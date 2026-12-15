#include "backend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace {

constexpr int MaxSavedReadingStates = 500;

QString defaultPinsPath() {
    const QString xdgState = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state");
    return xdgState + QStringLiteral("/omapis/pins.json");
}

QString defaultStatePath() {
    const QString xdgState = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state");
    return xdgState + QStringLiteral("/omapis/reading_state.json");
}

bool writeJsonAtomically(const QString &path, const QJsonDocument &doc, QJsonDocument::JsonFormat format) {
    if (path.isEmpty())
        return false;
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray payload = doc.toJson(format);
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

QString readingStateKeyFor(const QString &papisId, const QString &docFolder,
                           const QString &primaryPdf, const QString &activeFilePath) {
    if (papisId.isEmpty())
        return {};
    const QString active = activeFilePath.isEmpty() ? QString() : QDir::cleanPath(activeFilePath);
    const QString primary = primaryPdf.isEmpty() ? QString() : QDir::cleanPath(primaryPdf);
    if (active.isEmpty() || primary.isEmpty() || active == primary)
        return papisId;

    const QString folder = docFolder.isEmpty() ? QString() : QDir::cleanPath(docFolder);
    QString relative;
    if (!folder.isEmpty()) {
        const QString candidate = QDir(folder).relativeFilePath(active);
        if (candidate != QStringLiteral("..") && !candidate.startsWith(QStringLiteral("../")))
            relative = candidate;
    }
    if (relative.isEmpty()) {
        relative = active;
        while (relative.startsWith(QLatin1Char('/')))
            relative.remove(0, 1);
    }
    while (relative.startsWith(QStringLiteral("./")))
        relative.remove(0, 2);
    return papisId + QLatin1Char('|') + relative;
}

QVariantMap selectionToVariantMap(const PdfTextSelection &sel) {
    QVariantList rects;
    rects.reserve(sel.rects.size());
    for (const QRectF &r : sel.rects) {
        rects.push_back(QVariantMap{
            {QStringLiteral("x"), r.x()},
            {QStringLiteral("y"), r.y()},
            {QStringLiteral("w"), r.width()},
            {QStringLiteral("h"), r.height()}
        });
    }
    return {
        {QStringLiteral("text"), sel.text},
        {QStringLiteral("rects"), rects}
    };
}

} // namespace

Backend::Backend(std::shared_ptr<PdfStore> pdfStore,
                 const QString &databasePathOverride,
                 const QString &pinsPathOverride,
                 const QString &journalsPathOverride,
                 QObject *parent,
                 const QString &statePathOverride)
    : QObject(parent),
      m_pdfStore(pdfStore ? std::move(pdfStore) : std::make_shared<PdfStore>()),
      m_dbPathOverride(databasePathOverride),
      m_pinsPath(pinsPathOverride.isEmpty() ? defaultPinsPath() : pinsPathOverride),
      m_statePath(!statePathOverride.isEmpty()
                      ? statePathOverride
                      : (!pinsPathOverride.isEmpty()
                             ? (QFileInfo(pinsPathOverride).absolutePath() + QStringLiteral("/reading_state.json"))
                             : defaultStatePath())),
      m_journalsPath(journalsPathOverride.isEmpty() ? JournalAbbreviator::defaultConfigPath() : journalsPathOverride),
      m_libraryDir(PapisDb::resolveLibraryDir()) {
    m_papersModel.setPapers(&m_allPapers);
    m_workPool.setMaxThreadCount(2);

    loadPins();
    loadReadingState();
    discoverExternalApps();

    m_stateSaveTimer.setSingleShot(true);
    m_stateSaveTimer.setInterval(400);
    connect(&m_stateSaveTimer, &QTimer::timeout, this, &Backend::saveReadingState);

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
    if (m_stateDirty)
        saveReadingState();
    ++m_loadGeneration;
    if (m_pdfSearchCancel)
        m_pdfSearchCancel->store(true, std::memory_order_relaxed);
    m_pdfStore->bumpRevision();
    m_workPool.clear();
    m_workPool.waitForDone(2000);
}

