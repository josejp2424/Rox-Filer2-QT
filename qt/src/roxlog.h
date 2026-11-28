#pragma once

/*
 * ROX-Filer2-QT - technical diagnostic log, the Qt counterpart of GTK3
 * debug_log.c. Disabled by default. Enabled with --debug, --log-file or
 * --log-level; the default location follows XDG:
 *   $XDG_STATE_HOME/rox-filer2-qt/   or   ~/.local/state/rox-filer2-qt/
 * Five files are kept, each limited to 2 MiB. Line format, as GTK3:
 *   2026-11-25T10:43:00.123456-0300 | pid=123 | INFO | remote | message
 * A separate directory from the GTK3 build keeps --clear-logs of one edition
 * from deleting the other edition's logs.
 */

#include <QLoggingCategory>
#include <QString>
#include <QStringList>

Q_DECLARE_LOGGING_CATEGORY(roxRemote)
Q_DECLARE_LOGGING_CATEGORY(roxCommand)

namespace RoxLog {

QString defaultDirectory();

// Removes the automatically managed logs (rox-qt-*.log). Returns false and
// fills *error on failure.
bool clearDefault(QString *error);

// Opens the log and installs the Qt message handler. `level` is one of
// error, warning (warn), info, debug, trace; empty means debug.
bool enable(const QString &requestedPath, const QString &level, const QStringList &argv, QString *error);

QString currentPath();

} // namespace RoxLog
