#include "roxcli.h"

#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <getopt.h>
#include <vector>

#ifndef ROX_QT_VERSION
#define ROX_QT_VERSION "unknown"
#endif

namespace {

constexpr auto kSoapEnvNs = "http://www.w3.org/2001/12/soap-envelope";
constexpr auto kSoapEnvNsOld = "http://www.w3.org/2001/06/soap-envelope";
constexpr auto kSoapRpcNs = "http://www.w3.org/2001/12/soap-rpc";
constexpr auto kRoxNs = "http://rox.sourceforge.net/SOAP/ROX-Filer";

enum LongOnly {
    OptDesktop = 1000,
    OptDesktopWallpaper = 1001,
    OptDesktopApps = 1002,
    OptDesktopRefresh = 1003,
    OptPair = 1004,
    OptPairRealign = 1005,
    OptDesktopPreferences = 1006,
    OptConfigRox = 1007,
    OptDesktopDriveIconLayout = 1008,
    OptClassic = 1009,
    OptModern = 1010,
    OptDiagnoseOpenWith = 1100,
    OptDiagnoseTerminal = 1101,
    OptDiagnoseRename = 1102,
    OptDebug = 1200,
    OptLogFile = 1201,
    OptLogLevel = 1202,
    OptClearLogs = 1203,
    // Qt edition only.
    OptListImages = 2000,
    OptThemeSnapshot = 2001
};

// Same table and order as Rox-Filer2 2.14 main.c, plus the two Qt-only
// options that already existed in 1.0.12.
const struct option kLongOpts[] = {
    {"dir", 1, nullptr, 'd'},
    {"top", 1, nullptr, 't'},
    {"bottom", 1, nullptr, 'B'},
    {"border", 1, nullptr, 'b'},
    {"left", 1, nullptr, 'l'},
    {"override", 0, nullptr, 'o'},
    {"right", 1, nullptr, 'r'},
    {"help", 0, nullptr, 'h'},
    {"version", 0, nullptr, 'v'},
    {"user", 0, nullptr, 'u'},
    {"new", 0, nullptr, 'n'},
    {"RPC", 0, nullptr, 'R'},
    {"show", 1, nullptr, 's'},
    {"examine", 1, nullptr, 'x'},
    {"close", 1, nullptr, 'D'},
    {"mime-type", 1, nullptr, 'm'},
    {"client-id", 1, nullptr, 'c'},
    {"url", 1, nullptr, 'U'},
    {"desktop", 0, nullptr, OptDesktop},
    {"desktop-wallpaper", 0, nullptr, OptDesktopWallpaper},
    {"desktop-apps", 0, nullptr, OptDesktopApps},
    {"desktop-refresh", 0, nullptr, OptDesktopRefresh},
    {"pair", 0, nullptr, OptPair},
    {"pair-realign", 0, nullptr, OptPairRealign},
    {"desktop-preferences", 0, nullptr, OptDesktopPreferences},
    {"config-rox", 0, nullptr, OptConfigRox},
    {"desktop-drive-icon-layout", 0, nullptr, OptDesktopDriveIconLayout},
    {"classic", 0, nullptr, OptClassic},
    {"modern", 0, nullptr, OptModern},
    {"debug", 0, nullptr, OptDebug},
    {"log-file", 1, nullptr, OptLogFile},
    {"log-level", 1, nullptr, OptLogLevel},
    {"clear-logs", 0, nullptr, OptClearLogs},
    {"diagnose-open-with", 1, nullptr, OptDiagnoseOpenWith},
    {"diagnose-terminal", 1, nullptr, OptDiagnoseTerminal},
    {"diagnose-rename", 1, nullptr, OptDiagnoseRename},
    {"list-images", 0, nullptr, OptListImages},
    {"theme-snapshot", 0, nullptr, OptThemeSnapshot},
    {nullptr, 0, nullptr, 0},
};
constexpr auto kShortOpts = "c:d:t:b:l:r:B:os:hvnux:m:D:RU:";

RoxRequest request(const QString &method, std::initializer_list<QPair<QString, QString>> args = {})
{
    RoxRequest r;
    r.method = method;
    for (const auto &arg : args)
        r.args.insert(arg.first, arg.second);
    return r;
}

// GTK3: "#define VALUE (*optarg == '=' ? optarg + 1 : optarg)".
QString optValue()
{
    const char *value = optarg ? optarg : "";
    if (*value == '=')
        ++value;
    return QString::fromLocal8Bit(value);
}

} // namespace

