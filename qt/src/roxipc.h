#pragma once

/*
 * ROX-Filer2-QT - single instance, the Qt counterpart of GTK3 remote.c.
 *
 * GTK3 publishes an IPC window on the X root window and sends SOAP messages
 * through X properties. The Qt edition uses a Unix socket per effective user
 * and display instead, so it works the same on X11/XLibre and Wayland:
 *
 *   $XDG_RUNTIME_DIR/rox-filer2-qt-<euid>-<display>.sock        file manager
 *   $XDG_RUNTIME_DIR/rox-filer2-qt-desktop-<euid>-<display>.sock desktop
 *
 * ($XDG_RUNTIME_DIR is only used when it belongs to the effective user; root
 * processes started from a user session fall back to /tmp/rox-filer2-qt-0.)
 *
 * Administrative snapshots add a short theme digest to the filer socket name.
 * The desktop socket is unchanged.
 *
 * The socket is created with user-only access and every connection's peer
 * UID is checked, so another account can never drive this filer.
 */

#include <QByteArray>
#include <QLockFile>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

class QLocalServer;
class QLocalSocket;

namespace RoxIpc {

QString runtimeDirectory();
QString displayTag();
QString filerServerName();
QString desktopServerName();

// Blocking client. Usable before any Q(Core)Application exists. Returns false
// when nobody is listening or the owner did not answer within timeoutMs; the
// caller then services the request itself (GTK3 does the same with a busy
// owner: it never steals the ownership).
bool send(const QString &serverName, const QByteArray &payload, QByteArray *reply, int timeoutMs = 5000);

// Serialises "is a filer already running? otherwise I become it" between
// processes started at the same moment (GTK3 uses XGrabServer for this).
class StartupLock
{
public:
    explicit StartupLock(const QString &serverName);
    bool acquire(int timeoutMs = 5000);
    void release();

private:
    std::unique_ptr<QLockFile> m_lock;
};

class Server final : public QObject
{
    Q_OBJECT
public:
    // Returns the reply for one request. An empty reply makes the client run
    // the request itself (used while the primary instance is quitting).
    using Handler = std::function<QByteArray(const QByteArray &request)>;

    explicit Server(Handler handler, QObject *parent = nullptr);
    ~Server() override;

    bool listen(const QString &serverName);
    void close();
    bool isListening() const;
    QString errorString() const;

private:
    void onNewConnection();
    void onReadyRead(QLocalSocket *socket);

    Handler m_handler;
    QLocalServer *m_server = nullptr;
};

// Frame helpers, exposed for tests: 4-byte big-endian length + payload.
QByteArray frame(const QByteArray &payload);
bool unframe(QByteArray *buffer, QByteArray *payload);

} // namespace RoxIpc
