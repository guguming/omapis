#pragma once

#include <QHash>
#include <QString>

// Resolves clean journal abbreviations by checking a user override dictionary
// (~/.config/omapis/journals.json) first, then falling back to lightweight
// ISO 4 word-stem rules so titles stay compact without bundling a huge table.
class JournalAbbreviator {
public:
    static QString defaultConfigPath();

    void loadOverrides(const QString &jsonPath = {});

    // Returns the concise display venue:
    //   1. Exact / case-insensitive hit in overrides for journal or journalAbbreviation
    //   2. ISO 4 abbreviation of journalAbbreviation / journal
    //   3. Otherwise university / fallbackVenue untouched
    QString formatVenue(const QString &journal,
                        const QString &journalAbbreviation,
                        const QString &university,
                        const QString &fallbackVenue) const;

    // Rule-based ISO 4 abbreviator exposed for direct unit testing.
    static QString abbreviateIso4(const QString &title);

private:
    QString lookupOverride(const QString &name) const;

    QHash<QString, QString> m_exactOverrides;
    QHash<QString, QString> m_lowerOverrides;
};