QVariantMap RoxRequest::toVariant() const
{
    return {{QStringLiteral("method"), method}, {QStringLiteral("args"), args}};
}

RoxRequest RoxRequest::fromVariant(const QVariantMap &map)
{
    RoxRequest r;
    r.method = map.value(QStringLiteral("method")).toString();
    r.args = map.value(QStringLiteral("args")).toMap();
    return r;
}

namespace RoxCli {

QString pathdup(const QString &path, const QString &cwd)
{
    if (path.isEmpty())
        return path;
    const QString absolute = QDir::isAbsolutePath(path) ? path : QDir(cwd).absoluteFilePath(path);
    // realpath() when it succeeds, like GTK3; otherwise the cleaned absolute
    // path (GTK3 would keep a relative one, which another process cannot use).
    const QString real = QFileInfo(absolute).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(absolute) : real;
}

QStringList stripQtOptions(const QStringList &args)
{
    static const QStringList withValue = {
        QStringLiteral("-platform"), QStringLiteral("-platformpluginpath"),
        QStringLiteral("-platformtheme"), QStringLiteral("-plugin"),
        QStringLiteral("-style"), QStringLiteral("-stylesheet"),
        QStringLiteral("-session"), QStringLiteral("-display"),
        QStringLiteral("-qwindowgeometry"), QStringLiteral("-qwindowtitle"),
        QStringLiteral("-qwindowicon"), QStringLiteral("-qmljsdebugger")};
    static const QStringList alone = {
        QStringLiteral("-reverse"), QStringLiteral("-widgetcount"),
        QStringLiteral("-nograb"), QStringLiteral("-dograb")};
    QStringList out;
    for (int i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (i > 0 && arg == QStringLiteral("--"))
            return out + args.mid(i);
        if (i > 0 && withValue.contains(arg)) {
            ++i;
            continue;
        }
        if (i > 0 && (alone.contains(arg) || arg.startsWith(QStringLiteral("-style=")) ||
                      arg.startsWith(QStringLiteral("-stylesheet="))))
            continue;
        out << arg;
    }
    return out;
}

Parsed parse(const QStringList &args, const QString &cwd, const std::function<QByteArray()> &readStdin)
{
    Parsed p;
    QList<RoxRequest> rpcRequests;
    bool pairMode = false;
    bool pairRealign = false;

    std::vector<QByteArray> storage;
    storage.reserve(size_t(args.size()));
    for (const QString &arg : args)
        storage.push_back(arg.toLocal8Bit());
    std::vector<char *> argv;
    for (QByteArray &arg : storage)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    const int argc = int(args.size());

    optind = 0;   // glibc: full re-initialisation, so parse() can run twice
    opterr = 1;   // getopt prints "unrecognized option" itself, as in GTK3
    for (;;) {
        const int c = getopt_long(argc, argv.data(), kShortOpts, kLongOpts, nullptr);
        if (c == -1)
            break;
        switch (c) {
        case 'n':
            p.newCopy = true;
            break;
        case OptDesktop:
            p.desktop = true;
            p.newCopy = true;
            break;
        case OptDesktopWallpaper:
            p.desktopTool = DesktopTool::Wallpaper;
            p.newCopy = true;
            break;
        case OptDesktopApps:
            p.desktopTool = DesktopTool::Apps;
            p.newCopy = true;
            break;
        case OptDesktopRefresh:
            p.desktopTool = DesktopTool::Refresh;
            p.newCopy = true;
            break;
        case OptDesktopPreferences:
            p.desktopTool = DesktopTool::Preferences;
            p.newCopy = true;
            break;
        case OptDesktopDriveIconLayout:
            p.desktopTool = DesktopTool::DriveIconLayout;
            p.newCopy = true;
            break;
        case OptPair:
            pairMode = true;
            break;
        case OptPairRealign:
            pairRealign = true;
            break;
        case OptConfigRox:
            p.configRox = true;
            p.newCopy = true;
            break;
        case OptClassic:
            p.notices << QStringLiteral("Rox-Filer2-QT only provides the Modern interface; --classic is ignored.");
            break;
        case OptModern:
            break;   // the only interface of the Qt edition
        case OptDebug:
            p.debug = true;
            break;
        case OptLogFile:
            p.logFile = optValue();
            break;
        case OptLogLevel:
            p.logLevel = optValue();
            break;
        case OptClearLogs:
            p.clearLogs = true;
            break;
        case OptDiagnoseOpenWith:
        case OptDiagnoseTerminal:
        case OptDiagnoseRename:
            p.action = Parsed::Action::Error;
            p.error = QStringLiteral("The --diagnose-* options of the GTK3 build are not available in Rox-Filer2-QT.");
            return p;
        case OptListImages:
            p.listImages = true;
            break;
        case OptThemeSnapshot:
            break;   // handled by main() before parsing
        case 'o':
            p.notices << QStringLiteral("The -o argument is no longer used. You can turn on override "
                                        "redirect from the Options box instead.");
            break;
        case 'v':
            p.action = Parsed::Action::Version;
            return p;
        case 'h':
            p.action = Parsed::Action::Help;
            return p;
        case 'D':
        case 'd':
        case 'x': {
            const QString value = optValue();
            const QString path = (c == 'd' && value.startsWith(QLatin1Char('/'))) ? value : pathdup(value, cwd);
            p.requests << request(c == 'D' ? QStringLiteral("CloseDir")
                                  : c == 'd' ? QStringLiteral("OpenDir")
                                             : QStringLiteral("Examine"),
                                  {{QStringLiteral("Filename"), path}});
            break;
        }
        case 's': {
            const QString value = optValue();
            const QString dir = QFileInfo(value).path();
            QString leaf = value;
            while (leaf.size() > 1 && leaf.endsWith(QLatin1Char('/')))
                leaf.chop(1);
            leaf = leaf.section(QLatin1Char('/'), -1);
            p.requests << request(QStringLiteral("Show"),
                                  {{QStringLiteral("Directory"),
                                    dir.startsWith(QLatin1Char('/')) ? dir : pathdup(dir, cwd)},
                                   {QStringLiteral("Leafname"), leaf}});
            break;
        }
        case 'l':
        case 'r':
        case 't':
        case 'B':
            p.requests << request(QStringLiteral("Panel"),
                                  {{QStringLiteral("Name"), optValue()},
                                   {QStringLiteral("Side"), c == 'l' ? QStringLiteral("Left")
                                                            : c == 'r' ? QStringLiteral("Right")
                                                            : c == 't' ? QStringLiteral("Top")
                                                                       : QStringLiteral("Bottom")}});
            break;
        case 'b': {
            const QString value = optValue();
            if (value.isEmpty())
                p.requests << request(QStringLiteral("Panel"), {{QStringLiteral("Side"), QStringLiteral("Bottom")}});
            else
                p.requests << request(QStringLiteral("Panel"), {{QStringLiteral("Name"), value}});
            break;
        }
        case 'u':
            p.showUser = true;
            break;
        case 'm':
            p.action = Parsed::Action::MimeType;
            p.mimeTypePath = optValue();
            return p;
        case 'c':
            p.clientId = optValue();
            break;
        case 'R': {
            QString error;
            const QByteArray xml = readStdin ? readStdin() : QByteArray();
            if (!parseSoap(xml, &rpcRequests, &error)) {
                p.action = Parsed::Action::Error;
                p.error = QStringLiteral("Invalid XML in RPC: ") + error;
                return p;
            }
            p.rpc = true;
            break;
        }
        case 'U':
            p.requests << request(QStringLiteral("RunURI"), {{QStringLiteral("URI"), optValue()}});
            break;
        default:
            p.action = Parsed::Action::Error;   // getopt already printed why
            return p;
        }
    }

    if (!p.logLevel.isEmpty()) {
        static const QStringList levels = {QStringLiteral("error"), QStringLiteral("warning"),
                                           QStringLiteral("warn"), QStringLiteral("info"),
                                           QStringLiteral("debug"), QStringLiteral("trace")};
        if (!levels.contains(p.logLevel.toLower())) {
            p.action = Parsed::Action::Error;
            p.error = QStringLiteral("Unknown ROX log level '%1'").arg(p.logLevel);
            return p;
        }
    }

    QString pairLeft;
    QString pairRight;
    for (int i = optind; i < argc; ++i) {
        QString item = QString::fromLocal8Bit(argv[size_t(i)]);
        // rox-filer2-qt.desktop uses Exec=... %U, so launchers pass file://
        // URIs; 1.0.12 accepted them as paths and so does this version.
        if (item.startsWith(QStringLiteral("file:")))
            item = QUrl(item).toLocalFile();
        const QString path = pathdup(item, cwd);
        if (pairMode) {
            if (pairLeft.isEmpty())
                pairLeft = path;
            else if (pairRight.isEmpty())
                pairRight = path;
            else {
                p.action = Parsed::Action::Error;
                p.error = QStringLiteral("--pair accepts at most two folders.");
                return p;
            }
        } else {
            p.requests << request(QStringLiteral("Run"), {{QStringLiteral("Filename"), path}});
        }
    }
    if (pairMode)
        p.requests << request(QStringLiteral("PairWindows"),
                              {{QStringLiteral("Left"), pairLeft}, {QStringLiteral("Right"), pairRight}});
    if (pairRealign)
        p.requests << request(QStringLiteral("PairRealign"));

    if (p.rpc) {
        if (!p.requests.isEmpty()) {
            p.action = Parsed::Action::Error;
            p.error = QStringLiteral("Can't use -R with other options - sorry!");
            return p;
        }
        p.requests = rpcRequests;
    } else if (p.requests.isEmpty() && !p.desktop && p.desktopTool == DesktopTool::None &&
               !p.configRox && !p.listImages) {
        // The user didn't request any action: open the current directory.
        p.requests << request(QStringLiteral("OpenDir"), {{QStringLiteral("Filename"), cwd}});
        p.defaultOpen = true;
    }
    return p;
}

QString usageHint()
{
    return QStringLiteral("Try `rox-filer2-qt --help' for more information.\n");
}

QString helpText()
{
    return QStringLiteral(
        "Usage: rox-filer2-qt [OPTION]... [FILE]...\n"
        "Rox-Filer2-QT opens each directory or file listed, or the current working\n"
        "directory if no arguments are given.\n\n"
        "Desktop:\n"
        "      --desktop\tstart the single Rox-Filer2-QT Desktop instance\n\n"
        "Interface:\n"
        "      --modern\t\taccepted for compatibility; Modern is the only Qt interface\n"
        "      --classic\t\taccepted and ignored (the Qt edition has no Classic interface)\n\n"
        "Desktop commands (sent to the running desktop):\n"
        "      --desktop-wallpaper\topen the desktop wallpaper manager\n"
        "      --desktop-apps\tadd an application to the desktop\n"
        "      --desktop-refresh\trefresh the running Rox-Filer2-QT Desktop\n"
        "      --desktop-preferences\tROX Desktop Preferences\n"
        "      --desktop-drive-icon-layout\tArrange Drive Icons...\n"
        "      --config-rox\t\tOptions\n"
        "      --pair [LEFT RIGHT]\topen two folders side by side (split view)\n"
        "      --pair-realign\taccepted; the split view is always aligned\n\n"
        "Diagnostics (disabled by default):\n"
        "      --debug\t\twrite a technical diagnostic log\n"
        "      --log-file=FILE\twrite the diagnostic log to FILE\n"
        "      --log-level=LEVEL\terror, warning, info, debug or trace\n"
        "      --clear-logs\tremove automatically managed Rox-Filer2-QT logs\n"
        "      --list-images\tlist the disk images mounted by ROX\n\n"
        "File manager:\n"
        "  -c, --client-id=ID\tused for session management\n"
        "  -d, --dir=DIR\t\topen DIR as directory (not application)\n"
        "  -D, --close=DIR\tclose DIR and its subdirectories\n"
        "  -h, --help\t\tdisplay this help and exit\n"
        "  -m, --mime-type=FILE\tprint MIME type of FILE and exit\n"
        "  -n, --new\t\tstart a separate filer instance\n"
        "  -R, --RPC\t\tinvoke method call read from stdin\n"
        "  -s, --show=FILE\topen a directory showing FILE\n"
        "  -u, --user\t\tshow user name in each window\n"
        "  -U, --url=URL\t\topen file or directory in URI form\n"
        "  -v, --version\t\tdisplay version information and exit\n"
        "  -x, --examine=FILE\tFILE has changed - re-examine it\n\n"
        "Legacy ROX panel compatibility (not implemented in Rox-Filer2-QT yet):\n"
        "  -b, --border=PANEL\topen PANEL as a border panel\n"
        "  -B, --bottom=PANEL\topen PANEL as a bottom-edge panel\n"
        "  -l, --left=PANEL\topen PANEL as a left-edge panel\n"
        "  -r, --right=PANEL\topen PANEL as a right-edge panel\n"
        "  -t, --top=PANEL\topen PANEL as a top-edge panel\n"
        "\nReport bugs to <puppylinuxjosejp2424@gmail.com>.\n"
        "Rox-Filer2 continuation: josejp2424\n"
        "Original ROX-Filer author: Thomas Leonard\n");
}

QString versionText(const QString &qtCompiled, const QString &qtRunning)
{
    return QStringLiteral(
        "Rox-Filer2-QT %1\n"
        "Original ROX-Filer copyright (C) 2005 Thomas Leonard and contributors.\n"
        "Rox-Filer2 continuation and development (C) 2026 josejp2424.\n"
        "Rox-Filer2-QT comes with ABSOLUTELY NO WARRANTY,\n"
        "to the extent permitted by law.\n"
        "You may redistribute copies under the terms of the GNU General Public License.\n"
        "For more information, see the file named COPYING.\n\n"
        "Compiled with Qt version %2\n"
        "Running with Qt version %3\n")
        .arg(QStringLiteral(ROX_QT_VERSION), qtCompiled, qtRunning);
}

bool parseSoap(const QByteArray &xml, QList<RoxRequest> *out, QString *error)
{
    QXmlStreamReader reader(xml);
    bool inEnvelope = false;
    bool inBody = false;
    int depth = 0;
    RoxRequest current;
    bool inMethod = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            ++depth;
            const QStringView ns = reader.namespaceUri();
            if (depth == 1) {
                if (reader.name() != QLatin1String("Envelope") ||
                    (ns != QLatin1String(kSoapEnvNs) && ns != QLatin1String(kSoapEnvNsOld))) {
                    if (error) *error = QStringLiteral("Bad SOAP message received!");
                    return false;
                }
                inEnvelope = true;
            } else if (depth == 2 && inEnvelope && reader.name() == QLatin1String("Body")) {
                inBody = true;
            } else if (depth == 3 && inBody) {
                if (ns != QLatin1String(kRoxNs)) {
                    // GTK3: "Unknown namespace", the element is skipped.
                    reader.skipCurrentElement();
                    --depth;
                    continue;
                }
                current = RoxRequest();
                current.method = reader.name().toString();
                inMethod = true;
            } else if (depth == 4 && inMethod) {
                if (ns != QLatin1String(kRoxNs)) {
                    reader.skipCurrentElement();
                    --depth;
                    continue;
                }
                const QString name = reader.name().toString();
                const QString value = reader.readElementText(QXmlStreamReader::IncludeChildElements);
                current.args.insert(name, value);
                --depth;   // readElementText consumed the end element
            }
        } else if (reader.isEndElement()) {
            if (depth == 3 && inMethod) {
                out->append(current);
                inMethod = false;
            } else if (depth == 2) {
                inBody = false;
            }
            --depth;
        }
    }
    if (reader.hasError()) {
        if (error) *error = reader.errorString();
        return false;
    }
    if (!inEnvelope) {
        if (error) *error = QStringLiteral("Bad SOAP message received!");
        return false;
    }
    return true;
}

