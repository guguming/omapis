#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

class JournalAbbreviator;

struct PaperItem {
    QString papisId;
    QString ref;
    QString docType;
    QString typeCategory; // article | thesis | patent | conference | book | other
    QString title;
    QString author;
    QStringList authors;
    QString shortAuthor;
    QString year;
    QString venue;
    QString rawVenue;
    QString journal;
    QString university;
    QString doi;
    QString abstractText;
    QString timeAdded;
    QString docFolder;
    QString pdfPath;
    QStringList files;
    int fileCount = 0;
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

    // Resolves the configured default library directory from ~/.config/papis/config.
    static QString resolveLibraryDir(const QString &configPath = {});

    // Resolves the default Papis SQLite cache file from ~/.config/papis/config
    // and $XDG_CACHE_HOME/papis/database/sqlite, with optional overrides for tests.
    static QString resolveDatabasePath(const QString &configPath = {},
                                       const QString &cacheBaseDir = {});

    // Reads every document from a Papis SQLite database in read-only mode.
    static LoadResult loadAll(const QString &dbPath, const JournalAbbreviator *abbreviator = nullptr);

    // Builds the sorted hierarchical collection tree from loaded papers.
    // The first entries are special nodes (All, and Uncategorized if non-empty).
    static QVector<CollectionNode> buildCollectionTree(const QVector<PaperItem> &papers);

    // Maps raw BibTeX/Papis document type into one of 6 compact UI icon categories.
    static QString classifyDocType(const QString &rawType);

    // Formats a compact author label (first author surname or CJK name, plus et al./等).
    static QString formatShortAuthor(const QString &author, const QString &firstFamily);

    // Formats the full author list for the Info view according to UI language
    // (comma-separated in Chinese UI; single final "and" in English/other UI).
    static QString formatAuthors(const QStringList &authors, const QString &language);
};
