#include "models.h"

#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <algorithm>

CollectionTreeModel::CollectionTreeModel(QObject *parent) : QAbstractListModel(parent) {}

int CollectionTreeModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_visibleIndices.size();
}

QVariant CollectionTreeModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleIndices.size())
        return {};
    const CollectionNode &node = m_allNodes[m_visibleIndices[index.row()]];
    switch (role) {
    case PathRole: return node.path;
    case NameRole: return node.name;
    case DepthRole: return node.depth;
    case CountRole: return (node.isSpecial || m_includeSubfolders) ? node.recursiveCount : node.directCount;
    case HasChildrenRole: return node.hasChildren;
    case ExpandedRole: return m_expanded.contains(node.path);
    case IsSpecialRole: return node.isSpecial;
    case SelectedRole: return node.path == m_selectedPath;
    default: return {};
    }
}

QHash<int, QByteArray> CollectionTreeModel::roleNames() const {
    return {
        {PathRole, "path"},
        {NameRole, "name"},
        {DepthRole, "depth"},
        {CountRole, "count"},
        {HasChildrenRole, "hasChildren"},
        {ExpandedRole, "expanded"},
        {IsSpecialRole, "isSpecial"},
        {SelectedRole, "selected"}
    };
}

void CollectionTreeModel::setNodes(QVector<CollectionNode> nodes) {
    m_allNodes = std::move(nodes);
    QSet<QString> validPaths;
    for (const auto &n : m_allNodes)
        validPaths.insert(n.path);
    m_expanded.intersect(validPaths);
    rebuildVisible();
}

void CollectionTreeModel::setIncludeSubfolders(bool include) {
    if (m_includeSubfolders == include)
        return;
    m_includeSubfolders = include;
    if (!m_visibleIndices.isEmpty())
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1), {CountRole});
}

void CollectionTreeModel::setSelectedPath(const QString &path) {
    if (m_selectedPath == path)
        return;
    m_selectedPath = path;
    if (!m_visibleIndices.isEmpty())
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1), {SelectedRole});
}

QString CollectionTreeModel::pathAt(int row) const {
    if (row < 0 || row >= m_visibleIndices.size())
        return {};
    return m_allNodes[m_visibleIndices[row]].path;
}

int CollectionTreeModel::rowOfPath(const QString &path) const {
    for (int i = 0; i < m_visibleIndices.size(); ++i) {
        if (m_allNodes[m_visibleIndices[i]].path == path)
            return i;
    }
    return -1;
}

bool CollectionTreeModel::hasChildrenAt(int row) const {
    if (row < 0 || row >= m_visibleIndices.size())
        return false;
    return m_allNodes[m_visibleIndices[row]].hasChildren;
}

bool CollectionTreeModel::isExpandedAt(int row) const {
    if (row < 0 || row >= m_visibleIndices.size())
        return false;
    return m_expanded.contains(m_allNodes[m_visibleIndices[row]].path);
}

QString CollectionTreeModel::parentPathAt(int row) const {
    if (row < 0 || row >= m_visibleIndices.size())
        return {};
    return m_allNodes[m_visibleIndices[row]].parentPath;
}

void CollectionTreeModel::toggleExpanded(int row) {
    if (row < 0 || row >= m_visibleIndices.size())
        return;
    const CollectionNode &node = m_allNodes[m_visibleIndices[row]];
    if (!node.hasChildren)
        return;
    setExpanded(row, !m_expanded.contains(node.path));
}

void CollectionTreeModel::setExpanded(int row, bool expanded) {
    if (row < 0 || row >= m_visibleIndices.size())
        return;
    const CollectionNode &node = m_allNodes[m_visibleIndices[row]];
    if (!node.hasChildren)
        return;
    const bool currently = m_expanded.contains(node.path);
    if (currently == expanded)
        return;
    if (expanded)
        m_expanded.insert(node.path);
    else
        m_expanded.remove(node.path);
    rebuildVisible();
}

bool CollectionTreeModel::isAncestorChainExpanded(const QString &parentPath) const {
    if (parentPath.isEmpty())
        return true;
    const QStringList parts = parentPath.split('/', Qt::SkipEmptyParts);
    QString accum;
    for (const QString &p : parts) {
        accum = accum.isEmpty() ? p : (accum + "/" + p);
        if (!m_expanded.contains(accum))
            return false;
    }
    return true;
}

