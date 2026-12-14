#include "journals.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace {

bool containsCjk(const QString &text) {
    for (QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF))
            return true;
    }
    return false;
}

const QHash<QString, QString> &iso4WordMap() {
    static const QHash<QString, QString> map{
        {"academy", "Acad."}, {"acoustics", "Acoust."}, {"advances", "Adv."},
        {"aeronautical", "Aeronaut."}, {"aeronautics", "Aeronaut."}, {"aerospace", "Aerosp."},
        {"american", "Am."}, {"analysis", "Anal."}, {"analytical", "Anal."},
        {"annals", "Ann."}, {"annual", "Annu."}, {"applied", "Appl."},
        {"artificial", "Artif."}, {"astronautica", "Astronaut."}, {"astronautics", "Astronaut."},
        {"atmospheric", "Atmos."}, {"automation", "Autom."}, {"british", "Br."},
        {"bulletin", "Bull."}, {"chemical", "Chem."}, {"chemistry", "Chem."},
        {"chinese", "Chin."}, {"coatings", "Coat."}, {"communications", "Commun."},
        {"computational", "Comput."}, {"computer", "Comput."}, {"computers", "Comput."},
        {"computing", "Comput."}, {"conference", "Conf."}, {"design", "Des."},
        {"diagnostics", "Diagn."}, {"digital", "Digit."}, {"dynamics", "Dyn."},
        {"electrical", "Electr."}, {"electronic", "Electron."}, {"electronics", "Electron."},
        {"engineering", "Eng."}, {"environment", "Environ."}, {"environmental", "Environ."},
        {"european", "Eur."}, {"evaluation", "Eval."}, {"experimental", "Exp."},
        {"express", "Express"}, {"geosciences", "Geosci."}, {"industrial", "Ind."},
        {"information", "Inf."}, {"infrared", "Infrared"}, {"institute", "Inst."},
        {"instrument", "Instrum."}, {"instrumentation", "Instrum."}, {"instruments", "Instrum."},
        {"intelligence", "Intell."}, {"international", "Int."}, {"journal", "J."},
        {"laboratory", "Lab."}, {"lasers", "Lasers"}, {"learning", "Learn."},
        {"letters", "Lett."}, {"machine", "Mach."}, {"machines", "Mach."},
        {"manufacturing", "Manuf."}, {"materials", "Mater."}, {"mathematical", "Math."},
        {"mathematics", "Math."}, {"measurement", "Meas."}, {"measurements", "Meas."},
        {"mechanical", "Mech."}, {"mechanics", "Mech."}, {"meeting", "Meet."},
        {"metrology", "Metrol."}, {"microsystems", "Microsyst."}, {"modeling", "Model."},
        {"modelling", "Model."}, {"modern", "Mod."}, {"nanoscience", "Nanosci."},
        {"nanotechnology", "Nanotechnol."}, {"national", "Natl."}, {"natural", "Nat."},
        {"network", "Netw."}, {"networks", "Netw."}, {"neuroscience", "Neurosci."},
        {"numerical", "Numer."}, {"ophthalmology", "Ophthalmol."}, {"optical", "Opt."},
        {"optics", "Opt."}, {"optoelectronics", "Optoelectron."}, {"photogrammetry", "Photogramm."},
        {"photonic", "Photon."}, {"photonics", "Photon."}, {"physical", "Phys."},
        {"physics", "Phys."}, {"precision", "Precis."}, {"proceedings", "Proc."},
        {"process", "Process."}, {"processing", "Process."}, {"production", "Prod."},
        {"progress", "Prog."}, {"quality", "Qual."}, {"recognition", "Recognit."},
        {"reliability", "Reliab."}, {"reports", "Rep."}, {"research", "Res."},
        {"review", "Rev."}, {"reviews", "Rev."}, {"robotics", "Robot."},
        {"royal", "R."}, {"science", "Sci."}, {"sciences", "Sci."},
        {"scientific", "Sci."}, {"semiconductor", "Semicond."}, {"sensing", "Sens."},
        {"sensors", "Sens."}, {"series", "Ser."}, {"society", "Soc."},
        {"standards", "Stand."}, {"structural", "Struct."}, {"structures", "Struct."},
        {"surface", "Surf."}, {"symposium", "Symp."}, {"system", "Syst."},
        {"systems", "Syst."}, {"technical", "Tech."}, {"techniques", "Tech."},
        {"technologies", "Technol."}, {"technology", "Technol."}, {"testing", "Test."},
        {"theoretical", "Theor."}, {"thermal", "Therm."}, {"tillage", "Tillage"},
        {"transactions", "Trans."}, {"transfer", "Transf."}, {"tribology", "Tribol."},
        {"university", "Univ."}, {"vibration", "Vib."}, {"vision", "Vis."}
    };
    return map;
}

