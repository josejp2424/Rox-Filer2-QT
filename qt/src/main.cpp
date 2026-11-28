#include "mainwindow.h"
#include "desktopshell.h"
#include "imagevolumes.h"
#include "imagemounter.h"
#include "filedrop.h"
#include "themebridge.h"
#include "rootpalette.h"
#include "roxcli.h"
#include "roxcontroller.h"
#include "roxipc.h"
#include "roxlog.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QLockFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QProcess>
#include <QStringList>
#include <QSettings>
#include <QStyle>
#include <QStandardPaths>
#include <QTranslator>
#include <QUrl>
#include <cstdio>
#include <memory>
#include <pwd.h>
#include <unistd.h>

namespace {
// ---- GTK3 theme of the *calling user* (used only by --theme-snapshot) -------
// roxfiler-qt-root runs the snapshot as the unprivileged caller. Reading the
// caller's GTK3 settings there lets the root window follow the user's GTK3
// theme instead of root's. Only validated names and literal colours are
// forwarded; nothing from the caller's home is loaded by the privileged process.
struct Gtk3Settings {
    QString icon;
    QString font;
};

bool gtk3PlatformThemeInstalled()
{
    QStringList roots{QLibraryInfo::path(QLibraryInfo::PluginsPath)};
    roots += QString::fromLocal8Bit(qgetenv("QT_PLUGIN_PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &root : std::as_const(roots)) {
        if (QFileInfo::exists(root + QStringLiteral("/platformthemes/libqgtk3.so"))) return true;
    }
    return false;
}

Gtk3Settings readGtk3Settings()
{
    Gtk3Settings result;
    // User configuration first, then XDG_CONFIG_DIRS, as GTK itself does.
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation)) {
        const QSettings ini(dir + QStringLiteral("/gtk-3.0/settings.ini"), QSettings::IniFormat);
        if (result.icon.isEmpty())
            result.icon = ini.value(QStringLiteral("Settings/gtk-icon-theme-name")).toString().trimmed();
        if (result.font.isEmpty())
            result.font = ini.value(QStringLiteral("Settings/gtk-font-name")).toString().trimmed();
    }
    return result;
}

// An icon theme can only be used by the privileged process when it is
// installed system-wide; one that lives only in the caller's home is skipped.
bool iconThemeInstalledSystemWide(const QString &name)
{
    if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9_.+-]{1,96}$")).match(name).hasMatch()) return false;
    QStringList dirs{QStringLiteral("/usr/share/icons"), QStringLiteral("/usr/local/share/icons"),
                     QStringLiteral("/opt/essora/sonicde/share/icons")};
    for (const QString &data : QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts))
        dirs << data + QStringLiteral("/icons");
    for (const QString &dir : std::as_const(dirs)) {
        if (QFileInfo::exists(dir + QLatin1Char('/') + name + QStringLiteral("/index.theme"))) return true;
    }
    return false;
}

// "DejaVu Sans Bold 10" (Pango) -> QFont. Returns false for anything odd.
bool fontFromPango(const QString &description, QFont *font)
{
    QStringList words = description.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.size() < 2) return false;
    bool ok = false;
    const double size = words.takeLast().toDouble(&ok);
    if (!ok || size < 4.0 || size > 72.0) return false;
    static const QStringList styles{QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("oblique"),
                                    QStringLiteral("light"), QStringLiteral("regular"), QStringLiteral("normal")};
    bool bold = false;
    bool italic = false;
    while (!words.isEmpty() && styles.contains(words.last().toLower())) {
        const QString style = words.takeLast().toLower();
        bold = bold || style == QStringLiteral("bold");
        italic = italic || style == QStringLiteral("italic") || style == QStringLiteral("oblique");
    }
    const QString family = words.join(QLatin1Char(' '));
    if (family.isEmpty() ||
        !QRegularExpression(QStringLiteral("^[A-Za-z0-9 _.+-]{1,96}$")).match(family).hasMatch()) return false;
    font->setFamily(family);
    font->setPointSizeF(size);
    font->setBold(bold);
    font->setItalic(italic);
    return true;
}
void printFaults(const QList<RoxCli::SoapResult> &results)
{
    for (const RoxCli::SoapResult &r : results) {
        if (r.fault)
            fprintf(stderr, "%s\n", qPrintable(r.result));
    }
}

