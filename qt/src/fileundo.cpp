#include "fileundo.h"

#include "deviceoperationguard.h"
#include "fileops.h"
#include "transferprogress.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QWidget>

#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace {

bool lstatPath(const QString &path, struct stat *st)
{
    return ::lstat(QFile::encodeName(path).constData(), st) == 0;
}

bool existsOrLink(const QString &path)
{
    struct stat st {};
    return lstatPath(path, &st);
}

QString listForMessage(const QStringList &items)
{
    QStringList shown = items.mid(0, 12);
    if (items.size() > shown.size())
        shown << QStringLiteral("…");
    return shown.join(QLatin1Char('\n'));
}

} // namespace

FileUndo *FileUndo::instance()
{
    static FileUndo *undo = new FileUndo(QCoreApplication::instance());
    return undo;
}

bool FileUndo::makeStep(const QString &from, const QString &to, Step *step)
{
    struct stat st {};
    if (!step || to.isEmpty() || !lstatPath(to, &st))
        return false;
    step->from = from.isEmpty() ? QString() : QDir::cleanPath(from);
    step->to = QDir::cleanPath(to);
    step->device = quint64(st.st_dev);
    step->inode = quint64(st.st_ino);
    step->directory = S_ISDIR(st.st_mode);
    if (S_ISREG(st.st_mode)) {
        step->size = qint64(st.st_size);
        step->mtimeNs = qint64(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
    }
    if (S_ISLNK(st.st_mode)) {
        // The exact value of the link (relative links stay relative).
        char buffer[4096];
        const ssize_t length = ::readlink(QFile::encodeName(to).constData(), buffer, sizeof(buffer) - 1);
        if (length >= 0)
            step->linkTarget = QFile::decodeName(QByteArray(buffer, int(length)));
    }
    return true;
}

void FileUndo::record(Kind kind, const QList<Step> &steps)
{
    if (steps.isEmpty())
        return;
    m_stack.append(Entry{kind, steps});
    while (m_stack.size() > maxDepth)
        m_stack.removeFirst();
    emit changed();
}

void FileUndo::clear()
{
    if (m_stack.isEmpty())
        return;
    m_stack.clear();
    emit changed();
}

QString FileUndo::undoText() const
{
    if (m_stack.isEmpty())
        return tr("Undo");
    switch (m_stack.constLast().kind) {
    case Kind::Copy: return tr("Undo Copy");
    case Kind::Move: return tr("Undo Move");
    case Kind::Trash: return tr("Undo Move to Trash");
    case Kind::Rename: return tr("Undo Rename");
    case Kind::CreateFolder: return tr("Undo New Folder");
    case Kind::CreateFile: return tr("Undo New File");
    case Kind::Link: return tr("Undo Link");
    }
    return tr("Undo");
}

bool FileUndo::sameObject(const Step &step, bool checkContent)
{
    struct stat st {};
    if (!lstatPath(step.to, &st))
        return false;
    if (quint64(st.st_dev) != step.device || quint64(st.st_ino) != step.inode)
        return false;
    if (checkContent && S_ISREG(st.st_mode)) {
        const qint64 mtime = qint64(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
        if (qint64(st.st_size) != step.size || mtime != step.mtimeNs)
            return false;
    }
    return true;
}

void FileUndo::undo(QWidget *parent)
{
    if (m_stack.isEmpty())
        return;
    const Entry entry = m_stack.takeLast();
    emit changed();

    QStringList changedItems;
    QStringList errors;
    QStringList restored;
    // Revert in the reverse order of the operation.
    QList<Step> steps = entry.steps;
    std::reverse(steps.begin(), steps.end());

    switch (entry.kind) {
    case Kind::Rename:
        for (const Step &s : std::as_const(steps)) {
            if (!sameObject(s, false) || existsOrLink(s.from)) { changedItems << s.to; continue; }
            const bool ok = s.directory ? QDir().rename(s.to, s.from) : QFile::rename(s.to, s.from);
            if (ok) restored << s.from;
            else errors << s.to;
        }
        break;
    case Kind::CreateFolder:
        for (const Step &s : std::as_const(steps)) {
            // Only an empty folder is removed: anything put inside is kept.
            if (!sameObject(s, false) || !QDir(s.to).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System |
                                                              QDir::NoDotAndDotDot)) {
                changedItems << s.to;
                continue;
            }
            if (!QDir().rmdir(s.to)) errors << s.to;
        }
        break;
    case Kind::CreateFile:
        for (const Step &s : std::as_const(steps)) {
            if (!sameObject(s, true)) { changedItems << s.to; continue; }
            if (!QFile::remove(s.to)) errors << s.to;
        }
        break;
    case Kind::Link:
        for (const Step &s : std::as_const(steps)) {
            const QByteArray encoded = QFile::encodeName(s.to);
            char buffer[4096];
            const ssize_t length = ::readlink(encoded.constData(), buffer, sizeof(buffer) - 1);
            const QString value = length >= 0 ? QFile::decodeName(QByteArray(buffer, int(length))) : QString();
            if (!sameObject(s, false) || length < 0 || value != s.linkTarget) { changedItems << s.to; continue; }
            if (::unlink(encoded.constData()) != 0) errors << s.to;
        }
        break;
    case Kind::Copy: {
        // The copies go to the Trash (recoverable), never deleted outright.
        QStringList copies;
        for (const Step &s : std::as_const(steps)) {
            if (!sameObject(s, true)) { changedItems << s.to; continue; }
            copies << s.to;
        }
        if (!copies.isEmpty()) {
            const QStringList failed = FileOps::moveToTrash(copies, false);
            for (const QString &name : failed) errors << name;
        }
        break;
    }
    case Kind::Trash: {
        QStringList trashed;
        QStringList originals;
        for (const Step &s : std::as_const(steps)) {
            if (!sameObject(s, false) || existsOrLink(s.from)) { changedItems << s.from; continue; }
            trashed << s.to;
            originals << s.from;
        }
        if (!trashed.isEmpty()) {
            FileOps::restoreFromTrash(parent, trashed, [originals] {
                QStringList back;
                for (const QString &path : originals)
                    if (existsOrLink(path)) back << path;
                if (!back.isEmpty()) emit FileOps::events()->destinationsCreated(back);
            });
        }
        break;
    }
    case Kind::Move:
        if (!startMoveBack(parent, steps, &changedItems)) {
            m_stack.append(entry); // device busy: keep it for another try
            emit changed();
            QMessageBox::warning(parent, tr("Undo"),
                QCoreApplication::translate("PortableDevices",
                                            "The device is busy. Try again when the operation finishes."));
            return;
        }
        break;
    }

    if (!restored.isEmpty())
        emit FileOps::events()->destinationsCreated(restored);
    if (!changedItems.isEmpty())
        QMessageBox::information(parent, tr("Undo"),
            tr("These items changed after the operation and were left as they are:\n%1")
                .arg(listForMessage(changedItems)));
    if (!errors.isEmpty())
        QMessageBox::warning(parent, tr("Undo"), tr("Could not undo:\n%1").arg(listForMessage(errors)));
}

bool FileUndo::startMoveBack(QWidget *parent, const QList<Step> &steps, QStringList *changedItems)
{
    QList<QStringList> commands;
    QList<TransferProgress::Item> tracked;
    QStringList origins;
    QStringList leasePaths;
    for (const Step &s : steps) {
        const QString originDir = QFileInfo(s.from).absolutePath();
        if (!sameObject(s, false) || existsOrLink(s.from) || !QFileInfo(originDir).isDir()) {
            *changedItems << s.to;
            continue;
        }
        struct stat itemStat {};
        struct stat dirStat {};
        const bool sameDevice = lstatPath(s.to, &itemStat)
            && ::stat(QFile::encodeName(originDir).constData(), &dirStat) == 0
            && itemStat.st_dev == dirStat.st_dev;
        // Between devices this writes bytes: same tracked progress as a move.
        if (!sameDevice)
            tracked << TransferProgress::Item{s.to, s.from};
        commands << QStringList{QStringLiteral("mv"), QStringLiteral("--"), s.to, s.from};
        origins << s.from;
        leasePaths << s.to << s.from;
    }
    if (commands.isEmpty())
        return true;
    auto lease = DeviceOperationGuard::acquire(leasePaths, false);
    if (!lease)
        return false;
    QPointer<QWidget> guard(parent);
    auto finished = [guard, origins, lease](bool, const QString &errors) {
        if (!errors.isEmpty())
            QMessageBox::warning(guard, FileUndo::tr("Undo"), FileUndo::tr("Could not undo:\n%1").arg(errors));
        QStringList back;
        for (const QString &path : origins)
            if (existsOrLink(path)) back << path;
        if (!back.isEmpty()) emit FileOps::events()->destinationsCreated(back);
    };
    const QString title = QCoreApplication::translate("FileOps", "Moving…");
    if (tracked.isEmpty())
        FileJob::run(parent, title, commands, finished);
    else
        FileJob::runTracked(parent, title, commands, new TransferProgress(tracked), finished);
    return true;
}
