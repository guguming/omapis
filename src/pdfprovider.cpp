#include "pdfprovider.h"

#include <QColor>
#include <QFileInfo>
#include <QPdfBookmarkModel>
#include <QPdfDocument>
#include <QPdfDocumentRenderOptions>
#include <QPdfSelection>
#include <QPolygonF>
#include <QRectF>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace {

constexpr qsizetype MaxCacheBytes = 64 * 1024 * 1024; // 64 MiB hard LRU budget
constexpr size_t MaxPrefetchQueued = 3;
constexpr int MinRenderWidth = 200;
constexpr int MaxRenderWidth = 4096;
constexpr int MaxSearchHits = 2000;

void collectBookmarks(const QPdfBookmarkModel &model, const QModelIndex &parent,
                      int depth, int pageCount, QVector<PdfOutlineEntry> &out) {
    const int rows = model.rowCount(parent);
    for (int r = 0; r < rows; ++r) {
        const QModelIndex idx = model.index(r, 0, parent);
        PdfOutlineEntry entry;
        entry.title = model.data(idx, static_cast<int>(QPdfBookmarkModel::Role::Title)).toString().trimmed();
        entry.depth = depth;
        const int page = model.data(idx, static_cast<int>(QPdfBookmarkModel::Role::Page)).toInt();
        if (page >= 0 && page < pageCount)
            entry.pageIndex = page;
        if (!entry.title.isEmpty())
            out.push_back(std::move(entry));
        if (model.rowCount(idx) > 0)
            collectBookmarks(model, idx, depth + 1, pageCount, out);
    }
}

class PdfPageResponse : public QQuickImageResponse {
public:
    PdfPageResponse(std::shared_ptr<PdfStore> store, int revision, int pageIndex, int width)
        : m_cancelled(std::make_shared<std::atomic_bool>(false)) {
        auto cancelFlag = m_cancelled;
        store->enqueueVisibleRender(revision, pageIndex, width, cancelFlag,
                                    [this, cancelFlag](QImage img) {
                                        if (!cancelFlag->load(std::memory_order_relaxed))
                                            m_image = std::move(img);
                                        // Always queue finished() so cache-hit callbacks never emit
                                        // before requestImageResponse() returns to QQuickPixmap.
                                        QMetaObject::invokeMethod(this, &QQuickImageResponse::finished,
                                                                  Qt::QueuedConnection);
                                    });
    }

    QQuickTextureFactory *textureFactory() const override {
        return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override { return m_error; }

    void cancel() override { m_cancelled->store(true, std::memory_order_relaxed); }

private:
    std::shared_ptr<std::atomic_bool> m_cancelled;
    QImage m_image;
    QString m_error;
};

} // namespace

PdfStore::PdfStore() {
    m_workerThread.reset(QThread::create([this] { workerLoop(); }));
    m_workerThread->setObjectName(QStringLiteral("OmapisPdfWorker"));
    m_workerThread->start();
}

PdfStore::~PdfStore() {
    {
        QMutexLocker lock(&m_queueMutex);
        m_stopping = true;
        for (auto &job : m_visibleStack) {
            if (job.cancelled)
                job.cancelled->store(true, std::memory_order_relaxed);
            if (job.onDone)
                job.onDone({});
        }
        m_visibleStack.clear();
        m_prefetchQueue.clear();
        m_pendingVisible.store(0, std::memory_order_relaxed);
    }
    m_queueCv.wakeAll();
    if (m_workerThread && m_workerThread->isRunning())
        m_workerThread->wait(3000);
}

int PdfStore::bumpRevision() {
    int rev = 0;
    {
        QMutexLocker lock(&m_mutex);
        rev = ++m_revision;
    }
    // Immediately flush any queued renders from previous documents.
    std::vector<std::function<void(QImage)>> staleCallbacks;
    {
        QMutexLocker qlock(&m_queueMutex);
        for (auto &job : m_visibleStack) {
            if (job.onDone)
                staleCallbacks.push_back(std::move(job.onDone));
        }
        m_visibleStack.clear();
        m_prefetchQueue.clear();
        m_pendingVisible.store(0, std::memory_order_relaxed);
    }
    for (auto &cb : staleCallbacks)
        cb({});
    return rev;
}

int PdfStore::currentRevision() const {
    QMutexLocker lock(&m_mutex);
    return m_revision;
}

void PdfStore::clearCacheLocked() {
    m_cache.clear();
    m_cacheBytes = 0;
}