void Backend::loadPins() {
    m_pinnedIds.clear();
    QFile file(m_pinsPath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonArray arr = QJsonDocument::fromJson(file.readAll()).array();
    for (const QJsonValue &v : arr) {
        const QString id = v.toString().trimmed();
        if (!id.isEmpty() && !m_pinnedIds.contains(id))
            m_pinnedIds << id;
    }
}

void Backend::savePins() const {
    if (m_pinsPath.isEmpty())
        return;
    QJsonArray arr;
    for (const QString &id : m_pinnedIds)
        arr.append(id);
    writeJsonAtomically(m_pinsPath, QJsonDocument(arr), QJsonDocument::Indented);
}

void Backend::loadReadingState() {
    m_readingStates.clear();
    m_singlePageMode = false;
    QFile file(m_statePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_singlePageMode = root.value(QStringLiteral("singlePageMode")).toBool(false);
    const QJsonObject papers = root.value(QStringLiteral("papers")).toObject();
    for (auto it = papers.constBegin(); it != papers.constEnd(); ++it) {
        const QString id = it.key().trimmed();
        if (id.isEmpty() || !it.value().isObject())
            continue;
        const QJsonObject entry = it.value().toObject();
        ReadingState st;
        st.page = std::max(0, entry.value(QStringLiteral("page")).toInt(0));
        st.zoom = std::clamp(entry.value(QStringLiteral("zoom")).toDouble(1.0), 0.5, 3.0);
        st.updatedAt = static_cast<qint64>(entry.value(QStringLiteral("ts")).toDouble(0.0));
        m_readingStates.insert(id, st);
    }
}

void Backend::scheduleReadingStateSave() {
    m_stateDirty = true;
    m_stateSaveTimer.start();
}

void Backend::saveReadingState() {
    m_stateSaveTimer.stop();
    if (m_statePath.isEmpty()) {
        m_stateDirty = false;
        return;
    }

    QVector<QPair<QString, ReadingState>> entries;
    entries.reserve(m_readingStates.size());
    for (auto it = m_readingStates.constBegin(); it != m_readingStates.constEnd(); ++it)
        entries.push_back({it.key(), it.value()});
    if (entries.size() > MaxSavedReadingStates) {
        std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
            return a.second.updatedAt > b.second.updatedAt;
        });
        entries.resize(MaxSavedReadingStates);
    }

    QJsonObject papersObj;
    for (const auto &kv : entries) {
        QJsonObject obj;
        obj.insert(QStringLiteral("page"), kv.second.page);
        obj.insert(QStringLiteral("zoom"), std::round(kv.second.zoom * 100.0) / 100.0);
        obj.insert(QStringLiteral("ts"), static_cast<double>(kv.second.updatedAt));
        papersObj.insert(kv.first, obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("singlePageMode"), m_singlePageMode);
    root.insert(QStringLiteral("papers"), papersObj);

    if (writeJsonAtomically(m_statePath, QJsonDocument(root), QJsonDocument::Compact))
        m_stateDirty = false;
}

void Backend::setSinglePageMode(bool singlePage) {
    if (m_singlePageMode == singlePage)
        return;
    m_singlePageMode = singlePage;
    emit readingStateChanged();
    scheduleReadingStateSave();
}

QString Backend::currentReadingStateKey() const {
    return readingStateKeyFor(m_currentPaper.value(QStringLiteral("papisId")).toString(),
                              m_currentPaper.value(QStringLiteral("docFolder")).toString(),
                              m_currentPaper.value(QStringLiteral("pdfPath")).toString(),
                              m_activeFilePath);
}

QVariantMap Backend::currentReadingState() const {
    const QString key = currentReadingStateKey();
    return key.isEmpty() ? QVariantMap{} : paperReadingState(key);
}

void Backend::saveCurrentReadingState(int page, double zoom) {
    const QString key = currentReadingStateKey();
    if (!key.isEmpty())
        savePaperReadingState(key, page, zoom);
}

QVariantMap Backend::paperReadingState(const QString &papisId) const {
    const auto it = m_readingStates.constFind(papisId);
    if (it == m_readingStates.constEnd())
        return {};
    return {
        {QStringLiteral("page"), it->page},
        {QStringLiteral("zoom"), it->zoom}
    };
}

void Backend::savePaperReadingState(const QString &papisId, int page, double zoom) {
    if (papisId.isEmpty())
        return;
    const int clampedPage = std::max(0, page);
    const double clampedZoom = std::clamp(std::round(zoom * 100.0) / 100.0, 0.5, 3.0);
    const auto it = m_readingStates.constFind(papisId);
    if (it != m_readingStates.constEnd() && it->page == clampedPage && std::abs(it->zoom - clampedZoom) < 0.001)
        return;
    m_readingStates.insert(papisId, {clampedPage, clampedZoom, QDateTime::currentSecsSinceEpoch()});
    scheduleReadingStateSave();
}

void Backend::discoverExternalApps() {
    struct AppSpec {
        const char *id;
        const char *label;
        const char *exe;
        bool isFolder;
    };
    static const AppSpec specs[] = {
        {"sioyek", "Sioyek", "sioyek", false},
        {"papers", "Papers", "papers", false},
        {"qpdfview", "qpdfview", "qpdfview", false},
        {"zathura", "Zathura", "zathura", false},
        {"evince", "Evince", "evince", false},
        {"okular", "Okular", "okular", false},
        {"chromium", "Chromium", "chromium", false},
        {"chrome", "Chrome", "google-chrome-stable", false},
        {"firefox", "Firefox", "firefox", false},
        {"brave", "Brave", "brave", false},
        {"folio", "Folio", "folio", true},
        {"nautilus", "Files", "nautilus", true},
        {"dolphin", "Dolphin", "dolphin", true},
        {"thunar", "Thunar", "thunar", true},
    };

    m_externalApps.clear();
    for (const auto &s : specs) {
        const QString path = QStandardPaths::findExecutable(QString::fromLatin1(s.exe));
        if (!path.isEmpty()) {
            m_externalApps.push_back(QVariantMap{
                {QStringLiteral("id"), QString::fromLatin1(s.id)},
                {QStringLiteral("label"), QString::fromLatin1(s.label)},
                {QStringLiteral("executable"), path},
                {QStringLiteral("isFolder"), s.isFolder}
            });
        }
    }
}

void Backend::armWatcher() {
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());

    auto watchPath = [this](const QString &p) {
        if (!p.isEmpty() && QFileInfo::exists(p))
            m_watcher.addPath(p);
    };

    if (!m_dbPath.isEmpty()) {
        const QFileInfo info(m_dbPath);
        watchPath(info.absoluteFilePath());
        watchPath(info.absoluteFilePath() + QStringLiteral("-wal"));
        watchPath(info.absolutePath());
    }
    if (!m_journalsPath.isEmpty()) {
        const QFileInfo jInfo(m_journalsPath);
        watchPath(jInfo.absoluteFilePath());
        watchPath(jInfo.absolutePath());
    }
}