void CollectionTreeModel::rebuildVisible() {
    beginResetModel();
    m_visibleIndices.clear();
    m_visibleIndices.reserve(m_allNodes.size());
    for (int i = 0; i < m_allNodes.size(); ++i) {
        if (isAncestorChainExpanded(m_allNodes[i].parentPath))
            m_visibleIndices.push_back(i);
    }
    endResetModel();
}

// -----------------------------------------------------------------------------

PaperListModel::PaperListModel(QObject *parent) : QAbstractListModel(parent) {}

int PaperListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_filteredIndices.size();
}

QVariant PaperListModel::data(const QModelIndex &index, int role) const {
    const PaperItem *paper = paperAt(index.row());
    if (!paper)
        return {};
    switch (role) {
    case PapisIdRole: return paper->papisId;
    case TitleRole: return paper->title;
    case YearRole: return paper->year;
    case VenueRole: return paper->venue;
    case ShortAuthorRole: return paper->shortAuthor;
    case TypeCategoryRole: return paper->typeCategory;
    case FileCountRole: return paper->fileCount;
    case PinnedRole: return index.row() < m_pinnedCount;
    case IsLastPinnedRole: return m_pinnedCount > 0 && index.row() == m_pinnedCount - 1 && m_filteredIndices.size() > m_pinnedCount;
    default: return {};
    }
}

QHash<int, QByteArray> PaperListModel::roleNames() const {
    return {
        {PapisIdRole, "papisId"},
        {TitleRole, "title"},
        {YearRole, "year"},
        {VenueRole, "venue"},
        {ShortAuthorRole, "shortAuthor"},
        {TypeCategoryRole, "typeCategory"},
        {FileCountRole, "fileCount"},
        {PinnedRole, "pinned"},
        {IsLastPinnedRole, "isLastPinned"}
    };
}

void PaperListModel::setPapers(const QVector<PaperItem> *allPapers) {
    m_allPapers = allPapers;
}

namespace {

bool matchesCollection(const PaperItem &paper, const QString &selectedPath, bool includeSubfolders) {
    if (selectedPath.isEmpty())
        return true;
    if (selectedPath == QLatin1String(PapisDb::UncategorizedPath))
        return paper.collectionPaths.isEmpty();
    const QString prefix = selectedPath + "/";
    for (const QString &cp : paper.collectionPaths) {
        if (cp == selectedPath)
            return true;
        if (includeSubfolders && cp.startsWith(prefix))
            return true;
    }
    return false;
}

bool matchesQuery(const PaperItem &paper, const QStringList &tokens) {
    if (tokens.isEmpty())
        return true;
    for (const QString &token : tokens) {
        bool hit = paper.title.contains(token, Qt::CaseInsensitive)
            || paper.author.contains(token, Qt::CaseInsensitive)
            || paper.venue.contains(token, Qt::CaseInsensitive)
            || paper.rawVenue.contains(token, Qt::CaseInsensitive)
            || paper.journal.contains(token, Qt::CaseInsensitive)
            || paper.university.contains(token, Qt::CaseInsensitive)
            || paper.year.contains(token, Qt::CaseInsensitive)
            || paper.doi.contains(token, Qt::CaseInsensitive)
            || paper.ref.contains(token, Qt::CaseInsensitive)
            || paper.abstractText.contains(token, Qt::CaseInsensitive);
        if (!hit) {
            for (const QString &tag : paper.tags) {
                if (tag.contains(token, Qt::CaseInsensitive)) {
                    hit = true;
                    break;
                }
            }
        }
        if (!hit) {
            for (const QString &cp : paper.collectionPaths) {
                if (cp.contains(token, Qt::CaseInsensitive)) {
                    hit = true;
                    break;
                }
            }
        }
        if (!hit)
            return false;
    }
    return true;
}

} // namespace

