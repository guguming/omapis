#pragma once

#include "models.h"
#include "papisdb.h"
#include "pdfprovider.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

// Owns the Papis library state, filter/sort selection, filesystem watcher, and
// asynchronous PDF metadata loading, exposing properties and actions to QML.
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
    Q_PROPERTY(int currentPaperIndex READ currentPaperIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap currentPaper READ currentPaper NOTIFY selectionChanged)
    Q_PROPERTY(int pdfRevision READ pdfRevision NOTIFY pdfChanged)
    Q_PROPERTY(int pdfPageCount READ pdfPageCount NOTIFY pdfChanged)
    Q_PROPERTY(QVariantList pdfPageRatios READ pdfPageRatios NOTIFY pdfChanged)
    Q_PROPERTY(bool pdfLoading READ pdfLoading NOTIFY pdfChanged)
    Q_PROPERTY(QString pdfErrorCode READ pdfErrorCode NOTIFY pdfChanged)

public:
    explicit Backend(std::shared_ptr<PdfStore> pdfStore = nullptr,
                     const QString &databasePathOverride = {},
                     QObject *parent = nullptr);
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

    int currentPaperIndex() const { return m_currentPaperIndex; }
    QVariantMap currentPaper() const { return m_currentPaper; }
    int pdfRevision() const { return m_pdfRevision; }
    int pdfPageCount() const { return m_pdfPageCount; }
    QVariantList pdfPageRatios() const { return m_pdfPageRatios; }
    bool pdfLoading() const { return m_pdfLoading; }
    QString pdfErrorCode() const { return m_pdfErrorCode; }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void selectCollection(const QString &path);
    Q_INVOKABLE void selectCollectionRow(int row);
    Q_INVOKABLE void toggleCollectionExpanded(int row);
    Q_INVOKABLE void setCollectionExpanded(int row, bool expanded);
    Q_INVOKABLE void collapseOrSelectParent(int row);
    Q_INVOKABLE void setIncludeSubfolders(bool include);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void setSortBy(const QString &sortBy);
    Q_INVOKABLE void selectPaper(int row);
    Q_INVOKABLE bool openExternalPdf() const;
    Q_INVOKABLE bool openPaperFolder() const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

signals:
    void libraryChanged();
    void loadingChanged();
    void filterChanged();
    void selectionChanged();
    void pdfChanged();

private:
    void applyLoadedResult(int generation, PapisDb::LoadResult result);
    void refilter(const QString &preferredPapisId = {});
    void loadCurrentPdf();
    void armWatcher();

    std::shared_ptr<PdfStore> m_pdfStore;
    QString m_dbPathOverride;
    QString m_dbPath;
    QString m_errorCode;
    QString m_errorDetail;
    bool m_loading = false;
    int m_loadGeneration = 0;

    QVector<PaperItem> m_allPapers;
    CollectionTreeModel m_collectionsModel;
    PaperListModel m_papersModel;

    QString m_selectedCollection;
    bool m_includeSubfolders = true;
    QString m_searchQuery;
    QString m_sortBy = QStringLiteral("year");

    int m_currentPaperIndex = -1;
    QString m_currentPapisId;
    QVariantMap m_currentPaper;

    int m_pdfRevision = 0;
    int m_pdfPageCount = 0;
    QVariantList m_pdfPageRatios;
    bool m_pdfLoading = false;
    QString m_pdfErrorCode;

    QFileSystemWatcher m_watcher;
    QTimer m_reloadDebounce;
    QThreadPool m_workPool;
};
