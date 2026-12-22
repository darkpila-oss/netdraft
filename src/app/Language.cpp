// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/Language.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

namespace netd {

QList<Language> availableLanguages()
{
    QList<Language> out{{QStringLiteral("en"), QStringLiteral("English")}};
    const QStringList files = QDir(QStringLiteral(":/i18n")).entryList({QStringLiteral("netdraft_*.qm")}, QDir::Files,
                                                                      QDir::Name);
    for (const QString &f : files) {
        const QString code = f.mid(9, f.size() - 9 - 3);
        if (code == QLatin1String("en"))
            continue;
        QString name = QLocale(code).nativeLanguageName();
        if (!name.isEmpty())
            name[0] = name[0].toUpper();
        out.append({code, name.isEmpty() ? code : name});
    }
    return out;
}

QString chosenLanguage()
{
    return QSettings().value(QStringLiteral("ui/language")).toString();
}

void setChosenLanguage(const QString &code)
{
    QSettings().setValue(QStringLiteral("ui/language"), code);
}

QString currentLanguage()
{
    const QList<Language> langs = availableLanguages();
    auto has = [&langs](const QString &c) {
        for (const Language &l : langs)
            if (l.code == c)
                return true;
        return false;
    };
    const QString chosen = chosenLanguage();
    if (!chosen.isEmpty() && has(chosen))
        return chosen;
    for (const QString &ui : QLocale::system().uiLanguages()) {
        const QString c = ui.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
        if (has(c))
            return c;
    }
    return QStringLiteral("en");
}

void installTranslators(QCoreApplication *app)
{
    const QString lang = currentLanguage();
    for (const QString &name : {QStringLiteral("qtbase_"), QStringLiteral("netdraft_")}) {
        auto *t = new QTranslator(app);
        if (t->load(QStringLiteral(":/i18n/") + name + lang + QStringLiteral(".qm")))
            app->installTranslator(t);
        else
            delete t;
    }
}

} // namespace netd
