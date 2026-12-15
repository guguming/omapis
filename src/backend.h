#pragma once

#include "journals.h"
#include "models.h"
#include "papisdb.h"
#include "pdfprovider.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <memory>

// Owns the Papis library state, filter/sort/pin selection, journal overrides,
// external app discovery, and asynchronous PDF metadata/outline/search.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *collectionsModel READ collectionsModel CONSTANT)
    Q_PROPERTY(QAbstractItemModel *papersModel READ papersModel CONSTANT)
    Q_PROPERTY(QString databasePath READ databasePath NOTIFY libraryChanged)
    Q_PROPERTY(QString errorCode READ errorCode NOTIFY libraryChanged)
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY libraryChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY libraryChanged)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY filterChanged)
    Q_PROPERTY(QString selectedCollection READ selectedCollection NOTIFY filterChanged)
    Q_PROPERTY(int selectedCollectionRow READ selectedCollectionRow NOTIFY filterChanged)
    Q_PROPERTY(bool includeSubfolders READ includeSubfolders WRITE setIncludeSubfolders NOTIFY filterChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY filterChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY filterChanged)
    Q_PROPERTY(int currentPaperIndex READ currentPaperIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap currentPaper READ currentPaper NOTIFY selectionChanged)
    Q_PROPERTY(QString activeFilePath READ activeFilePath NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList externalApps READ externalApps CONSTANT)

    Q_PROPERTY(int pdfRevision READ pdfRevision NOTIFY pdfChanged)
    Q_PROPERTY(int pdfPageCount READ pdfPageCount NOTIFY pdfChanged)
    Q_PROPERTY(double pdfDefaultPageRatio READ pdfDefaultPageRatio NOTIFY pdfChanged)
    Q_PROPERTY(QVariantList pdfOutline READ pdfOutline NOTIFY pdfChanged)
    Q_PROPERTY(bool pdfLoading READ pdfLoading NOTIFY pdfChanged)
    Q_PROPERTY(QString pdfErrorCode READ pdfErrorCode NOTIFY pdfChanged)

    Q_PROPERTY(QString pdfSearchQuery READ pdfSearchQuery NOTIFY pdfSearchChanged)
    Q_PROPERTY(int pdfSearchCount READ pdfSearchCount NOTIFY pdfSearchChanged)
    Q_PROPERTY(int pdfSearchCurrent READ pdfSearchCurrent NOTIFY pdfSearchChanged)
    Q_PROPERTY(bool pdfSearching READ pdfSearching NOTIFY pdfSearchChanged)
    Q_PROPERTY(QVariantMap pdfSearchHighlights READ pdfSearchHighlights NOTIFY pdfSearchChanged)
    Q_PROPERTY(bool singlePageMode READ singlePageMode WRITE setSinglePageMode NOTIFY readingStateChanged)

public:
    explicit Backend(std::shared_ptr<PdfStore> pdfStore = nullptr,
                     const QString &databasePathOverride = {},
                     const QString &pinsPathOverride = {},
                     const QString &journalsPathOverride = {},
                     QObject *parent = nullptr,
                     const QString &statePathOverride = {});
    ~Backend() override;

    QAbstractItemModel *collectionsModel() { return &m_collectionsModel; }
    QAbstractItemModel *papersModel() { return &m_papersModel; }

    QString databasePath() const { return m_dbPath; }
    QString errorCode() const { return m_errorCode; }
    QString errorDetail() const { return m_errorDetail; }
    bool loading() const { return m_loading; }
    int totalCount() const { return m_allPapers.size(); }
    int visibleCount() const { return m_papersModel.rowCount(); }
    QString selectedCollection() const { return m_selectedCollection; }
    int selectedCollectionRow() const { return m_collectionsModel.rowOfPath(m_selectedCollection); }
    bool includeSubfolders() const { return m_includeSubfolders; }
    QString searchQuery() const { return m_searchQuery; }
    QString sortBy() const { return m_sortBy; }
    bool sortAscending() const { return m_sortAscending; }

    int currentPaperIndex() const { return m_currentPaperIndex; }
    QVariantMap currentPaper() const { return m_currentPaper; }
    QString activeFilePath() const { return m_activeFilePath; }
    QVariantList externalApps() const { return m_externalApps; }

    int pdfRevision() const { return m_pdfRevision; }
    int pdfPageCount() const { return m_pdfPageCount; }
    double pdfDefaultPageRatio() const { return m_pdfDefaultPageRatio; }
    QVariantList pdfOutline() const { return m_pdfOutline; }
    bool pdfLoading() const { return m_pdfLoading; }
    QString pdfErrorCode() const { return m_pdfErrorCode; }

    QString pdfSearchQuery() const { return m_pdfSearchQuery; }
    int pdfSearchCount() const { return m_pdfSearchHits.size(); }
    int pdfSearchCurrent() const { return m_pdfSearchCurrent; }
    bool pdfSearching() const { return m_pdfSearching; }
    QVariantMap pdfSearchHighlights() const { return m_pdfSearchHighlights; }
    bool singlePageMode() const { return m_singlePageMode; }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void selectCollection(const QString &path);
    Q_INVOKABLE void selectCollectionRow(int row);
    Q_INVOKABLE void toggleCollectionExpanded(int row);
    Q_INVOKABLE void setCollectionExpanded(int row, bool expanded);
    Q_INVOKABLE void collapseOrSelectParent(int row);
    Q_INVOKABLE void setIncludeSubfolders(bool include);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void setSortBy(const QString &sortBy);
    Q_INVOKABLE void setSortAscending(bool ascending);
    Q_INVOKABLE void toggleSortOrder();
    Q_INVOKABLE void selectPaper(int row);
    Q_INVOKABLE bool selectPaperFile(const QString &filePath);
    Q_INVOKABLE QString formatCurrentAuthors(const QString &language) const;
    Q_INVOKABLE void togglePin(const QString &papisId);
    Q_INVOKABLE void toggleCurrentPin();

    // Lazy per-page queries, logical page lookup, idle prefetch, and cache release.
    Q_INVOKABLE double pdfPageRatio(int pageIndex) const;
    Q_INVOKABLE QString pdfPageLabel(int pageIndex) const;
    Q_INVOKABLE int resolvePageInput(const QString &input) const;
    Q_INVOKABLE void prefetchPdfPage(int pageIndex, int targetWidth);
    Q_INVOKABLE void releasePdfCache();

    // PDF text selection (normalized [0..1] page coordinates) and agent-friendly copy.
    Q_INVOKABLE QVariantMap pdfSelectionBetween(int pageIndex, double startX, double startY,
                                                double endX, double endY) const;
    Q_INVOKABLE QVariantMap pdfWordAt(int pageIndex, double x, double y) const;
    Q_INVOKABLE void copyPdfSelection(const QString &text, int pageIndex) const;

    // Lightweight per-paper and global reading state persistence.
    Q_INVOKABLE void setSinglePageMode(bool singlePage);
    Q_INVOKABLE QString currentReadingStateKey() const;
    Q_INVOKABLE QVariantMap currentReadingState() const;
    Q_INVOKABLE void saveCurrentReadingState(int page, double zoom);
    Q_INVOKABLE QVariantMap paperReadingState(const QString &papisId) const;
    Q_INVOKABLE void savePaperReadingState(const QString &papisId, int page, double zoom);

    // In-PDF text search.
    Q_INVOKABLE void searchPdf(const QString &query);
    Q_INVOKABLE int nextPdfSearchHit();
    Q_INVOKABLE int prevPdfSearchHit();
    Q_INVOKABLE void clearPdfSearch();

    // External opening and path copying.
    Q_INVOKABLE bool openExternalPdf() const;
    Q_INVOKABLE bool openExternalFile(const QString &filePath) const;
    Q_INVOKABLE bool openWithApp(const QString &appId) const;
    Q_INVOKABLE QString currentRelativePath() const;
    Q_INVOKABLE QString currentAbsolutePath() const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

