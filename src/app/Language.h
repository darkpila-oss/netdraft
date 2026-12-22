// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QList>
#include <QString>

class QCoreApplication;

namespace netd {

// Interface languages. The texts in the code are English; the others come from
// translations/netdraft_<code>.ts, compiled into the app.
struct Language {
    QString code;     // "en", "it"
    QString name;     // in its own language: "English", "Italiano"
};

QList<Language> availableLanguages();
// The language chosen in View > Language ("" = the system's, if available).
QString chosenLanguage();
void setChosenLanguage(const QString &code);
// The language actually in use: the chosen one, or the system's, or English.
QString currentLanguage();
// Loads NetDraft's translation and Qt's own (standard dialogs) for currentLanguage().
void installTranslators(QCoreApplication *app);

} // namespace netd
