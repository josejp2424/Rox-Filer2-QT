// 1.0.17: portable devices (Android/MTP, PTP cameras, iPhone/iPad), a port of
// GTK3 drives.c without GVfs.  Fake helper programs stand in for simple-mtpfs,
// jmtpfs, gphoto2, idevice_id and friends, so no phone or FUSE is needed.
#include "portabledevices.h"
#include "deviceoperationguard.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <unistd.h>

using namespace PortableDevices;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static bool writeFile(const QString &path, const QByteArray &data, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.write(data);
    file.close();
    if (executable)
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                            QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                            QFileDevice::ReadOther | QFileDevice::ExeOther);
    return true;
}

static bool script(const QString &dir, const QString &name, const QByteArray &body)
{
    return writeFile(dir + QLatin1Char('/') + name, "#!/bin/sh\n" + body + "\n", true);
}

static const Device *byId(const List &list, const QString &id)
{
    for (const Device &d : list)
        if (d.id == id) return &d;
    return nullptr;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // --- Same directory names as GTK3 (GLib g_str_hash + safe component).
    CHECK(detail::gStrHash("mtp:simple:0") == 2176073828u);
    CHECK(detail::gStrHash("mtp:jmtpfs:first") == 4064632678u);
    CHECK(detail::gStrHash("ptp:gphoto:first") == 651578214u);
    CHECK(detail::gStrHash("ios:00008030-001A2B3C4D5E802E") == 3557783023u);
    CHECK(detail::gStrHash(QStringLiteral("ios:José").toUtf8()) == 1256228130u);  // signed chars
    CHECK(detail::safeComponent(QStringLiteral("Google Pixel 7 (MTP)")) == QStringLiteral("Google_Pixel_7_MTP_"));
    CHECK(detail::safeComponent(QStringLiteral("José")) == QStringLiteral("Jos_"));
    CHECK(detail::safeComponent(QString()) == QStringLiteral("portable-device"));
    Device pixel;
    pixel.id = QStringLiteral("mtp:simple:0");
    pixel.label = QStringLiteral("Pixel 7");
    CHECK(detail::mountTarget(QStringLiteral("/media/jose"), pixel) == QStringLiteral("/media/jose/Pixel_7-4064"));
    CHECK(detail::mountTarget(QString(), pixel).isEmpty());

    // --- /proc/self/mounts (GTK3 append_portable_mounted_paths).
    const QByteArray mounts =
        "/dev/sda1 /media/sda1 ext4 rw 0 0\n"
        "jmtpfs /media/jose/Pixel_7-5f66 fuse.jmtpfs rw,nosuid,nodev 0 0\n"
        "ifuse /run/user/1000/rox-filer2-media/iPhone_de_Ana-75ef fuse.ifuse rw 0 0\n"
        "gphotofs /media/cam\\040one fuse.gphotofs rw 0 0\n"
        "//server/share /media/share cifs rw 0 0\n"
        "tmpfs /media/ram tmpfs rw 0 0\n"
        "tmpfs /tmp tmpfs rw 0 0\n"
        "proc /proc proc rw 0 0\n";
    const List parsed = detail::parseMounts(mounts);
    CHECK(parsed.size() == 4);
    CHECK(parsed.at(0).transport == QStringLiteral("mtp"));
    CHECK(parsed.at(0).label == QStringLiteral("Pixel 7"));
    CHECK(parsed.at(0).mountPoint == QStringLiteral("/media/jose/Pixel_7-5f66"));
    CHECK(parsed.at(0).isMounted() && !parsed.at(0).canMount());
    CHECK(parsed.at(1).transport == QStringLiteral("ios"));
    CHECK(parsed.at(1).label == QStringLiteral("iPhone de Ana"));
    CHECK(parsed.at(2).transport == QStringLiteral("ptp"));
    CHECK(parsed.at(2).mountPoint == QStringLiteral("/media/cam one"));
    CHECK(parsed.at(3).transport == QStringLiteral("media") && parsed.at(3).label == QStringLiteral("ram"));
    CHECK(parsed.at(2).iconNames().first() == QStringLiteral("camera-photo"));
    CHECK(parsed.at(0).iconNames().first() == QStringLiteral("phone"));

    // --- Helper output parsers.
    const List simple = detail::parseSimpleMtpfs(QStringLiteral("1: Google Inc Nexus/Pixel (MTP)\n2:   \nnoise\n-1: bad\n"));
    CHECK(simple.size() == 2);
    CHECK(simple.at(0).id == QStringLiteral("mtp:simple:1") && simple.at(0).label == QStringLiteral("Google Inc Nexus/Pixel (MTP)"));
    CHECK(simple.at(1).id == QStringLiteral("mtp:simple:2") && !simple.at(1).label.isEmpty());
    CHECK(simple.at(0).canMount());
    CHECK(detail::parseJmtpfs(QStringLiteral("Device 0 (VID=18d1 and PID=4ee1) is a Google Inc Nexus/Pixel (MTP).\n"))
          == QStringLiteral("Google Inc Nexus/Pixel (MTP)"));
    CHECK(detail::parseJmtpfs(QStringLiteral("Available devices (busLocation, devNum, productId, vendorId, product, vendor):\n"
                                             "2, 9, 0x4ee1, 0x18d1, Nexus/Pixel (MTP), Google Inc\n"))
          == QStringLiteral("Google Inc Nexus/Pixel (MTP)"));
    CHECK(detail::parseJmtpfs(QStringLiteral("No devices\n")).isEmpty());
    CHECK(detail::parseIdeviceId(QStringLiteral("00008030-001A2B3C4D5E802E\n\n; rm -rf /\n"))
          == QStringList{QStringLiteral("00008030-001A2B3C4D5E802E")});
    CHECK(detail::parseGphotoAutoDetect(QStringLiteral("Model                          Port\n"
                                                       "----------------------------------------------------------\n"
                                                       "Canon EOS 600D                 usb:001,007\n"))
          == QStringLiteral("Canon EOS 600D"));
    CHECK(detail::parseGphotoAutoDetect(QStringLiteral("Model  Port\n------\n")).isEmpty());

    // --- sysfs gating: class 06, AOSP "MTP" vendor interface, Apple vendor.
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString usb = tmp.filePath(QStringLiteral("usb"));
    QDir().mkpath(usb + QStringLiteral("/usb1"));
    CHECK(!detail::usbHasStillImage(usb) && !detail::usbHasApple(usb));
    writeFile(usb + QStringLiteral("/1-1:1.0/bInterfaceClass"), "ff\n");
    writeFile(usb + QStringLiteral("/1-1:1.0/interface"), "MTP\n");
    CHECK(detail::usbHasStillImage(usb));
    writeFile(usb + QStringLiteral("/1-2/idVendor"), "05ac\n");
    CHECK(detail::usbHasApple(usb));
    const QString camera = tmp.filePath(QStringLiteral("usb-camera"));
    writeFile(camera + QStringLiteral("/2-1:1.0/bInterfaceClass"), "06\n");
    CHECK(detail::usbHasStillImage(camera) && !detail::usbHasApple(camera));

    // --- Full discovery with fake helpers.
    const QString bin = tmp.filePath(QStringLiteral("bin"));
    const QString marker = tmp.filePath(QStringLiteral("simple-called"));
    CHECK(script(bin, QStringLiteral("simple-mtpfs"),
                 "touch '" + marker.toUtf8() + "'\n[ \"$1\" = --list-devices ] && echo '0: Fake Phone (MTP)'"));
    CHECK(script(bin, QStringLiteral("jmtpfs"), "echo 'Device 0 (VID=1 and PID=2) is a Should Not Appear.'"));
    CHECK(script(bin, QStringLiteral("gphoto2"),
                 "printf 'Model  Port\\n------\\nFake Phone (MTP)   usb:001,002\\n'"));
    CHECK(script(bin, QStringLiteral("gphotofs"), "exit 0"));
    CHECK(script(bin, QStringLiteral("idevice_id"), "echo 00008030-001A2B3C4D5E802E"));
    CHECK(script(bin, QStringLiteral("ifuse"), "exit 0"));
    CHECK(script(bin, QStringLiteral("ideviceinfo"), "echo 'iPhone de Ana'"));
    const QString noMounts = tmp.filePath(QStringLiteral("mounts-empty"));
    writeFile(noMounts, "proc /proc proc rw 0 0\n");

    detail::Environment env;
    env.procMounts = noMounts;
    env.usbDevices = usb;      // MTP interface + Apple device
    env.path = bin;
    env.timeoutMs = 4000;
    List found = detail::scan(env);
    CHECK(byId(found, QStringLiteral("mtp:simple:0")) != nullptr);
    CHECK(byId(found, QStringLiteral("mtp:simple:0"))->label == QStringLiteral("Fake Phone (MTP)"));
    CHECK(byId(found, QStringLiteral("mtp:jmtpfs:first")) == nullptr);      // MTP already offered
    CHECK(byId(found, QStringLiteral("ptp:gphoto:first")) == nullptr);      // same phone via gphoto2
    CHECK(byId(found, QStringLiteral("ios:00008030-001A2B3C4D5E802E")) != nullptr);
    CHECK(byId(found, QStringLiteral("ios:00008030-001A2B3C4D5E802E"))->label == QStringLiteral("iPhone de Ana"));
    CHECK(QFileInfo::exists(marker));

    // jmtpfs is used when simple-mtpfs is absent; a real camera is offered.
    QFile::remove(bin + QStringLiteral("/simple-mtpfs"));
    CHECK(script(bin, QStringLiteral("jmtpfs"), "echo 'Device 0 (VID=1 and PID=2) is a Other Phone.'"));
    CHECK(script(bin, QStringLiteral("gphoto2"), "printf 'Model  Port\\n------\\nCanon EOS 600D  usb:001,007\\n'"));
    found = detail::scan(env);
    CHECK(byId(found, QStringLiteral("mtp:jmtpfs:first")) != nullptr);
    CHECK(byId(found, QStringLiteral("mtp:jmtpfs:first"))->label == QStringLiteral("Other Phone"));
    CHECK(byId(found, QStringLiteral("ptp:gphoto:first")) != nullptr);
    CHECK(byId(found, QStringLiteral("ptp:gphoto:first"))->transport == QStringLiteral("ptp"));

    // Unknown legacy MTP mount: do not expose a possibly duplicate device.
    QFile::remove(marker);
    CHECK(script(bin, QStringLiteral("simple-mtpfs"), "touch '" + marker.toUtf8() + "'; echo '0: X'"));
    CHECK(script(bin, QStringLiteral("jmtpfs"), "echo 'Device 0 is a X.'"));
    const QString withPhone = tmp.filePath(QStringLiteral("mounts-phone"));
    writeFile(withPhone, "jmtpfs /media/jose/Pixel_7-5f66 fuse.jmtpfs rw 0 0\n");
    env.procMounts = withPhone;
    found = detail::scan(env);
    CHECK(!QFileInfo::exists(marker));
    CHECK(found.size() >= 1 && found.first().isMounted() && found.first().transport == QStringLiteral("mtp"));

    // Addressed MTP devices: retain the mounted one and offer the other.
    const QString rows = QStringLiteral("Available devices (busLocation, devNum, productId, vendorId, product, vendor):\n"
                                       "2, 9, 0x4ee1, 0x18d1, Pixel, Google\n"
                                       "2, 10, 0x1234, 0x5678, Phone, Other\n");
    const List addressed = detail::parseJmtpfsDevices(rows);
    CHECK(addressed.size() == 2);
    CHECK(addressed.at(0).id == QStringLiteral("mtp:jmtpfs:2,9"));
    CHECK(addressed.at(1).id == QStringLiteral("mtp:jmtpfs:2,10"));
    CHECK(script(bin, QStringLiteral("jmtpfs"), "printf '%s' '" + rows.toUtf8() + "'"));
    const QString firstTarget = detail::mountTarget(QStringLiteral("/media/jose"), addressed.first());
    CHECK(writeFile(withPhone, "jmtpfs " + firstTarget.toUtf8() + " fuse.jmtpfs rw 0 0\n"));
    found = detail::scan(env);
    CHECK(byId(found, QStringLiteral("mtp:jmtpfs:2,9")) == nullptr);
    CHECK(byId(found, QStringLiteral("mtp:jmtpfs:2,10")) != nullptr);

    // An active copy or move and an eject cannot overlap in this process.
    auto transferLease = DeviceOperationGuard::acquire({QStringLiteral("/media/phone/DCIM")}, false);
    CHECK(transferLease);
    CHECK(!DeviceOperationGuard::acquire({QStringLiteral("/media/phone")}, true));
    CHECK(DeviceOperationGuard::acquire({QStringLiteral("/media/phone2")}, true));
    transferLease.reset();
    auto ejectLease = DeviceOperationGuard::acquire({QStringLiteral("/media/phone")}, true);
    CHECK(ejectLease);
    CHECK(!DeviceOperationGuard::acquire({QStringLiteral("/media/phone/DCIM")}, false));
    CHECK(!DeviceOperationGuard::acquire({QStringLiteral("/media/phone")}, true));
    ejectLease.reset();

    // No USB candidate: no helper is woken at all.
    env.procMounts = noMounts;
    env.usbDevices = tmp.filePath(QStringLiteral("usb-none"));
    QDir().mkpath(env.usbDevices);
    found = detail::scan(env);
    CHECK(found.isEmpty() && !QFileInfo::exists(marker));

    // --- isMountPoint and the asynchronous mount/unmount flow.
    const QString fakeMounts = tmp.filePath(QStringLiteral("mounts-mp"));
    writeFile(fakeMounts, "gphotofs /media/a\\040b fuse.gphotofs rw 0 0\n");
    CHECK(detail::isMountPoint(QStringLiteral("/media/a b"), fakeMounts));
    CHECK(!detail::isMountPoint(QStringLiteral("/media/a"), fakeMounts));

    if (geteuid() == 0) {
        // Root mounts below /media; do not touch the real /media from a test.
        std::fprintf(stderr, "SKIP mount flow as root (run the suite as a normal user)\n");
        std::fprintf(stdout, "portable devices: OK\n");
        return 0;
    }
    const QString runtime = tmp.filePath(QStringLiteral("runtime"));
    QDir().mkpath(runtime);
    QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("XDG_RUNTIME_DIR", runtime.toLocal8Bit());
    qputenv("PATH", (bin + QStringLiteral(":/usr/bin:/bin")).toLocal8Bit());
    const QString root = detail::mountRoot();
    CHECK(!root.isEmpty());

    QObject owner;
    auto runMount = [&](const Device &device, QString *mountPoint, QString *error) {
        QEventLoop loop;
        bool called = false;
        mount(&owner, device, [&](const QString &mp, const QString &err) {
            called = true;
            *mountPoint = mp;
            *error = err;
            loop.quit();
        });
        if (!called) {
            QTimer::singleShot(15000, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return called;
    };

    // A helper that "succeeds" without mounting: reported, directory removed.
    CHECK(script(bin, QStringLiteral("jmtpfs"), "exit 0"));
    Device phone;
    phone.id = QStringLiteral("mtp:jmtpfs:first");
    phone.label = QStringLiteral("Fake Phone");
    phone.transport = QStringLiteral("mtp");
    QString mp, error;
    CHECK(runMount(phone, &mp, &error));
    CHECK(mp.isEmpty() && error.contains(QStringLiteral("Fake Phone")));
    CHECK(!QFileInfo::exists(detail::mountTarget(root, phone)));

    // Never reuse or delete a directory that this process did not create.
    const QString existing = detail::mountTarget(root, phone);
    CHECK(QDir().mkpath(existing));
    CHECK(runMount(phone, &mp, &error));
    CHECK(mp.isEmpty() && QFileInfo(existing).isDir());
    CHECK(QDir().rmdir(existing));

    // A helper error message reaches the user.
    CHECK(script(bin, QStringLiteral("jmtpfs"), "echo 'No mtp devices found.' >&2; exit 1"));
    CHECK(runMount(phone, &mp, &error));
    CHECK(mp.isEmpty() && error == QStringLiteral("No mtp devices found."));
    CHECK(!QFileInfo::exists(detail::mountTarget(root, phone)));

    // Missing helper.
    Device iphone;
    iphone.id = QStringLiteral("ios:00008030-001A2B3C4D5E802E");
    iphone.label = QStringLiteral("iPhone");
    iphone.transport = QStringLiteral("ios");
    QFile::remove(bin + QStringLiteral("/ifuse"));
    CHECK(runMount(iphone, &mp, &error));
    CHECK(mp.isEmpty() && error.contains(QStringLiteral("ifuse")));

    // Unmounting something that is not mounted is a success (GTK3).
    bool unmounted = false;
    QEventLoop loop;
    Device gone = phone;
    gone.mountPoint = root + QStringLiteral("/not-mounted");
    unmount(&owner, gone, [&](bool ok, const QString &) { unmounted = ok; loop.quit(); });
    CHECK(unmounted);

    std::fprintf(stdout, "portable devices: OK\n");
    return 0;
}
