// 1.0.20: undo of file operations (Edit → Undo, Ctrl+Z). Offscreen test.
// Each operation is recorded with the identity of what it produced; undo
// reverts it only while that identity is unchanged.

#include "fileops.h"
#include "fileundo.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

namespace {
int dialogsClosed = 0;

void pump(int ms)
{
    for (int i = 0; i < ms / 10; ++i) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(10);
    }
}

bool waitFor(const std::function<bool()> &condition, int ms = 8000)
{
    for (int i = 0; i < ms / 20; ++i) {
        if (condition()) return true;
        pump(20);
    }
    return condition();
}

bool writeFile(const QString &path, const QByteArray &data = "undo test\n")
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool exists(const QString &path)
{
    struct stat st {};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

bool transfer(const QStringList &sources, const QString &dest, bool move)
{
    bool done = false;
    FileOps::transfer(nullptr, sources, dest, move, [&](bool) { done = true; });
    return waitFor([&] { return done; }, 15000);
}

// Undo shows a modal box for items that changed; close it and count it.
void autoCloseDialogs()
{
    auto *timer = new QTimer(qApp);
    timer->setInterval(30);
    QObject::connect(timer, &QTimer::timeout, [] {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (auto *box = qobject_cast<QMessageBox *>(w); box && box->isVisible()) {
                ++dialogsClosed;
                box->done(QMessageBox::Ok);
            }
        }
    });
    timer->start();
}
} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_DATA_HOME", (home.path() + "/.local/share").toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Qt 6.4 cannot create the home Trash when ~/.local/share is missing.
    QDir().mkpath(home.path() + "/.local/share");
    QApplication app(argc, argv);
    autoCloseDialogs();
    FileUndo *undo = FileUndo::instance();
    CHECK(!undo->canUndo());

    const QString a = home.filePath("a");
    const QString b = home.filePath("b");
    QDir().mkpath(a);
    QDir().mkpath(b);

    // --- copy: undo sends the copy to the Trash, the source stays.
    const QString file = a + "/nota.txt";
    CHECK(writeFile(file));
    CHECK(transfer({file}, b, false));
    CHECK(exists(b + "/nota.txt"));
    CHECK(undo->canUndo() && undo->undoText() == QStringLiteral("Undo Copy"));
    undo->undo(nullptr);
    CHECK(!exists(b + "/nota.txt"));
    CHECK(exists(file));
    CHECK(QDir(home.path() + "/.local/share/Trash/files").entryList(QDir::NoDotAndDotDot | QDir::AllEntries).contains("nota.txt"));

    // --- move: undo moves it back.
    CHECK(transfer({file}, b, true));
    CHECK(!exists(file) && exists(b + "/nota.txt"));
    CHECK(undo->undoText() == QStringLiteral("Undo Move"));
    undo->undo(nullptr);
    CHECK(waitFor([&] { return exists(file); }));
    CHECK(!exists(b + "/nota.txt"));

    // --- a folder moved and then given new contents still goes back whole.
    const QString folder = a + "/carpeta";
    QDir().mkpath(folder);
    CHECK(writeFile(folder + "/dentro.txt"));
    CHECK(transfer({folder}, b, true));
    CHECK(writeFile(b + "/carpeta/nuevo.txt"));
    undo->undo(nullptr);
    CHECK(waitFor([&] { return exists(folder + "/nuevo.txt"); }));
    CHECK(exists(folder + "/dentro.txt") && !exists(b + "/carpeta"));

    // --- a copy edited afterwards is NOT trashed by undo.
    CHECK(transfer({file}, b, false));
    QThread::msleep(20);
    CHECK(writeFile(b + "/nota.txt", "edited after the copy, keep me\n"));
    const int before = dialogsClosed;
    undo->undo(nullptr);
    pump(100);
    CHECK(readFile(b + "/nota.txt") == "edited after the copy, keep me\n");
    CHECK(dialogsClosed == before + 1); // "changed after the operation"
    QFile::remove(b + "/nota.txt");

    // --- move to Trash: undo restores it.
    CHECK(FileOps::moveToTrash({file}).isEmpty());
    CHECK(!exists(file));
    CHECK(undo->undoText() == QStringLiteral("Undo Move to Trash"));
    undo->undo(nullptr);
    CHECK(waitFor([&] { return exists(file); }));
    CHECK(readFile(file) == "undo test\n");

    // --- trash, then something else takes the name: nothing is overwritten.
    CHECK(FileOps::moveToTrash({file}).isEmpty());
    CHECK(writeFile(file, "new file with the same name\n"));
    undo->undo(nullptr);
    pump(200);
    CHECK(readFile(file) == "new file with the same name\n");

    // --- links: undo removes only the link.
    CHECK(FileOps::createLinksIn(nullptr, {file}, b, true));
    CHECK(QFileInfo(b + "/nota.txt").isSymLink());
    CHECK(undo->undoText() == QStringLiteral("Undo Link"));
    undo->undo(nullptr);
    CHECK(!exists(b + "/nota.txt") && exists(file));

    // --- new folder: removed only while empty.
    const QString created = a + "/Nueva";
    QDir().mkdir(created);
    FileUndo::Step step;
    CHECK(FileUndo::makeStep(QString(), created, &step));
    undo->record(FileUndo::Kind::CreateFolder, {step});
    undo->undo(nullptr);
    CHECK(!exists(created));
    QDir().mkdir(created);
    CHECK(FileUndo::makeStep(QString(), created, &step));
    undo->record(FileUndo::Kind::CreateFolder, {step});
    CHECK(writeFile(created + "/importante.txt"));
    undo->undo(nullptr);
    pump(100);
    CHECK(exists(created + "/importante.txt"));

    // --- rename: back to the old name, unless the old name is taken again.
    const QString renamed = a + "/renombrado.txt";
    CHECK(QFile::rename(file, renamed));
    CHECK(FileUndo::makeStep(file, renamed, &step));
    undo->record(FileUndo::Kind::Rename, {step});
    CHECK(undo->undoText() == QStringLiteral("Undo Rename"));
    undo->undo(nullptr);
    CHECK(exists(file) && !exists(renamed));

    // --- move between devices: same tracked job, data back at the origin.
    const QString shm = QStringLiteral("/dev/shm");
    struct stat homeStat {}, shmStat {};
    if (::stat(QFile::encodeName(home.path()).constData(), &homeStat) == 0 &&
        ::stat(QFile::encodeName(shm).constData(), &shmStat) == 0 &&
        homeStat.st_dev != shmStat.st_dev && QFileInfo(shm).isWritable()) {
        QTemporaryDir other(shm + "/rox-undo-XXXXXX");
        CHECK(transfer({file}, other.path(), true));
        CHECK(!exists(file) && exists(other.path() + "/nota.txt"));
        undo->undo(nullptr);
        CHECK(waitFor([&] { return exists(file); }, 15000));
        CHECK(!exists(other.path() + "/nota.txt"));
        CHECK(readFile(file) == "new file with the same name\n");
    } else {
        std::printf("undo: cross-device check SKIPPED (no separate tmpfs)\n");
    }

    // --- the stack is bounded.
    for (int i = 0; i < FileUndo::maxDepth + 10; ++i) {
        CHECK(FileUndo::makeStep(QString(), file, &step));
        undo->record(FileUndo::Kind::CreateFile, {step});
    }
    CHECK(undo->depth() == FileUndo::maxDepth);
    undo->clear();
    CHECK(!undo->canUndo() && undo->undoText() == QStringLiteral("Undo"));

    if (failures == 0) std::printf("undo: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