const QSet<QString> &stopWords() {
    static const QSet<QString> words{
        "of", "the", "and", "in", "for", "on", "to", "a", "an", "de", "des", "du", "et", "la", "le"
    };
    return words;
}

} // namespace

QString JournalAbbreviator::defaultConfigPath() {
    const QString xdgConfig = qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config");
    return xdgConfig + QStringLiteral("/omapis/journals.json");
}

void JournalAbbreviator::loadOverrides(const QString &jsonPath) {
    m_exactOverrides.clear();
    m_lowerOverrides.clear();

    const QString path = jsonPath.isEmpty() ? defaultConfigPath() : jsonPath;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;

    const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString key = it.key().trimmed();
        const QString val = it.value().toString().trimmed();
        if (!key.isEmpty() && !val.isEmpty()) {
            m_exactOverrides.insert(key, val);
            m_lowerOverrides.insert(key.toLower(), val);
        }
    }
}

QString JournalAbbreviator::lookupOverride(const QString &name) const {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (const auto it = m_exactOverrides.constFind(trimmed); it != m_exactOverrides.constEnd())
        return *it;
    if (const auto it = m_lowerOverrides.constFind(trimmed.toLower()); it != m_lowerOverrides.constEnd())
        return *it;
    return {};
}

QString JournalAbbreviator::abbreviateIso4(const QString &title) {
    QString clean = title.trimmed();
    if (clean.isEmpty())
        return {};

    // Leave pure CJK journal titles untouched.
    if (containsCjk(clean) && !clean.contains('/'))
        return clean;

    // Strip parenthetical country qualifiers such as "(Switzerland)".
    static const QRegularExpression parenRe(QStringLiteral("\\s*\\([^)]*\\)\\s*$"));
    clean.remove(parenRe);
    clean = clean.trimmed();

    // If it is a "Pinyin/English Name" form without an explicit override, take the English half.
    if (clean.contains('/')) {
        const QString right = clean.section('/', 1).trimmed();
        if (!right.isEmpty())
            clean = right;
    }

    // Remove colons/commas used as sub-title separators while keeping hyphens.
    clean.replace(':', ' ');
    clean.replace(',', ' ');
    const QStringList rawWords = clean.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (rawWords.size() <= 1)
        return clean;

    // If the string already contains ISO 4 periods (e.g. "Precis. Eng."), trust it.
    if (clean.contains('.'))
        return clean;

    const auto &map = iso4WordMap();
    const auto &stops = stopWords();

    QStringList out;
    out.reserve(rawWords.size());
    for (int i = 0; i < rawWords.size(); ++i) {
        const QString &w = rawWords[i];
        const QString lower = w.toLower();
        if (i > 0 && stops.contains(lower))
            continue;
        if (const auto it = map.constFind(lower); it != map.constEnd()) {
            out << *it;
        } else if (w.contains('-')) {
            const QStringList parts = w.split('-');
            QStringList mapped;
            for (const QString &p : parts) {
                const auto pit = map.constFind(p.toLower());
                mapped << (pit != map.constEnd() ? *pit : p);
            }
            out << mapped.join('-');
        } else {
            out << w;
        }
    }
    return out.isEmpty() ? clean : out.join(' ');
}

QString JournalAbbreviator::formatVenue(const QString &journal,
                                        const QString &journalAbbreviation,
                                        const QString &university,
                                        const QString &fallbackVenue) const {
    if (const QString hit = lookupOverride(journal); !hit.isEmpty())
        return hit;
    if (const QString hit = lookupOverride(journalAbbreviation); !hit.isEmpty())
        return hit;

    if (!journalAbbreviation.trimmed().isEmpty()) {
        // Prefer journalAbbreviation if it is already shorter or abbreviated,
        // otherwise apply ISO 4 rules to shorten full names stored in that field.
        return abbreviateIso4(journalAbbreviation);
    }
    if (!journal.trimmed().isEmpty())
        return abbreviateIso4(journal);
    if (!university.trimmed().isEmpty())
        return university.trimmed();
    return fallbackVenue.trimmed();
}
