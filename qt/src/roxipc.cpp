#include "roxipc.h"

#include <QDir>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QtEndian>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace RoxIpc {

namespace {

constexpr qint32 kMaxMessage = 4 * 1024 * 1024;

bool safeOwnedDirectory(const QString &path)
{
    struct stat st {};
    const QByteArray native = QFile::encodeName(path);
    if (lstat(native.constData(), &st) != 0)
        return false;
    return S_ISDIR(st.st_mode) && st.st_uid == geteuid() && (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

bool peerIsSameUser(QLocalSocket *socket)
{
    struct ucred cred {};
    socklen_t length = sizeof(cred);
    const int fd = int(socket->socketDescriptor());
    if (fd < 0 || getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &length) != 0)
        return false;
    return cred.uid == geteuid();
}

} // namespace

QString runtimeDirectory()
{
    const QString xdg = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!xdg.isEmpty() && QDir::isAbsolutePath(xdg) && safeOwnedDirectory(xdg))
        return xdg;
    const QString fallback = QDir::tempPath() + QStringLiteral("/rox-filer2-qt-%1").arg(geteuid());
    const QByteArray native = QFile::encodeName(fallback);
    if (mkdir(native.constData(), 0700) != 0 && errno != EEXIST)
        return QString();
    return safeOwnedDirectory(fallback) ? fallback : QString();
}

QString displayTag()
{
    QString tag;
    const QString x11 = qEnvironmentVariable("DISPLAY");
    const QString wayland = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (!x11.isEmpty())
        tag = QStringLiteral("x") + x11;
    else if (!wayland.isEmpty())
        tag = QStringLiteral("w") + wayland;
    else
        tag = QStringLiteral("none");
    tag.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    return tag;
}

static QString serverPath(const QString &kind)
{
    const QString dir = runtimeDirectory();
    if (dir.isEmpty())
        return QString();
    return dir + QStringLiteral("/rox-filer2-qt-%1%2-%3.sock").arg(kind).arg(geteuid()).arg(displayTag());
}

QString filerServerName()
{
    // Never deliver a themed administrative launch to a root process with a
    // different palette/style (or to an ordinary root session). The theme
    // snapshot is already available before QApplication and IPC startup.
    if (geteuid() == 0 && !qEnvironmentVariableIsEmpty("ROX_QT_THEME_PALETTE")) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (const char *key : {"ROX_QT_THEME_PALETTE", "ROX_QT_THEME_STYLE", "ROX_QT_THEME_ICON", "ROX_QT_THEME_FONT",
                                "QT_QPA_PLATFORMTHEME", "QT_STYLE_OVERRIDE", "PKEXEC_UID"}) {
            hash.addData(qgetenv(key));
            hash.addData(QByteArray(1, '\0'));
        }
        return serverPath(QStringLiteral("theme-%1-").arg(QString::fromLatin1(hash.result().toHex().left(16))));
    }
    return serverPath(QString());
}
QString desktopServerName() { return serverPath(QStringLiteral("desktop-")); }

QByteArray frame(const QByteArray &payload)
{
    QByteArray out(4, Qt::Uninitialized);
    qToBigEndian<qint32>(qint32(payload.size()), out.data());
    return out + payload;
}

bool unframe(QByteArray *buffer, QByteArray *payload)
{
    if (buffer->size() < 4)
        return false;
    const qint32 length = qFromBigEndian<qint32>(buffer->constData());
    if (length < 0 || length > kMaxMessage) {
        buffer->clear();
        return false;
    }
    if (buffer->size() < 4 + length)
        return false;
    *payload = buffer->mid(4, length);
    buffer->remove(0, 4 + length);
    return true;
}

bool send(const QString &serverName, const QByteArray &payload, QByteArray *reply, int timeoutMs)
{
    if (serverName.isEmpty() || !QFileInfo::exists(serverName))
        return false;
    QLocalSocket socket;
    socket.connectToServer(serverName);
    if (!socket.waitForConnected(timeoutMs))
        return false;
    socket.write(frame(payload));
    if (!socket.waitForBytesWritten(timeoutMs))
        return false;
    QElapsedTimer clock;
    clock.start();
    QByteArray buffer;
    QByteArray answer;
    while (!unframe(&buffer, &answer)) {
        const int left = timeoutMs - int(clock.elapsed());
        if (left <= 0)
            return false;
        if (!socket.waitForReadyRead(left)) {
            // The owner may have written the reply and closed in one go.
            buffer += socket.readAll();
            if (unframe(&buffer, &answer))
                break;
            return false;
        }
        buffer += socket.readAll();
    }
    socket.disconnectFromServer();
    // An empty answer means "not handled here": the caller runs it itself.
    if (answer.isEmpty())
        return false;
    if (reply)
        *reply = answer;
    return true;
}

StartupLock::StartupLock(const QString &serverName)
{
    if (!serverName.isEmpty())
        m_lock = std::make_unique<QLockFile>(serverName + QStringLiteral(".lock"));
}

bool StartupLock::acquire(int timeoutMs)
{
    if (!m_lock)
        return false;
    m_lock->setStaleLockTime(30000);
    return m_lock->tryLock(timeoutMs);
}

void StartupLock::release()
{
    if (m_lock && m_lock->isLocked())
        m_lock->unlock();
}

Server::Server(Handler handler, QObject *parent)
    : QObject(parent), m_handler(std::move(handler))
{
}

Server::~Server()
{
    close();
}

bool Server::listen(const QString &serverName)
{
    if (serverName.isEmpty())
        return false;
    if (!m_server) {
        m_server = new QLocalServer(this);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);
        connect(m_server, &QLocalServer::newConnection, this, &Server::onNewConnection);
    }
    // With UserAccessOption Qt creates the socket aside and rename()s it into
    // place, which would silently replace a live owner's socket. So check
    // first: a live owner is never replaced; a socket left behind by a crashed
    // owner is removed. The StartupLock held by the caller guarantees nobody
    // else is creating it at this moment.
    if (QFileInfo::exists(serverName) || QFileInfo(serverName).isSymLink()) {
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(300)) {
            probe.abort();
            return false;
        }
        QLocalServer::removeServer(serverName);
    }
    return m_server->listen(serverName);
}

void Server::close()
{
    if (m_server && m_server->isListening())
        m_server->close();
}

bool Server::isListening() const
{
    return m_server && m_server->isListening();
}

QString Server::errorString() const
{
    return m_server ? m_server->errorString() : QString();
}

void Server::onNewConnection()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        if (!peerIsSameUser(socket)) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setProperty("roxBuffer", QByteArray());
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void Server::onReadyRead(QLocalSocket *socket)
{
    QByteArray buffer = socket->property("roxBuffer").toByteArray() + socket->readAll();
    QByteArray payload;
    if (!unframe(&buffer, &payload)) {
        socket->setProperty("roxBuffer", buffer);
        return;
    }
    socket->setProperty("roxBuffer", QByteArray());
    const QByteArray answer = m_handler ? m_handler(payload) : QByteArray();
    socket->write(frame(answer));
    socket->flush();
    socket->disconnectFromServer();
}

} // namespace RoxIpc
