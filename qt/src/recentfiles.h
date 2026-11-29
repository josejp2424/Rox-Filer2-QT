#pragma once

#include <QDateTime>
#include <QFile>
#include <QSettings>
#include <QtGlobal>
#include <QtCore/qnamespace.h>
#include <sys/stat.h>

// Linux timestamps, not access time: browsing a file must not make it recent.
// ctime catches copies preserving mtime, renames and metadata changes; lstat
// also recognizes new symlinks without using the target's timestamps.
namespace RoxRecent {
inline constexpr auto settingsKey = "display/recentMinutes";
inline constexpr int defaultMinutes = 5;
inline constexpr int maxMinutes = 1440;
inline constexpr int refreshMs = 5000;

inline int minutes(const QSettings &settings)
{
    bool ok = false;
    const int value = settings.value(QLatin1String(settingsKey), defaultMinutes).toInt(&ok);
    return ok ? qBound(0, value, maxMinutes) : defaultMinutes;
}

inline bool timestampIsRecent(qint64 stamp, qint64 now, int duration)
{
    return duration > 0 && stamp > 0 && stamp <= now &&
           now - stamp < qint64(duration) * 60000;
}

inline bool fileIsRecent(const QString &path, qint64 now, int duration)
{
    if (duration <= 0 || path.isEmpty()) return false;
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) return false;
    const auto ms = [](const timespec &time) {
        return qint64(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
    };
    return timestampIsRecent(ms(info.st_ctim), now, duration) ||
           timestampIsRecent(ms(info.st_mtim), now, duration);
}
} // namespace RoxRecent

constexpr int RoxRecentRole = Qt::UserRole + 40;
