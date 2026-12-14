#pragma once

#include "papisdb.h"

#include <QAbstractListModel>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

class CollectionTreeModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        PathRole = Qt::UserRole + 1,
        NameRole,
        DepthRole,
        CountRole,
        HasChildrenRole,
        ExpandedRole,
        IsSpecialRole,
        SelectedRole
    };

    explicit CollectionTreeModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setNodes(QVector<CollectionNode> nodes);
    void setIncludeSubfolders(bool include);
    void setSelectedPath(const QString &path);

    QString pathAt(int row) const;
    int rowOfPath(const QString &path) const;
    bool hasChildrenAt(int row) const;
    bool isExpandedAt(int row) const;
    QString parentPathAt(int row) const;

    void toggleExpanded(int row);
    void setExpanded(int row, bool expanded);

private:
    void rebuildVisible();
    bool isAncestorChainExpanded(const QString &parentPath) const;

    QVector<CollectionNode> m_allNodes;
    QVector<int> m_visibleIndices;
    QSet<QString> m_expanded;
    QString m_selectedPath;
    bool m_includeSubfolders = true;
};

class PaperListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        PapisIdRole = Qt::UserRole + 1,
        TitleRole,
        YearRole,
        VenueRole,
        RawVenueRole,
        ShortAuthorRole,
        AuthorRole,
        DocTypeRole,
        TypeCategoryRole,
        HasPdfRole,
        FileCountRole,
        PdfPathRole,
        DoiRole,
        RefRole,
        AbstractRole,
        TagsRole,
        CollectionPathsRole,
        JournalRole,
        UniversityRole,
        TimeAddedRole,
        DocFolderRole,
        PinnedRole,
        IsLastPinnedRole
    };

    explicit PaperListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setPapers(const QVector<PaperItem> *allPapers);
    void applyFilter(const QString &collectionPath, bool includeSubfolders,
                     const QString &searchQuery, const QString &sortBy,
                     bool sortAscending, const QStringList &pinnedIds);

    const PaperItem *paperAt(int row) const;
    int rowOfPapisId(const QString &papisId) const;
    QVariantMap paperMapAt(int row) const;
    int pinnedVisibleCount() const { return m_pinnedCount; }

private:
    const QVector<PaperItem> *m_allPapers = nullptr;
    QVector<int> m_filteredIndices;
    QSet<QString> m_pinnedSet;
    int m_pinnedCount = 0;
};
