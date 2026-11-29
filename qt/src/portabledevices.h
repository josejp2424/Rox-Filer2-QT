#pragma once

/*
 * ROX-Filer2-QT portable devices — a port of the GTK3 Rox-Filer2 drives.c
 * portable-device support (2.12.2-95 .. 2.14.0-6), without GVfs.
 *
 *  - Android/MTP via simple-mtpfs (--list-devices / --device N) or jmtpfs,
 *    PTP cameras via gphoto2 --auto-detect + gphotofs, and iPhone/iPad via
 *    idevice_id (+ ideviceinfo for the name) + ifuse --udid.
 *  - Everything is a runtime helper: nothing here links libmtp, libgphoto2
 *    or libimobiledevice, so missing mobile stacks never prevent building or
 *    starting.  A missing helper simply means that kind of device is not
 *    offered.
 *  - Already mounted non-block filesystems below /media, and any mount made by
 *    one of those helpers, are listed too so they can be opened and unmounted.
 *  - Mount points: root -> /media; a normal user -> /media/$USER when it is
 *    writable, otherwise $XDG_RUNTIME_DIR/rox-filer2-media.  The leaf is
 *    <safe label>-<g_str_hash(device) & 0xffff>, exactly like GTK3, so both
 *    builds use the same directory for the same device.
 *  - Helpers are only woken when sysfs shows a USB still-image interface
 *    (class 06, used by MTP and PTP) or an Apple device (vendor 05ac), and
 *    addressed MTP/iOS devices can be discovered individually.
 */

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class QThread;
class QSocketNotifier;

namespace PortableDevices {

struct Device
{
    QString id;          // mtp:simple:N, mtp:jmtpfs:bus,dev (or first), ios:<udid>, ptp:gphoto:first,
                         // or the mount source of an already mounted filesystem
    QString label;
    QString fsType;
    QString transport;   // mtp | ios | ptp | media
    QString mountPoint;  // empty when not mounted

    bool isMounted() const { return !mountPoint.isEmpty(); }
    // A device that can be mounted by a helper (not merely a listed mount).
    bool canMount() const;
    // Stable identity while it is listed: the mount point, else the id.
    QString key() const { return mountPoint.isEmpty() ? id : mountPoint; }
    // Theme icon names, most specific first (GTK3 drive_icon_names_for_kind).
    QStringList iconNames() const;
    // "Android / MTP", "Camera (PTP)", "iPhone / iPad", "Media".
    QString transportName() const;
};
using List = QList<Device>;

// Translated section title shown above the devices ("Portable Devices").
QString sectionTitle();

// One string that changes whenever the visible list changes.
QString signature(const List &devices);

// Only the mounted entries, read from /proc/self/mounts (fast, no helpers).
List mounted();

// Full discovery: mounted() plus the helper programs.  May block for a few
// seconds per helper: call it outside the GUI thread (Monitor does).
List scan();

// Mount with the matching helper.  Asynchronous; `done` receives the mount
// point, or an empty string and a translated error.
void mount(QObject *owner, const Device &device,
           std::function<void(const QString &mountPoint, const QString &error)> done);

// fusermount3 -u, fusermount -u, then umount, like GTK3.  A device that is not
// mounted counts as success.  Only an empty directory created and tracked by
// this process is removed afterwards.
void unmount(QObject *owner, const Device &device,
             std::function<void(bool ok, const QString &error)> done);

// One shared scanner per process: every window and the desktop see the same
// snapshot, and only one discovery runs at a time.
class Monitor final : public QObject
{
    Q_OBJECT
public:
    static Monitor *instance();
    ~Monitor() override;
    List devices() const { return m_devices; }
    // Device by key() or id, from the current snapshot.
    bool find(const QString &keyOrId, Device *out) const;
    void requestScan();

signals:
    void changed();

private:
    explicit Monitor(QObject *parent = nullptr);
    void poll();
    void finishScan(const List &result);

    List m_devices;
    QString m_signature;
    QString m_usbSignature;
    QString m_mountSignature;
    QThread *m_worker = nullptr;
    bool m_rescan = false;
    int m_ticks = -1;
    int m_usbEventFd = -1;
    QSocketNotifier *m_usbNotifier = nullptr;
};

// Pure helpers, exposed for the regression tests.
namespace detail {
struct Environment
{
    QString procMounts = QStringLiteral("/proc/self/mounts");
    QString usbDevices = QStringLiteral("/sys/bus/usb/devices");
    QString path;        // empty: the process PATH
    int timeoutMs = 4000;
};
List parseMounts(const QByteArray &mounts);
QString unescapeMountField(const QByteArray &field);
List parseSimpleMtpfs(const QString &output);
List parseJmtpfsDevices(const QString &output);
QString parseJmtpfs(const QString &output);          // label of the first device
QStringList parseIdeviceId(const QString &output);   // UDIDs
QString parseGphotoAutoDetect(const QString &output); // first camera model
quint32 gStrHash(const QByteArray &text);            // GLib g_str_hash()
QString safeComponent(const QString &text);
QString mountRoot();
QString mountTarget(const QString &root, const Device &device);
bool usbHasStillImage(const QString &usbDevices);
bool usbHasApple(const QString &usbDevices);
List scan(const Environment &environment);
bool isMountPoint(const QString &path, const QString &procMounts = QString());
bool knownHelperType(const QString &fsType, const QString &source);
} // namespace detail

} // namespace PortableDevices
