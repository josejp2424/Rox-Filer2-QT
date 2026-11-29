#pragma once
// GUI-thread-only path leases. Shared by windows in one process, and by
// cooperating ROX processes of the same effective UID through flock().
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QStringList>
#include <algorithm>
#include <memory>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace DeviceOperationGuard {
struct Entry {
    QStringList paths;
    bool exclusive;
    QList<int> fds;
    ~Entry() { for (int fd : fds) ::close(fd); }
};
inline QList<const Entry *> &entries() { static QList<const Entry *> list; return list; }
inline QStringList normalized(const QStringList &paths, bool exclusive)
{
    QStringList result;
    for (const QString &path : paths) {
        if (!QDir::isAbsolutePath(path)) continue;
        const QString clean = QDir::cleanPath(path);
        if (!result.contains(clean)) result << clean;
        if (exclusive) continue; // an unplugged FUSE mount may no longer answer stat()
        const QString canonical = QFileInfo(clean).canonicalFilePath();
        if (!canonical.isEmpty() && !result.contains(canonical)) result << canonical;
    }
    return result;
}
inline bool inside(const QString &a, const QString &b)
{
    return a == b || a.startsWith(b.endsWith(QLatin1Char('/')) ? b : b + QLatin1Char('/'));
}
inline QString mountField(QByteArray field)
{
    // Decode the four escape sequences used by /proc/self/mounts.
    field.replace("\\040", " ").replace("\\011", "\t").replace("\\012", "\n").replace("\\134", "\\");
    return QString::fromUtf8(field);
}
inline QStringList lockTargets(const QStringList &paths, bool exclusive)
{
    if (exclusive) return paths;
    QStringList targets;
    QFile mounts(QStringLiteral("/proc/self/mounts"));
    if (!mounts.open(QIODevice::ReadOnly)) return targets;
    for (const QByteArray &line : mounts.readAll().split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.size() < 3) continue;
        const QString point = mountField(fields.at(1));
        const QByteArray source = fields.at(0), type = fields.at(2);
        const QByteArray kind = source + ' ' + type;
        const bool helper = kind.contains("mtp") || kind.contains("ifuse") || kind.contains("gphotofs");
        const bool media = point.startsWith(QStringLiteral("/media/")) && !source.startsWith("/dev/") &&
                           type != "cifs" && type != "smb3";
        if (!helper && !media) continue;
        for (const QString &path : paths) {
            if (inside(path, point) || inside(point, path)) {
                if (!targets.contains(point)) targets << point;
                break;
            }
        }
    }
    return targets;
}
inline bool lockAcrossProcesses(Entry &entry)
{
    QStringList targets = lockTargets(entry.paths, entry.exclusive);
    if (targets.isEmpty()) return true;
    std::sort(targets.begin(), targets.end());
    const QByteArray directory = QFile::encodeName(QStringLiteral("/tmp/rox-filer2-device-locks-%1").arg(geteuid()));
    ::mkdir(directory.constData(), 0700);
    const int dir = ::open(directory.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) return false;
    struct stat info {};
    if (::fstat(dir, &info) != 0 || info.st_uid != geteuid() || (info.st_mode & 077) != 0) {
        ::close(dir); return false;
    }
    bool ok = true;
    for (const QString &target : targets) {
        const QByteArray name = QCryptographicHash::hash(target.toUtf8(), QCryptographicHash::Sha256).toHex();
        const int fd = ::openat(dir, name.constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
        if (fd < 0) { ok = false; break; }
        if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
            info.st_nlink != 1 || (info.st_mode & 077) != 0 ||
            ::flock(fd, (entry.exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) != 0) {
            ::close(fd); ok = false; break;
        }
        entry.fds << fd;
    }
    ::close(dir);
    // Lock files are intentionally retained to avoid unlink/recreate races.
    return ok;
}
inline std::shared_ptr<Entry> acquire(const QStringList &paths, bool exclusive)
{
    const auto clean = normalized(paths, exclusive);
    for (const Entry *entry : entries()) {
        if (!exclusive && !entry->exclusive) continue;
        for (const QString &a : clean)
            for (const QString &b : entry->paths)
                if (inside(a, b) || inside(b, a)) return {};
    }
    auto lease = std::shared_ptr<Entry>(new Entry{clean, exclusive, {}}, [](Entry *e) {
        entries().removeAll(e); delete e;
    });
    if (!lockAcrossProcesses(*lease)) return {};
    entries().append(lease.get());
    return lease;
}
}