void Backend::reload() {
    m_abbreviator.loadOverrides(m_journalsPath);
    const QString resolved = m_dbPathOverride.isEmpty() ? PapisDb::resolveDatabasePath() : m_dbPathOverride;
    if (resolved != m_dbPath) {
        m_dbPath = resolved;
        armWatcher();
    }

    if (m_dbPath.isEmpty() || !QFileInfo::exists(m_dbPath)) {
        m_allPapers.clear();
        m_collectionsModel.setNodes({});
        m_papersModel.applyFilter({}, m_includeSubfolders, {}, m_sortBy, m_sortAscending, m_pinnedIds);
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
    const JournalAbbreviator abbrCopy = m_abbreviator;
    QPointer<Backend> self(this);
    m_workPool.start([self, gen, pathCopy, abbrCopy] {
        PapisDb::LoadResult result = PapisDb::loadAll(pathCopy, &abbrCopy);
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

    if (!m_selectedCollection.isEmpty() && m_collectionsModel.rowOfPath(m_selectedCollection) < 0)
        m_selectedCollection.clear();
    m_collectionsModel.setSelectedPath(m_selectedCollection);

    emit libraryChanged();
    refilter(m_currentPapisId, !m_currentPapisId.isEmpty());
}

void Backend::selectCollection(const QString &path) {
    if (m_selectedCollection == path)
        return;
    m_selectedCollection = path;
    m_collectionsModel.setSelectedPath(path);
    refilter(m_currentPapisId, true);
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
    refilter(m_currentPapisId, true);
}

void Backend::setSearchQuery(const QString &query) {
    if (m_searchQuery == query)
        return;
    m_searchQuery = query;
    refilter(m_currentPapisId, true);
}

void Backend::setSortBy(const QString &sortBy) {
    const QString normalized = (sortBy == QLatin1String("title") || sortBy == QLatin1String("added"))
        ? sortBy
        : QStringLiteral("year");
    if (m_sortBy == normalized)
        return;
    m_sortBy = normalized;
    m_sortAscending = (normalized == QLatin1String("title"));
    refilter(m_currentPapisId, true);
}

void Backend::setSortAscending(bool ascending) {
    if (m_sortAscending == ascending)
        return;
    m_sortAscending = ascending;
    refilter(m_currentPapisId, true);
}

void Backend::toggleSortOrder() {
    setSortAscending(!m_sortAscending);
}

void Backend::togglePin(const QString &papisId) {
    if (papisId.isEmpty())
        return;
    const qsizetype idx = m_pinnedIds.indexOf(papisId);
    if (idx >= 0)
        m_pinnedIds.removeAt(idx);
    else
        m_pinnedIds.prepend(papisId);
    savePins();
    refilter(m_currentPapisId, true);
}

void Backend::toggleCurrentPin() {
    if (!m_currentPapisId.isEmpty())
        togglePin(m_currentPapisId);
}

const PaperItem *Backend::findPaperById(const QString &papisId) const {
    if (papisId.isEmpty())
        return nullptr;
    for (const PaperItem &paper : m_allPapers) {
        if (paper.papisId == papisId)
            return &paper;
    }
    return nullptr;
}

QString Backend::activePdfPath() const {
    if (!m_activeFilePath.isEmpty())
        return m_activeFilePath;
    return m_currentPaper.value(QStringLiteral("pdfPath")).toString();
}

void Backend::commitSelection(int paperIndex, const QString &papisId, const QVariantMap &paper,
                              const QString &activeFilePath, bool retryLoadIfUnloaded) {
    const bool paperChanged = (papisId != m_currentPapisId);
    const bool fileChanged = (activeFilePath != m_activeFilePath);
    const bool selectionStateChanged = paperIndex != m_currentPaperIndex
        || paperChanged || paper != m_currentPaper || fileChanged;

    m_currentPaperIndex = paperIndex;
    m_currentPapisId = papisId;
    m_currentPaper = paper;
    m_activeFilePath = activeFilePath;

    if (selectionStateChanged)
        emit selectionChanged();

    const bool documentChanged = paperChanged || fileChanged;
    const bool retryLoad = !documentChanged && retryLoadIfUnloaded
        && m_pdfPageCount == 0 && !m_pdfLoading;
    if (!documentChanged && !retryLoad)
        return;

    if (documentChanged)
        emit activeDocumentChanged(paperChanged);
    clearPdfSearch();
    loadCurrentPdf();
}

void Backend::refilter(const QString &preferredPapisId, bool preserveCurrent) {
    m_papersModel.applyFilter(m_selectedCollection, m_includeSubfolders,
                              m_searchQuery, m_sortBy, m_sortAscending, m_pinnedIds);
    emit filterChanged();

    if (preserveCurrent && !m_currentPapisId.isEmpty()) {
        if (const PaperItem *existing = findPaperById(m_currentPapisId)) {
            const int newRow = m_papersModel.rowOfPapisId(m_currentPapisId);
            const QVariantMap newMap = PaperListModel::paperToMap(*existing, m_pinnedIds.contains(existing->papisId));
            const QString newActive = (!m_activeFilePath.isEmpty() && existing->files.contains(m_activeFilePath))
                ? m_activeFilePath
                : existing->pdfPath;
            commitSelection(newRow, m_currentPapisId, newMap, newActive, false);
            return;
        }
    }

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
        commitSelection(-1, QString(), {}, QString(), true);
        return;
    }

    const PaperItem *paper = m_papersModel.paperAt(row);
    const QString newId = paper ? paper->papisId : QString();
    const bool samePaper = (newId == m_currentPapisId && !newId.isEmpty());
    const QVariantMap newMap = m_papersModel.paperMapAt(row);
    const QString nextActive = (samePaper && paper && !m_activeFilePath.isEmpty() && paper->files.contains(m_activeFilePath))
        ? m_activeFilePath
        : (paper ? paper->pdfPath : QString());
    commitSelection(row, newId, newMap, nextActive, true);
}

bool Backend::selectPaperFile(const QString &filePath) {
    const QString trimmed = filePath.trimmed();
    if (trimmed.isEmpty())
        return false;
    if (!trimmed.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        return openExternalFile(trimmed);
    if (trimmed == m_activeFilePath && (m_pdfPageCount > 0 || m_pdfLoading))
        return true;
    commitSelection(m_currentPaperIndex, m_currentPapisId, m_currentPaper, trimmed, true);
    return true;
}

QString Backend::formatCurrentAuthors(const QString &language) const {
    const QStringList authors = m_currentPaper.value(QStringLiteral("authors")).toStringList();
    if (!authors.isEmpty())
        return PapisDb::formatAuthors(authors, language);
    return m_currentPaper.value(QStringLiteral("author")).toString();
}

void Backend::loadCurrentPdf() {
    const int revision = m_pdfStore->bumpRevision();
    m_pdfRevision = revision;
    m_pdfPageCount = 0;
    m_pdfDefaultPageRatio = 1.414;
    m_pdfOutline.clear();
    m_pdfErrorCode.clear();

    const QString pdfPath = activePdfPath();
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
            self->m_pdfDefaultPageRatio = meta.defaultPageRatio;
            self->m_pdfOutline.clear();
            self->m_pdfOutline.reserve(meta.outline.size());
            for (const PdfOutlineEntry &entry : meta.outline) {
                self->m_pdfOutline.push_back(QVariantMap{
                    {QStringLiteral("title"), entry.title},
                    {QStringLiteral("pageIndex"), entry.pageIndex},
                    {QStringLiteral("depth"), entry.depth}
                });
            }
            self->m_pdfErrorCode = meta.error;
            emit self->pdfChanged();
        }, Qt::QueuedConnection);
    });
}