void PdfStore::insertCacheLocked(const CacheKey &key, const QImage &image) {
    if (image.isNull())
        return;
    for (int i = 0; i < m_cache.size(); ++i) {
        if (m_cache[i].key == key) {
            CacheEntry entry = m_cache.takeAt(i);
            m_cache.push_back(std::move(entry));
            return;
        }
    }
    const qsizetype bytes = image.sizeInBytes();
    while (!m_cache.isEmpty() && (m_cacheBytes + bytes > MaxCacheBytes)) {
        m_cacheBytes -= m_cache.first().bytes;
        m_cache.removeFirst();
    }
    m_cache.push_back({key, image, bytes});
    m_cacheBytes += bytes;
}

QSizeF PdfStore::pagePointSizeLocked(int pageIndex) {
    if (!m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return QSizeF(595.0, 842.0);
    auto it = m_pageSizes.constFind(pageIndex);
    if (it != m_pageSizes.constEnd())
        return *it;
    QSizeF sz = m_doc->pagePointSize(pageIndex);
    if (sz.width() <= 0.0 || sz.height() <= 0.0)
        sz = QSizeF(595.0, 842.0);
    m_pageSizes.insert(pageIndex, sz);
    return sz;
}

PdfDocumentMeta PdfStore::loadDocument(int revision, const QString &filePath) {
    PdfDocumentMeta meta;
    meta.revision = revision;

    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        meta.error = QStringLiteral("missing");
        clearDocument(revision);
        return meta;
    }

    if (currentRevision() != revision)
        return meta;

    auto doc = std::make_unique<QPdfDocument>();
    const QPdfDocument::Error err = doc->load(filePath);
    if (err != QPdfDocument::Error::None) {
        meta.error = (err == QPdfDocument::Error::IncorrectPassword
                      || err == QPdfDocument::Error::UnsupportedSecurityScheme)
            ? QStringLiteral("locked")
            : QStringLiteral("open_failed");
        clearDocument(revision);
        return meta;
    }

    if (currentRevision() != revision)
        return meta;

    const int count = doc->pageCount();
    meta.pageCount = count;

    QSizeF firstSize(595.0, 842.0);
    if (count > 0) {
        const QSizeF s0 = doc->pagePointSize(0);
        if (s0.width() > 0.0 && s0.height() > 0.0)
            firstSize = s0;
    }
    meta.defaultPageRatio = firstSize.height() / firstSize.width();

    QPdfBookmarkModel bookmarks;
    bookmarks.setDocument(doc.get());
    if (bookmarks.rowCount() > 0)
        collectBookmarks(bookmarks, QModelIndex(), 0, count, meta.outline);
    bookmarks.setDocument(nullptr);

    std::unique_ptr<QPdfDocument> oldDoc;
    {
        QMutexLocker lock(&m_mutex);
        if (revision != m_revision)
            return meta;

        oldDoc = std::move(m_doc);
        m_doc = std::move(doc);
        m_loadedPath = filePath;
        m_pageCount = count;
        m_defaultRatio = meta.defaultPageRatio;
        m_pageSizes.clear();
        m_pageLabels.clear();
        if (count > 0)
            m_pageSizes.insert(0, firstSize);
        clearCacheLocked();
    }
    oldDoc.reset();
    return meta;
}

void PdfStore::clearDocument(int revision) {
    std::unique_ptr<QPdfDocument> oldDoc;
    {
        QMutexLocker lock(&m_mutex);
        if (revision != m_revision)
            return;
        oldDoc = std::move(m_doc);
        m_loadedPath.clear();
        m_pageCount = 0;
        m_defaultRatio = 1.414;
        m_pageSizes.clear();
        m_pageLabels.clear();
        clearCacheLocked();
    }
    oldDoc.reset();
}

void PdfStore::clearRenderCache() {
    QMutexLocker lock(&m_mutex);
    clearCacheLocked();
}

double PdfStore::pageRatio(int revision, int pageIndex) {
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return m_defaultRatio;
    const QSizeF sz = pagePointSizeLocked(pageIndex);
    return sz.height() / sz.width();
}

QString PdfStore::pageLabel(int revision, int pageIndex) {
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return {};
    auto it = m_pageLabels.constFind(pageIndex);
    if (it != m_pageLabels.constEnd())
        return *it;
    QString lbl = m_doc->pageLabel(pageIndex).trimmed();
    if (lbl.isEmpty())
        lbl = QString::number(pageIndex + 1);
    m_pageLabels.insert(pageIndex, lbl);
    return lbl;
}

