#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QPair>
#include <QPointF>
#include <QQuickAsyncImageProvider>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVector>
#include <QWaitCondition>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>

class QPdfDocument;

struct PdfOutlineEntry {
    QString title;
    int pageIndex = -1; // 0-based physical page index
    int depth = 0;
};

struct PdfSearchHit {
    int pageIndex = 0;
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

struct PdfTextSelection {
    QString text;
    QVector<QRectF> rects; // normalized [0..1] page-space rectangles per line
};

struct PdfDocumentMeta {
    int revision = 0;
    int pageCount = 0;
    double defaultPageRatio = 1.414;
    QVector<PdfOutlineEntry> outline;
    QString error;
};

// Owns the active QPdfDocument (Qt6::Pdf / PDFium), lazy per-page metadata caches,
// a 64 MB byte-budgeted LRU page bitmap cache, and a 2-tier LIFO render scheduler
// (visible pages LIFO > low-priority idle neighbor prefetch).
class PdfStore {
public:
    PdfStore();
    ~PdfStore();

    int bumpRevision();
    int currentRevision() const;

    // Loads a PDF document lazily (only reads pageCount, page 0 ratio, and bookmarks —
    // never iterates all pages on open). Safe to call from a worker thread.
    PdfDocumentMeta loadDocument(int revision, const QString &filePath);

    // Releases the active document and all cached page bitmaps.
    void clearDocument(int revision);

    // Frees all cached page bitmaps while keeping the loaded document ready
    // (e.g. when the preview pane is hidden with ']').
    void clearRenderCache();

    // Lazy per-page queries (cached on first lookup).
    double pageRatio(int revision, int pageIndex);
    QString pageLabel(int revision, int pageIndex);
    int resolvePageInput(int revision, const QString &input);

    // Renders a single page at exact `targetWidth` pixels (or returns a cached copy).
    // Returns a null QImage if cancelled or if `revision` is stale.
    QImage renderPage(int revision, int pageIndex, int targetWidth);

    // Returns true if the exact (revision, pageIndex, targetWidth) bitmap is already cached.
    bool isCached(int revision, int pageIndex, int targetWidth) const;
    qsizetype cacheBytes() const;

    // Enqueues a visible-page render at high priority (LIFO) so the newest viewport page
    // always jumps ahead of scrolled-past pages.
    void enqueueVisibleRender(int revision, int pageIndex, int targetWidth,
                              std::shared_ptr<std::atomic_bool> cancelled,
                              std::function<void(QImage)> onDone);

    // Enqueues a low-priority neighbor prefetch (runs only when no visible render is queued).
    void enqueuePrefetch(int revision, int pageIndex, int targetWidth);

    // Searches text across all pages of the currently loaded PDF (case-insensitive),
    // yielding whenever a visible page render is queued.
    QVector<PdfSearchHit> searchDocument(int revision, const QString &query,
                                         const std::atomic_bool &cancelled);

    // Text selection over a rendered page using normalized [0..1] page coordinates.
    PdfTextSelection selectionBetween(int revision, int pageIndex,
                                      QPointF startNorm, QPointF endNorm);
    PdfTextSelection wordAt(int revision, int pageIndex, QPointF pointNorm);

    // Expands the character at `index` in a single line of text to a word range
    // `[start, end]` (inclusive). Exposed for unit testing of punctuation/CJK rules.
    static QPair<int, int> wordRangeInText(const QString &lineText, int index);

private:
    struct CacheKey {
        int revision = 0;
        int pageIndex = 0;
        int width = 0;
        bool operator==(const CacheKey &other) const {
            return revision == other.revision && pageIndex == other.pageIndex && width == other.width;
        }
    };

    struct CacheEntry {
        CacheKey key;
        QImage image;
        qsizetype bytes = 0;
    };

    struct RenderJob {
        int revision = 0;
        int pageIndex = 0;
        int width = 0;
        std::shared_ptr<std::atomic_bool> cancelled;
        std::function<void(QImage)> onDone;
    };

    struct TextLine {
        int start = 0; // character index range [start, end) in page text (no line break)
        int end = 0;
        QRectF rect;   // normalized [0..1] page-space line bounds
    };

    struct PageTextLayout {
        QString text;
        QVector<TextLine> lines;
    };

    const PageTextLayout &textLayoutLocked(int pageIndex);
    int charIndexAtLocked(const PageTextLayout &layout, QPointF pointNorm) const;
    PdfTextSelection selectionForRangeLocked(int revision, int pageIndex,
                                             int start, int end);

    void workerLoop();
    void resetDocumentStateLocked(int pageCount, double defaultRatio);
    void clearCacheLocked();
    void insertCacheLocked(const CacheKey &key, const QImage &image);
    QSizeF pagePointSizeLocked(int pageIndex);
    void enqueueTextLayout(int revision, int pageIndex);

    mutable QMutex m_mutex;
    int m_revision = 0;
    std::unique_ptr<QPdfDocument> m_doc;
    int m_pageCount = 0;
    double m_defaultRatio = 1.414;
    QHash<int, QSizeF> m_pageSizes;   // lazily populated on demand
    QHash<int, QString> m_pageLabels; // lazily populated on demand
    QHash<int, PageTextLayout> m_textLayouts; // lazily populated for selection
    QList<int> m_textLayoutOrder;             // LRU order (oldest first)
    QSet<int> m_textLayoutsReady;             // guarded by m_queueMutex, avoids duplicate prefetch

    QList<CacheEntry> m_cache; // MRU at back; capped by MaxCacheBytes (64 MiB).
    qsizetype m_cacheBytes = 0;

    // 2-tier scheduler state: LIFO stack for visible pages, bounded queue for idle prefetch.
    QMutex m_queueMutex;
    QWaitCondition m_queueCv;
    bool m_stopping = false;
    std::vector<RenderJob> m_visibleStack;
    std::deque<RenderJob> m_prefetchQueue;
    std::deque<std::pair<int, int>> m_textQueue; // (revision, pageIndex) low-priority text layout prefetch
    std::atomic<int> m_pendingVisible{0};
    std::unique_ptr<QThread> m_workerThread;
};

// Serves `image://pdf/<revision>/<pageIndex>/<width>` asynchronously through PdfStore's
// LIFO visible-page scheduler so scrolling/flipping never stalls on scrolled-past pages.
class PdfImageProvider : public QQuickAsyncImageProvider {
public:
    explicit PdfImageProvider(std::shared_ptr<PdfStore> store);
    ~PdfImageProvider() override;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    std::shared_ptr<PdfStore> m_store;
};
