#pragma once

/*
 * ROX-Filer2-QT - command line of the GTK3 build (main.c), ported.
 *
 * The parser uses getopt_long() with the same option table as Rox-Filer2
 * 2.14 so abbreviations (--desk), "--opt=VALUE", grouped short options
 * (-nu) and options after file names behave exactly as in the GTK3 filer.
 *
 * A command line becomes a list of requests (the GTK3 SOAP methods: Run,
 * OpenDir, CloseDir, Examine, Show, RunURI, PairWindows, PairRealign,
 * Panel...).  The same list is what is forwarded to an already running
 * filer, executed locally, or read from stdin with -R/--RPC.
 *
 * Only the Modern interface exists in the Qt edition: --modern is accepted
 * and does nothing, --classic is accepted with a notice.
 */

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

struct RoxRequest {
    QString method;     // GTK3 SOAP method name, e.g. "OpenDir"
    QVariantMap args;   // GTK3 argument names, e.g. {"Filename": "/tmp"}

    QVariantMap toVariant() const;
    static RoxRequest fromVariant(const QVariantMap &map);
};

namespace RoxCli {

enum class DesktopTool { None, Wallpaper, Apps, Refresh, Preferences, DriveIconLayout };

struct Parsed {
    enum class Action { Normal, Help, Version, MimeType, Error };
    Action action = Action::Normal;

    QList<RoxRequest> requests;
    bool newCopy = false;        // -n and every option GTK3 runs in a new process
    bool desktop = false;        // --desktop
    DesktopTool desktopTool = DesktopTool::None;
    bool configRox = false;      // --config-rox
    bool showUser = false;       // -u
    bool rpc = false;            // -R
    bool defaultOpen = false;    // no explicit request: OpenDir(current directory)
    bool listImages = false;     // Qt only: --list-images
    QString mimeTypePath;        // -m FILE
    QString clientId;            // -c ID (accepted; session management is Qt's)
    QStringList notices;         // printed on stderr, the command continues
    QString error;               // printed on stderr, exit status 1

    bool debug = false;          // --debug
    bool clearLogs = false;      // --clear-logs
    QString logFile;             // --log-file
    QString logLevel;            // --log-level
};

// `args` includes argv[0]. Relative paths are resolved against `cwd` like
// GTK3 pathdup() (realpath when the path exists). `readStdin` is only called
// for -R/--RPC.
Parsed parse(const QStringList &args, const QString &cwd,
             const std::function<QByteArray()> &readStdin = {});

// Qt's own GUI options (-style, -platform, -session...) must be removed before
// getopt sees them: "-style" would otherwise be "-s tyle" (--show).
QStringList stripQtOptions(const QStringList &args);

QString pathdup(const QString &path, const QString &cwd);

QString helpText();
QString versionText(const QString &qtCompiled, const QString &qtRunning);
QString usageHint();

// GTK3 SOAP envelope (ROX namespace http://rox.sourceforge.net/SOAP/ROX-Filer).
bool parseSoap(const QByteArray &xml, QList<RoxRequest> *out, QString *error);

struct SoapResult {
    QString method;    // e.g. "Version" -> <rox:VersionResponse>
    QString result;
    bool fault = false;
    QString faultCode;
};
QByteArray soapReply(const QList<SoapResult> &results);

} // namespace RoxCli
