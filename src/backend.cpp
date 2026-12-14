#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QProcess>
#include <QRunnable>
#include <QStandardPaths>
#include <QThreadPool>

Backend::Backend(std::shared_ptr<PdfStore> pdfStore, const QString &databasePathOverride, QObject *parent)
    : QObject(parent),
      m_pdfStore(pdfStore ? std::move(pdfStore) : std::make_shared<PdfStore>()),
      m_dbPathOverride(databasePathOverride) {
    m_papersModel.setPapers(&m_allPapers);
    m_workPool.setMaxThreadCount(2);

    m_reloadDebounce.setSingleShot(true);
    m_reloadDebounce.setInterval(250);
    connect(&m_reloadDebounce, &QTimer::timeout, this, &Backend::reload);

    auto onFsChange = [this](const QString &) {
        armWatcher();
        m_reloadDebounce.start();
    };
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, onFsChange);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, onFsChange);

    reload();
}

Backend::~Backend() {
    ++m_loadGeneration;
    m_pdfStore->bumpRevision();
    m_workPool.clear();
    m_workPool.waitForDone(2000);
}

void Backend::armWatcher() {
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());

    if (m_dbPath.isEmpty())
        return;
    const QFileInfo info(m_dbPath);
    if (info.exists())
        m_watcher.addPath(info.absoluteFilePath());
    const QString walPath = info.absoluteFilePath() + QStringLiteral("-wal");
    if (QFileInfo::exists(walPath))
        m_watcher.addPath(walPath);
    const QString dirPath = info.absolutePath();
    if (QDir(dirPath).exists())
        m_watcher.addPath(dirPath);
}

void Backend::reload() {
    const QString resolved = m_dbPathOverride.isEmpty() ? PapisDb::resolveDatabasePath() : m_dbPathOverride;
    if (resolved != m_dbPath) {
        m_dbPath = resolved;
        armWatcher();
    }

    if (m_dbPath.isEmpty() || !QFileInfo::exists(m_dbPath)) {
        m_allPapers.clear();
        m_collectionsModel.setNodes({});
        m_papersModel.applyFilter({}, m_includeSubfolders, {}, m_sortBy);
        m_errorCode = QStringLiteral("missing_db");
        m_errorDetail = m_dbPath;
        m_loading = false;
        emit loadingChanged();
        emit libraryChanged();
        emit filterChanged();
        selectPaper(-1);
        return;
    }

    armWatcher();
    const int gen = ++m_loadGeneration;
    m_loading = true;
    emit loadingChanged();

    const QString pathCopy = m_dbPath;
    QPointer<Backend> self(this);
    m_workPool.start([self, gen, pathCopy] {
        PapisDb::LoadResult result = PapisDb::loadAll(pathCopy);
        if (!self)
            return;
        QMetaObject::invokeMethod(self, [self, gen, res = std::move(result)]() mutable {
            if (self)
                self->applyLoadedResult(gen, std::move(res));
        }, Qt::QueuedConnection);
    });
}

void Backend::applyLoadedResult(int generation, PapisDb::LoadResult result) {
    if (generation != m_loadGeneration)
        return;

    m_loading = false;
    emit loadingChanged();

    if (!result.error.isEmpty()) {
        m_errorCode = QStringLiteral("db_error");
        m_errorDetail = result.error;
        emit libraryChanged();
        return;
    }

    m_errorCode.clear();
    m_errorDetail.clear();
    m_allPapers = std::move(result.papers);
    m_collectionsModel.setNodes(PapisDb::buildCollectionTree(m_allPapers));
    m_collectionsModel.setIncludeSubfolders(m_includeSubfolders);

    // If the previously selected collection vanished, fall back to All Papers.
    if (!m_selectedCollection.isEmpty() && m_collectionsModel.rowOfPath(m_selectedCollection) < 0)
        m_selectedCollection.clear();
    m_collectionsModel.setSelectedPath(m_selectedCollection);

    emit libraryChanged();
    refilter(m_currentPapisId);
}

void Backend::selectCollection(const QString &path) {
    if (m_selectedCollection == path)
        return;
    m_selectedCollection = path;
    m_collectionsModel.setSelectedPath(path);
    refilter(m_currentPapisId);
}

void Backend::selectCollectionRow(int row) {
    if (row < 0 || row >= m_collectionsModel.rowCount())
        return;
    selectCollection(m_collectionsModel.pathAt(row));
}

void Backend::toggleCollectionExpanded(int row) {
    m_collectionsModel.toggleExpanded(row);
    emit filterChanged();
}

void Backend::setCollectionExpanded(int row, bool expanded) {
    m_collectionsModel.setExpanded(row, expanded);
    emit filterChanged();
}

void Backend::collapseOrSelectParent(int row) {
    if (row < 0 || row >= m_collectionsModel.rowCount())
        return;
    if (m_collectionsModel.hasChildrenAt(row) && m_collectionsModel.isExpandedAt(row)) {
        m_collectionsModel.setExpanded(row, false);
        emit filterChanged();
        return;
    }
    const QString parent = m_collectionsModel.parentPathAt(row);
    if (!parent.isEmpty())
        selectCollection(parent);
}

