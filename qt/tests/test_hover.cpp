// 1.0.16: hover preview. Audio as GTK3 (on by default), video optional (off
// by default) in a box that never covers the pointer.

#include "hoverpreview.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QRect>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(home.path() + QStringLiteral("/config")));
    qputenv("XDG_CONFIG_DIRS", QFile::encodeName(home.path() + QStringLiteral("/etc")));
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ROX-Filer2"));
    QCoreApplication::setApplicationName(QStringLiteral("rox-filer2-qt-hover-test"));

    // Defaults: audio on (GTK3 audio_hover_preview), video off (Qt only).
    HoverPreview *preview = HoverPreview::instance();
    CHECK(preview->isEnabled());
    CHECK(!preview->isVideoEnabled());

    // MIME classification by name, as GTK3 does for these extensions.
    const QString dir = home.path();
    for (const char *name : {"a.mp3", "b.ogg", "c.mp4", "d.mkv", "e.txt"}) {
        QFile f(QDir(dir).filePath(QString::fromLatin1(name)));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    CHECK(HoverPreview::isAudio(dir + QStringLiteral("/a.mp3")));
    CHECK(HoverPreview::isAudio(dir + QStringLiteral("/b.ogg")));
    CHECK(HoverPreview::isVideo(dir + QStringLiteral("/c.mp4")));
    CHECK(HoverPreview::isVideo(dir + QStringLiteral("/d.mkv")));
    CHECK(!HoverPreview::isAudio(dir + QStringLiteral("/e.txt")));
    CHECK(!HoverPreview::isVideo(dir + QStringLiteral("/e.txt")));
    CHECK(!HoverPreview::isVideo(dir));   // a folder is never media

    // With video off, a video file does not even become pending.
    preview->consider(&app, dir + QStringLiteral("/c.mp4"), QPoint(10, 10));
    CHECK(preview->activePath().isEmpty());
    preview->setVideoEnabled(true);
    preview->consider(&app, dir + QStringLiteral("/c.mp4"), QPoint(10, 10));
    CHECK(preview->activePath() == dir + QStringLiteral("/c.mp4"));
    preview->stopIfOwner(&app, "test");
    CHECK(preview->activePath().isEmpty());
    preview->setVideoEnabled(false);

    // The box: inside the screen and never containing the pointer, also at
    // every edge and corner.
    const QSize box(320, 180);
    const QList<QRect> screens = {QRect(0, 0, 1366, 768), QRect(1366, 0, 1920, 1080), QRect(0, 0, 800, 400)};
    for (const QRect &screen : screens) {
        for (int x = screen.left(); x <= screen.right(); x += 37) {
            for (int y = screen.top(); y <= screen.bottom(); y += 29) {
                const QPoint p(x, y);
                const QRect r = HoverPreview::videoBoxGeometry(p, screen, box);
                CHECK(!r.contains(p));
                CHECK(screen.contains(r) || screen.width() < box.width() + 40);
                if (r.contains(p) || !screen.contains(r)) {
                    std::fprintf(stderr, "  pointer %d,%d screen %d,%d %dx%d box %d,%d\n", x, y, screen.x(),
                                 screen.y(), screen.width(), screen.height(), r.x(), r.y());
                    return 1;
                }
            }
        }
    }
    // Usual case: below-right of the pointer, like a tooltip.
    CHECK(HoverPreview::videoBoxGeometry(QPoint(100, 100), QRect(0, 0, 1366, 768), box).topLeft() ==
          QPoint(118, 118));

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("hover preview checks passed\n");
    return 0;
}