// GTK3 soap_reply(): -R prints the SOAP reply on stdout; otherwise faults go
// to stderr and other results are printed as XML too.
void printReply(const QList<RoxCli::SoapResult> &results, bool rpc)
{
    if (results.isEmpty())
        return;
    bool hasFault = false;
    for (const RoxCli::SoapResult &r : results)
        hasFault = hasFault || r.fault;
    if (!rpc && hasFault) {
        printFaults(results);
        return;
    }
    const QByteArray xml = RoxCli::soapReply(results);
    fwrite(xml.constData(), 1, size_t(xml.size()), stdout);
    fflush(stdout);
}

QList<RoxCli::SoapResult> resultsFromJson(const QByteArray &reply)
{
    QList<RoxCli::SoapResult> out;
    const QJsonArray array = QJsonDocument::fromJson(reply).object().value(QStringLiteral("results")).toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        RoxCli::SoapResult r;
        r.method = o.value(QStringLiteral("method")).toString();
        r.result = o.value(QStringLiteral("result")).toString();
        r.fault = o.value(QStringLiteral("fault")).toBool();
        r.faultCode = o.value(QStringLiteral("faultCode")).toString();
        out << r;
    }
    return out;
}

QByteArray requestPayload(const QList<RoxRequest> &requests)
{
    QJsonArray array;
    for (const RoxRequest &r : requests)
        array.append(QJsonObject::fromVariantMap(r.toVariant()));
    return QJsonDocument(QJsonObject{{QStringLiteral("v"), 1}, {QStringLiteral("requests"), array}})
        .toJson(QJsonDocument::Compact);
}

QString desktopToolName(RoxCli::DesktopTool tool)
{
    switch (tool) {
    case RoxCli::DesktopTool::Wallpaper: return QStringLiteral("wallpaper");
    case RoxCli::DesktopTool::Apps: return QStringLiteral("apps");
    case RoxCli::DesktopTool::Refresh: return QStringLiteral("refresh");
    case RoxCli::DesktopTool::Preferences: return QStringLiteral("preferences");
    case RoxCli::DesktopTool::DriveIconLayout: return QStringLiteral("drive-icon-layout");
    case RoxCli::DesktopTool::None: break;
    }
    return QString();
}

bool sendDesktopTool(const QString &tool)
{
    QByteArray reply;
    const QByteArray payload = QJsonDocument(QJsonObject{{QStringLiteral("v"), 1},
                                                         {QStringLiteral("tool"), tool}})
                                   .toJson(QJsonDocument::Compact);
    if (!RoxIpc::send(RoxIpc::desktopServerName(), payload, &reply))
        return false;
    return QJsonDocument::fromJson(reply).object().value(QStringLiteral("ok")).toBool();
}
} // namespace