double Backend::pdfPageRatio(int pageIndex) const {
    if (m_pdfRevision <= 0 || pageIndex < 0 || pageIndex >= m_pdfPageCount)
        return m_pdfDefaultPageRatio;
    return m_pdfStore->pageRatio(m_pdfRevision, pageIndex);
}

QString Backend::pdfPageLabel(int pageIndex) const {
    if (m_pdfRevision <= 0 || pageIndex < 0 || pageIndex >= m_pdfPageCount)
        return {};
    return m_pdfStore->pageLabel(m_pdfRevision, pageIndex);
}

int Backend::resolvePageInput(const QString &input) const {
    if (m_pdfRevision <= 0 || m_pdfPageCount <= 0)
        return -1;
    return m_pdfStore->resolvePageInput(m_pdfRevision, input);
}

void Backend::prefetchPdfPage(int pageIndex, int targetWidth) {
    if (m_pdfRevision <= 0 || pageIndex < 0 || pageIndex >= m_pdfPageCount || targetWidth <= 0)
        return;
    m_pdfStore->enqueuePrefetch(m_pdfRevision, pageIndex, targetWidth);
}

void Backend::releasePdfCache() {
    m_pdfStore->clearRenderCache();
}

QVariantMap Backend::pdfSelectionBetween(int pageIndex, double startX, double startY,
                                         double endX, double endY) const {
    if (m_pdfRevision <= 0 || pageIndex < 0 || pageIndex >= m_pdfPageCount)
        return selectionToVariantMap(PdfTextSelection{});
    const PdfTextSelection sel = m_pdfStore->selectionBetween(
        m_pdfRevision, pageIndex, QPointF(startX, startY), QPointF(endX, endY));
    return selectionToVariantMap(sel);
}

