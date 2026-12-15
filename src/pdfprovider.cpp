#include "pdfprovider.h"
#include "textutil.h"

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
#include <limits>

namespace {

constexpr qsizetype MaxCacheBytes = 64 * 1024 * 1024; // 64 MiB hard LRU budget
constexpr size_t MaxPrefetchQueued = 3;
constexpr size_t MaxTextPrefetchQueued = 4;
constexpr int MaxTextLayouts = 64;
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

    void cancel() override { m_cancelled->store(true, std::memory_order_relaxed); }

private:
    std::shared_ptr<std::atomic_bool> m_cancelled;
    QImage m_image;
};

PdfTextSelection selectionFromPdf(const QPdfSelection &sel, const QSizeF &pts) {
    PdfTextSelection out;
    if (!sel.isValid())
        return out;
    out.text = sel.text();

    QList<QPolygonF> polys = sel.bounds();
    if (polys.isEmpty()) {
        const QRectF bounding = sel.boundingRectangle();
        if (bounding.width() > 0.0 && bounding.height() > 0.0)
            polys.push_back(QPolygonF(bounding));
    }

    auto addRect = [&](const QRectF &r) {
        const double x0 = std::clamp(r.x() / pts.width(), 0.0, 1.0);
        const double y0 = std::clamp(r.y() / pts.height(), 0.0, 1.0);
        const double x1 = std::clamp(r.right() / pts.width(), 0.0, 1.0);
        const double y1 = std::clamp(r.bottom() / pts.height(), 0.0, 1.0);
        if (x1 - x0 <= 0.0 || y1 - y0 <= 0.0)
            return;
        out.rects.push_back(QRectF(x0, y0, x1 - x0, y1 - y0));
    };
    for (const QPolygonF &poly : polys)
        addRect(poly.boundingRect());
    return out;
}

bool isWordCore(QChar ch) {
    return ch.isLetterOrNumber() && !isCjkChar(ch);
}

bool isWordJoiner(QChar ch) {
    return ch == QLatin1Char('-')
        || ch == QLatin1Char('\'')
        || ch == QChar(0x2019)
        || ch == QLatin1Char('_');
}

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
        m_textQueue.clear();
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
        m_textLayouts.clear();
        m_textLayoutOrder.clear();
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
        m_textQueue.clear();
        m_prefetchQueue.clear();
        m_textLayoutsReady.clear();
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
        m_pageCount = count;
        m_defaultRatio = meta.defaultPageRatio;
        m_pageSizes.clear();
        m_pageLabels.clear();
        m_textLayouts.clear();
        m_textLayoutOrder.clear();
        {
            QMutexLocker qlock(&m_queueMutex);
            m_textLayoutsReady.clear();
        }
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
        m_pageCount = 0;
        m_defaultRatio = 1.414;
        m_pageSizes.clear();
        m_pageLabels.clear();
        m_textLayouts.clear();
        m_textLayoutOrder.clear();
        {
            QMutexLocker qlock(&m_queueMutex);
            m_textLayoutsReady.clear();
        }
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

void PdfStore::enqueueTextLayout(int revision, int pageIndex) {
    if (revision <= 0 || pageIndex < 0)
        return;
    {
        QMutexLocker qlock(&m_queueMutex);
        if (m_stopping)
            return;
        if (m_textLayoutsReady.contains(pageIndex))
            return;
        for (const auto &entry : m_textQueue) {
            if (entry.first == revision && entry.second == pageIndex)
                return;
        }
        while (m_textQueue.size() >= MaxTextPrefetchQueued)
            m_textQueue.pop_front();
        m_textQueue.emplace_back(revision, pageIndex);
    }
    m_queueCv.wakeOne();
}

