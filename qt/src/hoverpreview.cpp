#include "hoverpreview.h"

#include "roxoptions.h"

#include <QApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeDatabase>
#include <QPalette>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QWidget>
#include <QWindow>

#include <csignal>
#include <unistd.h>

Q_LOGGING_CATEGORY(roxHover, "hover", QtWarningMsg)

namespace {
constexpr auto kEnabledKey = "preview/hoverMedia";
constexpr auto kVideoKey = "preview/hoverVideo";
constexpr QSize kBoxSize(320, 180);   // 16:9; mpv letterboxes other ratios
constexpr int kGap = 18;              // pointer-to-box distance
}

HoverPreview *HoverPreview::instance()
{
    static HoverPreview *self = nullptr;
    if (!self)
        self = new HoverPreview(qApp);
    return self;
}

HoverPreview::HoverPreview(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(1000); // same delay as the GTK build
    connect(&m_timer, &QTimer::timeout, this, &HoverPreview::start);
    // A value saved by the Qt Options dialog wins; otherwise the GTK3 option
    // audio_hover_preview (default on), like the other ROX options.
    QSettings settings;
    if (settings.contains(QLatin1String(kEnabledKey)))
        m_enabled = settings.value(QLatin1String(kEnabledKey)).toBool();
    else
        m_enabled = RoxOptions::gtkOptionValue(QStringLiteral("audio_hover_preview")) != QLatin1String("0");
    // Qt-only option, off by default so the default behaviour stays GTK3's.
    m_videoEnabled = settings.value(QLatin1String(kVideoKey), false).toBool();
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        cancelPending();
        stop("quit");
        if (m_process)
            m_process->waitForFinished(1500);
    });
}

void HoverPreview::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    QSettings().setValue(QLatin1String(kEnabledKey), enabled);
    if (!enabled) {
        cancelPending();
        stop("disabled");
    }
}

void HoverPreview::setVideoEnabled(bool enabled)
{
    if (enabled == m_videoEnabled)
        return;
    m_videoEnabled = enabled;
    QSettings().setValue(QLatin1String(kVideoKey), enabled);
    if (!enabled) {
        cancelPending();
        stop("video preview disabled");
    }
}

void HoverPreview::cancelPending()
{
    m_timer.stop();
    m_pendingPath.clear();
    m_pendingVideo = false;
}

QString HoverPreview::activePath() const
{
    return m_pendingPath.isEmpty() ? m_playingPath : m_pendingPath;
}

static QString mimeName(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.isFile())
        return QString();
    static const QMimeDatabase db;
    return db.mimeTypeForFile(fi).name();
}

bool HoverPreview::isAudio(const QString &path)
{
    return mimeName(path).startsWith(QLatin1String("audio/"));
}

bool HoverPreview::isVideo(const QString &path)
{
    return mimeName(path).startsWith(QLatin1String("video/"));
}

QRect HoverPreview::videoBoxGeometry(const QPoint &pointer, const QRect &screen, const QSize &size)
{
    // Preferred: below-right of the pointer, like a tooltip. Otherwise flip
    // to the side and/or above that has room; finally clamp to the screen
    // and, if the clamp moved the box under the pointer, push it out again.
    QRect box(QPoint(pointer.x() + kGap, pointer.y() + kGap), size);
    if (box.right() > screen.right())
        box.moveRight(pointer.x() - kGap);
    if (box.bottom() > screen.bottom())
        box.moveBottom(pointer.y() - kGap);
    if (box.left() < screen.left())
        box.moveLeft(screen.left());
    if (box.top() < screen.top())
        box.moveTop(screen.top());
    if (box.contains(pointer)) {
        // Screen smaller than box + gap on both sides vertically: keep the
        // pointer clear horizontally instead.
        if (pointer.x() - screen.left() > screen.right() - pointer.x())
            box.moveRight(pointer.x() - kGap);
        else
            box.moveLeft(pointer.x() + kGap);
    }
    return box;
}

