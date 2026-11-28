#include "roxcontroller.h"

#include "browserpage.h"
#include "filedialogs.h"
#include "filepane.h"
#include "imagemounter.h"
#include "mainwindow.h"
#include "mimeapps.h"
#include "roxlog.h"
#include "roxopen.h"
#include "roxoptions.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

#ifndef ROX_QT_VERSION
#define ROX_QT_VERSION "unknown"
#endif

namespace {

RoxCli::SoapResult fault(const QString &method, const QString &text,
                         const QString &code = QStringLiteral("Failed"))
{
    RoxCli::SoapResult r;
    r.method = method;
    r.result = text;
    r.fault = true;
    r.faultCode = code;
    return r;
}

RoxCli::SoapResult result(const QString &method, const QString &text)
{
    RoxCli::SoapResult r;
    r.method = method;
    r.result = text;
    return r;
}

// GTK3 string_value(): an empty element is "not given".
QString arg(const RoxRequest &request, const char *name)
{
    return request.args.value(QLatin1String(name)).toString();
}

// GTK3 bool_value(): absent -> -1; "true"/"yes"/"1" -> 1; anything else -> 0.
int boolArg(const RoxRequest &request, const char *name)
{
    if (!request.args.contains(QLatin1String(name)))
        return -1;
    const QString v = arg(request, name).trimmed().toLower();
    if (v.isEmpty())
        return -1;
    return (v == QLatin1String("true") || v == QLatin1String("yes") || v == QLatin1String("1")) ? 1 : 0;
}

QString realOrClean(const QString &path)
{
    const QString real = QFileInfo(path).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(path) : real;
}

} // namespace

QStringList RoxController::Reply::faults() const
{
    QStringList out;
    for (const RoxCli::SoapResult &r : results) {
        if (r.fault)
            out << r.result;
    }
    return out;
}

RoxController *RoxController::instance()
{
    static RoxController *controller = new RoxController(qApp);
    return controller;
}

RoxController::RoxController(QObject *parent)
    : QObject(parent)
{
}

QList<MainWindow *> RoxController::windows() const
{
    QList<MainWindow *> out;
    for (const QPointer<MainWindow> &w : m_windows) {
        if (w)
            out << w.data();
    }
    return out;
}

MainWindow *RoxController::primaryWindow() const
{
    for (const QPointer<MainWindow> &w : m_windows) {
        if (w)
            return w.data();
    }
    return nullptr;
}

void RoxController::track(MainWindow *window)
{
    window->setAttribute(Qt::WA_DeleteOnClose);
    m_windows << QPointer<MainWindow>(window);
    connect(window, &QObject::destroyed, this, [this, window] {
        // QPointer is cleared only after destroyed(): drop this one explicitly.
        m_windows.erase(std::remove_if(m_windows.begin(), m_windows.end(),
                                       [window](const QPointer<MainWindow> &w) {
                                           return !w || w.data() == window;
                                       }),
                        m_windows.end());
        qCInfo(roxCommand) << "window closed; windows =" << windows().size();
        QTimer::singleShot(0, this, [this] { quitIfIdle(); });
    });
    qCInfo(roxCommand) << "window opened; windows =" << windows().size();
}

void RoxController::present(MainWindow *window)
{
    if (!window)
        return;
    if (window->isMinimized())
        window->showNormal();
    else
        window->show();
    window->raise();
    window->activateWindow();
}

MainWindow *RoxController::createWindow(const QStringList &paths)
{
    auto *window = new MainWindow(paths);
    track(window);
    window->show();
    return window;
}

MainWindow *RoxController::newWindow(const QString &path)
{
    return createWindow(path.isEmpty() ? QStringList{QDir::homePath()} : QStringList{path});
}

