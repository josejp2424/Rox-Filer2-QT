#include "mainwindow.h"
#include "desktopshell.h"
#include "imagevolumes.h"
#include "imagemounter.h"
#include "filedrop.h"
#include "themebridge.h"
#include "rootpalette.h"
#include "sessiontheme.h"
#include "roxcli.h"
#include "roxcontroller.h"
#include "roxipc.h"
#include "roxlog.h"

#include <QApplication>
#include <QInputDialog>
#include <QLineEdit>
#include <QWidget>
#include <QDir>
#include <QFile>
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
    bool snapshotRequested = false;
    // 1.0.22: SUDO_ASKPASS helper for roxfiler-qt-root when Polkit is not
    // usable (for example Void without polkitd or without an agent).
    // Usage (by sudo, through rox-qt-askpass): rox-filer2-qt --askpass PROMPT
    bool askpassRequested = argc >= 2 && qstrcmp(argv[1], "--askpass") == 0;
    QString askpassPrompt;
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--theme-snapshot") == 0) snapshotRequested = true;
        else if (askpassRequested && i >= 2)
            askpassPrompt += (askpassPrompt.isEmpty() ? QString() : QStringLiteral(" ")) + QString::fromLocal8Bit(argv[i]);
    }
    RoxSessionTheme::prepareEnvironment();

    // ---- Command line (GTK3 main.c), handled before any GUI exists --------
    RoxCli::Parsed cli;
    std::unique_ptr<RoxIpc::StartupLock> startupLock;
    if (!snapshotRequested && !askpassRequested) {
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
    RoxSessionTheme::ensureNativeStyle(app);
    // Apply the privileged snapshot once, before creating any widgets.
    if (geteuid() == 0) RoxRootPalette::apply(app);
    RoxSessionTheme::applyEssoraScrollStyle(app);
    RoxSessionTheme::configureIcons();
    // Same Qt style, palette, icons and font as an ordinary user window.
    if (snapshotRequested) {
        // Resolve widget-level palette adjustments as in a normal filer window.
        if (geteuid() != 0 && app.style() && RoxSessionTheme::luvarekScrollStyle(app.style()->objectName()))
            app.setPalette(app.style()->standardPalette());
        QWidget probe;
        probe.ensurePolished();
        const QByteArray data = (QStringLiteral("PALETTE=")
            + SonicThemeBridge::encode(probe.palette()) + QStringLiteral("\nSTYLE=")
            + (app.style() ? app.style()->objectName() : QString())
            + QStringLiteral("\nICON=") + QIcon::themeName()
            + QStringLiteral("\nFONT=") + app.font().toString()
            + QStringLiteral("\nPLATFORM=") + qEnvironmentVariable("QT_QPA_PLATFORMTHEME")
            + QStringLiteral("\nSCROLLBAR=")
            + RoxSessionTheme::scrollbarPolicyName(app)
            + QLatin1Char('\n')).toUtf8();
        fwrite(data.constData(), 1, size_t(data.size()), stdout);
        return 0;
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

    if (askpassRequested) {
        // Runs as the calling user; the password goes only to sudo's pipe.
        bool accepted = false;
        const QString label = askpassPrompt.trimmed().isEmpty()
            ? QCoreApplication::translate("RoxAskpass", "Password:") : askpassPrompt.trimmed();
        const QString password = QInputDialog::getText(nullptr,
            QCoreApplication::translate("RoxAskpass", "ROX-Filer2-QT (administrator)"),
            label, QLineEdit::Password, QString(), &accepted,
            Qt::Dialog | Qt::WindowStaysOnTopHint);
        if (!accepted) {
            // Tell roxfiler-qt-root it was a cancel, not a failure. Only a
            // file of this user that the launcher created is written.
            const QString status = qEnvironmentVariable("ROX_QT_ASKPASS_STATUS");
            QFile marker(status);
            if (!status.isEmpty() && QFileInfo(status).isFile() && QFileInfo(status).ownerId() == getuid() &&
                marker.open(QIODevice::WriteOnly | QIODevice::Truncate))
                marker.write("cancel");
            return 1;
        }
        const QByteArray bytes = password.toLocal8Bit() + '\n';
        fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        fflush(stdout);
        return 0;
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