void PaperListModel::applyFilter(const QString &collectionPath, bool includeSubfolders,
                                 const QString &searchQuery, const QString &sortBy,
                                 bool sortAscending, const QStringList &pinnedIds) {
    beginResetModel();
    m_filteredIndices.clear();
    m_pinnedSet = QSet<QString>(pinnedIds.begin(), pinnedIds.end());
    m_pinnedCount = 0;

    if (!m_allPapers) {
        endResetModel();
        return;
    }

    const QStringList tokens = searchQuery.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    const auto &all = *m_allPapers;

    // Build an id -> index lookup so pinned items preserve their pin order at the top
    // across collection switches (acting like lightweight persistent tabs).
    QHash<QString, int> idToIndex;
    idToIndex.reserve(all.size());
    for (int i = 0; i < all.size(); ++i)
        idToIndex.insert(all[i].papisId, i);

    QVector<int> pinnedList;
    QSet<int> pinnedIndexSet;
    for (const QString &pid : pinnedIds) {
        const auto it = idToIndex.constFind(pid);
        if (it == idToIndex.constEnd())
            continue;
        const int idx = *it;
        if (tokens.isEmpty() || matchesQuery(all[idx], tokens)) {
            pinnedList.push_back(idx);
            pinnedIndexSet.insert(idx);
        }
    }

    QVector<int> regularList;
    regularList.reserve(all.size());
    for (int i = 0; i < all.size(); ++i) {
        if (pinnedIndexSet.contains(i))
            continue;
        const PaperItem &p = all[i];
        if (matchesCollection(p, collectionPath, includeSubfolders) && matchesQuery(p, tokens))
            regularList.push_back(i);
    }

    auto comparator = [&](int a, int b) {
        int cmp = 0;
        if (sortBy == QLatin1String("title")) {
            cmp = all[a].title.localeAwareCompare(all[b].title);
        } else if (sortBy == QLatin1String("added")) {
            cmp = all[a].timeAdded.compare(all[b].timeAdded);
            if (cmp == 0)
                cmp = all[a].title.localeAwareCompare(all[b].title);
        } else {
            cmp = all[a].year.compare(all[b].year);
            if (cmp == 0)
                cmp = all[a].title.localeAwareCompare(all[b].title);
        }
        return sortAscending ? (cmp < 0) : (cmp > 0);
    };

    std::stable_sort(regularList.begin(), regularList.end(), comparator);

    m_pinnedCount = pinnedList.size();
    m_filteredIndices.reserve(pinnedList.size() + regularList.size());
    m_filteredIndices.append(pinnedList);
    m_filteredIndices.append(regularList);

    endResetModel();
}

const PaperItem *PaperListModel::paperAt(int row) const {
    if (!m_allPapers || row < 0 || row >= m_filteredIndices.size())
        return nullptr;
    return &(*m_allPapers)[m_filteredIndices[row]];
}

int PaperListModel::rowOfPapisId(const QString &papisId) const {
    if (!m_allPapers || papisId.isEmpty())
        return -1;
    for (int i = 0; i < m_filteredIndices.size(); ++i) {
        if ((*m_allPapers)[m_filteredIndices[i]].papisId == papisId)
            return i;
    }
    return -1;
}

QVariantMap PaperListModel::paperMapAt(int row) const {
    const PaperItem *p = paperAt(row);
    if (!p)
        return {};
    return paperToMap(*p, m_pinnedSet.contains(p->papisId));
}

QVariantMap PaperListModel::paperToMap(const PaperItem &p, bool pinned) {
    QVariantList fileEntries;
    fileEntries.reserve(p.files.size());
    int pdfCount = 0;
    for (const QString &path : p.files) {
        const QFileInfo fi(path);
        const bool isPdf = path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive);
        if (isPdf)
            ++pdfCount;
        fileEntries.push_back(QVariantMap{
            {QStringLiteral("name"), fi.fileName()},
            {QStringLiteral("path"), path},
            {QStringLiteral("ext"), fi.suffix().toLower()},
            {QStringLiteral("isPdf"), isPdf}
        });
    }
    return {
        {QStringLiteral("papisId"), p.papisId},
        {QStringLiteral("ref"), p.ref},
        {QStringLiteral("docType"), p.docType},
        {QStringLiteral("typeCategory"), p.typeCategory},
        {QStringLiteral("title"), p.title},
        {QStringLiteral("author"), p.author},
        {QStringLiteral("authors"), p.authors},
        {QStringLiteral("shortAuthor"), p.shortAuthor},
        {QStringLiteral("year"), p.year},
        {QStringLiteral("venue"), p.venue},
        {QStringLiteral("rawVenue"), p.rawVenue},
        {QStringLiteral("journal"), p.journal},
        {QStringLiteral("university"), p.university},
        {QStringLiteral("doi"), p.doi},
        {QStringLiteral("abstractText"), p.abstractText},
        {QStringLiteral("timeAdded"), p.timeAdded},
        {QStringLiteral("docFolder"), p.docFolder},
        {QStringLiteral("pdfPath"), p.pdfPath},
        {QStringLiteral("hasPdf"), !p.pdfPath.isEmpty()},
        {QStringLiteral("files"), fileEntries},
        {QStringLiteral("pdfCount"), pdfCount},
        {QStringLiteral("fileCount"), p.fileCount},
        {QStringLiteral("tags"), p.tags},
        {QStringLiteral("collectionPaths"), p.collectionPaths},
        {QStringLiteral("pinned"), pinned}
    };
}