int main(int argc, char **argv)
{
    // The snapshot is taken as the calling user. Ask for Qt's GTK3 platform
    // theme (when the plugin is installed) so the palette handed to the root
    // window is the user's GTK3 theme, whatever Qt platform theme the session
    // happens to export. Must happen before QApplication is constructed.
    bool snapshotRequested = false;
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--theme-snapshot") == 0) snapshotRequested = true;
    }
    // Every unprivileged run (file manager, desktop, snapshot) follows the
    // user's GTK3 theme through Qt's GTK3 platform theme, so a normal window
    // and the root window opened from it look the same. A privileged process
    // never starts it: it would read root's GTK settings. Set
    // ROX_QT_KEEP_PLATFORMTHEME=1 to keep the session's own platform theme.
    const bool useGtk3Theme = geteuid() != 0 &&
                              qEnvironmentVariableIntValue("ROX_QT_KEEP_PLATFORMTHEME") == 0 &&
                              gtk3PlatformThemeInstalled();
    if (useGtk3Theme) qputenv("QT_QPA_PLATFORMTHEME", "gtk3");
    const bool snapshotUsesGtk3 = snapshotRequested && useGtk3Theme;

    // ---- Command line (GTK3 main.c), handled before any GUI exists --------
    RoxCli::Parsed cli;
    std::unique_ptr<RoxIpc::StartupLock> startupLock;
    if (!snapshotRequested) {
        QStringList rawArgs;
        for (int i = 0; i < argc; ++i)
            rawArgs << QString::fromLocal8Bit(argv[i]);
        cli = RoxCli::parse(RoxCli::stripQtOptions(rawArgs), QDir::currentPath(), [] {
            QFile in;
            return in.open(stdin, QIODevice::ReadOnly) ? in.readAll() : QByteArray();
        });
        for (const QString &notice : std::as_const(cli.notices))
            fprintf(stderr, "Rox-Filer2-QT: %s\n", qPrintable(notice));
        switch (cli.action) {
        case RoxCli::Parsed::Action::Error:
            if (!cli.error.isEmpty())
                fprintf(stderr, "Rox-Filer2-QT: %s\n", qPrintable(cli.error));
            fputs(qPrintable(RoxCli::usageHint()), stdout);
            return 1;
        case RoxCli::Parsed::Action::Help:
            fputs(qPrintable(RoxCli::helpText()), stdout);
            return 0;
        case RoxCli::Parsed::Action::Version:
            fputs(qPrintable(RoxCli::versionText(QStringLiteral(QT_VERSION_STR), QString::fromLatin1(qVersion()))),
                  stdout);
            return 0;
        case RoxCli::Parsed::Action::MimeType:
            printf("%s\n", qPrintable(QMimeDatabase().mimeTypeForFile(cli.mimeTypePath).name()));
            return 0;
        case RoxCli::Parsed::Action::Normal:
            break;
        }
        if (cli.clearLogs) {
            QString error;
            if (!RoxLog::clearDefault(&error)) {
                fprintf(stderr, "Rox-Filer2-QT: %s\n", qPrintable(error));
                return 1;
            }
            if (rawArgs.size() == 2) {
                printf("Rox-Filer2-QT: diagnostic logs removed.\n");
                return 0;
            }
        }
        if (cli.debug || !cli.logFile.isEmpty() || !cli.logLevel.isEmpty()) {
            QString error;
            if (!RoxLog::enable(cli.logFile, cli.logLevel, rawArgs, &error)) {
                fprintf(stderr, "Rox-Filer2-QT: %s\n", qPrintable(error));
                return 1;
            }
        }
        qCDebug(roxCommand) << "parsed desktop=" << cli.desktop << "tool=" << int(cli.desktopTool)
                            << "config=" << cli.configRox << "new_copy=" << cli.newCopy
                            << "rpc=" << cli.rpc << "requests=" << cli.requests.size();

        // Desktop commands go to the running Qt desktop (GTK3 runs them in a
        // new process; the Qt desktop owns its dialogs).
        if (cli.desktopTool != RoxCli::DesktopTool::None) {
            if (sendDesktopTool(desktopToolName(cli.desktopTool)))
                return 0;
            if (cli.desktopTool == RoxCli::DesktopTool::Refresh)
                fprintf(stderr, "No running ROX Desktop instance was found.\n");
            else
                fprintf(stderr, "The Rox-Filer2-QT desktop is not running. Start it with: rox-filer2-qt --desktop\n");
            return 1;
        }
        // A second --desktop refreshes the running desktop and exits.
        if (cli.desktop && sendDesktopTool(QStringLiteral("refresh"))) {
            qCInfo(roxRemote) << "refresh request delivered to existing desktop; exiting";
            return 0;
        }
        // Try to send the request to an already-running filer (GTK3
        // remote_init()); -n always starts a separate filer instance.
        if (!cli.desktop && !cli.configRox && !cli.listImages && !cli.newCopy) {
            startupLock = std::make_unique<RoxIpc::StartupLock>(RoxIpc::filerServerName());
            if (!startupLock->acquire())
                qCWarning(roxRemote) << "startup lock not acquired; continuing";
            QByteArray reply;
            if (RoxIpc::send(RoxIpc::filerServerName(), requestPayload(cli.requests), &reply)) {
                qCInfo(roxRemote) << "request delivered to an existing Rox-Filer2-QT process";
                printReply(resultsFromJson(reply), cli.rpc);
                return 0;
            }
        }
    }

    QApplication app(argc, argv);
    // Executed unprivileged by roxfiler-qt-root to capture the *effective* Qt
    // palette and style, including settings that are not in kdeglobals.
    if (app.arguments().contains(QStringLiteral("--theme-snapshot"))) {
        const QSettings kdeGlobals(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                                       + QStringLiteral("/kdeglobals"), QSettings::IniFormat);
        const Gtk3Settings gtk3 = readGtk3Settings();
        // The user's GTK3 icon theme wins; kdeglobals and the Qt session are
        // only the fallback when GTK3 names a theme root cannot see.
        QString effectiveIcon;
        if (iconThemeInstalledSystemWide(gtk3.icon)) effectiveIcon = gtk3.icon;
        if (effectiveIcon.isEmpty()) effectiveIcon = kdeGlobals.value(QStringLiteral("Icons/Theme")).toString().trimmed();
        if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9_.+-]{1,96}$"))
                 .match(effectiveIcon).hasMatch())
            effectiveIcon = QIcon::themeName();
        if (effectiveIcon.isEmpty() || effectiveIcon == QStringLiteral("hicolor"))
            effectiveIcon = QStringLiteral("hicolor");
        QFont effectiveFont = app.font();
        fontFromPango(gtk3.font, &effectiveFont);  // keeps the Qt font if unparsable
        const QByteArray data = (QStringLiteral("PALETTE=")
            + SonicThemeBridge::encode(app.palette()) + QStringLiteral("\nSTYLE=")
            + (app.style() ? app.style()->objectName() : QString())
            + QStringLiteral("\nICON=") + effectiveIcon
            + QStringLiteral("\nFONT=") + effectiveFont.toString()
            // Tells roxfiler-qt-root the palette came from GTK3, so root must
            // not start its own GTK3 platform theme from root's settings.
            + QStringLiteral("\nPLATFORM=") + (snapshotUsesGtk3 ? QStringLiteral("gtk3") : QString())
            + QLatin1Char('\n')).toUtf8();
        fwrite(data.constData(), 1, size_t(data.size()), stdout);
        return 0;
    }
    // Only roxfiler-qt-root forwards this snapshot from the calling user's Qt
    // session.  A direct root invocation retains the ordinary root settings.
    if (geteuid() == 0) {
        QPalette inherited(app.palette());
        if (SonicThemeBridge::apply(inherited, qEnvironmentVariable("ROX_QT_THEME_PALETTE"))) {
            app.setPalette(inherited);
            // Some native Qt styles paint menus/toolbars using their own
            // platform palettes, ignoring QApplication::setPalette(). Apply
            // ONLY literal user-derived colours on those surfaces; this does
            // not install or load any user-owned theme plugin into root.
            RoxRootPalette::applyChrome(app, inherited);
        }
        const QString inheritedFont = qEnvironmentVariable("ROX_QT_THEME_FONT");
        if (!inheritedFont.isEmpty()) {
            QFont font;
            if (font.fromString(inheritedFont)) app.setFont(font);
        }
    }
    QCoreApplication::setOrganizationName(QStringLiteral("ROX-Filer2"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("roxfiler2-qt"));
    QCoreApplication::setApplicationName(QStringLiteral("rox-filer2-qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral(ROX_QT_VERSION));
    FileDrop::log(QStringLiteral("START ROX-Filer2-QT %1 Qt %2 platform=%3 display='%4' log='%5'")
        .arg(QStringLiteral(ROX_QT_VERSION), QString::fromLatin1(qVersion()),
             QGuiApplication::platformName(), qEnvironmentVariable("DISPLAY"), FileDrop::logPath()));
    const bool isRoot = geteuid() == 0;
    if (isRoot) {
        // The root launcher copies only approved kdeglobals colour/icon
        // preferences into an isolated root-owned XDG_CONFIG_HOME. Keep
        // ROX application settings separate from the caller's account.
        QSettings::setPath(QSettings::NativeFormat, QSettings::SystemScope,
                           QStringLiteral("/var/empty"));
    }
    FileDrop::log(QStringLiteral("THEME style='%1' QT_QPA_PLATFORMTHEME='%2' QT_STYLE_OVERRIDE='%3' "
                                 "XDG_CONFIG_HOME='%4' XDG_CONFIG_DIRS='%5' window=%6 font='%7'")
        .arg(app.style() ? app.style()->objectName() : QString(),
             qEnvironmentVariable("QT_QPA_PLATFORMTHEME"), qEnvironmentVariable("QT_STYLE_OVERRIDE"),
             qEnvironmentVariable("XDG_CONFIG_HOME"), qEnvironmentVariable("XDG_CONFIG_DIRS"),
             app.palette().color(QPalette::Window).name(), app.font().toString()));
    QGuiApplication::setDesktopFileName(isRoot ? QStringLiteral("roxfiler-qt-root")
                                                : QStringLiteral("rox-filer2-qt"));

    // SonicDE uses the Essora icon set and the standard hicolor fallback.
    QStringList iconPaths = QIcon::themeSearchPaths();
    const QStringList preferred = {
        QStringLiteral("/usr/share/icons"),
        QStringLiteral("/usr/local/share/icons"),
        QStringLiteral("/opt/essora/sonicde/share/icons"),
        QDir::homePath() + QStringLiteral("/.icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons")
    };
    for (const QString &path : preferred) {
        if (!iconPaths.contains(path))
            iconPaths.prepend(path);
    }
    QIcon::setThemeSearchPaths(iconPaths);
    // Respect the user's Qt/SonicDE icon theme (including the root launcher's
    // sanitized kdeglobals). Only use Essora's icon theme if none was selected.
    const QSettings kdeGlobals(
        QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
            + QStringLiteral("/kdeglobals"), QSettings::IniFormat);
    const QString configuredIconTheme = kdeGlobals.value(QStringLiteral("Icons/Theme")).toString().trimmed();
    const QRegularExpression safeTheme(QStringLiteral("^[A-Za-z0-9_.+-]{1,96}$"));
    const QString inheritedIconTheme = isRoot ? qEnvironmentVariable("ROX_QT_THEME_ICON") : QString();
    // Same order as the root snapshot: the user's GTK3 icon theme first.
    const QString gtk3IconTheme = isRoot ? QString() : readGtk3Settings().icon;
    if (safeTheme.match(inheritedIconTheme).hasMatch()) {
        QIcon::setThemeName(inheritedIconTheme);
    } else if (safeTheme.match(gtk3IconTheme).hasMatch()) {
        QIcon::setThemeName(gtk3IconTheme);
    } else if (safeTheme.match(configuredIconTheme).hasMatch()) {
        QIcon::setThemeName(configuredIconTheme);
    } else {
        const QString sessionIconTheme = QIcon::themeName();
        if (sessionIconTheme.isEmpty() || sessionIconTheme == QStringLiteral("hicolor"))
            QIcon::setThemeName(QStringLiteral("hicolor"));
    }
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    const QString iconName = isRoot ? QStringLiteral("rox-filer2-qt-root")
                                    : QStringLiteral("rox-filer2-qt");
    const QIcon iconFallback(isRoot ? QStringLiteral(":/rox-qt/rox-filer2-qt-root.png")
                                    : QStringLiteral(":/rox-qt/rox-filer2-qt.png"));
    app.setWindowIcon(QIcon::fromTheme(iconName, iconFallback));

    QTranslator translator;
    const QLocale locale = QLocale::system();
    QString language = locale.name().section(QLatin1Char('_'), 0, 0);
    const QString translationDir = QStringLiteral(ROX_QT_TRANSLATION_DIR);
    if (translator.load(QStringLiteral("rox-filer2-qt_") + locale.name(), translationDir) ||
        translator.load(QStringLiteral("rox-filer2-qt_") + language, translationDir)) {
        app.installTranslator(&translator);
    }

    // Read-only, uses exactly the same detector as the sidebar and desktop.
    // Helps diagnose installations where mount namespaces or source strings
    // differ from the standard loop mount records.
    if (cli.listImages) {
        // What the interface shows: images mounted by ROX (state files).
        const auto managed = ImageMounter::managedMounts();
        fprintf(stdout, "Images mounted by ROX (shown and unmountable): %lld\n",
                static_cast<long long>(managed.size()));
        fprintf(stdout, "State directory: %s\n",
                qPrintable(ImageMounter::detail::stateDirectory()));
        for (const auto &m : managed) {
            const QByteArray line = (m.mountpoint + QStringLiteral(" | ") + m.blockdev +
                QStringLiteral(" | ") + m.image + (m.method == ImageMounter::Method::Root
                    ? QStringLiteral(" | root") : QStringLiteral(" | udisks")) + QLatin1Char('\n')).toUtf8();
            fwrite(line.constData(), 1, size_t(line.size()), stdout);
        }
        // Diagnostic only: every loop/image mount the kernel reports.
        const auto images = ImageVolumes::mounted();
        fprintf(stdout, "Kernel loop/image mounts (diagnostic, not shown): %lld\n",
                static_cast<long long>(images.size()));
        for (const auto &image : images) {
            const QByteArray line = (image.mountPoint + QStringLiteral(" | ") +
                image.device + QStringLiteral(" | ") + image.fsType +
                QStringLiteral(" | ") + image.imagePath +
                (image.protectedMount ? QStringLiteral(" | protected") :
                                        QStringLiteral(" | user-mount")) + QLatin1Char('\n')).toUtf8();
            fwrite(line.constData(), 1, size_t(line.size()), stdout);
        }
        return 0;
    }
    if (cli.desktop) {
        // Never infer the desktop mode from XDG_CURRENT_DESKTOP or from a
        // SonicDE binary installed on the system. SonicDE is an explicit user
        // choice. In that mode only the independent partition icons run.
        QSettings modeSettings;
        modeSettings.sync();
        if (modeSettings.value(QStringLiteral("desktop/sonicMode"), false).toBool()) {
            const QString helper = QStandardPaths::findExecutable(QStringLiteral("rox-qt-drives"));
            if (helper.isEmpty() || !QProcess::startDetached(helper, {})) {
                fprintf(stderr, "Cannot start the SonicDE drive-only helper.\n");
                return 1;
            }
            return 0;
        }
        // Support regular Essora sessions and traditional root-run Puppy
        // sessions alike; never request or escalate privileges here.
        const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const QString lockDir = !runtimeDir.isEmpty() && QFileInfo(runtimeDir).isDir()
            ? runtimeDir : QDir::tempPath();
        QLockFile lock(QDir(lockDir).filePath(QStringLiteral("rox-qt-desktop-%1.lock").arg(getuid())));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(100)) {
            fprintf(stderr, "ROX-Filer2-Qt desktop is already running.\n");
            return 0;
        }
        DesktopShell desktop;
        if (!desktop.isSupported()) {
            fprintf(stderr, "ROX Qt desktop needs X11/XLibre and the X11 development library at build time.\n");
            return 1;
        }
        // --desktop-refresh, --desktop-wallpaper... and a second --desktop
        // reach this desktop through its own socket.
        RoxIpc::Server desktopServer([&desktop](const QByteArray &payload) {
            const QJsonObject in = QJsonDocument::fromJson(payload).object();
            const bool ok = in.value(QStringLiteral("v")).toInt() == 1 &&
                            desktop.runTool(in.value(QStringLiteral("tool")).toString());
            qCInfo(roxRemote) << "desktop command" << in.value(QStringLiteral("tool")).toString() << ok;
            return QJsonDocument(QJsonObject{{QStringLiteral("v"), 1}, {QStringLiteral("ok"), ok}})
                .toJson(QJsonDocument::Compact);
        });
        if (!desktopServer.listen(RoxIpc::desktopServerName()))
            qCWarning(roxRemote) << "desktop commands unavailable:" << desktopServer.errorString();
        // DesktopShell is a long-running desktop-layer window. Unlike 1.0.7,
        // it does NOT launch the SonicDE independent rox-qt-drives helper.
        app.setQuitOnLastWindowClosed(true);
        const int result = app.exec();
        // When mode is changed from the running desktop preferences, release
        // the full-desktop lock before handing over to the SonicDE helper.
        lock.unlock();
        modeSettings.sync();
        if (modeSettings.value(QStringLiteral("desktop/sonicMode"), false).toBool()) {
            const QString helper = QStandardPaths::findExecutable(QStringLiteral("rox-qt-drives"));
            if (!helper.isEmpty()) QProcess::startDetached(helper, {});
        }
        return result;
    }
    // --config-rox: the Options window on its own (GTK3 runs it in a new
    // process too). The hidden window never saves its geometry or path.
    if (cli.configRox) {
        MainWindow options;
        options.setPersistState(false);
        options.showOptions();
        return 0;
    }

    // The filer: one process, many windows (GTK3). It quits when its last
    // window closes and nothing started by a request is still pending.
    app.setQuitOnLastWindowClosed(false);
    RoxController *controller = RoxController::instance();
    if (cli.showUser) {
        const struct passwd *pw = getpwuid(geteuid());
        controller->setUserMessage(QCoreApplication::translate("RoxController", "Running as user '%1'")
                                       .arg(pw ? QString::fromLocal8Bit(pw->pw_name)
                                               : QString::number(geteuid())));
    }
    if (!cli.clientId.isEmpty())
        qCInfo(roxCommand) << "client-id" << cli.clientId << "(session management is handled by Qt)";
    RoxIpc::Server server([controller](const QByteArray &payload) { return controller->handleRemote(payload); });
    if (!cli.newCopy) {
        if (server.listen(RoxIpc::filerServerName()))
            controller->setStopServing([&server] { server.close(); });
        else
            qCWarning(roxRemote) << "not accepting requests from other processes:" << server.errorString();
    }
    if (startupLock)
        startupLock->release();

    const RoxController::Reply reply = controller->execute(cli.requests, cli.defaultOpen);
    printReply(reply.results, cli.rpc);
    controller->quitIfIdle();
    if (controller->quitting())
        return 0;
    return app.exec();
}