void PdfStore::enqueueVisibleRender(int revision, int pageIndex, int targetWidth,
                                    std::shared_ptr<std::atomic_bool> cancelled,
                                    std::function<void(QImage)> onDone) {
    enqueueTextLayout(revision, pageIndex);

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
    enqueueTextLayout(revision, pageIndex);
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
        int textRevision = 0;
        int textPage = -1;
        {
            QMutexLocker qlock(&m_queueMutex);
            while (!m_stopping && m_visibleStack.empty() && m_prefetchQueue.empty()
                   && m_textQueue.empty()) {
                m_queueCv.wait(&m_queueMutex);
            }
            if (m_stopping)
                break;

            // Priority 1: LIFO visible pages (newest viewport page first).
            if (!m_visibleStack.empty()) {
                job = std::move(m_visibleStack.back());
                m_visibleStack.pop_back();
                m_pendingVisible.store(static_cast<int>(m_visibleStack.size()), std::memory_order_relaxed);
                isVisible = true;
            } else if (!m_prefetchQueue.empty()) {
                // Priority 2: Idle neighbor prefetch (only when visible stack is empty).
                job = std::move(m_prefetchQueue.front());
                m_prefetchQueue.pop_front();
            } else {
                // Priority 3: Idle text layout prefetch (keeps first selection off getAllText).
                textRevision = m_textQueue.front().first;
                textPage = m_textQueue.front().second;
                m_textQueue.pop_front();
            }
        }

        if (textPage >= 0) {
            QMutexLocker lock(&m_mutex);
            if (textRevision == m_revision && m_doc)
                textLayoutLocked(textPage);
            continue;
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

const PdfStore::PageTextLayout &PdfStore::textLayoutLocked(int pageIndex) {
    auto it = m_textLayouts.constFind(pageIndex);
    if (it != m_textLayouts.constEnd()) {
        m_textLayoutOrder.removeAll(pageIndex);
        m_textLayoutOrder.append(pageIndex);
        return *it;
    }

    PageTextLayout layout;
    if (m_doc && pageIndex >= 0 && pageIndex < m_pageCount) {
        const QSizeF pts = pagePointSizeLocked(pageIndex);
        const QPdfSelection all = m_doc->getAllText(pageIndex);
        layout.text = all.text();
        const QList<QPolygonF> bounds = all.bounds();

        QVector<QPair<int, int>> ranges;
        int lineStart = 0;
        for (int i = 0; i < layout.text.size(); ++i) {
            if (layout.text.at(i) != QLatin1Char('\n'))
                continue;
            int lineEnd = i;
            if (lineEnd > lineStart && layout.text.at(lineEnd - 1) == QLatin1Char('\r'))
                --lineEnd;
            ranges.push_back({lineStart, lineEnd});
            lineStart = i + 1;
        }
        if (lineStart < layout.text.size() || ranges.isEmpty())
            ranges.push_back({lineStart, layout.text.size()});

        auto normalizedRect = [&](const QPolygonF &poly) {
            const QRectF r = poly.boundingRect();
            const double x0 = std::clamp(r.x() / pts.width(), 0.0, 1.0);
            const double y0 = std::clamp(r.y() / pts.height(), 0.0, 1.0);
            const double x1 = std::clamp(r.right() / pts.width(), 0.0, 1.0);
            const double y1 = std::clamp(r.bottom() / pts.height(), 0.0, 1.0);
            return QRectF(x0, y0, std::max(0.0, x1 - x0), std::max(0.0, y1 - y0));
        };

        for (int i = 0; i < ranges.size(); ++i) {
            TextLine line;
            line.start = ranges[i].first;
            line.end = ranges[i].second;
            if (bounds.size() == ranges.size()) {
                line.rect = normalizedRect(bounds.at(i));
            } else if (!bounds.isEmpty()) {
                // Bounds and newline-split lines can disagree on unusual PDFs
                // (multi-column, rotated text, merged fragments). Map proportionally
                // instead of reusing the last bounds rect for every remaining line;
                // point-based PDFium selection remains exact in this fallback case.
                const int boundIndex = std::clamp(
                    static_cast<int>(i * bounds.size() / ranges.size()),
                    0, static_cast<int>(bounds.size()) - 1);
                line.rect = normalizedRect(bounds.at(boundIndex));
            }
            layout.lines.push_back(line);
        }
    }
    while (m_textLayoutOrder.size() >= MaxTextLayouts) {
        const int victim = m_textLayoutOrder.takeFirst();
        m_textLayouts.remove(victim);
        QMutexLocker qlock(&m_queueMutex);
        m_textLayoutsReady.remove(victim);
    }
    PageTextLayout &stored = *m_textLayouts.insert(pageIndex, layout);
    m_textLayoutOrder.append(pageIndex);
    {
        QMutexLocker qlock(&m_queueMutex);
        m_textLayoutsReady.insert(pageIndex);
    }
    return stored;
}

int PdfStore::charIndexAtLocked(const PageTextLayout &layout, QPointF point) const {
    if (layout.lines.isEmpty())
        return -1;

    const TextLine *best = nullptr;
    double bestDist = std::numeric_limits<double>::max();
    for (const TextLine &line : layout.lines) {
        const QRectF &r = line.rect;
        double dy = 0.0;
        if (point.y() < r.top())
            dy = r.top() - point.y();
        else if (point.y() > r.bottom())
            dy = point.y() - r.bottom();
        double dx = 0.0;
        if (point.x() < r.left())
            dx = r.left() - point.x();
        else if (point.x() > r.right())
            dx = point.x() - r.right();
        const double dist = dy * 100.0 + dx;
        if (dist < bestDist) {
            bestDist = dist;
            best = &line;
        }
    }
    if (!best)
        return -1;

    // Reject clicks well outside the text band (blank margins/footer area).
    const QRectF &bestRect = best->rect;
    const double verticalGap = point.y() < bestRect.top()
        ? bestRect.top() - point.y()
        : (point.y() > bestRect.bottom() ? point.y() - bestRect.bottom() : 0.0);
    if (verticalGap > std::max(bestRect.height() * 1.5, 0.02))
        return -1;

    const int len = best->end - best->start;
    if (len <= 0)
        return best->start;
    const double width = bestRect.width();
    const double t = width > 1e-9 ? (point.x() - bestRect.left()) / width : 0.0;
    int offset = static_cast<int>(std::floor(t * len));
    offset = std::clamp(offset, 0, len - 1);
    return best->start + offset;
}

PdfTextSelection PdfStore::selectionForRangeLocked(int revision, int pageIndex, int start, int end) {
    PdfTextSelection out;
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return out;
    const PageTextLayout &layout = textLayoutLocked(pageIndex);
    const int len = layout.text.size();
    if (len <= 0)
        return out;
    start = std::clamp(start, 0, len - 1);
    end = std::clamp(end, 0, len - 1);
    if (start > end)
        std::swap(start, end);

    const QPdfSelection sel = m_doc->getSelectionAtIndex(pageIndex, start, end - start + 1);
    return selectionFromPdf(sel, pagePointSizeLocked(pageIndex));
}

QPair<int, int> PdfStore::wordRangeInText(const QString &lineText, int index) {
    const int len = lineText.size();
    if (len <= 0)
        return {-1, -1};
    if (index < 0 || index >= len)
        return {-1, -1};

    int local = index;
    const QChar clicked = lineText.at(local);

    // Double-clicking a CJK character selects that character alone; there is no
    // dictionary-based word segmentation available, and selecting the rest of
    // an unspaced line would be far too broad.
    if (isCjkChar(clicked))
        return {local, local};

    auto coreAt = [&](int i) {
        return i >= 0 && i < len && isWordCore(lineText.at(i));
    };
    auto joinerAt = [&](int i) {
        return i >= 0 && i < len && isWordJoiner(lineText.at(i));
    };

    if (clicked.isSpace()) {
        // Clicking whitespace snaps to the nearest non-space character on the line.
        int right = local;
        while (right < len && lineText.at(right).isSpace())
            ++right;
        int left = local;
        while (left >= 0 && lineText.at(left).isSpace())
            --left;
        if (right < len && (left < 0 || (right - local) <= (local - left)))
            local = right;
        else if (left >= 0)
            local = left;
        else
            return {-1, -1};
        if (isCjkChar(lineText.at(local)))
            return {local, local};
    }

    if (!coreAt(local) && !joinerAt(local)) {
        // Standalone punctuation: select just that punctuation mark.
        return {local, local};
    }
    if (joinerAt(local) && !coreAt(local - 1) && !coreAt(local + 1)) {
        return {local, local};
    }

    int wordStart = local;
    int wordEnd = local;
    while (wordStart > 0 && (coreAt(wordStart - 1) || joinerAt(wordStart - 1)))
        --wordStart;
    while (wordEnd + 1 < len && (coreAt(wordEnd + 1) || joinerAt(wordEnd + 1)))
        ++wordEnd;
    // Trim leading/trailing joiners so punctuation like a leading '-' is not glued on.
    while (wordStart <= wordEnd && !coreAt(wordStart))
        ++wordStart;
    while (wordEnd >= wordStart && !coreAt(wordEnd))
        --wordEnd;
    if (wordStart > wordEnd)
        return {local, local};
    return {wordStart, wordEnd};
}

PdfTextSelection PdfStore::selectionBetween(int revision, int pageIndex,
                                            QPointF startNorm, QPointF endNorm) {
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return {};

    // PDFium's point-based selection hits the real character boxes, so it stays
    // accurate for proportional fonts, justified lines, ligatures and multi-column
    // layouts where linear interpolation over a line rect would pick the wrong char.
    const QSizeF pts = pagePointSizeLocked(pageIndex);
    const QPointF startPt(std::clamp(startNorm.x(), 0.0, 1.0) * pts.width(),
                          std::clamp(startNorm.y(), 0.0, 1.0) * pts.height());
    const QPointF endPt(std::clamp(endNorm.x(), 0.0, 1.0) * pts.width(),
                        std::clamp(endNorm.y(), 0.0, 1.0) * pts.height());
    const QPdfSelection direct = m_doc->getSelection(pageIndex, startPt, endPt);
    if (direct.isValid() && !direct.text().trimmed().isEmpty())
        return selectionFromPdf(direct, pts);

    // Fallback for endpoints outside the text band (e.g. dragging past a margin).
    const PageTextLayout &layout = textLayoutLocked(pageIndex);
    if (layout.text.trimmed().isEmpty())
        return {};
    const int a = charIndexAtLocked(layout, startNorm);
    const int b = charIndexAtLocked(layout, endNorm);
    if (a < 0 || b < 0)
        return {};
    return selectionForRangeLocked(revision, pageIndex, std::min(a, b), std::max(a, b));
}

PdfTextSelection PdfStore::wordAt(int revision, int pageIndex, QPointF pointNorm) {
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageCount)
        return {};
    const PageTextLayout &layout = textLayoutLocked(pageIndex);
    const int len = layout.text.size();
    if (len <= 0)
        return {};
    int idx = charIndexAtLocked(layout, pointNorm);
    if (idx < 0)
        return {};

    const TextLine *line = nullptr;
    for (const TextLine &candidate : layout.lines) {
        if (idx >= candidate.start && idx <= candidate.end) {
            line = &candidate;
            break;
        }
    }
    if (!line || line->end <= line->start)
        return {};
    const QString lineText = layout.text.mid(line->start, line->end - line->start);
    const int lineLength = lineText.size();
    if (lineLength <= 0)
        return {};
    int local = std::clamp(idx - line->start, 0, lineLength - 1);

    // Refine the approximate line interpolation with PDFium's exact character index
    // when the click is inside the line bounds.
    if (!line->rect.isEmpty()) {
        const QSizeF pts = pagePointSizeLocked(pageIndex);
        const double clickY = std::clamp(pointNorm.y(), 0.0, 1.0) * pts.height();
        const double lineLeft = line->rect.left() * pts.width();
        const double clickX = std::clamp(pointNorm.x(), 0.0, 1.0) * pts.width();
        if (clickX >= lineLeft) {
            const QPdfSelection prefix = m_doc->getSelection(
                pageIndex, QPointF(lineLeft, clickY), QPointF(clickX, clickY));
            if (prefix.isValid()) {
                const int endIndex = prefix.endIndex();
                const int startIndex = prefix.startIndex();
                if (startIndex >= line->start && endIndex <= line->end && endIndex > startIndex) {
                    const int exactLocal = std::clamp(endIndex - 1 - line->start, 0, lineLength - 1);
                    local = exactLocal;
                }
            }
        }
    }

    const QPair<int, int> range = wordRangeInText(lineText, local);
    if (range.first < 0)
        return {};
    return selectionForRangeLocked(revision, pageIndex,
                                   line->start + range.first, line->start + range.second);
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