int PdfStore::resolvePageInput(int revision, const QString &input) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty())
        return -1;

    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || m_pageCount <= 0)
        return -1;

    // 1. Prefer PDF logical page label (exact, then case-insensitive fallback for roman numerals).
    int idx = m_doc->pageIndexForLabel(trimmed);
    if (idx >= 0 && idx < m_pageCount)
        return idx;
    const QString lower = trimmed.toLower();
    if (lower != trimmed) {
        idx = m_doc->pageIndexForLabel(lower);
        if (idx >= 0 && idx < m_pageCount)
            return idx;
    }

    // 2. Fall back to 1-based physical page number.
    bool ok = false;
    const int physical = trimmed.toInt(&ok);
    if (ok && physical >= 1)
        return std::min(m_pageCount - 1, physical - 1);

    return -1;
}

bool PdfStore::isCached(int revision, int pageIndex, int targetWidth) const {
    const int width = std::clamp(targetWidth, MinRenderWidth, MaxRenderWidth);
    const CacheKey key{revision, pageIndex, width};
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision)
        return false;
    for (const CacheEntry &entry : m_cache) {
        if (entry.key == key)
            return true;
    }
    return false;
}

qsizetype PdfStore::cacheBytes() const {
    QMutexLocker lock(&m_mutex);
    return m_cacheBytes;
}

QImage PdfStore::renderPage(int revision, int pageIndex, int targetWidth) {
    const int width = std::clamp(targetWidth, MinRenderWidth, MaxRenderWidth);
    const CacheKey key{revision, pageIndex, width};

    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return {};

    for (int i = 0; i < m_cache.size(); ++i) {
        if (m_cache[i].key == key) {
            CacheEntry hit = m_cache.takeAt(i);
            m_cache.push_back(hit);
            return hit.image;
        }
    }

    const QSizeF pts = pagePointSizeLocked(pageIndex);
    const double ratio = pts.height() / pts.width();
    const int targetHeight = std::max(1, static_cast<int>(std::lround(static_cast<double>(width) * ratio)));

    QPdfDocumentRenderOptions opts;
    opts.setRenderFlags(QPdfDocumentRenderOptions::RenderFlag::Annotations
                        | QPdfDocumentRenderOptions::RenderFlag::OptimizedForLcd);

    QImage rendered = m_doc->render(pageIndex, QSize(width, targetHeight), opts,
                                    QImage::Format_RGB32, Qt::white);
    if (rendered.isNull())
        return {};

    insertCacheLocked(key, rendered);
    return rendered;
}

void PdfStore::enqueueVisibleRender(int revision, int pageIndex, int targetWidth,
                                    std::shared_ptr<std::atomic_bool> cancelled,
                                    std::function<void(QImage)> onDone) {
    // Fast path: cache hit returns immediately without touching the worker queue.
    {
        const int width = std::clamp(targetWidth, MinRenderWidth, MaxRenderWidth);
        const CacheKey key{revision, pageIndex, width};
        QMutexLocker lock(&m_mutex);
        if (revision == m_revision) {
            for (int i = 0; i < m_cache.size(); ++i) {
                if (m_cache[i].key == key) {
                    CacheEntry hit = m_cache.takeAt(i);
                    m_cache.push_back(hit);
                    lock.unlock();
                    if (onDone)
                        onDone(hit.image);
                    return;
                }
            }
        }
    }

    {
        QMutexLocker qlock(&m_queueMutex);
        if (m_stopping) {
            qlock.unlock();
            if (onDone)
                onDone({});
            return;
        }
        m_visibleStack.push_back({revision, pageIndex, targetWidth, std::move(cancelled), std::move(onDone)});
        m_pendingVisible.store(static_cast<int>(m_visibleStack.size()), std::memory_order_relaxed);
    }
    m_queueCv.wakeOne();
}

void PdfStore::enqueuePrefetch(int revision, int pageIndex, int targetWidth) {
    if (revision <= 0 || pageIndex < 0 || targetWidth <= 0)
        return;
    if (isCached(revision, pageIndex, targetWidth))
        return;

    QMutexLocker qlock(&m_queueMutex);
    if (m_stopping)
        return;
    for (const auto &job : m_prefetchQueue) {
        if (job.revision == revision && job.pageIndex == pageIndex && job.width == targetWidth)
            return;
    }
    while (m_prefetchQueue.size() >= MaxPrefetchQueued)
        m_prefetchQueue.pop_front();
    m_prefetchQueue.push_back({revision, pageIndex, targetWidth, nullptr, nullptr});
    m_queueCv.wakeOne();
}

