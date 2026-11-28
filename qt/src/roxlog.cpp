#include "roxlog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>

#include <algorithm>
#include <unistd.h>

// Silent by default, like GTK3: only warnings reach stderr unless the
// diagnostic log is enabled.
Q_LOGGING_CATEGORY(roxRemote, "remote", QtWarningMsg)
Q_LOGGING_CATEGORY(roxCommand, "command", QtWarningMsg)

namespace RoxLog {

namespace {

constexpr int kMaxFiles = 5;
constexpr qint64 kMaxBytes = 2 * 1024 * 1024;

enum Level { Error = 0, Warning, Info, Debug, Trace };

QMutex g_mutex;
QFile *g_file = nullptr;
qint64 g_bytes = 0;
bool g_limitReported = false;
Level g_level = Debug;
QtMessageHandler g_previous = nullptr;

Level parseLevel(const QString &text)
{
    const QString t = text.toLower();
    if (t == QLatin1String("error")) return Error;
    if (t == QLatin1String("warning") || t == QLatin1String("warn")) return Warning;
    if (t == QLatin1String("info")) return Info;
    if (t == QLatin1String("trace")) return Trace;
    return Debug;
}

const char *levelName(Level level)
{
    switch (level) {
    case Error: return "ERROR";
    case Warning: return "WARNING";
    case Info: return "INFO";
    case Debug: return "DEBUG";
    case Trace: return "TRACE";
    }
    return "DEBUG";
}

Level fromQt(QtMsgType type)
{
    switch (type) {
    case QtCriticalMsg:
    case QtFatalMsg: return Error;
    case QtWarningMsg: return Warning;
    case QtInfoMsg: return Info;
    case QtDebugMsg: break;
    }
    return Debug;
}

// GTK3: g_date_time_format(now, "%Y-%m-%dT%H:%M:%S.%f%z").
QString timestamp()
{
    const QDateTime now = QDateTime::currentDateTime();
    const int offset = now.offsetFromUtc();
    const int minutes = qAbs(offset) / 60;
    return now.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss."))
        + QStringLiteral("%1").arg(now.time().msec() * 1000, 6, 10, QLatin1Char('0'))
        + (offset < 0 ? QLatin1Char('-') : QLatin1Char('+'))
        + QStringLiteral("%1%2").arg(minutes / 60, 2, 10, QLatin1Char('0')).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

bool isManagedName(const QString &name)
{
    return name.startsWith(QLatin1String("rox-qt-")) && name.endsWith(QLatin1String(".log"));
}

void writeLine(Level level, const QString &category, const QString &message)
{
    QMutexLocker locker(&g_mutex);
    if (!g_file || level > g_level)
        return;
    const QByteArray line = (timestamp()
        + QStringLiteral(" | pid=%1 | %2 | %3 | %4\n")
              .arg(getpid())
              .arg(QLatin1String(levelName(level)))
              .arg(category.isEmpty() || category == QLatin1String("default") ? QStringLiteral("general") : category)
              .arg(message)).toUtf8();
    if (g_bytes + line.size() > kMaxBytes) {
        if (!g_limitReported) {
            g_file->write("ROX diagnostic log reached the 2 MiB limit; further messages are suppressed.\n");
            g_file->flush();
            g_limitReported = true;
        }
        return;
    }
    g_file->write(line);
    g_file->flush();
    g_bytes += line.size();
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    writeLine(fromQt(type), QString::fromLatin1(context.category ? context.category : ""), message);
    // The terminal keeps showing only what it showed without the log.
    if (g_previous && type != QtDebugMsg && type != QtInfoMsg)
        g_previous(type, context, message);
}

bool rotate(const QString &directory, QString *error)
{
    QDir dir(directory);
    QFileInfoList files;
    for (const QFileInfo &info : dir.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        if (isManagedName(info.fileName()))
            files << info;
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        if (a.lastModified() != b.lastModified())
            return a.lastModified() < b.lastModified();
        return a.filePath() < b.filePath();
    });
    while (files.size() >= kMaxFiles) {
        if (!QFile::remove(files.first().filePath()) && files.first().exists()) {
            if (error) *error = QStringLiteral("Unable to remove old Rox-Filer2-QT log '%1'").arg(files.first().filePath());
            return false;
        }
        files.removeFirst();
    }
    return true;
}

} // namespace

QString defaultDirectory()
{
    const QString state = qEnvironmentVariable("XDG_STATE_HOME");
    const QString base = (!state.isEmpty() && QDir::isAbsolutePath(state))
        ? state : QDir::homePath() + QStringLiteral("/.local/state");
    return base + QStringLiteral("/rox-filer2-qt");
}

bool clearDefault(QString *error)
{
    QDir dir(defaultDirectory());
    if (!dir.exists())
        return true;
    for (const QFileInfo &info : dir.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        if (!isManagedName(info.fileName()))
            continue;
        if (!QFile::remove(info.filePath()) && info.exists()) {
            if (error) *error = QStringLiteral("Unable to remove ROX log '%1'").arg(info.filePath());
            return false;
        }
    }
    return true;
}

QString currentPath()
{
    QMutexLocker locker(&g_mutex);
    return g_file ? g_file->fileName() : QString();
}

bool enable(const QString &requestedPath, const QString &level, const QStringList &argv, QString *error)
{
    QString path;
    if (!requestedPath.isEmpty()) {
        path = QFileInfo(requestedPath).absoluteFilePath();
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
            if (error) *error = QStringLiteral("Unable to create log directory '%1'").arg(QFileInfo(path).absolutePath());
            return false;
        }
    } else {
        const QString dir = defaultDirectory();
        if (!QDir().mkpath(dir)) {
            if (error) *error = QStringLiteral("Unable to create ROX log directory '%1'").arg(dir);
            return false;
        }
        QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        if (!rotate(dir, error))
            return false;
        path = dir + QStringLiteral("/rox-qt-%1-%2.log")
                         .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")))
                         .arg(getpid());
    }
    auto *file = new QFile(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("Unable to open ROX log '%1': %2").arg(path, file->errorString());
        delete file;
        return false;
    }
    file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    {
        QMutexLocker locker(&g_mutex);
        g_file = file;
        g_bytes = 0;
        g_limitReported = false;
        g_level = level.isEmpty() ? Debug : parseLevel(level);
    }
    // Trace and debug both need Qt's debug messages; categories are enabled
    // here so qCDebug() output reaches the file.
    if (g_level >= Debug)
        QLoggingCategory::setFilterRules(QStringLiteral("*.debug=true\n*.info=true\nqt.*.debug=false\nqt.*.info=false"));
    else if (g_level == Info)
        QLoggingCategory::setFilterRules(QStringLiteral("*.info=true\nqt.*.info=false"));
    g_previous = qInstallMessageHandler(handler);
    writeLine(Info, QStringLiteral("startup"),
              QStringLiteral("technical log enabled; level=%1; file=%2")
                  .arg(QLatin1String(levelName(g_level)), path));
    for (int i = 0; i < argv.size(); ++i)
        writeLine(Debug, QStringLiteral("argv"), QStringLiteral("argv[%1]=%2").arg(i).arg(argv.at(i)));
    return true;
}

} // namespace RoxLog