signals:
    void libraryChanged();
    void loadingChanged();
    void filterChanged();
    void selectionChanged();
    void activeDocumentChanged(bool paperChanged);
    void pdfChanged();
    void pdfSearchChanged();
    void pdfSearchHitReady(int pageIndex, double yRatio);
    void readingStateChanged();

private:
    struct ReadingState {
        int page = 0;
        double zoom = 1.0;
        qint64 updatedAt = 0;
    };

    void applyLoadedResult(int generation, PapisDb::LoadResult result);
    void refilter(const QString &preferredPapisId = {}, bool preserveCurrent = false);
    void commitSelection(int paperIndex, const QString &papisId, const QVariantMap &paper,
                         const QString &activeFilePath, bool retryLoadIfUnloaded);
    const PaperItem *findPaperById(const QString &papisId) const;
    QString activePdfPath() const;
    void loadCurrentPdf();
    void loadPins();
    void savePins() const;
    void loadReadingState();
    void scheduleReadingStateSave();
    void saveReadingState();
    void discoverExternalApps();
    void armWatcher();

    std::shared_ptr<PdfStore> m_pdfStore;
    QString m_dbPathOverride;
    QString m_pinsPath;
    QString m_statePath;
    QString m_journalsPath;
    QString m_libraryDir;
    QString m_dbPath;
    QString m_errorCode;
    QString m_errorDetail;
    bool m_loading = false;
    int m_loadGeneration = 0;

    JournalAbbreviator m_abbreviator;
    QVector<PaperItem> m_allPapers;
    CollectionTreeModel m_collectionsModel;
    PaperListModel m_papersModel;
    QStringList m_pinnedIds;
    QVariantList m_externalApps;

    QString m_selectedCollection;
    bool m_includeSubfolders = true;
    QString m_searchQuery;
    QString m_sortBy = QStringLiteral("year");
    bool m_sortAscending = false;

    int m_currentPaperIndex = -1;
    QString m_currentPapisId;
    QVariantMap m_currentPaper;
    QString m_activeFilePath;

    int m_pdfRevision = 0;
    int m_pdfPageCount = 0;
    double m_pdfDefaultPageRatio = 1.414;
    QVariantList m_pdfOutline;
    bool m_pdfLoading = false;
    QString m_pdfErrorCode;

    QString m_pdfSearchQuery;
    QVector<PdfSearchHit> m_pdfSearchHits;
    int m_pdfSearchCurrent = -1;
    bool m_pdfSearching = false;
    QVariantMap m_pdfSearchHighlights;
    int m_pdfSearchGen = 0;
    std::shared_ptr<std::atomic_bool> m_pdfSearchCancel;

    QHash<QString, ReadingState> m_readingStates;
    bool m_singlePageMode = false;
    bool m_stateDirty = false;
    QTimer m_stateSaveTimer;

    QFileSystemWatcher m_watcher;
    QTimer m_reloadDebounce;
    QThreadPool m_workPool;
};