QVariantMap Backend::pdfWordAt(int pageIndex, double x, double y) const {
    if (m_pdfRevision <= 0 || pageIndex < 0 || pageIndex >= m_pdfPageCount)
        return selectionToVariantMap(PdfTextSelection{});
    const PdfTextSelection sel = m_pdfStore->wordAt(m_pdfRevision, pageIndex, QPointF(x, y));
    return selectionToVariantMap(sel);
}

void Backend::copyPdfSelection(const QString &text, int pageIndex) const {
    QString body = text;
    body.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    body.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    body = body.trimmed();
    if (body.isEmpty())
        return;

    const QString path = currentAbsolutePath();
    const QString physical = QString::number(pageIndex + 1);
    const QString label = pdfPageLabel(pageIndex);
    const QString pageText = label.isEmpty() ? physical : label;

    QString header;
    if (!path.isEmpty())
        header += QStringLiteral("File: ") + path + QLatin1Char('\n');
    header += QStringLiteral("Page: ") + pageText;
    if (pageText != physical)
        header += QStringLiteral(" (") + physical + QLatin1Char(')');

    copyToClipboard(header + QStringLiteral("\n\n") + body);
}

void Backend::searchPdf(const QString &query) {
    const QString trimmed = query.trimmed();
    if (m_pdfSearchCancel)
        m_pdfSearchCancel->store(true, std::memory_order_relaxed);

    m_pdfSearchQuery = trimmed;
    m_pdfSearchHits.clear();
    m_pdfSearchCurrent = -1;
    m_pdfSearchHighlights.clear();

    if (trimmed.isEmpty() || m_pdfPageCount <= 0) {
        m_pdfSearching = false;
        emit pdfSearchChanged();
        return;
    }

    const int searchGen = ++m_pdfSearchGen;
    const int revision = m_pdfRevision;
    auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    m_pdfSearchCancel = cancelFlag;
    m_pdfSearching = true;
    emit pdfSearchChanged();

    auto store = m_pdfStore;
    QPointer<Backend> self(this);
    m_workPool.start([self, store, revision, searchGen, trimmed, cancelFlag] {
        QVector<PdfSearchHit> hits = store->searchDocument(revision, trimmed, *cancelFlag);
        if (!self || cancelFlag->load(std::memory_order_relaxed))
            return;
        QMetaObject::invokeMethod(self, [self, revision, searchGen, hits = std::move(hits)]() mutable {
            if (!self || searchGen != self->m_pdfSearchGen || revision != self->m_pdfRevision)
                return;
            self->m_pdfSearching = false;
            self->m_pdfSearchHits = std::move(hits);
            self->m_pdfSearchHighlights.clear();
            for (int i = 0; i < self->m_pdfSearchHits.size(); ++i) {
                const PdfSearchHit &h = self->m_pdfSearchHits[i];
                const QString key = QString::number(h.pageIndex);
                QVariantList list = self->m_pdfSearchHighlights.value(key).toList();
                list.push_back(QVariantMap{
                    {QStringLiteral("x"), h.x},
                    {QStringLiteral("y"), h.y},
                    {QStringLiteral("w"), h.w},
                    {QStringLiteral("h"), h.h},
                    {QStringLiteral("hitIndex"), i}
                });
                self->m_pdfSearchHighlights.insert(key, list);
            }
            self->m_pdfSearchCurrent = self->m_pdfSearchHits.isEmpty() ? -1 : 0;
            emit self->pdfSearchChanged();
            if (self->m_pdfSearchCurrent >= 0) {
                const PdfSearchHit &firstHit = self->m_pdfSearchHits[0];
                emit self->pdfSearchHitReady(firstHit.pageIndex, firstHit.y);
            }
        }, Qt::QueuedConnection);
    });
}

