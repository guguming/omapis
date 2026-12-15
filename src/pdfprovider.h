#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVector>
#include <atomic>
#include <memory>
#include <vector>

namespace Poppler {
class Document;
}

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

struct PdfDocumentMeta {
    int revision = 0;
    int pageCount = 0;
    QList<double> pageRatios;   // height / width for each page
    QStringList pageLabels;     // logical page labels (e.g. "i", "1", "5")
    QVector<PdfOutlineEntry> outline;
    QString error;
};

// Holds the active Poppler::Document and a small LRU cache of rendered pages.
// Accessed from both the GUI thread (revision bumps) and worker threads
// (document loading, text searching, and page rendering).
class PdfStore {
public:
    PdfStore();
    ~PdfStore();

    int bumpRevision();
    int currentRevision() const;

    // Loads a PDF document on a worker thread and installs it if `revision`
    // is still current. Safe to call from any thread.
    PdfDocumentMeta loadDocument(int revision, const QString &filePath);

    // Clears the currently loaded document.
    void clearDocument(int revision);

    // Renders a single page at `targetWidth` pixels (or returns a cached copy).
    // Returns a null QImage if cancelled or if `revision` is stale.
    QImage renderPage(int revision, int pageIndex, int targetWidth);

    // Returns true if the exact (revision, pageIndex, targetWidth) bitmap is already cached.
    bool isCached(int revision, int pageIndex, int targetWidth) const;

    // Searches text across all pages of the currently loaded PDF (case-insensitive),
    // returning normalized [0, 1] bounding rectangles per hit.
    QVector<PdfSearchHit> searchDocument(int revision, const QString &query,
                                         const std::atomic_bool &cancelled);

private:
    struct CacheKey {
        int revision = 0;
        int pageIndex = 0;
        int width = 0;
        bool operator==(const CacheKey &other) const {
            return revision == other.revision && pageIndex == other.pageIndex && width == other.width;
        }
    };

    mutable QMutex m_mutex;
    int m_revision = 0;
    QString m_loadedPath;
    std::vector<std::unique_ptr<Poppler::Document>> m_docPool;
    QList<QSizeF> m_pageSizes;

    struct CacheEntry {
        CacheKey key;
        QImage image;
    };
    QList<CacheEntry> m_cache; // Most-recently-used at the back; capped at 32 pages.
};

// Serves `image://pdf/<revision>/<pageIndex>/<width>` asynchronously on a
// dedicated worker pool so PDF rendering never stalls the GUI thread.
class PdfImageProvider : public QQuickAsyncImageProvider {
public:
    explicit PdfImageProvider(std::shared_ptr<PdfStore> store);
    ~PdfImageProvider() override;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    std::shared_ptr<PdfStore> m_store;
    QThreadPool m_pool;
};