QByteArray soapReply(const QList<SoapResult> &results)
{
    if (results.isEmpty())
        return {};
    QByteArray xml;
    QXmlStreamWriter w(&xml);
    w.setAutoFormatting(true);
    w.writeStartDocument(QStringLiteral("1.0"));
    w.writeNamespace(QLatin1String(kSoapEnvNs), QStringLiteral("env"));
    w.writeStartElement(QLatin1String(kSoapEnvNs), QStringLiteral("Envelope"));
    w.writeStartElement(QLatin1String(kSoapEnvNs), QStringLiteral("Body"));
    w.writeNamespace(QLatin1String(kRoxNs), QStringLiteral("rox"));
    for (const SoapResult &r : results) {
        if (r.fault) {
            w.writeStartElement(QLatin1String(kSoapEnvNs), QStringLiteral("Fault"));
            w.writeNamespace(QLatin1String(kSoapRpcNs), QStringLiteral("rpc"));
            w.writeTextElement(QStringLiteral("faultcode"), r.faultCode.isEmpty() ? QStringLiteral("Failed")
                                                                                   : r.faultCode);
            w.writeTextElement(QStringLiteral("faultstring"), r.result);
            w.writeEndElement();
        } else {
            w.writeStartElement(QLatin1String(kRoxNs), r.method + QStringLiteral("Response"));
            w.writeNamespace(QLatin1String(kSoapRpcNs), QStringLiteral("soap"));
            w.writeTextElement(QLatin1String(kSoapRpcNs), QStringLiteral("result"), r.result);
            w.writeEndElement();
        }
    }
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return xml;
}

} // namespace RoxCli
