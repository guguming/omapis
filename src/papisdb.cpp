#include "papisdb.h"
#include "journals.h"
#include "textutil.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
#include <algorithm>
#include <functional>
#include <sqlite3.h>

namespace {

QString expandUserPath(QString path) {
    path = path.trimmed();
    if (path.startsWith("~/"))
        return QDir::homePath() + path.mid(1);
    if (path == "~")
        return QDir::homePath();
    return path;
}

QString stripQuotes(QString value) {
    value = value.trimmed();
    if (value.size() >= 2
        && ((value.startsWith('"') && value.endsWith('"'))
            || (value.startsWith('\'') && value.endsWith('\'')))) {
        return value.mid(1, value.size() - 2);
    }
    return value;
}

QHash<QString, QHash<QString, QString>> parseIni(const QString &path) {
    QHash<QString, QHash<QString, QString>> sections;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return sections;

    QString currentSection;
    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith(';'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            currentSection = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        const qsizetype eq = line.indexOf('=');
        if (eq > 0 && !currentSection.isEmpty()) {
            const QString key = line.left(eq).trimmed();
            const QString val = stripQuotes(line.mid(eq + 1));
            sections[currentSection][key] = val;
        }
    }
    return sections;
}

QString jsonString(const QJsonObject &obj, const QString &key) {
    const QJsonValue v = obj.value(key);
    if (v.isString())
        return v.toString().trimmed();
    if (v.isDouble())
        return QString::number(static_cast<qint64>(v.toDouble()));
    return {};
}

QStringList jsonStringList(const QJsonObject &obj, const QString &key) {
    QStringList out;
    const QJsonValue v = obj.value(key);
    if (v.isArray()) {
        for (const QJsonValue &elem : v.toArray()) {
            const QString s = elem.toString().trimmed();
            if (!s.isEmpty())
                out << s;
        }
    } else if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty())
            out << s;
    }
    return out;
}

QString extractYear(const QJsonObject &obj) {
    static const QRegularExpression yearRe(QStringLiteral("\\b((?:19|20)\\d{2})\\b"));
    const QString year = jsonString(obj, QStringLiteral("year"));
    if (auto m = yearRe.match(year); m.hasMatch())
        return m.captured(1);
    const QString date = jsonString(obj, QStringLiteral("date"));
    if (auto m = yearRe.match(date); m.hasMatch())
        return m.captured(1);
    return year;
}

QString normalizeCollectionPath(QString path) {
    path = path.trimmed();
    while (path.startsWith('/'))
        path.remove(0, 1);
    while (path.endsWith('/'))
        path.chop(1);
    return path;
}

QString pickFallbackVenue(const QJsonObject &obj) {
    static const QStringList keys = {
        QStringLiteral("institution"),
        QStringLiteral("school"),
        QStringLiteral("booktitle"),
        QStringLiteral("publisher")
    };
    for (const QString &key : keys) {
        const QString v = jsonString(obj, key);
        if (!v.isEmpty())
            return v;
    }
    return {};
}

QString formatSingleAuthorName(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty())
        return {};
    if (!containsCjk(s) && s.count(u',') == 1) {
        const QString fam = s.section(u',', 0, 0).trimmed();
        const QString giv = s.section(u',', 1, 1).trimmed();
        if (!fam.isEmpty() && !giv.isEmpty())
            return giv + QLatin1Char(' ') + fam;
    }
    return s;
}

QStringList extractAuthors(const QJsonObject &obj, const QString &rawAuthor) {
    QStringList out;
    const QJsonArray authorList = obj.value(QStringLiteral("author_list")).toArray();
    for (const QJsonValue &val : authorList) {
        if (!val.isObject())
            continue;
        const QJsonObject a = val.toObject();
        const QString fam = jsonString(a, QStringLiteral("family"));
        const QString giv = jsonString(a, QStringLiteral("given"));
        QString full;
        if (!fam.isEmpty() && !giv.isEmpty()) {
            full = (containsCjk(fam) || containsCjk(giv))
                ? (fam + giv)
                : (giv + QLatin1Char(' ') + fam);
        } else if (!fam.isEmpty()) {
            full = fam;
        } else if (!giv.isEmpty()) {
            full = giv;
        } else {
            full = jsonString(a, QStringLiteral("name"));
        }
        if (!full.isEmpty())
            out << full;
    }
    if (!out.isEmpty() || rawAuthor.trimmed().isEmpty())
        return out;

    static const QRegularExpression andSplit(QStringLiteral("\\s+and\\s+"), QRegularExpression::CaseInsensitiveOption);
    QStringList parts = rawAuthor.split(andSplit, Qt::SkipEmptyParts);
    if (parts.size() == 1 && rawAuthor.contains(u';'))
        parts = rawAuthor.split(u';', Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString formatted = formatSingleAuthorName(part);
        if (!formatted.isEmpty())
            out << formatted;
    }
    return out;
}

} // namespace

