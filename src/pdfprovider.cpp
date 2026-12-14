#include "pdfprovider.h"

#include <QFileInfo>
#include <QRunnable>
#include <QStringList>
#include <algorithm>
#include <functional>
#include <poppler-link.h>
#include <poppler-qt6.h>

namespace {

constexpr int MaxCachedPages = 16;
constexpr int MinRenderWidth = 200;
constexpr int MaxRenderWidth = 2400;
constexpr int MaxSearchHits = 2000;

class PdfPageResponse : public QQuickImageResponse {
public:
    PdfPageResponse(std::shared_ptr<PdfStore> store, int revision, int pageIndex, int width,
                    QThreadPool *pool)
        : m_store(std::move(store)), m_revision(revision), m_pageIndex(pageIndex), m_width(width) {
        auto *task = new RenderTask(this);
        task->setAutoDelete(true);
        pool->start(task);
    }

    QQuickTextureFactory *textureFactory() const override {
        return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override { return m_error; }

    void cancel() override { m_cancelled.store(true, std::memory_order_relaxed); }

private:
    class RenderTask : public QRunnable {
    public:
        explicit RenderTask(PdfPageResponse *response) : m_response(response) {}

        void run() override {
            if (!m_response->m_cancelled.load(std::memory_order_relaxed)) {
                QImage img = m_response->m_store->renderPage(
                    m_response->m_revision, m_response->m_pageIndex, m_response->m_width);
                if (!m_response->m_cancelled.load(std::memory_order_relaxed)) {
                    m_response->m_image = std::move(img);
                }
            }
            emit m_response->finished();
        }

    private:
        PdfPageResponse *m_response;
    };

    std::shared_ptr<PdfStore> m_store;
    int m_revision = 0;
    int m_pageIndex = 0;
    int m_width = 0;
    std::atomic_bool m_cancelled{false};
    QImage m_image;
    QString m_error;
};

void collectOutline(const QVector<Poppler::OutlineItem> &items, int depth, int pageCount,
                    QVector<PdfOutlineEntry> &out) {
    for (const Poppler::OutlineItem &item : items) {
        if (item.isNull())
            continue;
        PdfOutlineEntry entry;
        entry.title = item.name().trimmed();
        entry.depth = depth;
        if (auto dest = item.destination()) {
            const int p = dest->pageNumber() - 1; // Poppler destination pageNumber() is 1-based.
            if (p >= 0 && p < pageCount)
                entry.pageIndex = p;
        }
        if (!entry.title.isEmpty())
            out.push_back(std::move(entry));
        if (item.hasChildren())
            collectOutline(item.children(), depth + 1, pageCount, out);
    }
}

} // namespace

PdfStore::PdfStore() = default;
PdfStore::~PdfStore() = default;

int PdfStore::bumpRevision() {
    QMutexLocker lock(&m_mutex);
    return ++m_revision;
}

int PdfStore::currentRevision() const {
    QMutexLocker lock(&m_mutex);
    return m_revision;
}

PdfDocumentMeta PdfStore::loadDocument(int revision, const QString &filePath) {
    PdfDocumentMeta meta;
    meta.revision = revision;

    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        meta.error = QStringLiteral("missing");
        clearDocument(revision);
        return meta;
    }

    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(filePath);
    if (!doc) {
        meta.error = QStringLiteral("open_failed");
        clearDocument(revision);
        return meta;
    }
    if (doc->isLocked()) {
        meta.error = QStringLiteral("locked");
        clearDocument(revision);
        return meta;
    }

    doc->setRenderHint(Poppler::Document::Antialiasing);
    doc->setRenderHint(Poppler::Document::TextAntialiasing);

    const int count = doc->numPages();
    QList<QSizeF> sizes;
    sizes.reserve(count);
    meta.pageRatios.reserve(count);
    meta.pageLabels.reserve(count);

    for (int i = 0; i < count; ++i) {
        std::unique_ptr<Poppler::Page> page = doc->page(i);
        QSizeF sz = page ? page->pageSizeF() : QSizeF(595.0, 842.0);
        if (sz.width() <= 0.0 || sz.height() <= 0.0)
            sz = QSizeF(595.0, 842.0);
        sizes.push_back(sz);
        meta.pageRatios.push_back(sz.height() / sz.width());
        const QString lbl = page ? page->label().trimmed() : QString();
        meta.pageLabels.push_back(lbl.isEmpty() ? QString::number(i + 1) : lbl);
    }
    meta.pageCount = count;

    const QVector<Poppler::OutlineItem> rawOutline = doc->outline();
    if (!rawOutline.isEmpty())
        collectOutline(rawOutline, 0, count, meta.outline);

    QMutexLocker lock(&m_mutex);
    if (revision != m_revision)
        return meta;

    m_doc = std::move(doc);
    m_loadedPath = filePath;
    m_pageSizes = std::move(sizes);
    m_cache.clear();
    return meta;
}

void PdfStore::clearDocument(int revision) {
    QMutexLocker lock(&m_mutex);
    if (revision != m_revision)
        return;
    m_doc.reset();
    m_loadedPath.clear();
    m_pageSizes.clear();
    m_cache.clear();
}

QImage PdfStore::renderPage(int revision, int pageIndex, int targetWidth) {
    const int width = std::clamp(targetWidth, MinRenderWidth, MaxRenderWidth);
    const CacheKey key{revision, pageIndex, width};

    QMutexLocker lock(&m_mutex);
    if (revision != m_revision || !m_doc || pageIndex < 0 || pageIndex >= m_pageSizes.size())
        return {};

    for (int i = 0; i < m_cache.size(); ++i) {
        if (m_cache[i].key == key) {
            CacheEntry hit = m_cache.takeAt(i);
            m_cache.push_back(hit);
            return hit.image;
        }
    }

    std::unique_ptr<Poppler::Page> page = m_doc->page(pageIndex);
    if (!page)
        return {};

    const QSizeF pts = m_pageSizes[pageIndex];
    const double dpi = (pts.width() > 0.0) ? (static_cast<double>(width) * 72.0 / pts.width()) : 150.0;
    QImage rendered = page->renderToImage(dpi, dpi);
    if (rendered.isNull())
        return {};

    if (m_cache.size() >= MaxCachedPages)
        m_cache.removeFirst();
    m_cache.push_back({key, rendered});
    return rendered;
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
        pageCount = m_pageSizes.size();
    }

    for (int i = 0; i < pageCount; ++i) {
        if (cancelled.load(std::memory_order_relaxed))
            return {};

        QMutexLocker lock(&m_mutex);
        if (revision != m_revision || !m_doc || i >= m_pageSizes.size())
            return {};

        std::unique_ptr<Poppler::Page> page = m_doc->page(i);
        if (!page)
            continue;
        const QSizeF pts = m_pageSizes[i];
        if (pts.width() <= 0.0 || pts.height() <= 0.0)
            continue;

        const QList<QRectF> rects = page->search(needle, Poppler::Page::IgnoreCase);
        for (const QRectF &r : rects) {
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

    return hits;
}

PdfImageProvider::PdfImageProvider(std::shared_ptr<PdfStore> store) : m_store(std::move(store)) {
    m_pool.setMaxThreadCount(1);
}

PdfImageProvider::~PdfImageProvider() {
    m_pool.clear();
    m_pool.waitForDone(2000);
}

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
    return new PdfPageResponse(m_store, revision, pageIndex, width, &m_pool);
}
