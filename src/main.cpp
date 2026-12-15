// omapis — Minimal three-pane Papis literature browser.

#include <QCommandLineParser>
#include <QFont>
#include <QFontInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <memory>

#include "backend.h"
#include "pdfprovider.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // Qt Quick composites grayscale NativeTextRendering masks in sRGB without
    // gamma correction, whereas FreeType's default CFF stem darkening assumes
    // linear blending and double-darkens OTF/CFF glyphs (notably CJK fonts).
    QByteArray ftProps = qgetenv("FREETYPE_PROPERTIES");
    auto appendFtProp = [&ftProps](const QByteArray &key, const QByteArray &setting) {
        if (ftProps.contains(key))
            return;
        if (!ftProps.isEmpty())
            ftProps.append(' ');
        ftProps.append(setting);
    };
    appendFtProp("cff:no-stem-darkening", "cff:no-stem-darkening=1");
    appendFtProp("autofitter:no-stem-darkening", "autofitter:no-stem-darkening=1");
    qputenv("FREETYPE_PROPERTIES", ftProps);

    QGuiApplication app(argc, argv);
    app.setApplicationName("omapis");
    app.setApplicationVersion("0.1.0");

    // Matches the window to omapis.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("omapis");
    app.setWindowIcon(QIcon::fromTheme("omapis", QIcon(":/omapis.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Minimal Papis literature browser"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption dbOption({QStringLiteral("d"), QStringLiteral("db")},
                                QStringLiteral("Path to a Papis SQLite database file."),
                                QStringLiteral("path"));
    parser.addOption(dbOption);
    parser.process(app);

    QQuickStyle::setStyle("Material");
    // Respect fontconfig's configured sans-serif stack (e.g. unified Latin+CJK
    // fonts set in ~/.config/fontconfig/fonts.conf) instead of a Latin-only
    // platform theme font that forces mismatched CJK fallback rendering.
    // Resolve the concrete family name once so all weights (Normal/Medium/
    // DemiBold/Bold) stay within the same family rather than falling back to
    // unrelated system fonts.
    {
        QFont probe(QStringLiteral("sans-serif"));
        probe.setStyleHint(QFont::SansSerif);
        const QString resolved = QFontInfo(probe).family();
        QFont uiFont = app.font();
        if (!resolved.isEmpty() && resolved.compare(QLatin1String("sans-serif"), Qt::CaseInsensitive) != 0)
            uiFont.setFamilies({resolved, QStringLiteral("sans-serif")});
        else
            uiFont.setFamily(QStringLiteral("sans-serif"));
        uiFont.setStyleHint(QFont::SansSerif);
        uiFont.setHintingPreference(QFont::PreferDefaultHinting);
        app.setFont(uiFont);
    }
    // Use native FreeType/HarfBuzz hinted text instead of Qt's distance-field
    // shader, which looks hazy at 1x (96 DPI) and especially on CJK glyphs.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    auto pdfStore = std::make_shared<PdfStore>();
    Backend backend(pdfStore, parser.value(dbOption));

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("pdf"), new PdfImageProvider(pdfStore));
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
