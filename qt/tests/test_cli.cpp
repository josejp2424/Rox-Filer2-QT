// 1.0.13: GTK3 command line (main.c), -R/SOAP (remote.c) and the
// single-instance socket of the Qt edition.

#include "roxcli.h"
#include "roxipc.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

#include <atomic>
#include <cstdio>
#include <thread>

static int failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

static RoxCli::Parsed parse(const QStringList &args, const QString &cwd,
                            const QByteArray &stdinData = QByteArray())
{
    return RoxCli::parse(QStringList{QStringLiteral("rox-filer2-qt")} + args, cwd,
                         [stdinData] { return stdinData; });
}

static QString arg(const RoxRequest &r, const char *name)
{
    return r.args.value(QLatin1String(name)).toString();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString cwd = tmp.path();
    QDir(cwd).mkpath(QStringLiteral("sub/inner"));
    QFile file(cwd + QStringLiteral("/sub/a.txt"));
    CHECK(file.open(QIODevice::WriteOnly));
    file.close();

    // No arguments: GTK3 opens the current directory.
    {
        const auto p = parse({}, cwd);
        CHECK(p.action == RoxCli::Parsed::Action::Normal);
        CHECK(p.defaultOpen);
        CHECK(p.requests.size() == 1 && p.requests[0].method == QLatin1String("OpenDir"));
        CHECK(arg(p.requests[0], "Filename") == cwd);
    }
    // Files become Run requests; relative paths are resolved like pathdup().
    {
        const auto p = parse({QStringLiteral("sub"), QStringLiteral("sub/a.txt")}, cwd);
        CHECK(!p.defaultOpen);
        CHECK(p.requests.size() == 2);
        CHECK(p.requests[0].method == QLatin1String("Run"));
        CHECK(arg(p.requests[0], "Filename") == QDir(cwd).canonicalPath() + QStringLiteral("/sub"));
        CHECK(arg(p.requests[1], "Filename").endsWith(QStringLiteral("/sub/a.txt")));
    }
    // %U in the .desktop launcher: file:// URIs are local paths (as in 1.0.12).
    {
        const auto p = parse({QStringLiteral("file://") + cwd + QStringLiteral("/sub%20x")}, cwd);
        CHECK(p.requests.size() == 1 && arg(p.requests[0], "Filename") == cwd + QStringLiteral("/sub x"));
    }
    // -d keeps an absolute path verbatim, resolves a relative one.
    {
        const auto p = parse({QStringLiteral("-d"), QStringLiteral("/no/such/dir"),
                              QStringLiteral("--dir=sub")}, cwd);
        CHECK(p.requests.size() == 2);
        CHECK(p.requests[0].method == QLatin1String("OpenDir"));
        CHECK(arg(p.requests[0], "Filename") == QStringLiteral("/no/such/dir"));
        CHECK(arg(p.requests[1], "Filename").endsWith(QStringLiteral("/sub")));
    }
    // -s splits directory and leaf; -x, -D, -U map to their methods.
    {
        const auto p = parse({QStringLiteral("-s"), QStringLiteral("sub/a.txt"),
                              QStringLiteral("-x"), QStringLiteral("sub"),
                              QStringLiteral("-D"), QStringLiteral("sub/inner"),
                              QStringLiteral("-U"), QStringLiteral("file:///tmp")}, cwd);
        CHECK(p.requests.size() == 4);
        CHECK(p.requests[0].method == QLatin1String("Show"));
        CHECK(arg(p.requests[0], "Directory").endsWith(QStringLiteral("/sub")));
        CHECK(arg(p.requests[0], "Leafname") == QStringLiteral("a.txt"));
        CHECK(p.requests[1].method == QLatin1String("Examine"));
        CHECK(p.requests[2].method == QLatin1String("CloseDir"));
        CHECK(p.requests[3].method == QLatin1String("RunURI"));
        CHECK(arg(p.requests[3], "URI") == QStringLiteral("file:///tmp"));
    }
    // getopt_long semantics: grouped short options, abbreviations, options
    // after file names.
    {
        const auto p = parse({QStringLiteral("sub"), QStringLiteral("-nu"), QStringLiteral("--exam=sub")}, cwd);
        CHECK(p.newCopy);
        CHECK(p.showUser);
        CHECK(p.requests.size() == 2);
        CHECK(p.requests[0].method == QLatin1String("Examine"));
        CHECK(p.requests[1].method == QLatin1String("Run"));
    }
    // Interface: only Modern. --classic is accepted with a notice.
    {
        const auto p = parse({QStringLiteral("--classic")}, cwd);
        CHECK(p.action == RoxCli::Parsed::Action::Normal);
        CHECK(p.notices.size() == 1);
        CHECK(p.defaultOpen);
        const auto m = parse({QStringLiteral("--modern")}, cwd);
        CHECK(m.notices.isEmpty() && m.defaultOpen);
    }
    // Desktop and tools are new processes and never open the current folder.
    {
        const auto p = parse({QStringLiteral("--desktop")}, cwd);
        CHECK(p.desktop && p.newCopy && p.requests.isEmpty());
        const auto r = parse({QStringLiteral("--desktop-refresh")}, cwd);
        CHECK(r.desktopTool == RoxCli::DesktopTool::Refresh && r.requests.isEmpty());
        const auto w = parse({QStringLiteral("--desktop-wall")}, cwd);   // abbreviation
        CHECK(w.desktopTool == RoxCli::DesktopTool::Wallpaper);
        const auto c = parse({QStringLiteral("--config-rox")}, cwd);
        CHECK(c.configRox && c.requests.isEmpty());
    }
    // --pair takes up to two folders.
    {
        const auto p = parse({QStringLiteral("--pair"), QStringLiteral("sub"), QStringLiteral("sub/inner")}, cwd);
        CHECK(p.requests.size() == 1 && p.requests[0].method == QLatin1String("PairWindows"));
        CHECK(arg(p.requests[0], "Left").endsWith(QStringLiteral("/sub")));
        CHECK(arg(p.requests[0], "Right").endsWith(QStringLiteral("/sub/inner")));
        const auto bad = parse({QStringLiteral("--pair"), QStringLiteral("a"), QStringLiteral("b"),
                                QStringLiteral("c")}, cwd);
        CHECK(bad.action == RoxCli::Parsed::Action::Error);
    }
    // Panels: requests the Qt edition answers with "not implemented".
    {
        const auto p = parse({QStringLiteral("-t"), QStringLiteral("Top"), QStringLiteral("-b"), QString()}, cwd);
        CHECK(p.requests.size() == 2);
        CHECK(p.requests[0].method == QLatin1String("Panel") && arg(p.requests[0], "Side") == QStringLiteral("Top"));
        CHECK(arg(p.requests[1], "Side") == QStringLiteral("Bottom"));
    }
    // -h, -v, -m stop parsing; unknown options are errors.
    {
        CHECK(parse({QStringLiteral("-h"), QStringLiteral("sub")}, cwd).action == RoxCli::Parsed::Action::Help);
        CHECK(parse({QStringLiteral("--version")}, cwd).action == RoxCli::Parsed::Action::Version);
        const auto m = parse({QStringLiteral("-m"), QStringLiteral("x.txt")}, cwd);
        CHECK(m.action == RoxCli::Parsed::Action::MimeType && m.mimeTypePath == QStringLiteral("x.txt"));
        CHECK(parse({QStringLiteral("--no-such-option")}, cwd).action == RoxCli::Parsed::Action::Error);
        CHECK(parse({QStringLiteral("--log-level=loud")}, cwd).action == RoxCli::Parsed::Action::Error);
        const auto l = parse({QStringLiteral("--debug"), QStringLiteral("--log-level"), QStringLiteral("trace")}, cwd);
        CHECK(l.debug && l.logLevel == QStringLiteral("trace") && l.defaultOpen);
    }
    // Qt's own GUI options never reach getopt ("-style" is not "-s tyle").
    {
        const QStringList stripped = RoxCli::stripQtOptions({QStringLiteral("rox"), QStringLiteral("-style"),
                                                             QStringLiteral("Fusion"), QStringLiteral("-session"),
                                                             QStringLiteral("abc"), QStringLiteral("-reverse"),
                                                             QStringLiteral("-n")});
        CHECK(stripped == (QStringList{QStringLiteral("rox"), QStringLiteral("-n")}));
    }
    // -R reads a GTK3 SOAP envelope; it cannot be combined with other requests.
    {
        const QByteArray soap =
            "<?xml version=\"1.0\"?>"
            "<env:Envelope xmlns:env=\"http://www.w3.org/2001/12/soap-envelope\">"
            "<env:Body xmlns=\"http://rox.sourceforge.net/SOAP/ROX-Filer\">"
            "<OpenDir><Filename>/tmp</Filename><Hidden>yes</Hidden></OpenDir>"
            "<Version/>"
            "<Other xmlns=\"urn:ignored\"><X>1</X></Other>"
            "</env:Body></env:Envelope>";
        const auto p = parse({QStringLiteral("-R")}, cwd, soap);
        CHECK(p.rpc);
        CHECK(p.requests.size() == 2);
        CHECK(p.requests[0].method == QLatin1String("OpenDir"));
        CHECK(arg(p.requests[0], "Filename") == QStringLiteral("/tmp"));
        CHECK(arg(p.requests[0], "Hidden") == QStringLiteral("yes"));
        CHECK(p.requests[1].method == QLatin1String("Version"));
        CHECK(!p.defaultOpen);
        CHECK(parse({QStringLiteral("-R"), QStringLiteral("sub")}, cwd, soap).action ==
              RoxCli::Parsed::Action::Error);
        CHECK(parse({QStringLiteral("-R")}, cwd, "<not-soap/>").action == RoxCli::Parsed::Action::Error);

        RoxCli::SoapResult version;
        version.method = QStringLiteral("Version");
        version.result = QStringLiteral("1.0.13");
        const QByteArray reply = RoxCli::soapReply({version});
        CHECK(reply.contains("VersionResponse"));
        CHECK(reply.contains("1.0.13"));
        CHECK(RoxCli::soapReply({}).isEmpty());
    }
    // Requests survive the JSON-friendly round trip used between processes.
    {
        RoxRequest r;
        r.method = QStringLiteral("Show");
        r.args = {{QStringLiteral("Directory"), QStringLiteral("/a b")}, {QStringLiteral("Leafname"), QStringLiteral("ü")}};
        const RoxRequest back = RoxRequest::fromVariant(r.toVariant());
        CHECK(back.method == r.method && back.args == r.args);
    }
    // Framing.
    {
        QByteArray buffer = RoxIpc::frame("hello") + RoxIpc::frame("") + QByteArray("\0\0", 2);
        QByteArray payload;
        CHECK(RoxIpc::unframe(&buffer, &payload) && payload == "hello");
        CHECK(RoxIpc::unframe(&buffer, &payload) && payload.isEmpty());
        CHECK(!RoxIpc::unframe(&buffer, &payload));
    }
    // A real socket: a blocking client (another thread, as another process
    // would be) talks to the server running in this event loop.
    {
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(cwd));
        QFile::setPermissions(cwd, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        qputenv("DISPLAY", ":rox-test");
        const QString name = RoxIpc::filerServerName();
        CHECK(name.startsWith(cwd + QStringLiteral("/rox-filer2-qt-")));
        CHECK(name.endsWith(QStringLiteral("-x_rox-test.sock")));
        CHECK(!RoxIpc::send(name, "nobody", nullptr, 300));   // nobody listening

        RoxIpc::Server server([](const QByteArray &in) {
            return in == "decline" ? QByteArray() : QByteArray("echo:") + in;
        });
        CHECK(server.listen(name));
        RoxIpc::Server second([](const QByteArray &) { return QByteArray("x"); });
        CHECK(!second.listen(name));   // a live owner is never replaced

        std::atomic<int> done{0};
        QByteArray reply;
        bool delivered = false;
        bool declined = true;
        std::thread client([&] {
            delivered = RoxIpc::send(name, "ping", &reply, 3000);
            declined = RoxIpc::send(name, "decline", nullptr, 3000);
            done = 1;
        });
        QEventLoop loop;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done) loop.quit(); });
        poll.start(10);
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        client.join();
        CHECK(delivered && reply == "echo:ping");
        CHECK(!declined);   // empty answer: the caller serves it itself

        // A socket left by a crashed owner is replaced.
        server.close();
        QFile stale(name);
        CHECK(stale.open(QIODevice::WriteOnly));
        stale.close();
        RoxIpc::Server third([](const QByteArray &) { return QByteArray("ok"); });
        CHECK(third.listen(name));
        third.close();

        RoxIpc::StartupLock a(name);
        RoxIpc::StartupLock b(name);
        CHECK(a.acquire(100));
        CHECK(!b.acquire(100));
        a.release();
        CHECK(b.acquire(100));
        b.release();
    }

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("command line and single-instance checks passed\n");
    return 0;
}