MainWindow *RoxController::openDir(const QString &path, const QString &windowClass, const QString &windowId)
{
    MainWindow *window = nullptr;
    if (!windowId.isEmpty())
        window = m_ids.value(windowId);
    if (window) {
        // GTK3 filer_change_to(): the window with this ID shows the folder.
        window->navigateCurrent(path);
        present(window);
        return window;
    }
    // GTK3 2.13.0-2: with "New Tab", ordinary requests become tabs of the
    // first window; a custom WM class or an explicit window ID keeps its own.
    if (windowClass.isEmpty() && windowId.isEmpty() &&
        RoxOptions::newInstanceMode() == RoxOptions::NewInstanceMode::NewTab) {
        if (MainWindow *primary = primaryWindow()) {
            primary->openInNewTab(path);
            qCInfo(roxCommand) << "opened as a tab of the first window:" << path;
            present(primary);
            window = primary;
        }
    }
    if (!window)
        window = createWindow({path});
    if (!windowId.isEmpty())
        m_ids.insert(windowId, window);
    return window;
}

void RoxController::warn(const QString &message)
{
    // Non-modal, like GTK3 delayed_error(): the request that caused it (and
    // the process waiting for its answer) is never blocked by the dialog.
    beginPending();
    auto *box = new QMessageBox(QMessageBox::Warning, tr("Rox-Filer2-QT"), message, QMessageBox::Ok,
                                primaryWindow());
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(box, &QObject::destroyed, this, [this] { endPending(); });
    box->open();
}

void RoxController::beginPending()
{
    ++m_pending;
}

void RoxController::endPending()
{
    if (m_pending > 0)
        --m_pending;
    QTimer::singleShot(0, this, [this] { quitIfIdle(); });
}

void RoxController::quitIfIdle()
{
    m_started = true;
    if (m_quitting || m_pending > 0 || !windows().isEmpty())
        return;
    // A dialog opened by a request (chooser, error) is a window too.
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (top->isVisible() && !qobject_cast<MainWindow *>(top))
            return;
    }
    m_quitting = true;
    qCInfo(roxCommand) << "no windows left; quitting";
    if (m_stopServing)
        m_stopServing();
    QCoreApplication::quit();
}

// GTK3 run_by_path() / run_diritem().
void RoxController::run(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.exists()) {
        warn(tr("File doesn't exist, or I can't access it:\n%1").arg(path));
        return;
    }
    QString error;
    const QString dir = fi.absolutePath();
    if (fi.isDir()) {
        if (RoxOpen::isAppDir(path)) {
            if (!RoxOpen::runAppDir(path, &error))
                warn(error);
            return;
        }
        if (RoxOpen::isFstabMountPoint(path) && !RoxOpen::isMounted(path)) {
            // Opening an unmounted fstab mount point mounts it, then enters it.
            MainWindow *window = openDir(path);
            if (window && window->activePage())
                window->activePage()->activePane()->runItem(path);
            return;
        }
        openDir(path);
        return;
    }
    if (ImageMounter::canHandle(path)) {
        const QString point = ImageMounter::mountedPoint(path);
        if (!point.isEmpty()) {
            openDir(point);
            return;
        }
        beginPending();
        QPointer<RoxController> self(this);
        ImageMounter::mount(primaryWindow(), path, [self](const QString &mountPoint) {
            if (!self)
                return;
            if (!mountPoint.isEmpty())
                self->openDir(mountPoint);
            self->endPending();
        });
        return;
    }
    if (RoxOpen::isDesktopFile(path)) {
        if (!RoxOpen::runDesktopFile(path, dir, &error))
            warn(error.isEmpty() ? tr("Could not open:\n%1").arg(path) : error);
        return;
    }
    if (RoxOpen::isExecutableFile(path)) {
        if (!RoxOpen::runExecutable(path, dir, &error))
            warn(error);
        return;
    }
    const DesktopApp app = MimeApps::defaultAppForMime(MimeApps::mimeTypeForPath(path));
    if (app.isValid() && MimeApps::launch(app, {path}, dir, &error))
        return;
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return;
    // No application: the chooser, after the requesting process got its answer.
    beginPending();
    QTimer::singleShot(0, this, [this, path] {
        RoxDialogs::chooseApplication(primaryWindow(), {path}, false);
        endPending();
    });
}