QString PapisDb::resolveLibraryDir(const QString &configPath) {
    const QString xdgConfig = qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config");
    const QString cfg = configPath.isEmpty() ? (xdgConfig + "/papis/config") : configPath;
    const auto sections = parseIni(cfg);
    const QString defaultLib = sections.value("settings").value("default-library", "papers");
    QString libDir = expandUserPath(sections.value(defaultLib).value("dir"));
    if (libDir.endsWith('/') && libDir.size() > 1)
        libDir.chop(1);
    return libDir;
}

QString PapisDb::resolveDatabasePath(const QString &configPath, const QString &cacheBaseDir) {
    if (const QString envDb = qEnvironmentVariable("OMAPIS_DB"); !envDb.isEmpty() && configPath.isEmpty())
        return expandUserPath(envDb);

    const QString xdgCache = qEnvironmentVariable("XDG_CACHE_HOME", QDir::homePath() + "/.cache");
    const QString cacheDir = cacheBaseDir.isEmpty()
        ? (xdgCache + "/papis/database/sqlite")
        : cacheBaseDir;

    const QString libDir = resolveLibraryDir(configPath);
    if (!libDir.isEmpty()) {
        const QByteArray digest = QCryptographicHash::hash(libDir.toUtf8(), QCryptographicHash::Md5).toHex();
        const QString baseName = QFileInfo(libDir).fileName();
        const QString expected = cacheDir + "/" + QString::fromLatin1(digest) + "-" + baseName + ".sqlite";
        if (QFileInfo::exists(expected))
            return expected;
    }

    const QDir dir(cacheDir);
    const QStringList candidates = dir.entryList({QStringLiteral("*.sqlite")}, QDir::Files, QDir::Time);
    if (!candidates.isEmpty())
        return dir.filePath(candidates.first());

    return {};
}

QString PapisDb::classifyDocType(const QString &rawType) {
    const QString t = rawType.trimmed().toLower();
    if (t == QLatin1String("article"))
        return QStringLiteral("article");
    if (t == QLatin1String("phdthesis") || t == QLatin1String("mastersthesis") || t == QLatin1String("thesis"))
        return QStringLiteral("thesis");
    if (t == QLatin1String("patent"))
        return QStringLiteral("patent");
    if (t == QLatin1String("inproceedings") || t == QLatin1String("conference") || t == QLatin1String("proceedings"))
        return QStringLiteral("conference");
    if (t == QLatin1String("book") || t == QLatin1String("inbook") || t == QLatin1String("incollection")
        || t == QLatin1String("report") || t == QLatin1String("techreport") || t == QLatin1String("manual"))
        return QStringLiteral("book");
    return QStringLiteral("other");
}

QString PapisDb::formatShortAuthor(const QString &author, const QString &firstFamily) {
    const QString trimmed = author.trimmed();
    if (trimmed.isEmpty() && firstFamily.isEmpty())
        return {};

    const bool multi = trimmed.contains(QStringLiteral(" and "), Qt::CaseInsensitive)
        || trimmed.contains(u';')
        || trimmed.contains(u'、');

    QString primary = firstFamily.trimmed();
    if (primary.isEmpty()) {
        QString first = trimmed.split(QStringLiteral(" and "), Qt::SkipEmptyParts, Qt::CaseInsensitive).first().trimmed();
        if (first.contains(u';'))
            first = first.section(u';', 0, 0).trimmed();
        if (first.contains(u','))
            primary = first.section(u',', 0, 0).trimmed();
        else
            primary = first;
    }

    if (!multi)
        return primary;
    return containsCjk(primary) ? (primary + QStringLiteral(" 等")) : (primary + QStringLiteral(" et al."));
}

