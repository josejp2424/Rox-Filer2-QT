#pragma once

/*
 * ROX-Filer2-QT - play media while the pointer rests on a file.
 *
 * Audio: port of filer.c audio_preview_* from the GTK3 build (Rox-Filer2
 * 2.14), unchanged since 1.0.15:
 *   - audio files (MIME media type "audio"), 1 second delay
 *   - mpv --no-video --audio-display=no, no window at all
 *   - mpv in its own process group, stopped with kill(-pgid) so the whole
 *     run-as-spot -> su -> mpv chain dies (Puppy/EssoraPup root sessions)
 *   - only one preview at a time, global to the application
 *
 * Video (Qt edition only, off by default, 1.0.16): video files play with
 * sound in a small box next to the pointer. mpv draws into that box (--wid),
 * so it stays a separate process: a broken video crashes mpv, not the filer.
 * The box never covers the pointer and takes no focus. Without an
 * X11/XLibre window to draw into (Wayland), or in a root window that plays
 * through run-as-spot (spot may not draw on root's display), the video is
 * previewed as sound only, never as an empty black box.
 */

#include <QLoggingCategory>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QTimer>

Q_DECLARE_LOGGING_CATEGORY(roxHover)

class QProcess;
class QWidget;

class HoverPreview final : public QObject
{
    Q_OBJECT
public:
    static HoverPreview *instance();

    bool isEnabled() const { return m_enabled; }          // audio (GTK3 option)
    void setEnabled(bool enabled);
    bool isVideoEnabled() const { return m_videoEnabled; } // video (Qt option)
    void setVideoEnabled(bool enabled);

    /* Called when the item under the pointer changes. */
    void consider(QObject *owner, const QString &path, const QPoint &globalPos = QPoint());
    void stopIfOwner(QObject *owner, const char *reason = "owner");
    void stop(const char *reason = "stop");

    // The file being played or waiting for the delay (empty when idle).
    QString activePath() const;

    // GTK3 audio_preview_item_is_audio(): exposed for tests.
    static bool isAudio(const QString &path);
    static bool isVideo(const QString &path);

    // Where the video box goes: beside the pointer, inside `screen`, never
    // containing the pointer. Exposed for tests.
    static QRect videoBoxGeometry(const QPoint &pointer, const QRect &screen, const QSize &size);

signals:
    void message(const QString &text);

private:
    explicit HoverPreview(QObject *parent = nullptr);
    void start();
    void launch(const QString &program, const QStringList &args, const QString &path, bool embed,
                int generation, int attempt);
    void cancelPending();
    QWidget *videoBox();
    void hideVideoBox();
    bool canEmbedVideo() const;

    QTimer m_timer;
    QString m_pendingPath;
    bool m_pendingVideo = false;
    QPoint m_pendingPos;
    QString m_playingPath;
    QPointer<QObject> m_owner;
    QPointer<QProcess> m_process;
    QPointer<QWidget> m_box;
    bool m_enabled = true;
    bool m_videoEnabled = false;
    bool m_warnedNoMpv = false;
    bool m_warnedAudioOnly = false;
    int m_generation = 0;   // bumped by stop(): cancels a launch still waiting
};