void PdfStore::workerLoop() {
    while (true) {
        RenderJob job;
        bool isVisible = false;
        {
            QMutexLocker qlock(&m_queueMutex);
            while (!m_stopping && m_visibleStack.empty() && m_prefetchQueue.empty())
                m_queueCv.wait(&m_queueMutex);
            if (m_stopping)
                break;

            // Priority 1: LIFO visible pages (newest viewport page first).
            if (!m_visibleStack.empty()) {
                job = std::move(m_visibleStack.back());
                m_visibleStack.pop_back();
                m_pendingVisible.store(static_cast<int>(m_visibleStack.size()), std::memory_order_relaxed);
                isVisible = true;
            } else {
                // Priority 2: Idle neighbor prefetch (only when visible stack is empty).
                job = std::move(m_prefetchQueue.front());
                m_prefetchQueue.pop_front();
            }
        }

        const bool skip = (job.cancelled && job.cancelled->load(std::memory_order_relaxed))
            || currentRevision() != job.revision;
        QImage result;
        if (!skip)
            result = renderPage(job.revision, job.pageIndex, job.width);

        if (isVisible && job.onDone)
            job.onDone(std::move(result));
    }
}

QVector<PdfSearchHit> PdfStore::searchDocument(int revision, const QString &query,
                                               const std::atomic_bool &cancelled) {
    QVector<PdfSearchHit> hits;
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return hits;

    int pageCount = 0;
    {
        QMutexLocker lock(&m_mutex);
        if (revision != m_revision || !m_doc)
            return hits;
        pageCount = m_pageCount;
    }

    for (int i = 0; i < pageCount; ++i) {
        if (cancelled.load(std::memory_order_relaxed) || currentRevision() != revision)
            return {};

        // Yield cleanly whenever a visible page render is waiting in the LIFO stack.
        if (m_pendingVisible.load(std::memory_order_relaxed) > 0)
            QThread::msleep(4);

        QMutexLocker lock(&m_mutex);
        if (revision != m_revision || !m_doc || i >= m_pageCount)
            return {};

        const QSizeF pts = pagePointSizeLocked(i);
        const QString pageText = m_doc->getAllText(i).text();
        if (pageText.isEmpty())
            continue;

        qsizetype pos = 0;
        while ((pos = pageText.indexOf(needle, pos, Qt::CaseInsensitive)) >= 0) {
            const QPdfSelection sel = m_doc->getSelectionAtIndex(i, static_cast<int>(pos),
                                                                 static_cast<int>(needle.size()));
            const QList<QPolygonF> polys = sel.bounds();
            if (!polys.isEmpty()) {
                for (const QPolygonF &poly : polys) {
                    const QRectF r = poly.boundingRect();
                    if (r.width() <= 0.0 || r.height() <= 0.0)
                        continue;
                    PdfSearchHit hit;
                    hit.pageIndex = i;
                    hit.x = std::clamp(r.x() / pts.width(), 0.0, 1.0);
                    hit.y = std::clamp(r.y() / pts.height(), 0.0, 1.0);
                    hit.w = std::clamp(r.width() / pts.width(), 0.0, 1.0 - hit.x);
                    hit.h = std::clamp(r.height() / pts.height(), 0.0, 1.0 - hit.y);
                    hits.push_back(hit);
                    if (hits.size() >= MaxSearchHits)
                        return hits;
                }
            } else if (sel.isValid()) {
                const QRectF r = sel.boundingRectangle();
                if (r.width() > 0.0 && r.height() > 0.0) {
                    PdfSearchHit hit;
                    hit.pageIndex = i;
                    hit.x = std::clamp(r.x() / pts.width(), 0.0, 1.0);
                    hit.y = std::clamp(r.y() / pts.height(), 0.0, 1.0);
                    hit.w = std::clamp(r.width() / pts.width(), 0.0, 1.0 - hit.x);
                    hit.h = std::clamp(r.height() / pts.height(), 0.0, 1.0 - hit.y);
                    hits.push_back(hit);
                    if (hits.size() >= MaxSearchHits)
                        return hits;
                }
            }
            pos += std::max<qsizetype>(1, needle.size());
        }
    }

    return hits;
}

PdfImageProvider::PdfImageProvider(std::shared_ptr<PdfStore> store) : m_store(std::move(store)) {}

PdfImageProvider::~PdfImageProvider() = default;

QQuickImageResponse *PdfImageProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    const QStringList parts = id.split('/');
    int revision = 0;
    int pageIndex = -1;
    int width = requestedSize.width() > 0 ? requestedSize.width() : 800;

    if (parts.size() >= 2) {
        revision = parts[0].toInt();
        pageIndex = parts[1].toInt();
    }
    if (parts.size() >= 3 && parts[2].toInt() > 0) {
        width = parts[2].toInt();
    }
    return new PdfPageResponse(m_store, revision, pageIndex, width);
}
