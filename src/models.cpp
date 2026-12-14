#include "models.h"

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
    case PathRole:
        return node.path;
    case NameRole:
        return node.name;
    case DepthRole:
        return node.depth;
    case CountRole:
        return (node.isSpecial || m_includeSubfolders) ? node.recursiveCount : node.directCount;
    case HasChildrenRole:
        return node.hasChildren;
    case ExpandedRole:
        return m_expanded.contains(node.path);
    case IsSpecialRole:
        return node.isSpecial;
    case SelectedRole:
        return node.path == m_selectedPath;
    default:
        return {};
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
    // Keep only expanded paths that still exist after reload.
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
    case AuthorRole: return paper->author;
    case HasPdfRole: return !paper->pdfPath.isEmpty();
    case PdfPathRole: return paper->pdfPath;
    case DoiRole: return paper->doi;
    case RefRole: return paper->ref;
    case AbstractRole: return paper->abstractText;
    case TagsRole: return paper->tags;
    case CollectionPathsRole: return paper->collectionPaths;
    case JournalRole: return paper->journal;
    case UniversityRole: return paper->university;
    case TimeAddedRole: return paper->timeAdded;
    case DocFolderRole: return paper->docFolder;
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
        {AuthorRole, "author"},
        {HasPdfRole, "hasPdf"},
        {PdfPathRole, "pdfPath"},
        {DoiRole, "doi"},
        {RefRole, "ref"},
        {AbstractRole, "abstractText"},
        {TagsRole, "tags"},
        {CollectionPathsRole, "collectionPaths"},
        {JournalRole, "journal"},
        {UniversityRole, "university"},
        {TimeAddedRole, "timeAdded"},
        {DocFolderRole, "docFolder"}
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
                                 const QString &searchQuery, const QString &sortBy) {
    beginResetModel();
    m_filteredIndices.clear();
    if (!m_allPapers) {
        endResetModel();
        return;
    }

    const QStringList tokens = searchQuery.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    m_filteredIndices.reserve(m_allPapers->size());
    for (int i = 0; i < m_allPapers->size(); ++i) {
        const PaperItem &p = (*m_allPapers)[i];
        if (matchesCollection(p, collectionPath, includeSubfolders) && matchesQuery(p, tokens))
            m_filteredIndices.push_back(i);
    }

    const auto &all = *m_allPapers;
    if (sortBy == QLatin1String("title")) {
        std::stable_sort(m_filteredIndices.begin(), m_filteredIndices.end(), [&](int a, int b) {
            return all[a].title.localeAwareCompare(all[b].title) < 0;
        });
    } else if (sortBy == QLatin1String("added")) {
        std::stable_sort(m_filteredIndices.begin(), m_filteredIndices.end(), [&](int a, int b) {
            if (all[a].timeAdded != all[b].timeAdded)
                return all[a].timeAdded > all[b].timeAdded;
            return all[a].title.localeAwareCompare(all[b].title) < 0;
        });
    } else {
        // Default: newest year first, then title.
        std::stable_sort(m_filteredIndices.begin(), m_filteredIndices.end(), [&](int a, int b) {
            if (all[a].year != all[b].year)
                return all[a].year > all[b].year;
            return all[a].title.localeAwareCompare(all[b].title) < 0;
        });
    }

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
    return {
        {QStringLiteral("papisId"), p->papisId},
        {QStringLiteral("ref"), p->ref},
        {QStringLiteral("title"), p->title},
        {QStringLiteral("author"), p->author},
        {QStringLiteral("shortAuthor"), p->shortAuthor},
        {QStringLiteral("year"), p->year},
        {QStringLiteral("venue"), p->venue},
        {QStringLiteral("journal"), p->journal},
        {QStringLiteral("university"), p->university},
        {QStringLiteral("doi"), p->doi},
        {QStringLiteral("url"), p->url},
        {QStringLiteral("abstractText"), p->abstractText},
        {QStringLiteral("timeAdded"), p->timeAdded},
        {QStringLiteral("docFolder"), p->docFolder},
        {QStringLiteral("pdfPath"), p->pdfPath},
        {QStringLiteral("hasPdf"), !p->pdfPath.isEmpty()},
        {QStringLiteral("tags"), p->tags},
        {QStringLiteral("collectionPaths"), p->collectionPaths}
    };
}