int Backend::nextPdfSearchHit() {
    if (m_pdfSearchHits.isEmpty())
        return -1;
    m_pdfSearchCurrent = (m_pdfSearchCurrent + 1) % m_pdfSearchHits.size();
    emit pdfSearchChanged();
    const PdfSearchHit &hit = m_pdfSearchHits[m_pdfSearchCurrent];
    emit pdfSearchHitReady(hit.pageIndex, hit.y);
    return hit.pageIndex;
}

int Backend::prevPdfSearchHit() {
    if (m_pdfSearchHits.isEmpty())
        return -1;
    m_pdfSearchCurrent = (m_pdfSearchCurrent - 1 + m_pdfSearchHits.size()) % m_pdfSearchHits.size();
    emit pdfSearchChanged();
    const PdfSearchHit &hit = m_pdfSearchHits[m_pdfSearchCurrent];
    emit pdfSearchHitReady(hit.pageIndex, hit.y);
    return hit.pageIndex;
}

void Backend::clearPdfSearch() {
    if (m_pdfSearchCancel)
        m_pdfSearchCancel->store(true, std::memory_order_relaxed);
    ++m_pdfSearchGen;
    const bool hadState = !m_pdfSearchQuery.isEmpty() || !m_pdfSearchHits.isEmpty() || m_pdfSearching;
    m_pdfSearchQuery.clear();
    m_pdfSearchHits.clear();
    m_pdfSearchCurrent = -1;
    m_pdfSearchHighlights.clear();
    m_pdfSearching = false;
    if (hadState)
        emit pdfSearchChanged();
}

