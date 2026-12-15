#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>
#include <atomic>
#include <sqlite3.h>

#include "backend.h"
#include "journals.h"
#include "papisdb.h"
#include "pdfprovider.h"
#include "theme.h"
#include "textutil.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// Writes a minimal, valid multi-page PDF containing searchable text ("Aerostatic Bearing").
bool writeMinimalPdf(const QString &path, int pageCount = 1) {
    QByteArray pdf = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    auto addObj = [&](const QByteArray &body) {
        offsets << pdf.size();
        pdf += QByteArray::number(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    const int fontObj = 3 + pageCount * 2;
    QByteArray kids;
    for (int i = 0; i < pageCount; ++i) {
        if (i > 0)
            kids += ' ';
        kids += QByteArray::number(3 + i * 2) + " 0 R";
    }
    addObj("<< /Type /Catalog /Pages 2 0 R >>");
    addObj("<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(pageCount) + " >>");
    for (int i = 0; i < pageCount; ++i) {
        const int contentObj = 4 + i * 2;
        const QByteArray stream = "BT /F1 14 Tf 72 720 Td (Aerostatic Bearing Test Page "
                                  + QByteArray::number(i + 1) + ") Tj ET\n";
        addObj("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 "
               + QByteArray::number(fontObj) + " 0 R >> >> /Contents "
               + QByteArray::number(contentObj) + " 0 R >>");
        addObj("<< /Length " + QByteArray::number(stream.size()) + " >>\nstream\n" + stream + "endstream");
    }
    addObj("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");

    const qsizetype xrefPos = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(offsets.size() + 1) + "\n";
    pdf += "0000000000 65535 f \n";
    for (qsizetype off : offsets)
        pdf += QByteArray::number(off).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer << /Size " + QByteArray::number(offsets.size() + 1) + " /Root 1 0 R >>\n";
    pdf += "startxref\n" + QByteArray::number(xrefPos) + "\n%%EOF\n";
    return write(path, pdf);
}

// Writes a valid single-page PDF whose content stream is supplied verbatim.
bool writePdfStream(const QString &path, const QByteArray &stream) {
    QByteArray pdf = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    auto addObj = [&](const QByteArray &body) {
        offsets << pdf.size();
        pdf += QByteArray::number(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    addObj("<< /Type /Catalog /Pages 2 0 R >>");
    addObj("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    addObj("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>");
    addObj("<< /Length " + QByteArray::number(stream.size()) + " >>\nstream\n" + stream + "endstream");
    addObj("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    const qsizetype xrefPos = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(offsets.size() + 1) + "\n";
    pdf += "0000000000 65535 f \n";
    for (qsizetype off : offsets)
        pdf += QByteArray::number(off).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer << /Size " + QByteArray::number(offsets.size() + 1) + " /Root 1 0 R >>\n";
    pdf += "startxref\n" + QByteArray::number(xrefPos) + "\n%%EOF\n";
    return write(path, pdf);
}

bool createSampleDb(const QString &dbPath, const QString &paperDir) {
    sqlite3 *db = nullptr;
    if (sqlite3_open(dbPath.toUtf8().constData(), &db) != SQLITE_OK)
        return false;

    const char *schema =
        "CREATE TABLE documents ("
        "  id INTEGER PRIMARY KEY,"
        "  papis_id TEXT UNIQUE NOT NULL,"
        "  doc_folder TEXT NOT NULL,"
        "  doc JSON NOT NULL"
        ");";
    if (sqlite3_exec(db, schema, nullptr, nullptr, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        return false;
    }

    auto insertDoc = [&](const char *id, const QString &folder, const QString &json) {
        sqlite3_stmt *stmt = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO documents(papis_id, doc_folder, doc) VALUES(?, ?, ?)", -1, &stmt, nullptr);
        sqlite3_bind_text(stmt, 1, id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, folder.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, json.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
        sqlite3_finalize(stmt);
        return ok;
    };

    const QString doc1 = QStringLiteral(R"({
        "type": "article",
        "title": "Rotational Errors of Aerostatic Bearings",
        "author": "Wang, Ping and Kong, Lingbao",
        "author_list": [{"family": "Wang", "given": "Ping"}, {"family": "Kong", "given": "Lingbao"}],
        "year": "2023",
        "journal": "Precision Engineering",
        "doi": "10.3390/mi14101952",
        "ref": "Wang_2023",
        "collection_paths": ["转台及其误差/主轴回转误差"],
        "files": ["sample.pdf", "supp.pdf", "notes.md"],
        "tags": ["气浮轴承", "反转法"]
    })");

    const QString doc2 = QStringLiteral(R"({
        "type": "phdthesis",
        "title": "主轴回转误差高精度分离方法研究",
        "author": "张三",
        "year": "2021",
        "university": "清华大学",
        "ref": "Zhang_2021",
        "collection_paths": ["转台及其误差"],
        "files": ["sample.pdf"],
        "abstract": "研究超精密气浮主轴回转误差分离。"
    })");

    const QString doc3 = QStringLiteral(R"({
        "type": "patent",
        "title": "Uncategorized Classic Patent",
        "author": "Donaldson, R. R.",
        "date": "1972-00-00 1972",
        "journal": "Guangxue Jingmi Gongcheng/Optics and Precision Engineering",
        "ref": "Donaldson_1972"
    })");

    const bool ok = insertDoc("id1", paperDir, doc1)
        && insertDoc("id2", paperDir, doc2)
        && insertDoc("id3", paperDir, doc3);
    sqlite3_close(db);
    return ok;
}

bool createSingleDocumentDb(const QString &dbPath, const QString &paperDir, const QString &papisId,
                            const QString &docJson) {
    sqlite3 *db = nullptr;
    if (sqlite3_open(dbPath.toUtf8().constData(), &db) != SQLITE_OK)
        return false;
    const char *schema =
        "CREATE TABLE documents ("
        "  id INTEGER PRIMARY KEY,"
        "  papis_id TEXT UNIQUE NOT NULL,"
        "  doc_folder TEXT NOT NULL,"
        "  doc JSON NOT NULL"
        ");";
    bool ok = sqlite3_exec(db, schema, nullptr, nullptr, nullptr) == SQLITE_OK;
    if (ok) {
        sqlite3_stmt *stmt = nullptr;
        ok = sqlite3_prepare_v2(db, "INSERT INTO documents(papis_id, doc_folder, doc) VALUES(?, ?, ?)",
                                -1, &stmt, nullptr) == SQLITE_OK;
        if (ok) {
            sqlite3_bind_text(stmt, 1, papisId.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, paperDir.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, docJson.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            ok = sqlite3_step(stmt) == SQLITE_DONE;
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
    return ok;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class OmapisTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void journalAbbreviatorRulesAndOverrides() {
        QTemporaryDir dir;
        const QString overrides = dir.filePath("journals.json");
        QVERIFY(write(overrides, R"({"Guangxue Jingmi Gongcheng/Optics and Precision Engineering": "光学精密工程"})"));

        JournalAbbreviator abbr;
        abbr.loadOverrides(overrides);

        QCOMPARE(abbr.formatVenue("Guangxue Jingmi Gongcheng/Optics and Precision Engineering", {}, {}, {}),
                 QStringLiteral("光学精密工程"));
        QCOMPARE(abbr.formatVenue("Precision Engineering", {}, {}, {}), QStringLiteral("Precis. Eng."));
        QCOMPARE(abbr.formatVenue("Measurement Science and Technology", {}, {}, {}),
                 QStringLiteral("Meas. Sci. Technol."));
        QCOMPARE(abbr.formatVenue("Measurement", {}, {}, {}), QStringLiteral("Measurement"));
        QCOMPARE(abbr.formatVenue("Applied Sciences (Switzerland)", {}, {}, {}), QStringLiteral("Appl. Sci."));
        QCOMPARE(abbr.formatVenue({}, {}, "清华大学", {}), QStringLiteral("清华大学"));
    }

    void papisDbLoadsAndBuildsTree() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf")));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(write(journalsPath, R"({"Guangxue Jingmi Gongcheng/Optics and Precision Engineering": "光学精密工程"})"));
        QVERIFY(createSampleDb(dbPath, dir.path()));

        JournalAbbreviator abbr;
        abbr.loadOverrides(journalsPath);
        const auto loaded = PapisDb::loadAll(dbPath, &abbr);
        QVERIFY2(loaded.error.isEmpty(), qPrintable(loaded.error));
        QCOMPARE(loaded.papers.size(), 3);

        QHash<QString, PaperItem> byId;
        for (const auto &p : loaded.papers)
            byId.insert(p.papisId, p);

        QCOMPARE(byId["id1"].venue, QStringLiteral("Precis. Eng."));
        QCOMPARE(byId["id1"].typeCategory, QStringLiteral("article"));
        QCOMPARE(byId["id1"].fileCount, 3);
        QCOMPARE(byId["id1"].files.size(), 3);
        QCOMPARE(byId["id1"].authors, QStringList({QStringLiteral("Ping Wang"), QStringLiteral("Lingbao Kong")}));
        QCOMPARE(byId["id2"].venue, QStringLiteral("清华大学"));
        QCOMPARE(byId["id2"].typeCategory, QStringLiteral("thesis"));
        QCOMPARE(byId["id2"].fileCount, 1);
        QCOMPARE(byId["id3"].venue, QStringLiteral("光学精密工程"));
        QCOMPARE(byId["id3"].typeCategory, QStringLiteral("patent"));
        QCOMPARE(byId["id3"].fileCount, 0);

        const auto nodes = PapisDb::buildCollectionTree(loaded.papers);
        QCOMPARE(nodes.size(), 4);
        QCOMPARE(nodes[2].directCount, 1);
        QCOMPARE(nodes[2].recursiveCount, 2);
    }

    void backendPinsSortAndSubfolders() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf")));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Backend backend(nullptr, dbPath, pinsPath, journalsPath);
        QTRY_COMPARE(backend.totalCount(), 3);
        QCOMPARE(backend.visibleCount(), 3);

        // Pin id3 (uncategorized, 1972) and switch to collection "转台及其误差":
        // id3 must stay pinned at index 0 across collection changes.
        backend.togglePin(QStringLiteral("id3"));
        backend.selectCollection(QStringLiteral("转台及其误差"));
        QCOMPARE(backend.visibleCount(), 3); // 1 pinned + 2 in collection
        backend.selectPaper(0);
        QCOMPARE(backend.currentPaper().value("papisId").toString(), QStringLiteral("id3"));
        QVERIFY(backend.currentPaper().value("pinned").toBool());

        // Toggle subfolders off -> 1 pinned + 1 direct member.
        backend.setIncludeSubfolders(false);
        QCOMPARE(backend.visibleCount(), 2);

        // Toggle sort ascending -> oldest regular item first.
        backend.selectCollection(QString());
        backend.togglePin(QStringLiteral("id3")); // unpin
        backend.setSortAscending(true);
        QCOMPARE(backend.currentPaper().value("year").toString(), QStringLiteral("1972"));
    }

    void collectionSwitchPreservesActivePaperAndMultiFileSwitch() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 3));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 2));
        QVERIFY(write(dir.filePath("notes.md"), "# Notes\n"));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Backend backend(nullptr, dbPath, pinsPath, journalsPath);
        QTRY_COMPARE(backend.totalCount(), 3);
        // Initial load selects id1 (2023) with sample.pdf (3 pages).
        QCOMPARE(backend.currentPaper().value("papisId").toString(), QStringLiteral("id1"));
        QTRY_COMPARE(backend.pdfPageCount(), 3);

        // Switching to Uncategorized (which does NOT contain id1) must keep id1 & its PDF displayed,
        // while clearing the list highlight (currentPaperIndex == -1).
        backend.selectCollection(QString::fromLatin1(PapisDb::UncategorizedPath));
        QCOMPARE(backend.visibleCount(), 1);
        QCOMPARE(backend.currentPaperIndex(), -1);
        QCOMPARE(backend.currentPaper().value("papisId").toString(), QStringLiteral("id1"));
        QCOMPARE(backend.pdfPageCount(), 3);

        // Switching back to All Papers restores id1's highlight without reloading.
        backend.selectCollection(QString());
        QCOMPARE(backend.currentPaperIndex(), 0);
        QCOMPARE(backend.currentPaper().value("papisId").toString(), QStringLiteral("id1"));

        // Multi-file switching: switch active PDF from sample.pdf (3 pages) to supp.pdf (2 pages).
        const QVariantList files = backend.currentPaper().value("files").toList();
        QCOMPARE(files.size(), 3);
        QCOMPARE(backend.activeFilePath(), dir.filePath("sample.pdf"));
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QCOMPARE(backend.activeFilePath(), dir.filePath("supp.pdf"));
        QCOMPARE(backend.currentAbsolutePath(), dir.filePath("supp.pdf"));
        QTRY_COMPARE(backend.pdfPageCount(), 2);

        // Author formatting respects UI language (zh: comma-only; en: single final "and").
        const QStringList fourAuthors{
            QStringLiteral("Lei Huang"), QStringLiteral("Liping Wang"),
            QStringLiteral("Weitao Li"), QStringLiteral("Guang Yu")
        };
        QCOMPARE(PapisDb::formatAuthors(fourAuthors, QStringLiteral("zh-CN")),
                 QStringLiteral("Lei Huang, Liping Wang, Weitao Li, Guang Yu"));
        QCOMPARE(PapisDb::formatAuthors(fourAuthors, QStringLiteral("en")),
                 QStringLiteral("Lei Huang, Liping Wang, Weitao Li, and Guang Yu"));
        QCOMPARE(PapisDb::formatAuthors({QStringLiteral("张琳娜"), QStringLiteral("李四")}, QStringLiteral("zh-CN")),
                 QStringLiteral("张琳娜, 李四"));
        QCOMPARE(PapisDb::formatAuthors({QStringLiteral("A"), QStringLiteral("B")}, QStringLiteral("en")),
                 QStringLiteral("A and B"));
        QCOMPARE(backend.formatCurrentAuthors(QStringLiteral("zh-CN")),
                 QStringLiteral("Ping Wang, Lingbao Kong"));
        QCOMPARE(backend.formatCurrentAuthors(QStringLiteral("en")),
                 QStringLiteral("Ping Wang and Lingbao Kong"));
    }

    void readingStatePersistsAcrossRestart() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 4));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        const QString statePath = dir.filePath("reading_state.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        {
            Backend first(nullptr, dbPath, pinsPath, journalsPath, nullptr, statePath);
            QTRY_COMPARE(first.totalCount(), 3);
            first.setSinglePageMode(true);
            first.savePaperReadingState(QStringLiteral("id1"), 2, 1.35);
        }

        Backend reopened(nullptr, dbPath, pinsPath, journalsPath, nullptr, statePath);
        QVERIFY(reopened.singlePageMode());
        const QVariantMap st = reopened.paperReadingState(QStringLiteral("id1"));
        QCOMPARE(st.value(QStringLiteral("page")).toInt(), 2);
        QVERIFY(qAbs(st.value(QStringLiteral("zoom")).toDouble() - 1.35) < 0.01);
    }

    void readingStateStorageKeepsDocumentKeysIsolated() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 3));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 2));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        const QString statePath = dir.filePath("reading_state.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        {
            Backend first(nullptr, dbPath, pinsPath, journalsPath, nullptr, statePath);
            QTRY_COMPARE(first.totalCount(), 3);
            first.savePaperReadingState(QStringLiteral("id1"), 2, 1.35);
            first.savePaperReadingState(QStringLiteral("id1|supp.pdf"), 1, 0.8);
            first.savePaperReadingState(QStringLiteral("id2"), 0, 1.0);
        }
        QVERIFY(QFileInfo::exists(statePath));

        Backend reopened(nullptr, dbPath, pinsPath, journalsPath, nullptr, statePath);
        QTRY_COMPARE(reopened.totalCount(), 3);
        const QVariantMap primary = reopened.paperReadingState(QStringLiteral("id1"));
        QCOMPARE(primary.value(QStringLiteral("page")).toInt(), 2);
        QVERIFY(qAbs(primary.value(QStringLiteral("zoom")).toDouble() - 1.35) < 0.01);
        const QVariantMap supplemental = reopened.paperReadingState(QStringLiteral("id1|supp.pdf"));
        QCOMPARE(supplemental.value(QStringLiteral("page")).toInt(), 1);
        QVERIFY(qAbs(supplemental.value(QStringLiteral("zoom")).toDouble() - 0.8) < 0.01);
        const QVariantMap secondPaper = reopened.paperReadingState(QStringLiteral("id2"));
        QCOMPARE(secondPaper.value(QStringLiteral("page")).toInt(), 0);
        QVERIFY(qAbs(secondPaper.value(QStringLiteral("zoom")).toDouble() - 1.0) < 0.01);
        QVERIFY(reopened.paperReadingState(QStringLiteral("missing")).isEmpty());
    }

    void readingStateKeyDerivesExistingDocumentKeyBoundaries() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 2));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 1));
        QVERIFY(QDir().mkpath(dir.filePath("a")));
        QVERIFY(QDir().mkpath(dir.filePath("b")));
        QVERIFY(writeMinimalPdf(dir.filePath("a/chapter.pdf"), 1));
        QVERIFY(writeMinimalPdf(dir.filePath("b/chapter.pdf"), 1));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        const QString docJson = QStringLiteral(R"({
            "type": "article",
            "title": "Key Derivation Test",
            "author": "Tester",
            "year": "2024",
            "ref": "Tester_2024",
            "files": ["sample.pdf", "supp.pdf", "a/chapter.pdf", "b/chapter.pdf"]
        })");
        QVERIFY(createSingleDocumentDb(dbPath, dir.path(), QStringLiteral("id1"), docJson));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        auto pdfStore = std::make_shared<PdfStore>();
        Backend backend(pdfStore, dbPath, pinsPath, journalsPath);

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("pdf"), new PdfImageProvider(pdfStore));
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QTRY_COMPARE(backend.totalCount(), 1);
        QTRY_COMPARE(backend.pdfPageCount(), 2);
        auto *pdfPane = window->findChild<QQuickItem *>("pdfPane");
        QVERIFY(pdfPane);
        auto stateKey = [&]() {
            return backend.currentReadingStateKey();
        };

        const QString papisId = backend.currentPaper().value(QStringLiteral("papisId")).toString();
        QCOMPARE(papisId, QStringLiteral("id1"));
        const QString primaryPath = backend.currentPaper().value(QStringLiteral("pdfPath")).toString();
        QCOMPARE(backend.activeFilePath(), primaryPath);
        QCOMPARE(stateKey(), papisId);
        QCOMPARE(stateKey(), QStringLiteral("id1"));

        QStringList files;
        for (const QVariant &entry : backend.currentPaper().value(QStringLiteral("files")).toList())
            files << entry.toMap().value(QStringLiteral("path")).toString();
        QString suppPath;
        QString chapterAPath;
        QString chapterBPath;
        for (const QString &file : files) {
            if (QFileInfo(file).fileName() == QStringLiteral("supp.pdf"))
                suppPath = file;
            else if (file.endsWith(QStringLiteral("/a/chapter.pdf")))
                chapterAPath = file;
            else if (file.endsWith(QStringLiteral("/b/chapter.pdf")))
                chapterBPath = file;
        }
        QVERIFY(!suppPath.isEmpty());
        QVERIFY(!chapterAPath.isEmpty());
        QVERIFY(!chapterBPath.isEmpty());

        QVERIFY(backend.selectPaperFile(suppPath));
        QTRY_COMPARE(backend.pdfPageCount(), 1);
        QCOMPARE(backend.activeFilePath(), suppPath);
        QCOMPARE(stateKey(), QStringLiteral("id1|supp.pdf"));

        QVERIFY(backend.selectPaperFile(chapterAPath));
        QTRY_COMPARE(backend.pdfPageCount(), 1);
        QCOMPARE(backend.activeFilePath(), chapterAPath);
        const QString keyA = stateKey();
        QCOMPARE(keyA, QStringLiteral("id1|a/chapter.pdf"));

        QVERIFY(backend.selectPaperFile(chapterBPath));
        QTRY_COMPARE(backend.pdfPageCount(), 1);
        QCOMPARE(backend.activeFilePath(), chapterBPath);
        const QString keyB = stateKey();
        QCOMPARE(keyB, QStringLiteral("id1|b/chapter.pdf"));
        QVERIFY(keyA != keyB);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void readingStateKeyNormalizesDocFolderTrailingSlash() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 2));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 1));
        QVERIFY(QDir().mkpath(dir.filePath("a")));
        QVERIFY(QDir().mkpath(dir.filePath("b")));
        QVERIFY(writeMinimalPdf(dir.filePath("a/chapter.pdf"), 1));
        QVERIFY(writeMinimalPdf(dir.filePath("b/chapter.pdf"), 1));
        const QString docJson = QStringLiteral(R"({
            "type": "article",
            "title": "Trailing Slash Test",
            "author": "Tester",
            "year": "2024",
            "ref": "Tester_2024",
            "files": ["sample.pdf", "supp.pdf", "a/chapter.pdf", "b/chapter.pdf"]
        })");
        const QString slashDb = dir.filePath("slash.sqlite");
        const QString plainDb = dir.filePath("plain.sqlite");
        QVERIFY(createSingleDocumentDb(slashDb, dir.path() + "/", QStringLiteral("id1"), docJson));
        QVERIFY(createSingleDocumentDb(plainDb, dir.path(), QStringLiteral("id1"), docJson));
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");

        Backend slash(nullptr, slashDb, pinsPath, journalsPath);
        Backend plain(nullptr, plainDb, pinsPath, journalsPath);
        QTRY_COMPARE(slash.totalCount(), 1);
        QTRY_COMPARE(plain.totalCount(), 1);
        QTRY_COMPARE(slash.pdfPageCount(), 2);
        QTRY_COMPARE(plain.pdfPageCount(), 2);

        auto findFile = [](const Backend &backend, const QString &suffix) {
            const QVariantList files = backend.currentPaper().value(QStringLiteral("files")).toList();
            for (const QVariant &entry : files) {
                const QString path = entry.toMap().value(QStringLiteral("path")).toString();
                if (QDir::cleanPath(path).endsWith(suffix))
                    return path;
            }
            return QString();
        };

        QCOMPARE(slash.currentReadingStateKey(), QStringLiteral("id1"));
        QCOMPARE(plain.currentReadingStateKey(), QStringLiteral("id1"));

        const QStringList suffixes{QStringLiteral("/supp.pdf"), QStringLiteral("/a/chapter.pdf"),
                                   QStringLiteral("/b/chapter.pdf")};
        const QStringList expected{QStringLiteral("id1|supp.pdf"),
                                   QStringLiteral("id1|a/chapter.pdf"),
                                   QStringLiteral("id1|b/chapter.pdf")};
        for (int i = 0; i < suffixes.size(); ++i) {
            const QString slashPath = findFile(slash, suffixes[i]);
            const QString plainPath = findFile(plain, suffixes[i]);
            QVERIFY(!slashPath.isEmpty());
            QVERIFY(!plainPath.isEmpty());
            QVERIFY(slash.selectPaperFile(slashPath));
            QVERIFY(plain.selectPaperFile(plainPath));
            QCOMPARE(slash.currentReadingStateKey(), expected[i]);
            QCOMPARE(plain.currentReadingStateKey(), expected[i]);
            const QString key = slash.currentReadingStateKey();
            const qsizetype sep = key.indexOf(QLatin1Char('|'));
            QVERIFY(sep > 0);
            QVERIFY(!key.mid(sep + 1).startsWith(QLatin1Char('/')));
            QVERIFY(!key.contains(QStringLiteral("//")));
        }

        QVERIFY(slash.selectPaperFile(findFile(slash, QStringLiteral("/supp.pdf"))));
        slash.saveCurrentReadingState(1, 1.25);
        const QVariantMap saved = slash.paperReadingState(QStringLiteral("id1|supp.pdf"));
        QCOMPARE(saved.value(QStringLiteral("page")).toInt(), 1);
        QVERIFY(qAbs(saved.value(QStringLiteral("zoom")).toDouble() - 1.25) < 0.001);
        QCOMPARE(slash.currentReadingState(), saved);
    }

    void activeDocumentChangedTracksDocumentAndSearchLifecycle() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 3));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 2));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Backend backend(nullptr, dbPath, pinsPath, journalsPath);
        QSignalSpy activeSpy(&backend, &Backend::activeDocumentChanged);
        QSignalSpy selectionSpy(&backend, &Backend::selectionChanged);
        QTRY_COMPARE(backend.totalCount(), 3);
        QTRY_COMPARE(backend.pdfPageCount(), 3);
        activeSpy.clear();
        selectionSpy.clear();

        // Re-selecting the same paper is not a document change and emits nothing.
        backend.selectPaper(backend.currentPaperIndex());
        QCOMPARE(activeSpy.count(), 0);
        QCOMPARE(selectionSpy.count(), 0);

        backend.searchPdf(QStringLiteral("aerostatic"));
        QTRY_COMPARE(backend.pdfSearchCount(), 3);
        backend.selectPaper(backend.currentPaperIndex());
        QCOMPARE(activeSpy.count(), 0);
        QCOMPARE(selectionSpy.count(), 0);
        QCOMPARE(backend.pdfSearchQuery(), QStringLiteral("aerostatic"));
        QCOMPARE(backend.pdfSearchCount(), 3);

        // Metadata-only changes (pin) still emit selectionChanged, not activeDocumentChanged.
        backend.togglePin(QStringLiteral("id1"));
        QCOMPARE(activeSpy.count(), 0);
        QVERIFY(selectionSpy.count() >= 1);
        QCOMPARE(backend.pdfSearchQuery(), QStringLiteral("aerostatic"));
        QCOMPARE(backend.pdfSearchCount(), 3);
        selectionSpy.clear();

        // Switching attachment of the same paper emits activeDocumentChanged(false) and clears search.
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QCOMPARE(activeSpy.count(), 1);
        QCOMPARE(activeSpy.takeFirst().at(0).toBool(), false);
        QVERIFY(selectionSpy.count() >= 1);
        QVERIFY(backend.pdfSearchQuery().isEmpty());
        QCOMPARE(backend.pdfSearchCount(), 0);
        QTRY_COMPARE(backend.pdfPageCount(), 2);
        selectionSpy.clear();

        // Re-selecting the loaded active file emits nothing.
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QCOMPARE(activeSpy.count(), 0);
        QCOMPARE(selectionSpy.count(), 0);

        // Switching to another paper emits activeDocumentChanged(true).
        backend.selectPaper(1);
        QCOMPARE(activeSpy.count(), 1);
        QCOMPARE(activeSpy.takeFirst().at(0).toBool(), true);
        QVERIFY(selectionSpy.count() >= 1);
        QVERIFY(backend.pdfSearchQuery().isEmpty());
        QTRY_COMPARE(backend.pdfPageCount(), 3);
    }

    void searchStateResetsOnlyWhenActiveFileChanges() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 3));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 2));
        QVERIFY(write(dir.filePath("notes.md"), "# Notes\n"));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Backend backend(nullptr, dbPath, pinsPath, journalsPath);
        QTRY_COMPARE(backend.totalCount(), 3);
        QCOMPARE(backend.currentPaper().value(QStringLiteral("papisId")).toString(), QStringLiteral("id1"));
        QTRY_COMPARE(backend.pdfPageCount(), 3);

        backend.searchPdf(QStringLiteral("aerostatic"));
        QTRY_COMPARE(backend.pdfSearchCount(), 3);
        QCOMPARE(backend.pdfSearchQuery(), QStringLiteral("aerostatic"));
        QVERIFY(!backend.pdfSearchHighlights().isEmpty());

        // Re-selecting the same paper must keep the active search state.
        backend.selectPaper(backend.currentPaperIndex());
        QCOMPARE(backend.pdfSearchQuery(), QStringLiteral("aerostatic"));
        QCOMPARE(backend.pdfSearchCount(), 3);
        QCOMPARE(backend.pdfSearchCurrent(), 0);
        QVERIFY(!backend.pdfSearchHighlights().isEmpty());

        // Switching to another attachment of the same paper must clear search state.
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QTRY_COMPARE(backend.pdfPageCount(), 2);
        QVERIFY(backend.pdfSearchQuery().isEmpty());
        QCOMPARE(backend.pdfSearchCount(), 0);
        QCOMPARE(backend.pdfSearchCurrent(), -1);
        QVERIFY(backend.pdfSearchHighlights().isEmpty());
    }

    void failedPersistenceWritesKeepExistingFilesIntact() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 1));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        // Parent path is a regular file: save targets cannot be created and must not crash.
        const QString blocker = dir.filePath("blocker");
        QVERIFY(write(blocker, "regular file"));
        {
            Backend backend(nullptr, dbPath, blocker + QStringLiteral("/pins.json"), journalsPath, nullptr,
                            blocker + QStringLiteral("/reading_state.json"));
            QTRY_COMPARE(backend.totalCount(), 3);
            backend.togglePin(QStringLiteral("id2"));
            backend.savePaperReadingState(QStringLiteral("id1"), 3, 1.4);
            QTest::qWait(500);
        }
        QFile blocked(blocker);
        QVERIFY(blocked.open(QIODevice::ReadOnly));
        QCOMPARE(blocked.readAll(), QByteArray("regular file"));
    }

    void readOnlyPersistenceDirectoryPreservesExistingFiles() {
        if (::geteuid() == 0)
            QSKIP("Read-only directory write check requires a non-root user");
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 1));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        const QString readOnlyDir = dir.filePath("readonly");
        QVERIFY(QDir().mkpath(readOnlyDir));
        const QString pinsPath = readOnlyDir + QStringLiteral("/pins.json");
        const QString statePath = readOnlyDir + QStringLiteral("/reading_state.json");
        const QByteArray pinsBefore = "[\n    \"id1\"\n]\n";
        const QByteArray stateBefore =
            "{\"singlePageMode\":false,\"papers\":{\"id1\":{\"page\":1,\"zoom\":1,\"ts\":1}}}";
        QVERIFY(write(pinsPath, pinsBefore));
        QVERIFY(write(statePath, stateBefore));
        const QFile::Permissions originalPermissions = QFile::permissions(readOnlyDir);
        QVERIFY(QFile::setPermissions(readOnlyDir, QFile::ReadOwner | QFile::ExeOwner));
        const auto restorePermissions = qScopeGuard([&] {
            QFile::setPermissions(readOnlyDir, originalPermissions);
        });
        {
            Backend backend(nullptr, dbPath, pinsPath, journalsPath, nullptr, statePath);
            QTRY_COMPARE(backend.totalCount(), 3);
            backend.togglePin(QStringLiteral("id2"));
            backend.savePaperReadingState(QStringLiteral("id1"), 3, 1.4);
            QTest::qWait(500);
        }
        QFile pinsAfter(pinsPath);
        QVERIFY(pinsAfter.open(QIODevice::ReadOnly));
        QCOMPARE(pinsAfter.readAll(), pinsBefore);
        QFile stateAfter(statePath);
        QVERIFY(stateAfter.open(QIODevice::ReadOnly));
        QCOMPARE(stateAfter.readAll(), stateBefore);
    }

    void pdfStoreLabelsAndSearch() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("sample.pdf");
        QVERIFY(writeMinimalPdf(pdfPath, 3));

        PdfStore store;
        const int rev = store.bumpRevision();
        const PdfDocumentMeta meta = store.loadDocument(rev, pdfPath);
        QVERIFY2(meta.error.isEmpty(), qPrintable(meta.error));
        QCOMPARE(meta.pageCount, 3);
        QVERIFY(meta.defaultPageRatio > 1.0);
        QCOMPARE(store.pageLabel(rev, 0), QStringLiteral("1"));
        QCOMPARE(store.pageLabel(rev, 2), QStringLiteral("3"));
        QCOMPARE(store.resolvePageInput(rev, QStringLiteral("2")), 1);

        const QImage img = store.renderPage(rev, 0, 400);
        QVERIFY(!img.isNull());
        QCOMPARE(img.width(), 400);
        QVERIFY(store.isCached(rev, 0, 400));
        QVERIFY(store.cacheBytes() > 0);

        store.clearRenderCache();
        QCOMPARE(store.cacheBytes(), qsizetype(0));
        QVERIFY(!store.isCached(rev, 0, 400));

        std::atomic_bool cancelled{false};
        const auto hits = store.searchDocument(rev, QStringLiteral("aerostatic"), cancelled);
        QCOMPARE(hits.size(), 3);
        QCOMPARE(hits[0].pageIndex, 0);
        QVERIFY(hits[0].w > 0.0 && hits[0].h > 0.0);

        // Text selection and word hit-testing in normalized page coordinates.
        const PdfTextSelection sel = store.selectionBetween(
            rev, 0, QPointF(0.12, 0.085), QPointF(0.45, 0.085));
        QVERIFY2(sel.text.contains(QStringLiteral("Aerostatic")), qPrintable(sel.text));
        QVERIFY(!sel.rects.isEmpty());
        for (const QRectF &r : sel.rects) {
            QVERIFY(r.x() >= 0.0 && r.y() >= 0.0 && r.right() <= 1.0001 && r.bottom() <= 1.0001);
            QVERIFY(r.width() >= 0.0 && r.height() > 0.0);
        }
        const PdfTextSelection word = store.wordAt(rev, 0, QPointF(0.16, 0.085));
        QCOMPARE(word.text.trimmed(), QStringLiteral("Aerostatic"));
        QVERIFY(!word.rects.isEmpty());
        // A click outside the text area returns no selection rather than crashing.
        const PdfTextSelection outside = store.selectionBetween(
            rev, 0, QPointF(0.9, 0.95), QPointF(0.95, 0.95));
        QVERIFY(outside.text.trimmed().isEmpty());
    }

    void pdfSelectionWordsAndLines() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("words.pdf");
        QVERIFY(writePdfStream(pdfPath,
            "BT /F1 14 Tf 72 720 Td (Hello, world! foo-bar don't stop.) Tj ET\n"
            "BT /F1 14 Tf 72 690 Td (Second proportional line here) Tj ET\n"
            "BT /F1 12 Tf 72 650 Td (Left column alpha) Tj ET\n"
            "BT /F1 12 Tf 330 650 Td (Right column beta) Tj ET\n"));

        PdfStore store;
        const int rev = store.bumpRevision();
        const PdfDocumentMeta meta = store.loadDocument(rev, pdfPath);
        QVERIFY2(meta.error.isEmpty(), qPrintable(meta.error));

        // Multi-line point-based selection must keep both lines in reading order.
        const PdfTextSelection multi = store.selectionBetween(
            rev, 0, QPointF(0.105, 0.085), QPointF(0.62, 0.124));
        QVERIFY2(multi.text.contains(QStringLiteral("Hello")), qPrintable(multi.text));
        QVERIFY2(multi.text.contains(QStringLiteral("world")), qPrintable(multi.text));
        QVERIFY2(multi.text.contains(QStringLiteral("Second")), qPrintable(multi.text));
        QVERIFY(multi.rects.size() >= 2);

        // A point-based selection inside the right column must not pull in the
        // left column on the same baseline.
        const PdfTextSelection rightCol = store.selectionBetween(
            rev, 0, QPointF(0.55, 0.176), QPointF(0.66, 0.176));
        QVERIFY2(rightCol.text.contains(QStringLiteral("Right")), qPrintable(rightCol.text));
        QVERIFY2(!rightCol.text.contains(QStringLiteral("Left")), qPrintable(rightCol.text));

        // Scan the first line to verify word boundaries, including hyphen/apostrophe
        // and punctuation trimming, through PDFium's real glyph hit testing.
        QSet<QString> words;
        for (int i = 0; i < 60; ++i) {
            const double x = 0.105 + i * 0.01;
            const PdfTextSelection w = store.wordAt(rev, 0, QPointF(x, 0.085));
            const QString t = w.text.trimmed();
            if (!t.isEmpty())
                words.insert(t);
        }
        QVERIFY2(words.contains(QStringLiteral("Hello")), qPrintable(words.values().join("|")));
        QVERIFY2(words.contains(QStringLiteral("world")), qPrintable(words.values().join("|")));
        QVERIFY2(words.contains(QStringLiteral("foo-bar")), qPrintable(words.values().join("|")));
        QVERIFY2(words.contains(QStringLiteral("don't")) || words.contains(QStringLiteral("don\u2019t")),
                 qPrintable(words.values().join("|")));
        QVERIFY2(words.contains(QStringLiteral("stop")), qPrintable(words.values().join("|")));

        // Pure word segmentation rules (used by double-click and exact hit refinement).
        const QString line = QStringLiteral("Hello, world! foo-bar don't stop.");
        QCOMPARE(PdfStore::wordRangeInText(line, 8), qMakePair(7, 11)); // world
        QCOMPARE(PdfStore::wordRangeInText(line, 19), qMakePair(14, 20)); // foo-bar
        QCOMPARE(PdfStore::wordRangeInText(line, 25), qMakePair(22, 26)); // don't
        QCOMPARE(PdfStore::wordRangeInText(line, 5), qMakePair(5, 5)); // comma alone
        const QString cjk = QStringLiteral("这是一个测试，hello");
        QCOMPARE(PdfStore::wordRangeInText(cjk, 2), qMakePair(2, 2)); // CJK single char
        QCOMPARE(PdfStore::wordRangeInText(cjk, 6), qMakePair(6, 6)); // full-width comma alone
        QCOMPARE(PdfStore::wordRangeInText(cjk, 8), qMakePair(7, 11)); // latin word
        const QString mixed1 = QStringLiteral("中hello");
        QCOMPARE(PdfStore::wordRangeInText(mixed1, 1), qMakePair(1, 5));
        QCOMPARE(PdfStore::wordRangeInText(mixed1, 0), qMakePair(0, 0));
        const QString mixed2 = QStringLiteral("hello中");
        QCOMPARE(PdfStore::wordRangeInText(mixed2, 0), qMakePair(0, 4));
        QCOMPARE(PdfStore::wordRangeInText(mixed2, 4), qMakePair(0, 4));
        const QString punct = QStringLiteral("...");
        QCOMPARE(PdfStore::wordRangeInText(punct, 1), qMakePair(1, 1));
        QVERIFY(containsCjk(QStringLiteral("かな")));
        QVERIFY(containsCjk(QStringLiteral("한")));
        QVERIFY(!containsCjk(QStringLiteral("hello")));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf"), 3));
        QVERIFY(writeMinimalPdf(dir.filePath("supp.pdf"), 2));
        const QString dbPath = dir.filePath("test.sqlite");
        const QString pinsPath = dir.filePath("pins.json");
        const QString journalsPath = dir.filePath("journals.json");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        auto pdfStore = std::make_shared<PdfStore>();
        Backend backend(pdfStore, dbPath, pinsPath, journalsPath);

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("pdf"), new PdfImageProvider(pdfStore));
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QTRY_COMPARE(backend.totalCount(), 3);
        QCOMPARE(backend.currentPaperIndex(), 0);
        QTRY_COMPARE(backend.pdfPageCount(), 3);

        // Agent-friendly copy includes the absolute file path, page number, and selected text.
        QGuiApplication::clipboard()->clear();
        backend.copyPdfSelection(QStringLiteral("Aerostatic Bearing Test Page 1"), 0);
        const QString clip = QGuiApplication::clipboard()->text();
        QVERIFY2(clip.contains(QStringLiteral("File: ") + dir.filePath("sample.pdf")), qPrintable(clip));
        QVERIFY2(clip.contains(QStringLiteral("Page: 1")), qPrintable(clip));
        QVERIFY2(clip.contains(QStringLiteral("Aerostatic Bearing Test Page 1")), qPrintable(clip));

        // Single-page mode: test mouse wheel flipping, Ctrl+wheel zoom, and keyboard flipping.
        auto *singleView = window->findChild<QQuickItem *>("singlePdfView");
        auto *pdfView = window->findChild<QQuickItem *>("pdfView");
        QVERIFY(singleView && pdfView);
        QQuickItem *pdfPane = window->findChild<QQuickItem *>("pdfPane");
        QVERIFY(pdfPane);

        QTest::keyClick(window, 'v');
        QTRY_VERIFY(singleView->isVisible());
        QCOMPARE(pdfPane->property("currentPage").toInt(), 0);

        // Drag-select text on the page, then Ctrl+C copies with path + page header.
        auto *singleSheet = window->findChild<QQuickItem *>("singlePdfSheet");
        QVERIFY(singleSheet);
        QTRY_VERIFY(singleSheet->width() > 0 && singleSheet->height() > 0);
        const QPoint p0 = singleSheet->mapToScene(QPointF(singleSheet->width() * 0.12,
                                                         singleSheet->height() * 0.085)).toPoint();
        const QPoint p1 = singleSheet->mapToScene(QPointF(singleSheet->width() * 0.45,
                                                         singleSheet->height() * 0.085)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, p0);
        QTest::mouseMove(window, p1);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, p1);
        QTRY_VERIFY(pdfPane->property("hasSelection").toBool());
        QVERIFY2(pdfPane->property("selectionText").toString().contains(QStringLiteral("Aerostatic")),
                 qPrintable(pdfPane->property("selectionText").toString()));
        QGuiApplication::clipboard()->clear();
        QTest::keyClick(window, 'C', Qt::ControlModifier);
        QTRY_VERIFY(QGuiApplication::clipboard()->text().contains(
            QStringLiteral("File: ") + dir.filePath("sample.pdf")));
        QVERIFY2(QGuiApplication::clipboard()->text().contains(QStringLiteral("Page: 1")),
                 qPrintable(QGuiApplication::clipboard()->text()));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!pdfPane->property("hasSelection").toBool());

        // Double-click selects one word (not punctuation or the whole line).
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, p0);
        QTRY_VERIFY(pdfPane->property("hasSelection").toBool());
        QCOMPARE(pdfPane->property("selectionText").toString().trimmed(), QStringLiteral("Aerostatic"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!pdfPane->property("hasSelection").toBool());

        auto sendWheel = [&](QQuickItem *target, int angleY, Qt::KeyboardModifiers mods = Qt::NoModifier,
                             int pixelY = 0) {
            const QPointF center = target->mapToScene(QPointF(target->width() / 2.0, target->height() / 2.0));
            QWheelEvent ev(center, window->mapToGlobal(center.toPoint()), QPoint(0, pixelY),
                           QPoint(0, angleY), Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(window, &ev);
        };

        sendWheel(singleView, -120);
        QCOMPARE(pdfPane->property("currentPage").toInt(), 1);
        // Even a smaller discrete mouse notch (e.g. scaled by Wayland scroll_factor) flips cleanly.
        sendWheel(singleView, -60);
        QCOMPARE(pdfPane->property("currentPage").toInt(), 2);
        sendWheel(singleView, 60);
        QCOMPARE(pdfPane->property("currentPage").toInt(), 1);

        // Pixel-only touchpad event flips pages in single-page mode after a smooth
        // accumulation threshold, then respects the flip cooldown.
        sendWheel(singleView, 0, Qt::NoModifier, 30);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 0);
        QTest::qWait(140);
        sendWheel(singleView, 0, Qt::NoModifier, -30);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 1);

        // Ctrl+wheel zooms in and out.
        const double zoomBefore = pdfPane->property("zoom").toDouble();
        sendWheel(singleView, 120, Qt::ControlModifier);
        QVERIFY(pdfPane->property("zoom").toDouble() > zoomBefore);
        sendWheel(singleView, -120, Qt::ControlModifier);
        QVERIFY(qAbs(pdfPane->property("zoom").toDouble() - zoomBefore) < 0.05);

        // Return to continuous mode and page 0.
        QTest::keyClick(window, 'v');
        QTRY_VERIFY(pdfView->isVisible());

        // Continuous view must scroll a full notch even when Wayland reports a tiny pixelDelta too.
        QTest::qWait(120);
        const qreal beforeWheelY = pdfView->property("contentY").toReal();
        sendWheel(pdfView, -120, Qt::NoModifier, 1);
        QTRY_VERIFY(pdfView->property("contentY").toReal() > beforeWheelY + 100);
        sendWheel(pdfView, 120, Qt::NoModifier, 1);
        QTRY_VERIFY(qAbs(pdfView->property("contentY").toReal() - beforeWheelY) < 5);

        // Pixel-only touchpad scrolling stays smooth but still moves a meaningful amount.
        sendWheel(pdfView, 0, Qt::NoModifier, -30);
        QTRY_VERIFY(pdfView->property("contentY").toReal() > beforeWheelY + 30);
        sendWheel(pdfView, 0, Qt::NoModifier, 30);
        QTRY_VERIFY(qAbs(pdfView->property("contentY").toReal() - beforeWheelY) < 6);

        // Small angle-only events (high-precision wheel) scroll proportionally rather
        // than being rounded to a whole notch or ignored.
        sendWheel(pdfView, -20);
        QTRY_VERIFY(pdfView->property("contentY").toReal() > beforeWheelY + 15);
        sendWheel(pdfView, 20);
        QTRY_VERIFY(qAbs(pdfView->property("contentY").toReal() - beforeWheelY) < 6);

        // Fullscreen-like wide window: side whitespace exists around the PDF page, so
        // changing the PDF pane width (toggling TreePane '[' or OutlinePane 't') must NOT
        // scale the page or trigger a new renderWidth.
        window->resize(1920, 1080);
        QTest::qWait(220);
        QTRY_VERIFY(pdfView->width() > 1100);
        const int contPageWidthBefore = pdfView->property("pageWidth").toInt();
        const int contRenderWidthBefore = pdfView->property("renderWidth").toInt();
        const qreal pdfDpr = pdfPane->property("dpr").toReal();
        QVERIFY(contPageWidthBefore > 0 && contPageWidthBefore < pdfView->width() - 100);
        // Rendered bitmap width must match exact physical pixel width (1:1) to avoid bilinear text blur.
        QCOMPARE(contRenderWidthBefore, qMax(200, qRound(contPageWidthBefore * pdfDpr)));
        QTest::keyClick(window, '[');
        QTRY_VERIFY(!window->property("showTree").toBool());
        QTest::qWait(220);
        QCOMPARE(pdfView->property("pageWidth").toInt(), contPageWidthBefore);
        QCOMPARE(pdfView->property("renderWidth").toInt(), contRenderWidthBefore);
        QTest::keyClick(window, '[');
        QTRY_VERIFY(window->property("showTree").toBool());

        QVERIFY(pdfView->property("pageWidth").toInt() > 0);
        // Symmetric horizontal squeeze: when zoomed wider than the viewport, opening OutlinePane
        // shrinks pdfView.width and must keep the PDF horizontally centered (squeezing both sides equally).
        window->resize(1280, 800);
        QTest::qWait(220);
        QMetaObject::invokeMethod(pdfPane, "applyZoom", Q_ARG(QVariant, 1.5));
        QTRY_VERIFY(pdfView->property("contentWidth").toReal() > pdfView->width() + 40);
        const qreal centeredBefore = (pdfView->property("contentWidth").toReal() - pdfView->width()) / 2.0;
        QTRY_VERIFY(qAbs(pdfView->property("contentX").toReal() - centeredBefore) <= 2.0);
        QTest::keyClick(window, 't');
        QTRY_VERIFY(window->property("showOutline").toBool());
        QTest::qWait(150);
        const qreal centeredWithOutline = (pdfView->property("contentWidth").toReal() - pdfView->width()) / 2.0;
        QVERIFY(centeredWithOutline > centeredBefore + 40.0);
        QTRY_VERIFY(qAbs(pdfView->property("contentX").toReal() - centeredWithOutline) <= 2.0);
        QTest::keyClick(window, 't');
        QTRY_VERIFY(!window->property("showOutline").toBool());
        QTest::qWait(150);
        QTRY_VERIFY(qAbs(pdfView->property("contentX").toReal() - centeredBefore) <= 2.0);
        QMetaObject::invokeMethod(pdfPane, "resetZoom");
        QTest::qWait(120);

        // In-PDF search: re-selecting the same paper must not desync or close the search bar;
        // first Escape blurs the input while keeping highlights for n / Shift+N, second Escape closes it.
        QMetaObject::invokeMethod(pdfPane, "openPdfSearch");
        QVERIFY(pdfPane->property("pdfSearchOpen").toBool());
        backend.searchPdf(QStringLiteral("aerostatic"));
        QTRY_COMPARE(backend.pdfSearchCount(), 3);
        QCOMPARE(backend.pdfSearchCurrent(), 0);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 0);
        backend.selectPaper(backend.currentPaperIndex());
        QVERIFY(pdfPane->property("pdfSearchOpen").toBool());
        QCOMPARE(backend.pdfSearchCount(), 3);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(pdfPane->property("pdfSearchOpen").toBool());
        QVERIFY(!pdfPane->property("inputFocused").toBool());
        QTest::keyClick(window, 'n');
        QCOMPARE(backend.pdfSearchCurrent(), 1);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 1);
        QTest::keyClick(window, 'N', Qt::ShiftModifier);
        QCOMPARE(backend.pdfSearchCurrent(), 0);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!pdfPane->property("pdfSearchOpen").toBool());
        QCOMPARE(backend.pdfSearchCount(), 0);

        // Switching to another PDF of the SAME paper must close & clear the in-PDF search bar,
        // and maintain independent per-file reading state.
        auto *pdfSearchInput = window->findChild<QQuickItem *>("pdfSearchInput");
        QVERIFY(pdfSearchInput);
        QMetaObject::invokeMethod(pdfPane, "openPdfSearch");
        pdfSearchInput->setProperty("text", QStringLiteral("aerostatic"));
        backend.searchPdf(QStringLiteral("aerostatic"));
        QTRY_COMPARE(backend.pdfSearchCount(), 3);
        QVERIFY(pdfPane->property("pdfSearchOpen").toBool());
        QMetaObject::invokeMethod(pdfPane, "goToPage", Q_ARG(QVariant, 2), Q_ARG(QVariant, false));
        QCOMPARE(pdfPane->property("currentPage").toInt(), 2);
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QTRY_COMPARE(backend.pdfPageCount(), 2);
        QVERIFY(!pdfPane->property("pdfSearchOpen").toBool());
        QCOMPARE(pdfSearchInput->property("text").toString(), QString());
        QCOMPARE(backend.pdfSearchCount(), 0);
        QCOMPARE(pdfPane->property("currentPage").toInt(), 0);
        QMetaObject::invokeMethod(pdfPane, "goToPage", Q_ARG(QVariant, 1), Q_ARG(QVariant, false));
        QCOMPARE(pdfPane->property("currentPage").toInt(), 1);
        QVERIFY(backend.selectPaperFile(dir.filePath("sample.pdf")));
        QTRY_COMPARE(backend.pdfPageCount(), 3);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 2);
        QVERIFY(backend.selectPaperFile(dir.filePath("supp.pdf")));
        QTRY_COMPARE(backend.pdfPageCount(), 2);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 1);
        QVERIFY(backend.selectPaperFile(dir.filePath("sample.pdf")));
        QTRY_COMPARE(backend.pdfPageCount(), 3);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 2);

        // Reading state restores page when switching away and back to the same paper.
        backend.selectPaper(1);
        QTRY_COMPARE(backend.pdfPageCount(), 3);
        backend.selectPaper(0);
        QTRY_COMPARE(backend.pdfPageCount(), 3);
        QTRY_COMPARE(pdfPane->property("currentPage").toInt(), 2);

        // Return focus to paper list pane: Down moves selection; 'p' pins current paper; 't' opens outline; ']' hides & restores right group remembering outline.
        QTest::keyClick(window, 'h');
        QCOMPARE(window->property("activePane").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.currentPaperIndex(), 1);
        QTest::keyClick(window, 'p');
        QVERIFY(backend.currentPaper().value("pinned").toBool());

        // Verify Pane 1 and Pane 3 toggle buttons keep identical screen coordinates when toggled.
        auto *collapseTreeBtn = window->findChild<QQuickItem *>("collapseTreeButton");
        auto *expandTreeBtn = window->findChild<QQuickItem *>("expandTreeButton");
        auto *collapseOutlineBtn = window->findChild<QQuickItem *>("collapseOutlineButton");
        auto *expandOutlineBtn = window->findChild<QQuickItem *>("expandOutlineButton");
        QVERIFY(collapseTreeBtn && expandTreeBtn && collapseOutlineBtn && expandOutlineBtn);

        QTRY_VERIFY(collapseTreeBtn->width() > 0 && expandOutlineBtn->width() > 0);
        const QPointF treePosShown = collapseTreeBtn->mapToScene(QPointF(0, 0));
        const QPointF outlinePosHidden = expandOutlineBtn->mapToScene(QPointF(0, 0));

        QVERIFY(!window->property("showOutline").toBool());
        QTest::keyClick(window, 't');
        QVERIFY(window->property("showOutline").toBool());
        QTRY_VERIFY(collapseOutlineBtn->isVisible() && collapseOutlineBtn->width() > 0);
        const QPointF outlinePosShown = collapseOutlineBtn->mapToScene(QPointF(0, 0));
        QCOMPARE(qRound(outlinePosShown.x()), qRound(outlinePosHidden.x()));
        QCOMPARE(qRound(outlinePosShown.y()), qRound(outlinePosHidden.y()));

        QTest::keyClick(window, ']');
        QVERIFY(!window->property("showPreview").toBool());
        QVERIFY(window->property("showOutline").toBool());
        QTest::keyClick(window, ']');
        QVERIFY(window->property("showPreview").toBool());
        QVERIFY(window->property("showOutline").toBool());

        // '[' hides and restores left tree pane, keeping the toggle button stationary.
        QTest::keyClick(window, '[');
        QVERIFY(!window->property("showTree").toBool());
        QTRY_VERIFY(expandTreeBtn->isVisible() && expandTreeBtn->width() > 0);
        QTRY_COMPARE(qRound(expandTreeBtn->mapToScene(QPointF(0, 0)).x()), qRound(treePosShown.x()));
        QTRY_COMPARE(qRound(expandTreeBtn->mapToScene(QPointF(0, 0)).y()), qRound(treePosShown.y()));
        QTest::keyClick(window, '[');
        QVERIFY(window->property("showTree").toBool());

        // 'S' toggles includeSubfolders.
        QVERIFY(backend.includeSubfolders());
        QTest::keyClick(window, 's');
        QVERIFY(!backend.includeSubfolders());

        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmapisTests)
#include "omapis_tests.moc"