void Backend::setIncludeSubfolders(bool include) {
    if (m_includeSubfolders == include)
        return;
    m_includeSubfolders = include;
    m_collectionsModel.setIncludeSubfolders(include);
    refilter(m_currentPapisId);
}

void Backend::setSearchQuery(const QString &query) {
    if (m_searchQuery == query)
        return;
    m_searchQuery = query;
    refilter(m_currentPapisId);
}

void Backend::setSortBy(const QString &sortBy) {
    const QString normalized = (sortBy == QLatin1String("title") || sortBy == QLatin1String("added"))
        ? sortBy
        : QStringLiteral("year");
    if (m_sortBy == normalized)
        return;
    m_sortBy = normalized;
    refilter(m_currentPapisId);
}

void Backend::refilter(const QString &preferredPapisId) {
    m_papersModel.applyFilter(m_selectedCollection, m_includeSubfolders, m_searchQuery, m_sortBy);
    emit filterChanged();

    if (m_papersModel.rowCount() == 0) {
        selectPaper(-1);
        return;
    }
    int nextRow = m_papersModel.rowOfPapisId(preferredPapisId);
    if (nextRow < 0)
        nextRow = 0;
    selectPaper(nextRow);
}

void Backend::selectPaper(int row) {
    if (row < 0 || row >= m_papersModel.rowCount()) {
        const bool changed = (m_currentPaperIndex != -1 || !m_currentPapisId.isEmpty());
        m_currentPaperIndex = -1;
        m_currentPapisId.clear();
        m_currentPaper.clear();
        if (changed)
            emit selectionChanged();
        loadCurrentPdf();
        return;
    }

    const PaperItem *paper = m_papersModel.paperAt(row);
    const QString newId = paper ? paper->papisId : QString();
    const bool samePaper = (newId == m_currentPapisId && !newId.isEmpty());

    m_currentPaperIndex = row;
    m_currentPapisId = newId;
    m_currentPaper = m_papersModel.paperMapAt(row);
    emit selectionChanged();

    if (!samePaper || (m_pdfPageCount == 0 && !m_pdfLoading))
        loadCurrentPdf();
}

void Backend::loadCurrentPdf() {
    const int revision = m_pdfStore->bumpRevision();
    m_pdfRevision = revision;
    m_pdfPageCount = 0;
    m_pdfPageRatios.clear();
    m_pdfErrorCode.clear();

    const QString pdfPath = m_currentPaper.value(QStringLiteral("pdfPath")).toString();
    if (pdfPath.isEmpty()) {
        m_pdfLoading = false;
        m_pdfStore->clearDocument(revision);
        emit pdfChanged();
        return;
    }

    if (!QFileInfo::exists(pdfPath)) {
        m_pdfLoading = false;
        m_pdfErrorCode = QStringLiteral("missing");
        m_pdfStore->clearDocument(revision);
        emit pdfChanged();
        return;
    }

    m_pdfLoading = true;
    emit pdfChanged();

    auto store = m_pdfStore;
    QPointer<Backend> self(this);
    m_workPool.start([self, store, revision, pdfPath] {
        PdfDocumentMeta meta = store->loadDocument(revision, pdfPath);
        if (!self)
            return;
        QMetaObject::invokeMethod(self, [self, meta = std::move(meta)]() {
            if (!self || meta.revision != self->m_pdfRevision)
                return;
            self->m_pdfLoading = false;
            self->m_pdfPageCount = meta.pageCount;
            self->m_pdfPageRatios.clear();
            self->m_pdfPageRatios.reserve(meta.pageRatios.size());
            for (double ratio : meta.pageRatios)
                self->m_pdfPageRatios.push_back(ratio);
            self->m_pdfErrorCode = meta.error;
            emit self->pdfChanged();
        }, Qt::QueuedConnection);
    });
}

bool Backend::openExternalPdf() const {
    const QString pdfPath = m_currentPaper.value(QStringLiteral("pdfPath")).toString();
    if (pdfPath.isEmpty() || !QFileInfo::exists(pdfPath))
        return false;

    const QString sioyek = QStandardPaths::findExecutable(QStringLiteral("sioyek"));
    if (!sioyek.isEmpty())
        return QProcess::startDetached(sioyek, {pdfPath});
    return QProcess::startDetached(QStringLiteral("xdg-open"), {pdfPath});
}

bool Backend::openPaperFolder() const {
    const QString folder = m_currentPaper.value(QStringLiteral("docFolder")).toString();
    if (folder.isEmpty() || !QDir(folder).exists())
        return false;
    return QProcess::startDetached(QStringLiteral("xdg-open"), {folder});
}

void Backend::copyToClipboard(const QString &text) const {
    if (text.isEmpty())
        return;
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}