QString PapisDb::formatAuthors(const QStringList &authors, const QString &language) {
    QStringList clean;
    clean.reserve(authors.size());
    for (const QString &a : authors) {
        const QString t = a.trimmed();
        if (!t.isEmpty())
            clean << t;
    }
    if (clean.isEmpty())
        return {};
    if (clean.size() == 1)
        return clean.first();
    if (language.startsWith(QLatin1String("zh"), Qt::CaseInsensitive))
        return clean.join(QStringLiteral(", "));
    if (clean.size() == 2)
        return clean[0] + QStringLiteral(" and ") + clean[1];
    return clean.mid(0, clean.size() - 1).join(QStringLiteral(", "))
        + QStringLiteral(", and ") + clean.last();
}

PapisDb::LoadResult PapisDb::loadAll(const QString &dbPath, const JournalAbbreviator *abbreviator) {
    LoadResult result;
    if (dbPath.isEmpty() || !QFileInfo::exists(dbPath)) {
        result.error = QStringLiteral("Papis database not found");
        return result;
    }

    sqlite3 *db = nullptr;
    const int rc = sqlite3_open_v2(dbPath.toUtf8().constData(), &db,
                                   SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr);
    if (rc != SQLITE_OK) {
        result.error = db ? QString::fromUtf8(sqlite3_errmsg(db)) : QStringLiteral("Failed to open SQLite database");
        if (db)
            sqlite3_close(db);
        return result;
    }

    sqlite3_busy_timeout(db, 1000);

    const char *sql = "SELECT papis_id, doc_folder, doc FROM documents";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        result.error = QString::fromUtf8(sqlite3_errmsg(db));
        sqlite3_close(db);
        return result;
    }

    JournalAbbreviator fallbackAbbrev;
    const JournalAbbreviator &abbr = abbreviator ? *abbreviator : fallbackAbbrev;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const auto colText = [&](int col) -> QString {
            const unsigned char *text = sqlite3_column_text(stmt, col);
            return text ? QString::fromUtf8(reinterpret_cast<const char *>(text)) : QString();
        };

        PaperItem item;
        item.papisId = colText(0);
        item.docFolder = colText(1);
        const QByteArray rawDoc = QByteArray(reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2)));
        const QJsonObject obj = QJsonDocument::fromJson(rawDoc).object();

        item.ref = jsonString(obj, QStringLiteral("ref"));
        item.docType = jsonString(obj, QStringLiteral("type"));
        item.typeCategory = classifyDocType(item.docType);
        item.title = jsonString(obj, QStringLiteral("title"));
        if (item.title.isEmpty())
            item.title = item.ref.isEmpty() ? QFileInfo(item.docFolder).fileName() : item.ref;

        item.author = jsonString(obj, QStringLiteral("author"));
        item.authors = extractAuthors(obj, item.author);
        QString firstFamily;
        const QJsonArray authorList = obj.value(QStringLiteral("author_list")).toArray();
        if (!authorList.isEmpty() && authorList.first().isObject()) {
            const QJsonObject a0 = authorList.first().toObject();
            const QString fam = jsonString(a0, QStringLiteral("family"));
            const QString giv = jsonString(a0, QStringLiteral("given"));
            firstFamily = containsCjk(fam) ? (fam + giv) : fam;
        }
        item.shortAuthor = formatShortAuthor(item.author, firstFamily);

        item.year = extractYear(obj);
        const QString journalAbbreviation = jsonString(obj, QStringLiteral("journalAbbreviation"));
        item.journal = jsonString(obj, QStringLiteral("journal"));
        item.university = jsonString(obj, QStringLiteral("university"));
        const QString fallback = pickFallbackVenue(obj);
        item.rawVenue = !item.journal.isEmpty() ? item.journal
                      : !item.university.isEmpty() ? item.university
                      : !journalAbbreviation.isEmpty() ? journalAbbreviation
                      : fallback;
        item.venue = abbr.formatVenue(item.journal, journalAbbreviation, item.university, fallback);

        item.doi = jsonString(obj, QStringLiteral("doi"));
        item.abstractText = jsonString(obj, QStringLiteral("abstract"));
        item.timeAdded = jsonString(obj, QStringLiteral("time-added"));
        item.tags = jsonStringList(obj, QStringLiteral("tags"));

        const QStringList rawPaths = jsonStringList(obj, QStringLiteral("collection_paths"));
        QSet<QString> seenPaths;
        for (const QString &raw : rawPaths) {
            const QString norm = normalizeCollectionPath(raw);
            if (!norm.isEmpty() && !seenPaths.contains(norm)) {
                seenPaths.insert(norm);
                item.collectionPaths << norm;
            }
        }

        QStringList rawFiles = jsonStringList(obj, QStringLiteral("files"));
        const QString notesFile = jsonString(obj, QStringLiteral("notes"));
        if (!notesFile.isEmpty())
            rawFiles << notesFile;
        QSet<QString> seenFiles;
        for (const QString &f : rawFiles) {
            const QString full = QFileInfo(f).isAbsolute() ? f : (item.docFolder + "/" + f);
            if (seenFiles.contains(full))
                continue;
            seenFiles.insert(full);
            item.files << full;
            if (item.pdfPath.isEmpty() && full.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
                item.pdfPath = full;
        }
        item.fileCount = item.files.size();

        result.papers.push_back(std::move(item));
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return result;
}

