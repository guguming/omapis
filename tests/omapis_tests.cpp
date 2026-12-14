#include <QDir>
#include <QFile>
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
#include <QTemporaryDir>
#include <QtTest>
#include <sqlite3.h>

#include "backend.h"
#include "papisdb.h"
#include "pdfprovider.h"
#include "theme.h"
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

// Writes a minimal, standards-compliant 1-page PDF file for Poppler tests.
bool writeMinimalPdf(const QString &path) {
    const QByteArray pdf =
        "%PDF-1.4\n"
        "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
        "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
        "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R >> endobj\n"
        "4 0 obj << /Length 0 >> stream\nendstream endobj\n"
        "xref\n0 5\n"
        "0000000000 65535 f \n"
        "0000000009 00000 n \n"
        "0000000058 00000 n \n"
        "0000000115 00000 n \n"
        "0000000202 00000 n \n"
        "trailer << /Size 5 /Root 1 0 R >>\n"
        "startxref\n251\n%%EOF\n";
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
        "title": "Rotational Errors of Aerostatic Bearings",
        "author": "Wang, Ping and Kong, Lingbao",
        "author_list": [{"family": "Wang", "given": "Ping"}, {"family": "Kong", "given": "Lingbao"}],
        "year": "2023",
        "journal": "Micromachines Full",
        "journalAbbreviation": "Micromachines",
        "doi": "10.3390/mi14101952",
        "ref": "Wang_2023",
        "collection_paths": ["转台及其误差/主轴回转误差"],
        "files": ["sample.pdf"],
        "tags": ["气浮轴承", "反转法"]
    })");

    const QString doc2 = QStringLiteral(R"({
        "title": "主轴回转误差高精度分离方法研究",
        "author": "张三",
        "year": "2021",
        "university": "清华大学",
        "ref": "Zhang_2021",
        "collection_paths": ["转台及其误差"],
        "abstract": "研究超精密气浮主轴回转误差分离。"
    })");

    const QString doc3 = QStringLiteral(R"({
        "title": "Uncategorized Classic Paper",
        "author": "Donaldson, R. R.",
        "date": "1972-00-00 1972",
        "journal": "CIRP Annals",
        "ref": "Donaldson_1972"
    })");

    const bool ok = insertDoc("id1", paperDir, doc1)
        && insertDoc("id2", paperDir, doc2)
        && insertDoc("id3", paperDir, doc3);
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

    void papisDbLoadsAndBuildsTree() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf")));
        const QString dbPath = dir.filePath("test.sqlite");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        const auto loaded = PapisDb::loadAll(dbPath);
        QVERIFY2(loaded.error.isEmpty(), qPrintable(loaded.error));
        QCOMPARE(loaded.papers.size(), 3);

        // Verify venue priority: journalAbbreviation > journal > university.
        QHash<QString, PaperItem> byId;
        for (const auto &p : loaded.papers)
            byId.insert(p.papisId, p);

        QCOMPARE(byId["id1"].venue, QStringLiteral("Micromachines"));
        QCOMPARE(byId["id1"].shortAuthor, QStringLiteral("Wang et al."));
        QCOMPARE(byId["id1"].pdfPath, dir.filePath("sample.pdf"));
        QCOMPARE(byId["id2"].venue, QStringLiteral("清华大学"));
        QCOMPARE(byId["id3"].year, QStringLiteral("1972"));
        QCOMPARE(byId["id3"].venue, QStringLiteral("CIRP Annals"));

        const auto nodes = PapisDb::buildCollectionTree(loaded.papers);
        // All Papers, Uncategorized, 转台及其误差, 转台及其误差/主轴回转误差.
        QCOMPARE(nodes.size(), 4);
        QCOMPARE(nodes[0].recursiveCount, 3);
        QCOMPARE(nodes[1].path, QString::fromLatin1(PapisDb::UncategorizedPath));
        QCOMPARE(nodes[1].directCount, 1);
        QCOMPARE(nodes[2].path, QStringLiteral("转台及其误差"));
        QCOMPARE(nodes[2].directCount, 1);
        QCOMPARE(nodes[2].recursiveCount, 2);
        QVERIFY(nodes[2].hasChildren);
        QCOMPARE(nodes[3].depth, 1);
        QCOMPARE(nodes[3].directCount, 1);
    }

    void backendFiltersSubfoldersAndSearch() {
        QTemporaryDir dir;
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf")));
        const QString dbPath = dir.filePath("test.sqlite");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Backend backend(nullptr, dbPath);
        QTRY_COMPARE(backend.totalCount(), 3);
        QCOMPARE(backend.visibleCount(), 3);

        // Selecting parent collection with includeSubfolders=true shows both papers.
        backend.selectCollection(QStringLiteral("转台及其误差"));
        QCOMPARE(backend.visibleCount(), 2);

        // Toggling includeSubfolders=false restricts to direct members only.
        backend.setIncludeSubfolders(false);
        QCOMPARE(backend.visibleCount(), 1);
        QCOMPARE(backend.currentPaper().value("university").toString(), QStringLiteral("清华大学"));

        // CJK + venue search across All Papers.
        backend.selectCollection(QString());
        backend.setSearchQuery(QStringLiteral("清华"));
        QCOMPARE(backend.visibleCount(), 1);
        backend.setSearchQuery(QStringLiteral("气浮轴承"));
        QCOMPARE(backend.visibleCount(), 1);
        QCOMPARE(backend.currentPaper().value("ref").toString(), QStringLiteral("Wang_2023"));
    }

    void pdfStoreRendersValidPdf() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("sample.pdf");
        QVERIFY(writeMinimalPdf(pdfPath));

        PdfStore store;
        const int rev = store.bumpRevision();
        const PdfDocumentMeta meta = store.loadDocument(rev, pdfPath);
        QVERIFY2(meta.error.isEmpty(), qPrintable(meta.error));
        QCOMPARE(meta.pageCount, 1);
        QCOMPARE(meta.pageRatios.size(), 1);
        QVERIFY(meta.pageRatios[0] > 1.2 && meta.pageRatios[0] < 1.4);

        const QImage img = store.renderPage(rev, 0, 400);
        QVERIFY(!img.isNull());
        QVERIFY(img.width() >= 390 && img.width() <= 410);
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
        QVERIFY(writeMinimalPdf(dir.filePath("sample.pdf")));
        const QString dbPath = dir.filePath("test.sqlite");
        QVERIFY(createSampleDb(dbPath, dir.path()));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        auto pdfStore = std::make_shared<PdfStore>();
        Backend backend(pdfStore, dbPath);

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
        QTRY_COMPARE(backend.pdfPageCount(), 1);

        // Down moves to the second paper in the list.
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.currentPaperIndex(), 1);

        // 'S' toggles includeSubfolders.
        QVERIFY(backend.includeSubfolders());
        QTest::keyClick(window, 's');
        QVERIFY(!backend.includeSubfolders());

        auto *toggle = item(window->contentItem(), "subfoldersToggle");
        QVERIFY(toggle);

        // '?' opens help, Escape closes it.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmapisTests)
#include "omapis_tests.moc"