// GTK3 run_by_uri(): file: URIs run the local path; other schemes use the
// handler in Choices/URI/<scheme> (read from the ROX configuration).
QString RoxController::runUri(const QString &uri)
{
    const int colon = uri.indexOf(QLatin1Char(':'));
    const QString scheme = colon > 0 ? uri.left(colon) : QString();
    if (scheme.isEmpty() ||
        !QRegularExpression(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*$")).match(scheme).hasMatch())
        return tr("'%1' is not a valid URI").arg(uri);
    if (scheme == QLatin1String("file")) {
        const QUrl url(uri);
        if (!url.host().isEmpty() && url.host() != QLatin1String("localhost"))
            return tr("Non-local URL %1").arg(uri);
        const QString path = url.toLocalFile();
        if (path.isEmpty() || !QFileInfo::exists(path))
            return tr("%1 not accessable").arg(path.isEmpty() ? uri : path);
        run(realOrClean(path));
        return QString();
    }
    const QStringList configDirs = QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
    for (const QString &base : configDirs) {
        const QString handler = base + QStringLiteral("/rox.sourceforge.net/URI/") + scheme;
        const QFileInfo info(handler);
        if (!info.exists())
            continue;
        QString error;
        bool ok = false;
        if (info.isDir() && RoxOpen::isAppDir(handler))
            ok = QProcess::startDetached(handler + QStringLiteral("/AppRun"), {uri}, QDir::homePath());
        else if (info.isFile() && info.isExecutable())
            ok = QProcess::startDetached(handler, {uri}, QDir::homePath());
        if (ok)
            return QString();
    }
    return tr("%1: no handler for %2").arg(uri, scheme);
}

// GTK3 open_to_show(): open the folder and select the item (hidden items
// switch on "Show Hidden").
void RoxController::show(const QString &directory, const QString &leaf)
{
    const QString full = leaf.isEmpty() ? directory : QDir(directory).filePath(leaf);
    MainWindow *window = openDir(directory.isEmpty() ? QStringLiteral("/") : directory);
    if (!window || !window->activePage() || leaf.isEmpty())
        return;
    FilePane *pane = window->activePage()->activePane();
    if (leaf.startsWith(QLatin1Char('.')))
        pane->setShowHidden(true);
    pane->selectPathWhenLoaded(full);
}

void RoxController::closeRecursive(const QString &path)
{
    for (MainWindow *window : windows())
        window->closePagesUnder(path);
}

void RoxController::examine(const QString &path)
{
    for (MainWindow *window : windows())
        window->examinePath(path);
}

// GTK3 filer_pair_open(). The Qt edition's paired windows are the F3 split
// view: LEFT and RIGHT appear side by side in one window.
void RoxController::pairWindows(const QString &left, const QString &right)
{
    MainWindow *source = qobject_cast<MainWindow *>(QApplication::activeWindow());
    if (!source)
        source = primaryWindow();
    MainWindow *window = source;
    if (!window || (!left.isEmpty() && window->activePage() &&
                    QDir::cleanPath(window->activePage()->leftPanePath()) != QDir::cleanPath(left)))
        window = createWindow({left.isEmpty() ? QDir::homePath() : left});
    window->openPaired(left, right);
    present(window);
}

RoxCli::SoapResult RoxController::runOne(const RoxRequest &request, bool restoreSession)
{
    const QString &m = request.method;
    qCInfo(roxCommand) << "request" << m << request.args;
    if (m == QLatin1String("Version"))
        return result(m, QStringLiteral(ROX_QT_VERSION));
    if (m == QLatin1String("FileType")) {
        const QString path = arg(request, "Filename");
        return result(m, QMimeDatabase().mimeTypeForFile(path).name());
    }
    if (m == QLatin1String("Run")) {
        run(arg(request, "Filename"));
        return {};
    }
    if (m == QLatin1String("OpenDir")) {
        const QString path = arg(request, "Filename");
        MainWindow *window = nullptr;
        if (restoreSession && windows().isEmpty())
            window = createWindow({});   // first window: last session
        else
            window = openDir(path, arg(request, "Class"), arg(request, "ID"));
        if (!window || !window->activePage())
            return {};
        FilePane *pane = window->activePage()->activePane();
        QStringList errors;
        const QString style = arg(request, "Style");
        if (!style.isEmpty() && !pane->setRemoteStyle(style))
            errors << tr("Unknown style '%1'").arg(style);
        const QString details = arg(request, "Details");
        if (!details.isEmpty() && !pane->setRemoteDetails(details))
            errors << tr("Unknown details type '%1'").arg(details);
        const QString sort = arg(request, "Sort");
        if (!sort.isEmpty() && !pane->setRemoteSort(sort))
            errors << tr("Unknown sorting type '%1'").arg(sort);
        const int hidden = boolArg(request, "Hidden");
        if (hidden != -1)
            pane->setShowHidden(hidden == 1);
        const QString filter = arg(request, "Filter");
        if (!filter.isEmpty())
            pane->setGlobFilter(filter);
        if (!errors.isEmpty())
            return fault(m, errors.join(QLatin1Char('\n')));
        return {};
    }
    if (m == QLatin1String("CloseDir")) {
        closeRecursive(arg(request, "Filename"));
        return {};
    }
    if (m == QLatin1String("Examine")) {
        examine(arg(request, "Filename"));
        return {};
    }
    if (m == QLatin1String("Show")) {
        show(arg(request, "Directory"), arg(request, "Leafname"));
        return {};
    }
    if (m == QLatin1String("RunURI")) {
        const QString error = runUri(arg(request, "URI"));
        return error.isEmpty() ? RoxCli::SoapResult{} : fault(m, error);
    }
    if (m == QLatin1String("PairWindows")) {
        pairWindows(arg(request, "Left"), arg(request, "Right"));
        return {};
    }
    if (m == QLatin1String("PairRealign"))
        return {};   // the split view is always aligned
    static const QStringList pending = {
        QStringLiteral("Panel"), QStringLiteral("PanelAdd"), QStringLiteral("PanelRemove"),
        QStringLiteral("Copy"), QStringLiteral("Move"), QStringLiteral("Link"),
        QStringLiteral("Mount"), QStringLiteral("Unmount"),
        QStringLiteral("SetIcon"), QStringLiteral("UnsetIcon"),
        QStringLiteral("GetOption"), QStringLiteral("SetOption")};
    if (pending.contains(m))
        return fault(m, tr("%1 is not implemented in Rox-Filer2-QT yet").arg(m));
    return fault(m, tr("Attempt to invoke unknown SOAP method '%1'").arg(m),
                 QStringLiteral("rpc:ProcedureNotPresent"));
}

RoxController::Reply RoxController::execute(const QList<RoxRequest> &requests, bool restoreSession)
{
    Reply reply;
    // GTK3 run_soap(): do not quit in the middle of the list (a request may
    // close windows before the next one opens another).
    beginPending();
    for (const RoxRequest &request : requests) {
        RoxCli::SoapResult r = runOne(request, restoreSession);
        if (!r.method.isEmpty())
            reply.results << r;
    }
    --m_pending;
    if (m_started)
        QTimer::singleShot(0, this, [this] { quitIfIdle(); });
    return reply;
}

QByteArray RoxController::handleRemote(const QByteArray &payload)
{
    if (m_quitting)
        return {};
    const QJsonObject in = QJsonDocument::fromJson(payload).object();
    if (in.value(QStringLiteral("v")).toInt() != 1)
        return {};
    QList<RoxRequest> requests;
    for (const QJsonValue &value : in.value(QStringLiteral("requests")).toArray())
        requests << RoxRequest::fromVariant(value.toObject().toVariantMap());
    qCInfo(roxRemote) << "request from another process:" << requests.size() << "method(s)";
    const Reply reply = execute(requests, false);
    QJsonArray results;
    for (const RoxCli::SoapResult &r : reply.results) {
        results.append(QJsonObject{{QStringLiteral("method"), r.method},
                                   {QStringLiteral("result"), r.result},
                                   {QStringLiteral("fault"), r.fault},
                                   {QStringLiteral("faultCode"), r.faultCode}});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("v"), 1},
                                     {QStringLiteral("ok"), true},
                                     {QStringLiteral("results"), results}})
        .toJson(QJsonDocument::Compact);
}