bool HoverPreview::canEmbedVideo() const
{
    // mpv --wid needs an X11 window id; on Wayland there is nothing to embed into.
    if (QGuiApplication::platformName() != QLatin1String("xcb"))
        return false;
    // Root window playing through run-as-spot: spot may not be allowed to draw
    // on root's display, which would leave an empty black box.
    if (::geteuid() == 0 && !QStandardPaths::findExecutable(QStringLiteral("run-as-spot")).isEmpty())
        return false;
    return true;
}

QWidget *HoverPreview::videoBox()
{
    if (m_box)
        return m_box;
    // A tooltip-like native window: no frame, no taskbar entry, no focus.
    // Not Qt::WindowTransparentForInput: with it mpv never maps its video
    // window inside the box (black box; tested under Xvfb with mpv 0.37).
    // The box never covers the pointer; moving the pointer onto it leaves
    // the file, which stops the preview. mpv ignores clicks (no bindings).
    auto *box = new QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    box->setObjectName(QStringLiteral("roxHoverVideo"));
    box->setAttribute(Qt::WA_ShowWithoutActivating);
    box->setAttribute(Qt::WA_NativeWindow);
    box->setAttribute(Qt::WA_DontCreateNativeAncestors);
    QPalette pal = box->palette();
    pal.setColor(QPalette::Window, Qt::black);
    box->setPalette(pal);
    box->setAutoFillBackground(true);
    box->resize(kBoxSize);
    m_box = box;
    return box;
}

void HoverPreview::hideVideoBox()
{
    if (m_box)
        m_box->hide();
}

// GTK3 audio_preview_consider(), plus video files when enabled.
void HoverPreview::consider(QObject *owner, const QString &path, const QPoint &globalPos)
{
    const bool audio = m_enabled && !path.isEmpty() && isAudio(path);
    const bool video = !audio && m_videoEnabled && !path.isEmpty() && isVideo(path);
    if (!audio && !video) {
        cancelPending();
        stop("not a media file to preview");
        return;
    }
    if (path == m_playingPath || path == m_pendingPath)
        return;

    cancelPending();
    stop("pointer on another media file");
    m_owner = owner;
    m_pendingPath = path;
    m_pendingVideo = video;
    m_pendingPos = globalPos;
    m_timer.start();
}

void HoverPreview::stopIfOwner(QObject *owner, const char *reason)
{
    if (!owner || m_owner == owner || !m_owner) {
        cancelPending();
        stop(reason);
    }
}

void HoverPreview::stop(const char *reason)
{
    ++m_generation;
    if (m_process && m_process->state() != QProcess::NotRunning) {
        qCDebug(roxHover) << "stopping preview of" << m_playingPath << "reason:" << reason;
        const qint64 pid = m_process->processId();
        // Negative PID: the whole process group (run-as-spot/su/mpv), never
        // an unrelated mpv instance owned by the user.
        if (pid > 0)
            ::kill(-static_cast<pid_t>(pid), SIGTERM);
    }
    hideVideoBox();
    m_playingPath.clear();
}

