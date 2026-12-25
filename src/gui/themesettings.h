#pragma once

#include <QSettings>
#include <QStringList>
#include <algorithm>

namespace ScoutThemes {

inline QStringList installedThemeNames(QSettings &settings)
{
    QStringList names = settings.value(QStringLiteral("appearance/themeNames")).toStringList();
    settings.beginGroup(QStringLiteral("appearance/themes"));
    names.append(settings.childGroups());
    settings.endGroup();
    names.append(settings.value(QStringLiteral("appearance/themeName")).toString());
    names.removeAll(QString());
    names.removeAll(QStringLiteral("Default"));
    names.removeDuplicates();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return QString::localeAwareCompare(a, b) < 0; });
    names.prepend(QStringLiteral("Default"));
    return names;
}

inline QString selectionKey(QSettings &settings)
{
    const auto server = settings.value("activeProfile", "Default").toString();
    const auto identity = settings.value("profiles/" + server + "/postingIdentity", server).toString();
    const auto key = "profiles/" + identity + "/profile/themeName";
    const auto assigned = settings.value(key).toString();
    if (!assigned.isEmpty() && installedThemeNames(settings).contains(assigned)) return key;
    return QStringLiteral("appearance/themeName");
}

inline QString current(QSettings &settings)
{
    return settings.value(selectionKey(settings), "Default").toString();
}

}
