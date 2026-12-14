#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

struct PaperItem {
    QString papisId;
    QString ref;
    QString title;
    QString author;
    QString shortAuthor;
    QString year;
    QString venue;
    QString journal;
    QString journalAbbreviation;
    QString university;
    QString doi;
    QString url;
    QString abstractText;
    QString timeAdded;
    QString docFolder;
    QString pdfPath;
    QStringList files;
    QStringList tags;
    QStringList collectionPaths;
};

struct CollectionNode {
    QString path;
    QString name;
    QString parentPath;
    int depth = 0;
    bool isSpecial = false;
    bool hasChildren = false;
    int directCount = 0;
    int recursiveCount = 0;
};

class PapisDb {
public:
    static constexpr const char *AllPath = "";
    static constexpr const char *UncategorizedPath = "__uncategorized__";

    struct LoadResult {
        QVector<PaperItem> papers;
        QString error;
    };

    // Resolves the default Papis SQLite cache file from ~/.config/papis/config
    // and $XDG_CACHE_HOME/papis/database/sqlite, with optional overrides for tests.
    static QString resolveDatabasePath(const QString &configPath = {},
                                       const QString &cacheBaseDir = {});

    // Reads every document from a Papis SQLite database in read-only mode.
    static LoadResult loadAll(const QString &dbPath);

    // Builds the sorted hierarchical collection tree from loaded papers.
    // The first two entries are always special nodes (All, Uncategorized).
    static QVector<CollectionNode> buildCollectionTree(const QVector<PaperItem> &papers);

    // Formats a compact author label (first author surname or CJK name, plus et al./等).
    static QString formatShortAuthor(const QString &author, const QString &firstFamily);
};