// GTK3 audio_preview_start_cb().
void HoverPreview::start()
{
    const QString path = m_pendingPath;
    const bool video = m_pendingVideo;
    const QPoint pointer = m_pendingPos;
    m_pendingPath.clear();
    m_pendingVideo = false;
    if (path.isEmpty() || !m_owner || !QFileInfo(path).isFile())
        return;
    if (video ? !m_videoEnabled : !m_enabled)
        return;

    const QString mpv = QStandardPaths::findExecutable(QStringLiteral("mpv"));
    if (mpv.isEmpty()) {
        qCDebug(roxHover) << "mpv is not installed; preview skipped";
        if (!m_warnedNoMpv) {
            m_warnedNoMpv = true;
            emit message(tr("mpv is not installed: audio preview on hover is unavailable."));
        }
        return;
    }

    const bool embed = video && canEmbedVideo();
    if (video && !embed && !m_warnedAudioOnly) {
        m_warnedAudioOnly = true;
        emit message(tr("This session cannot show video in the preview box: video files are previewed as sound only."));
    }

    QStringList args;
    if (embed) {
        QWidget *box = videoBox();
        QScreen *screen = QGuiApplication::screenAt(pointer);
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        const QRect area = screen ? screen->availableGeometry() : QRect(QPoint(0, 0), QSize(1024, 768));
        box->setGeometry(videoBoxGeometry(pointer, area, kBoxSize));
        box->show();
        box->raise();
        // --wid is added by launch(): the X window only exists once the box
        // is exposed, and Qt may replace the window it created first while
        // showing a tooltip-type window (the early winId() was a destroyed
        // window: BadDrawable/BadWindow in mpv, found under Xvfb).
        args // gpu first; plain X11 output when the GPU output cannot draw
             // into a foreign window (some drivers), instead of a black box.
             << QStringLiteral("--vo=gpu,x11")
             << QStringLiteral("--hwdec=auto-safe")
             << QStringLiteral("--no-osc") << QStringLiteral("--osd-level=0")
             << QStringLiteral("--no-input-default-bindings") << QStringLiteral("--input-vo-keyboard=no")
             << QStringLiteral("--input-cursor=no") << QStringLiteral("--cursor-autohide=no")
             << QStringLiteral("--keep-open=no");
    } else {
        args << QStringLiteral("--no-video") << QStringLiteral("--audio-display=no");
    }
    args << QStringLiteral("--really-quiet") << QStringLiteral("--no-terminal")
         << QStringLiteral("--") << path;

    QString program = mpv;
    // Same rule as the GTK build: the real run-as-spot script decides whether
    // it has to switch from root to spot; for normal users it just execs.
    const QString runAsSpot = QStandardPaths::findExecutable(QStringLiteral("run-as-spot"));
    if (!runAsSpot.isEmpty()) {
        args.prepend(mpv);
        program = runAsSpot;
    }

    m_playingPath = path;
    launch(program, args, path, embed, m_generation, 0);
}

// mpv may only start once the box exists on the X server: with --wid on a
// window that is not there yet it fails with BadDrawable/BadWindow and exits
// (found under Xvfb in 1.0.16 development). Wait for the box to be exposed.
void HoverPreview::launch(const QString &program, const QStringList &args, const QString &path, bool embed,
                          int generation, int attempt)
{
    if (generation != m_generation || m_playingPath != path)
        return;   // stopped or replaced while waiting
    if (embed) {
        QWindow *window = m_box ? m_box->windowHandle() : nullptr;
        if (!window || !window->isExposed()) {
            if (attempt >= 50) {   // one second: give up, play the sound only
                qCDebug(roxHover) << "preview box never became visible; playing sound only";
                hideVideoBox();
                QStringList audio{QStringLiteral("--no-video"), QStringLiteral("--audio-display=no")};
                const int dashes = args.indexOf(QStringLiteral("--really-quiet"));
                audio << args.mid(dashes);
                if (program != args.value(0) && !args.isEmpty() && !args.first().startsWith(QLatin1Char('-')))
                    audio.prepend(args.first());   // run-as-spot <mpv> ...
                launch(program, audio, path, false, generation, 0);
                return;
            }
            QTimer::singleShot(20, this, [this, program, args, path, embed, generation, attempt] {
                launch(program, args, path, embed, generation, attempt + 1);
            });
            return;
        }
    }
    QStringList finalArgs = args;
    if (embed) {
        // After "run-as-spot <mpv>" when present, otherwise first.
        const int at = (!finalArgs.isEmpty() && !finalArgs.first().startsWith(QLatin1Char('-'))) ? 1 : 0;
        finalArgs.insert(at, QStringLiteral("--wid=%1").arg(quintptr(m_box->windowHandle()->winId())));
    }

    auto *process = new QProcess(this);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    process->setWorkingDirectory(QFileInfo(path).absolutePath());
    process->setChildProcessModifier([] { ::setpgid(0, 0); });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        qCDebug(roxHover) << "player finished code" << code << "status" << status;
        if (m_process == process) {
            m_playingPath.clear();
            hideVideoBox();
        }
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        qCDebug(roxHover) << "player failed to start" << process->errorString();
        if (m_process == process) {
            m_playingPath.clear();
            hideVideoBox();
        }
        process->deleteLater();
    });

    m_process = process;
    qCDebug(roxHover) << "start" << (embed ? "video" : "audio") << program << finalArgs;
    process->start(program, finalArgs);
}
