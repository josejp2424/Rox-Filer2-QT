#pragma once

// Qt-first theme policy shared by the filer, desktop, drive helper and snapshot.
// GTK3 platform integration and icon settings are last-resort fallbacks.
#include "essorascrollstyle.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QLibraryInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>
#include <QStringList>
#include <unistd.h>

namespace RoxSessionTheme {
inline bool gtkName(const QString &name)
{
    return name.trimmed().startsWith(QStringLiteral("gtk"), Qt::CaseInsensitive);
}
inline bool safeName(const QString &name)
{
    return QRegularExpression(QStringLiteral("^[A-Za-z0-9_.+-]{1,96}$")).match(name).hasMatch();
}
inline bool usefulIcon(const QString &name)
{
    return safeName(name) && name.compare(QStringLiteral("hicolor"), Qt::CaseInsensitive) != 0;
}
inline bool platformPluginAvailable(const QString &file)
{
    QStringList roots{QLibraryInfo::path(QLibraryInfo::PluginsPath)};
    roots += QString::fromLocal8Bit(qgetenv("QT_PLUGIN_PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &root : roots)
        if (QFileInfo::exists(root + QStringLiteral("/platformthemes/") + file)) return true;
    return false;
}
inline bool qt6ctAvailable()
{
    return platformPluginAvailable(QStringLiteral("libqt6ct.so"));
}
inline bool gtk3Available()
{
    return platformPluginAvailable(QStringLiteral("libqgtk3.so"));
}
inline bool nativeDesktop(const QString &desktop)
{
    const QString d = desktop.toLower();
    return d.contains(QStringLiteral("luvarek")) || d.contains(QStringLiteral("sonic")) ||
           d.contains(QStringLiteral("kde")) || d.contains(QStringLiteral("plasma")) ||
           d.contains(QStringLiteral("lxqt")) || d.contains(QStringLiteral("fluxbox2-qt"));
}
inline bool luvarekSession()
{
    if (geteuid() == 0 && luvarekScrollStyle(qEnvironmentVariable("ROX_QT_THEME_STYLE"))) return true;
    return (qEnvironmentVariable("XDG_CURRENT_DESKTOP") + QLatin1Char(':') +
            qEnvironmentVariable("XDG_SESSION_DESKTOP") + QLatin1Char(':') +
            qEnvironmentVariable("DESKTOP_SESSION")).contains(QStringLiteral("luvarek"), Qt::CaseInsensitive);
}
// Keep the policy independent of the installed plugins for regression tests.
inline QString preferredPlatform(const QString &requested, const QString &desktop,
                                 bool nativeStyle, bool configuredCt, bool gtkAvailable)
{
    if (!requested.isEmpty() && !gtkName(requested)) return requested;
    if (nativeDesktop(desktop)) return {};
    if (nativeStyle) return {};
    if (configuredCt) return QStringLiteral("qt6ct");
    if (gtkAvailable) return QStringLiteral("gtk3");
    return {};
}
inline bool explicitQtStyle(const QString &name)
{
    return safeName(name) && !gtkName(name) && !genericScrollStyle(name);
}
inline void prepareEnvironment()
{
    // LUVAREK and other native Qt desktops resolve their own platform/style.
    // In a lightweight session use configured qt6ct, then optional GTK3.
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP") + QLatin1Char(':') +
                            qEnvironmentVariable("XDG_SESSION_DESKTOP") + QLatin1Char(':') +
                            qEnvironmentVariable("DESKTOP_SESSION");
    const QString platform = qEnvironmentVariable("QT_QPA_PLATFORMTHEME");
    QString style = qEnvironmentVariable("QT_STYLE_OVERRIDE");
    const bool inherited = geteuid() == 0 && !qEnvironmentVariableIsEmpty("ROX_QT_THEME_PALETTE");
    if (gtkName(style) || (inherited && luvarekScrollStyle(qEnvironmentVariable("ROX_QT_THEME_STYLE")) &&
                           !luvarekScrollStyle(style))) {
        qunsetenv("QT_STYLE_OVERRIDE");
        style.clear();
    }
    // An inherited snapshot must not pick root's unrelated qt6ct settings.
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const bool configuredCt = !inherited && qt6ctAvailable() &&
        QFileInfo::exists(config + QStringLiteral("/qt6ct/qt6ct.conf"));
    const QString selected = preferredPlatform(platform, desktop,
        explicitQtStyle(style) || (inherited && explicitQtStyle(qEnvironmentVariable("ROX_QT_THEME_STYLE"))),
        configuredCt, gtk3Available());
    if (selected.isEmpty()) qunsetenv("QT_QPA_PLATFORMTHEME");
    else qputenv("QT_QPA_PLATFORMTHEME", selected.toUtf8());
}
inline void ensureNativeStyle(QApplication &app)
{
    // A LUVAREK external style may not be a factory key. Do not replace it.
    if (!app.style() || !luvarekSession() || luvarekScrollStyle(app.style()->objectName())) return;
    // Prefer the system LUVAREK style if this Qt installation exposes one.
    for (const QString &key : QStyleFactory::keys()) {
        if (luvarekScrollStyle(key)) {
            if (QStyle *style = QStyleFactory::create(key)) { app.setStyle(style); return; }
        }
    }
    // No forced generic style. Qt retains the platform's own style.
}
inline QString configuredQtIcon()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QSettings luvarek(config + QStringLiteral("/luvarek/desktop.conf"), QSettings::IniFormat);
    const QString lv = luvarek.value(QStringLiteral("Appearance/IconTheme")).toString().trimmed();
    if (luvarekSession() && usefulIcon(lv)) return lv;
    const QSettings qt6ct(config + QStringLiteral("/qt6ct/qt6ct.conf"), QSettings::IniFormat);
    const QSettings kde(config + QStringLiteral("/kdeglobals"), QSettings::IniFormat);
    const QString ct = qt6ct.value(QStringLiteral("Appearance/icon_theme")).toString().trimmed();
    const QString kd = kde.value(QStringLiteral("Icons/Theme")).toString().trimmed();
    if (qEnvironmentVariable("QT_QPA_PLATFORMTHEME").startsWith(QStringLiteral("qt6ct")))
        return usefulIcon(ct) ? ct : kd;
    return usefulIcon(kd) ? kd : ct;
}
inline QString gtkFallbackIcon()
{
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation)) {
        const QSettings ini(dir + QStringLiteral("/gtk-3.0/settings.ini"), QSettings::IniFormat);
        const QString name = ini.value(QStringLiteral("Settings/gtk-icon-theme-name")).toString().trimmed();
        if (usefulIcon(name)) return name;
    }
    return {};
}
inline bool systemIconInstalled(const QString &name)
{
    if (!safeName(name)) return false;
    QStringList dirs{QStringLiteral("/usr/share/icons"), QStringLiteral("/usr/local/share/icons"),
                     QStringLiteral("/opt/essora/sonicde/share/icons")};
    for (const QString &dir : QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts))
        dirs << dir + QStringLiteral("/icons");
    for (const QString &dir : dirs)
        if (QFileInfo::exists(dir + QLatin1Char('/') + name + QStringLiteral("/index.theme"))) return true;
    return false;
}
inline void configureIcons()
{
    QStringList paths = QIcon::themeSearchPaths();
    const QStringList extras{QStringLiteral("/usr/share/icons"), QStringLiteral("/usr/local/share/icons"),
        QStringLiteral("/opt/essora/sonicde/share/icons"), QDir::homePath() + QStringLiteral("/.icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons")};
    for (const QString &path : extras)
        if (!paths.contains(path)) paths.append(path);
    auto fallback = QIcon::fallbackSearchPaths();
    QStringList roots = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    roots << QStringLiteral("/usr/local/share") << QStringLiteral("/usr/share")
          << QStringLiteral("/var/lib/flatpak/exports/share")
          << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share");
    for (const QString &root : roots) {
        paths << root + QStringLiteral("/icons");
        fallback << root + QStringLiteral("/pixmaps") << root + QStringLiteral("/icons");
    }
    paths.removeDuplicates(); fallback.removeDuplicates();
    QIcon::setThemeSearchPaths(paths);
    QIcon::setFallbackSearchPaths(fallback);
    const bool root = geteuid() == 0;
    const QString inherited = root ? qEnvironmentVariable("ROX_QT_THEME_ICON") : QString();
    if (usefulIcon(inherited) && systemIconInstalled(inherited)) {
        if (QIcon::themeName() != inherited) QIcon::setThemeName(inherited);
    } else if (!usefulIcon(QIcon::themeName())) {
        const QString qt = configuredQtIcon();
        const QString gtk = root && !qEnvironmentVariableIsEmpty("ROX_QT_THEME_PALETTE") ? QString() : gtkFallbackIcon();
        if (usefulIcon(qt)) QIcon::setThemeName(qt);
        else if (usefulIcon(gtk)) QIcon::setThemeName(gtk);
        // Leave the platform's icon engine alone if no alternative was found.
    }
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));
}
} // namespace RoxSessionTheme