bool Backend::openExternalPdf() const {
    return openExternalFile(activePdfPath());
}

bool Backend::openExternalFile(const QString &filePath) const {
    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
        return false;

    if (filePath.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
        const QString sioyek = QStandardPaths::findExecutable(QStringLiteral("sioyek"));
        if (!sioyek.isEmpty())
            return QProcess::startDetached(sioyek, {filePath});
    }
    return QProcess::startDetached(QStringLiteral("xdg-open"), {filePath});
}

bool Backend::openWithApp(const QString &appId) const {
    for (const QVariant &v : m_externalApps) {
        const QVariantMap app = v.toMap();
        if (app.value(QStringLiteral("id")).toString() != appId)
            continue;
        const bool isFolder = app.value(QStringLiteral("isFolder")).toBool();
        const QString target = isFolder
            ? m_currentPaper.value(QStringLiteral("docFolder")).toString()
            : activePdfPath();
        if (target.isEmpty() || !QFileInfo::exists(target))
            return false;
        return QProcess::startDetached(app.value(QStringLiteral("executable")).toString(), {target});
    }
    return false;
}

QString Backend::currentAbsolutePath() const {
    const QString pdf = activePdfPath();
    if (!pdf.isEmpty())
        return pdf;
    return m_currentPaper.value(QStringLiteral("docFolder")).toString();
}

QString Backend::currentRelativePath() const {
    const QString abs = currentAbsolutePath();
    if (abs.isEmpty())
        return {};
    if (!m_libraryDir.isEmpty()) {
        const QDir lib(m_libraryDir);
        const QString rel = lib.relativeFilePath(abs);
        if (!rel.startsWith(QStringLiteral("..")))
            return rel;
    }
    return QFileInfo(abs).fileName();
}

void Backend::copyToClipboard(const QString &text) const {
    if (text.isEmpty())
        return;
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}