QVector<CollectionNode> PapisDb::buildCollectionTree(const QVector<PaperItem> &papers) {
    struct NodeAcc {
        QString path;
        QString name;
        QString parentPath;
        int depth = 0;
        QSet<int> directIndices;
        QSet<int> recursiveIndices;
        QSet<QString> children;
    };

    QHash<QString, NodeAcc> nodes;
    int uncategorizedCount = 0;

    for (int i = 0; i < papers.size(); ++i) {
        const PaperItem &paper = papers[i];
        if (paper.collectionPaths.isEmpty()) {
            ++uncategorizedCount;
            continue;
        }
        for (const QString &fullPath : paper.collectionPaths) {
            const QStringList segments = fullPath.split('/', Qt::SkipEmptyParts);
            QString accum;
            for (int d = 0; d < segments.size(); ++d) {
                const QString parent = accum;
                accum = accum.isEmpty() ? segments[d] : (accum + "/" + segments[d]);
                auto &acc = nodes[accum];
                if (acc.path.isEmpty()) {
                    acc.path = accum;
                    acc.name = segments[d];
                    acc.parentPath = parent;
                    acc.depth = d;
                }
                acc.recursiveIndices.insert(i);
                if (d == segments.size() - 1)
                    acc.directIndices.insert(i);
                if (!parent.isEmpty())
                    nodes[parent].children.insert(accum);
            }
        }
    }

    QVector<CollectionNode> result;

    CollectionNode allNode;
    allNode.path = QString::fromLatin1(AllPath);
    allNode.name = QStringLiteral("All Papers");
    allNode.depth = 0;
    allNode.isSpecial = true;
    allNode.directCount = papers.size();
    allNode.recursiveCount = papers.size();
    result.push_back(allNode);

    if (uncategorizedCount > 0) {
        CollectionNode uncat;
        uncat.path = QString::fromLatin1(UncategorizedPath);
        uncat.name = QStringLiteral("Uncategorized");
        uncat.depth = 0;
        uncat.isSpecial = true;
        uncat.directCount = uncategorizedCount;
        uncat.recursiveCount = uncategorizedCount;
        result.push_back(uncat);
    }

    QStringList roots;
    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        if (it.value().parentPath.isEmpty())
            roots << it.key();
    }
    auto sortPaths = [](QStringList &list) {
        std::sort(list.begin(), list.end(), [](const QString &a, const QString &b) {
            return a.localeAwareCompare(b) < 0;
        });
    };
    sortPaths(roots);

    std::function<void(const QString &)> visit = [&](const QString &path) {
        const NodeAcc &acc = nodes[path];
        CollectionNode node;
        node.path = acc.path;
        node.name = acc.name;
        node.parentPath = acc.parentPath;
        node.depth = acc.depth;
        node.hasChildren = !acc.children.isEmpty();
        node.directCount = acc.directIndices.size();
        node.recursiveCount = acc.recursiveIndices.size();
        result.push_back(node);

        QStringList kids(acc.children.begin(), acc.children.end());
        sortPaths(kids);
        for (const QString &kid : kids)
            visit(kid);
    };

    for (const QString &root : roots)
        visit(root);

    return result;
}
