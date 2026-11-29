#include "portabledevices.h"
#include "deviceoperationguard.h"
#include <QSocketNotifier>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <cctype>
#include <memory>
#include <utility>

#include <pwd.h>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <cerrno>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace PortableDevices {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("PortableDevices", text);
}

constexpr int kActionTimeoutMs = 90000;   // GTK3 DRIVE_ACTION_TIMEOUT_SECONDS
constexpr int kInfoTimeoutMs = 2000;      // ideviceinfo DeviceName

// Labels of the devices this process mounted, keyed by mount point.  The
// directory name is sanitised (GTK3 rule), so this keeps "José's Pixel"
// instead of "Jos_s_Pixel" while the mount lives.
QHash<QString, QString> &mountedLabels()
{
    static QHash<QString, QString> labels;
    return labels;
}

QByteArray readSmallFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

QString findProgram(const QString &name, const QString &path)
{
    if (path.isEmpty()) {
        if (geteuid() == 0)
            return QStandardPaths::findExecutable(name, {QStringLiteral("/usr/bin"), QStringLiteral("/bin"), QStringLiteral("/usr/sbin"), QStringLiteral("/sbin"), QStringLiteral("/usr/local/bin"), QStringLiteral("/usr/local/sbin")});
        return QStandardPaths::findExecutable(name);
    }
    return QStandardPaths::findExecutable(name, path.split(QLatin1Char(':'), Qt::SkipEmptyParts));
}

// GTK3 drive_system_program(): fixed system directories, never $PATH.
QString systemProgram(const QString &name)
{
    static const char *const dirs[] = {"/usr/bin", "/bin", "/usr/sbin", "/sbin",
                                       "/usr/local/bin", "/usr/local/sbin"};
    for (const char *dir : dirs) {
        const QString candidate = QString::fromLatin1(dir) + QLatin1Char('/') + name;
        if (QFileInfo(candidate).isExecutable())
            return candidate;
    }
    return {};
}

// Blocking capture used by the scanner thread only.
bool capture(const QString &program, const QStringList &args, int timeoutMs, QString *out)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(program, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(timeoutMs))
        return false;
    process.closeWriteChannel();
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(500);
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return false;
    if (out)
        *out = QString::fromUtf8(process.readAllStandardOutput());
    return true;
}

QString transportFor(const QString &fsType, const QString &source)
{
    const auto has = [&](const char *word) {
        const QLatin1String w(word);
        return fsType.contains(w) || source.contains(w);
    };
    if (has("mtp") || has("jmtpfs"))
        return QStringLiteral("mtp");
    if (has("ifuse"))
        return QStringLiteral("ios");
    if (has("gphotofs"))
        return QStringLiteral("ptp");
    return QStringLiteral("media");
}

bool underMedia(const QString &path)
{
    return path.startsWith(QStringLiteral("/media/")) && path.size() > 7;
}

// The directory name of a mount made by Rox-Filer2 is "<safe label>-xxxx".
QString labelFromMountDirectory(const QString &mountPoint, bool helperMount)
{
    QString base = QFileInfo(mountPoint).fileName();
    if (!helperMount)
        return base;
    static const QRegularExpression suffix(QStringLiteral("^(.+)-[0-9a-f]{4}$"));
    const QRegularExpressionMatch match = suffix.match(base);
    if (match.hasMatch())
        base = match.captured(1);
    base.replace(QLatin1Char('_'), QLatin1Char(' '));
    base = base.simplified();
    return base.isEmpty() ? QFileInfo(mountPoint).fileName() : base;
}

bool usbSysfsMatches(const QString &usbDevices, const std::function<bool(const QString &)> &test)
{
    const QDir dir(usbDevices);
    const QStringList names = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System);
    for (const QString &name : names) {
        if (test(dir.filePath(name)))
            return true;
    }
    return false;
}

QString trimmedFile(const QString &path)
{
    return QString::fromUtf8(readSmallFile(path)).trimmed();
}

void addUnique(List &devices, const Device &device)
{
    for (const Device &d : std::as_const(devices)) {
        if (device.isMounted() ? d.mountPoint == device.mountPoint
                               : (!d.isMounted() && d.id == device.id))
            return;
    }
    devices.append(device);
}

bool transportPresent(const List &devices, const QString &transport)
{
    for (const Device &d : devices)
        if (d.transport == transport)
            return true;
    return false;
}

QString displayName(const Device &device)
{
    return device.label.isEmpty() ? device.id : device.label;
}

bool makeDirectory(const QString &path, mode_t mode)
{
    if (QFileInfo(path).isDir())
        return true;
    const QString parent = QFileInfo(path).absolutePath();
    if (parent != path && !QFileInfo(parent).isDir() && !makeDirectory(parent, 0755))
        return false;
    return ::mkdir(QFile::encodeName(path).constData(), mode) == 0 || QFileInfo(path).isDir();
}

// Only directories created by this process may be removed. Never infer
// ownership from a filesystem type or a path under /media.
struct DirectoryIdentity { dev_t device; ino_t inode; };
QHash<QString, DirectoryIdentity> &ownedDirectories()
{
    static QHash<QString, DirectoryIdentity> dirs;
    return dirs;
}
bool confirmedUnmounted(const QString &path)
{
    const QByteArray mounts = readSmallFile(QStringLiteral("/proc/self/mounts"));
    if (mounts.isEmpty() || path.isEmpty()) return false;
    for (const QByteArray &line : mounts.split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.size() >= 2 && detail::unescapeMountField(fields.at(1)) == path) return false;
    }
    return true;
}
bool createOwnedDirectory(const QString &path)
{
    const QFileInfo parent(QFileInfo(path).absolutePath());
    if (parent.canonicalFilePath() != parent.absoluteFilePath()) return false;
    struct stat parentStat {};
    if (geteuid() == 0 && (::stat(QFile::encodeName(parent.absoluteFilePath()).constData(), &parentStat) != 0 ||
                           parentStat.st_uid != 0 || (parentStat.st_mode & 022) != 0)) return false;
    const QByteArray name = QFile::encodeName(path);
    if (::mkdir(name.constData(), 0755) != 0) return false;
    struct stat st {};
    if (::lstat(name.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid()) return false;
    ownedDirectories().insert(path, {st.st_dev, st.st_ino});
    return true;
}
void removeOwnedDirectory(const QString &path)
{
    auto &dirs = ownedDirectories();
    if (!dirs.contains(path) || !confirmedUnmounted(path)) return;
    const DirectoryIdentity identity = dirs.take(path);
    const QFileInfo parent(QFileInfo(path).absolutePath());
    if (parent.canonicalFilePath() != parent.absoluteFilePath()) return;
    struct stat parentStat {};
    if (geteuid() == 0 && (::stat(QFile::encodeName(parent.absoluteFilePath()).constData(), &parentStat) != 0 ||
                           parentStat.st_uid != 0 || (parentStat.st_mode & 022) != 0)) return;
    struct stat st {};
    const QByteArray name = QFile::encodeName(path);
    if (::lstat(name.constData(), &st) == 0 && S_ISDIR(st.st_mode) &&
        st.st_uid == geteuid() && st.st_dev == identity.device && st.st_ino == identity.inode)
        ::rmdir(name.constData()); // never recursive; never removes somebody else's directory
}

// Runs `program args` asynchronously with the GTK3 action timeout.
void runAction(QObject *owner, const QString &program, const QStringList &args,
               std::function<void(bool ok, const QString &error)> done)
{
    auto *process = new QProcess(owner);
    // A FUSE helper daemonises; it must not keep our pipes busy.
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardInputFile(QProcess::nullDevice());
    auto *timer = new QTimer(process);
    timer->setSingleShot(true);
    auto finished = std::make_shared<bool>(false);
    auto timedOut = std::make_shared<bool>(false);
    auto finish = [process, timer, finished, timedOut, done](bool ok, const QString &error) {
        if (*finished)
            return;
        *finished = true;
        timer->stop();
        process->deleteLater();
        done(ok && !*timedOut, *timedOut ? tr("The operation timed out.") : error);
    };
    QObject::connect(timer, &QTimer::timeout, process, [process, timedOut] {
        *timedOut = true;
        process->kill(); // keep the operation lease until the process actually exits
    });
    QObject::connect(process, &QProcess::finished, process,
        [process, finish](int code, QProcess::ExitStatus status) {
            const QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
            finish(status == QProcess::NormalExit && code == 0, error);
        });
    QObject::connect(process, &QProcess::errorOccurred, process,
        [process, finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish(false, process->errorString());
        });
    timer->start(kActionTimeoutMs);
    process->start(program, args);
}

// fusermount3 -u, fusermount -u, umount: one attempt after the other.  The
// chain is owned only by the pending process callback, so it cannot leak.
struct UnmountChain : std::enable_shared_from_this<UnmountChain>
{
    QPointer<QObject> guard;
    std::shared_ptr<DeviceOperationGuard::Entry> lease;
    QList<QPair<QString, QStringList>> attempts;
    QString mountPoint;
    QString failed;
    std::function<void(bool, const QString &)> done;

    void step(int index, const QString &lastError)
    {
        if (confirmedUnmounted(mountPoint)) {
            finished(index, true, {});
            return;
        }
        if (index >= attempts.size()) {
            lease.reset();
            if (guard) done(false, lastError.isEmpty() ? failed : lastError);
            return;
        }
        auto self = shared_from_this();
        runAction(QCoreApplication::instance(), attempts.at(index).first, attempts.at(index).second,
                  [self, index](bool ok, const QString &error) { self->finished(index, ok, error); });
    }

    void finished(int index, bool ok, const QString &error);
};

} // namespace

// ----------------------------------------------------------------- Device

bool Device::canMount() const
{
    return id.startsWith(QStringLiteral("mtp:simple:")) || id.startsWith(QStringLiteral("mtp:jmtpfs:")) ||
           id.startsWith(QStringLiteral("ios:")) || id.startsWith(QStringLiteral("ptp:gphoto:"));
}

QStringList Device::iconNames() const
{
    if (transport == QStringLiteral("ptp"))
        return {QStringLiteral("camera-photo"), QStringLiteral("camera"),
                QStringLiteral("image-x-generic"), QStringLiteral("drive-removable-media")};
    return {QStringLiteral("phone"), QStringLiteral("multimedia-player"),
            QStringLiteral("smartphone"), QStringLiteral("drive-removable-media")};
}

QString Device::transportName() const
{
    if (transport == QStringLiteral("mtp"))
        return tr("Android / MTP");
    if (transport == QStringLiteral("ptp"))
        return tr("Camera (PTP)");
    if (transport == QStringLiteral("ios"))
        return tr("iPhone / iPad");
    return tr("Media");
}

QString sectionTitle()
{
    return tr("Portable Devices");
}

QString signature(const List &devices)
{
    QStringList parts;
    parts.reserve(devices.size());
    for (const Device &d : devices)
        parts << d.id + QLatin1Char('|') + d.label + QLatin1Char('|') + d.transport +
                 QLatin1Char('|') + d.mountPoint;
    return parts.join(QLatin1Char('\n'));
}

// ----------------------------------------------------------------- detail

namespace detail {

QString unescapeMountField(const QByteArray &field)
{
    // /proc/self/mounts escapes space, tab, newline and backslash as \ooo.
    QByteArray out;
    out.reserve(field.size());
    for (int i = 0; i < field.size(); ++i) {
        if (field.at(i) == '\\' && i + 3 < field.size()) {
            const QByteArray octal = field.mid(i + 1, 3);
            bool ok = octal.size() == 3;
            for (const char c : octal)
                ok = ok && c >= '0' && c <= '7';
            if (ok) {
                out.append(char(octal.toInt(nullptr, 8)));
                i += 3;
                continue;
            }
        }
        out.append(field.at(i));
    }
    return QString::fromUtf8(out);
}

bool knownHelperType(const QString &fsType, const QString &source)
{
    static const char *const words[] = {"mtp", "jmtpfs", "simple-mtpfs", "ifuse", "gphotofs"};
    for (const char *word : words) {
        const QLatin1String w(word);
        if (fsType.contains(w) || source.contains(w))
            return true;
    }
    return false;
}

// GTK3 append_portable_mounted_paths().
List parseMounts(const QByteArray &mounts)
{
    List devices;
    for (const QByteArray &line : mounts.split('\n')) {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() < 3)
            continue;
        const QString source = unescapeMountField(fields.at(0));
        const QString dir = unescapeMountField(fields.at(1));
        const QString type = unescapeMountField(fields.at(2));
        const bool helper = knownHelperType(type, source);
        if ((!underMedia(dir) && !helper) || source.startsWith(QStringLiteral("/dev/")) ||
            type == QStringLiteral("cifs") || type == QStringLiteral("smb3"))
            continue;
        Device d;
        d.id = source.isEmpty() ? dir : source;
        d.mountPoint = dir;
        d.fsType = type;
        d.transport = transportFor(type, source);
        d.label = labelFromMountDirectory(dir, helper);
        addUnique(devices, d);
    }
    return devices;
}

// "1: Google Inc Nexus/Pixel (MTP)" -> mtp:simple:1
List parseSimpleMtpfs(const QString &output)
{
    List devices;
    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const int colon = raw.indexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        bool ok = false;
        const long index = raw.left(colon).trimmed().toLong(&ok);
        if (!ok || index < 0)
            continue;
        Device d;
        d.id = QStringLiteral("mtp:simple:%1").arg(index);
        d.label = raw.mid(colon + 1).trimmed();
        if (d.label.isEmpty())
            d.label = tr("MTP device");
        d.fsType = QStringLiteral("mtp");
        d.transport = QStringLiteral("mtp");
        addUnique(devices, d);
    }
    return devices;
}

// libmtp prints "Device 0 (VID=18d1 and PID=4ee1) is a Google Inc Nexus/Pixel (MTP)."
// jmtpfs -l itself prints "busLocation, devNum, productId, vendorId, product, vendor".
QString parseJmtpfs(const QString &output)
{
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (!line.startsWith(QStringLiteral("Device ")))
            continue;
        const int isA = line.indexOf(QStringLiteral(" is a "));
        QString label = isA >= 0 ? line.mid(isA + 6).trimmed() : line;
        if (label.endsWith(QLatin1Char('.')))
            label.chop(1);
        return label.trimmed().isEmpty() ? tr("MTP device") : label.trimmed();
    }
    bool header = false;
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("Available devices"))) {
            header = true;
            continue;
        }
        if (!header)
            continue;
        const QStringList fields = line.split(QLatin1Char(','));
        if (fields.size() >= 6) {
            const QString label = (fields.at(5).trimmed() + QLatin1Char(' ') + fields.at(4).trimmed()).trimmed();
            return label.isEmpty() ? tr("MTP device") : label;
        }
    }
    return {};
}

List parseJmtpfsDevices(const QString &output)
{
    List devices;
    bool header = false;
    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("Available devices"))) { header = true; continue; }
        if (!header) continue;
        const QStringList fields = line.split(QLatin1Char(','));
        if (fields.size() < 6) continue;
        bool busOk = false, devOk = false;
        const uint bus = fields.at(0).trimmed().toUInt(&busOk);
        const uint dev = fields.at(1).trimmed().toUInt(&devOk);
        if (!busOk || !devOk || !bus || !dev) continue;
        Device d;
        d.id = QStringLiteral("mtp:jmtpfs:%1,%2").arg(bus).arg(dev);
        d.label = (fields.at(5).trimmed() + QLatin1Char(' ') + fields.at(4).trimmed()).trimmed();
        if (d.label.isEmpty()) d.label = tr("MTP device");
        d.fsType = QStringLiteral("mtp");
        d.transport = QStringLiteral("mtp");
        addUnique(devices, d);
    }
    return devices;
}

QStringList parseIdeviceId(const QString &output)
{
    static const QRegularExpression udid(QStringLiteral("^[A-Za-z0-9-]{8,64}$"));
    QStringList result;
    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (udid.match(line).hasMatch() && !result.contains(line))
            result << line;
    }
    return result;
}

// "Canon EOS 600D    usb:001,007" -> "Canon EOS 600D"
QString parseGphotoAutoDetect(const QString &output)
{
    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        const int usb = line.indexOf(QStringLiteral("usb:"));
        if (usb <= 0)
            continue;
        const QString label = line.left(usb).trimmed();
        if (!label.isEmpty())
            return label;
    }
    return {};
}

quint32 gStrHash(const QByteArray &text)
{
    // GLib: guint32 h = 5381; h = (h << 5) + h + *p, with p a signed char.
    quint32 h = 5381;
    for (const char c : text)
        h = (h << 5) + h + quint32(qint32(qint8(c)));
    return h;
}

QString safeComponent(const QString &text)
{
    // Byte-wise on UTF-8, like GTK3 portable_safe_component().
    const QByteArray source = (text.isEmpty() ? QStringLiteral("portable-device") : text).toUtf8();
    QByteArray safe;
    bool underscore = false;
    for (char c : source) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool keep = (u < 0x80 && (std::isalnum(u) || c == '-' || c == '_' || c == '.'));
        if (!keep)
            c = '_';
        if (c == '_' && underscore)
            continue;
        underscore = c == '_';
        safe.append(c);
    }
    return safe.isEmpty() ? QStringLiteral("portable-device") : QString::fromLatin1(safe);
}

QString mountRoot()
{
    if (geteuid() == 0) {
        makeDirectory(QStringLiteral("/media"), 0755);
        return QStringLiteral("/media");
    }
    const struct passwd *pw = getpwuid(geteuid());
    const QString user = pw && pw->pw_name ? QString::fromLocal8Bit(pw->pw_name)
                                           : qEnvironmentVariable("USER");
    if (!user.isEmpty() && !user.contains(QLatin1Char('/'))) {
        const QString media = QStringLiteral("/media/") + user;
        if (makeDirectory(media, 0755) &&
            ::access(QFile::encodeName(media).constData(), W_OK | X_OK) == 0)
            return media;
    }
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString fallback = !runtime.isEmpty()
        ? QDir(runtime).filePath(QStringLiteral("rox-filer2-media"))
        : QStringLiteral("/tmp/rox-filer2-%1-media").arg(geteuid());
    return makeDirectory(fallback, 0700) ? fallback : QString();
}

QString mountTarget(const QString &root, const Device &device)
{
    if (root.isEmpty())
        return {};
    const QString safe = safeComponent(displayName(device));
    const quint32 hash = gStrHash((device.id.isEmpty() ? safe : device.id).toUtf8()) & 0xffff;
    return QDir(root).filePath(QStringLiteral("%1-%2").arg(safe).arg(hash, 4, 16, QLatin1Char('0')));
}

bool usbHasStillImage(const QString &usbDevices)
{
    // Class 06 (Still Image) is PTP and some MTP stacks (Samsung, cameras).
    // AOSP's MTP interface is vendor specific (ff) and is named "MTP".
    return usbSysfsMatches(usbDevices, [](const QString &entry) {
        if (trimmedFile(entry + QStringLiteral("/bInterfaceClass")).compare(QStringLiteral("06"), Qt::CaseInsensitive) == 0)
            return true;
        return trimmedFile(entry + QStringLiteral("/interface")).compare(QStringLiteral("MTP"), Qt::CaseInsensitive) == 0;
    });
}

bool usbHasApple(const QString &usbDevices)
{
    return usbSysfsMatches(usbDevices, [](const QString &entry) {
        return trimmedFile(entry + QStringLiteral("/idVendor")).compare(QStringLiteral("05ac"), Qt::CaseInsensitive) == 0;
    });
}

bool isMountPoint(const QString &path, const QString &procMounts)
{
    if (path.isEmpty())
        return false;
    const QByteArray mounts = readSmallFile(procMounts.isEmpty() ? QStringLiteral("/proc/self/mounts") : procMounts);
    for (const QByteArray &line : mounts.split('\n')) {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() >= 2 && unescapeMountField(fields.at(1)) == path)
            return true;
    }
    return false;
}

List scan(const Environment &env)
{
    List devices = parseMounts(readSmallFile(env.procMounts));
    const bool stillImage = usbHasStillImage(env.usbDevices);
    const bool apple = usbHasApple(env.usbDevices);
    QString out;

    // Explicit bus/device addresses are safer than a shifting MTP index.
    // Keep the legacy helpers as fallbacks when no addressed rows are available.
    const auto sameTarget = [](const Device &mounted, const Device &candidate) {
        return mounted.transport == candidate.transport && mounted.isMounted() &&
               mounted.mountPoint == mountTarget(QFileInfo(mounted.mountPoint).absolutePath(), candidate);
    };
    if (stillImage) {
        const QString jmtpfs = findProgram(QStringLiteral("jmtpfs"), env.path);
        List addressed;
        bool unknownMount = false;
        QString jmtpOutput;
        if (!jmtpfs.isEmpty() && capture(jmtpfs, {QStringLiteral("-l")}, env.timeoutMs, &jmtpOutput))
            addressed = parseJmtpfsDevices(jmtpOutput);
        // Do not expose an ambiguous second device if a previously mounted
        // legacy MTP filesystem cannot be associated with an explicit address.
        for (const Device &m : std::as_const(devices)) {
            if (m.transport != QStringLiteral("mtp")) continue;
            bool matched = false;
            for (const Device &d : std::as_const(addressed)) if (sameTarget(m, d)) { matched = true; break; }
            if (!matched) unknownMount = true;
        }
        if (!unknownMount) {
            for (const Device &d : std::as_const(addressed)) {
                bool already = false;
                for (const Device &m : std::as_const(devices)) if (sameTarget(m, d)) { already = true; break; }
                if (!already) addUnique(devices, d);
            }
        }
        if (!transportPresent(devices, QStringLiteral("mtp"))) {
            const QString program = findProgram(QStringLiteral("simple-mtpfs"), env.path);
            if (!program.isEmpty() && capture(program, {QStringLiteral("--list-devices")}, env.timeoutMs, &out))
                for (const Device &d : parseSimpleMtpfs(out)) addUnique(devices, d);
        }
        if (!transportPresent(devices, QStringLiteral("mtp")) && !jmtpOutput.isEmpty()) {
            const QString label = parseJmtpfs(jmtpOutput);
            if (!label.isEmpty()) {
                Device d;
                d.id = QStringLiteral("mtp:jmtpfs:first"); d.label = label;
                d.fsType = QStringLiteral("mtp"); d.transport = QStringLiteral("mtp");
                addUnique(devices, d);
            }
        }
    }
    // iPhone / iPad.
    if (apple) {
        const QString idProgram = findProgram(QStringLiteral("idevice_id"), env.path);
        const QString ifuse = findProgram(QStringLiteral("ifuse"), env.path);
        if (!idProgram.isEmpty() && !ifuse.isEmpty() &&
            capture(idProgram, {QStringLiteral("-l")}, env.timeoutMs, &out)) {
            const QString info = findProgram(QStringLiteral("ideviceinfo"), env.path);
            const QStringList udids = parseIdeviceId(out);
            for (const QString &udid : udids) {
                Device d;
                d.id = QStringLiteral("ios:") + udid;
                QString name;
                if (!info.isEmpty() &&
                    capture(info, {QStringLiteral("-u"), udid, QStringLiteral("-k"), QStringLiteral("DeviceName")},
                            qMin(env.timeoutMs, kInfoTimeoutMs), &name))
                    d.label = name.trimmed();
                if (d.label.isEmpty())
                    d.label = tr("iPhone / iPad");
                d.fsType = QStringLiteral("ifuse");
                d.transport = QStringLiteral("ios");
                bool already = false;
                for (const Device &m : std::as_const(devices))
                    if (sameTarget(m, d) || (m.transport == d.transport && m.isMounted() && m.id.contains(udid))) {
                        already = true; break;
                    }
                if (!already && !(udids.size() == 1 && transportPresent(devices, QStringLiteral("ios")))) addUnique(devices, d);
            }
        }
    }
    // PTP cameras.
    if (stillImage && !transportPresent(devices, QStringLiteral("ptp"))) {
        const QString gphoto = findProgram(QStringLiteral("gphoto2"), env.path);
        const QString gphotofs = findProgram(QStringLiteral("gphotofs"), env.path);
        if (!gphoto.isEmpty() && !gphotofs.isEmpty() &&
            capture(gphoto, {QStringLiteral("--auto-detect")}, env.timeoutMs, &out)) {
            const QString label = parseGphotoAutoDetect(out);
            // gphoto2 also lists MTP phones ("... (MTP)").  When the phone is
            // already offered as an MTP device, do not offer it twice.
            const bool duplicatePhone = label.contains(QStringLiteral("MTP"), Qt::CaseInsensitive) &&
                                        transportPresent(devices, QStringLiteral("mtp"));
            if (!label.isEmpty() && !duplicatePhone) {
                Device d;
                d.id = QStringLiteral("ptp:gphoto:first");
                d.label = label;
                d.fsType = QStringLiteral("gphotofs");
                d.transport = QStringLiteral("ptp");
                addUnique(devices, d);
            }
        }
    }
    return devices;
}

} // namespace detail

// ----------------------------------------------------------------- public

void UnmountChain::finished(int index, bool ok, const QString &error)
{
    Q_UNUSED(ok);
    if (confirmedUnmounted(mountPoint)) {
        mountedLabels().remove(mountPoint);
        removeOwnedDirectory(mountPoint);
        Monitor::instance()->requestScan();
        lease.reset();
        if (guard) done(true, {});
        return;
    }
    step(index + 1, error);
}


List mounted()
{
    List devices = detail::parseMounts(readSmallFile(QStringLiteral("/proc/self/mounts")));
    for (Device &d : devices) {
        const QString label = mountedLabels().value(d.mountPoint);
        if (!label.isEmpty())
            d.label = label;
    }
    return devices;
}

List scan()
{
    return detail::scan(detail::Environment());
}

void mount(QObject *owner, const Device &device,
           std::function<void(const QString &, const QString &)> done)
{
    if (!owner || !done)
        return;
    if (device.isMounted() && detail::isMountPoint(device.mountPoint)) {
        done(device.mountPoint, {});
        return;
    }
    const QString failed = tr("Could not mount '%1'.").arg(displayName(device));
    if (!device.canMount()) {
        done({}, failed);
        return;
    }
    const QString target = detail::mountTarget(detail::mountRoot(), device);
    if (target.isEmpty()) { done({}, failed); return; }
    auto lease = DeviceOperationGuard::acquire({target}, true);
    if (!lease) { done({}, tr("The device is busy. Try again when the operation finishes.")); return; }
    if (!confirmedUnmounted(target) || !createOwnedDirectory(target)) {
        done({}, failed);
        return;
    }

    QString needed;
    QStringList args;
    if (device.id.startsWith(QStringLiteral("mtp:simple:"))) {
        needed = QStringLiteral("simple-mtpfs");
        args = {QStringLiteral("--device"), device.id.mid(11), target};
    } else if (device.id.startsWith(QStringLiteral("mtp:jmtpfs:"))) {
        needed = QStringLiteral("jmtpfs");
        const QString selector = device.id.mid(11);
        if (selector == QStringLiteral("first")) args = {target};
        else if (QRegularExpression(QStringLiteral("^[0-9]+,[0-9]+$")).match(selector).hasMatch())
            args = {QStringLiteral("-device=") + selector, target};
        else { removeOwnedDirectory(target); done({}, failed); return; }
    } else if (device.id.startsWith(QStringLiteral("ios:"))) {
        needed = QStringLiteral("ifuse");
        args = {target, QStringLiteral("--udid"), device.id.mid(4)};
    } else {
        needed = QStringLiteral("gphotofs");
        args = {target};
    }
    const QString program = geteuid() == 0 ? systemProgram(needed) : QStandardPaths::findExecutable(needed);
    if (program.isEmpty()) {
        removeOwnedDirectory(target);
        done({}, tr("Required program '%1' was not found.").arg(needed));
        return;
    }

    QPointer<QObject> guard(owner);
    const QString label = displayName(device);
    runAction(QCoreApplication::instance(), program, args, [guard, target, failed, label, done, lease](bool ok, const QString &error) {
        if (!ok && !detail::isMountPoint(target)) {
            removeOwnedDirectory(target);
            if (guard) done({}, error.isEmpty() ? failed : error);
            return;
        }
        // The helper has daemonised; give FUSE up to three seconds (GTK3).
        auto *timer = new QTimer(QCoreApplication::instance());
        auto tries = std::make_shared<int>(0);
        QObject::connect(timer, &QTimer::timeout, timer, [guard, timer, tries, target, failed, label, done, lease] {
            if (detail::isMountPoint(target)) {
                timer->deleteLater();
                mountedLabels().insert(target, label);
                Monitor::instance()->requestScan();
                if (guard) done(target, {});
                return;
            }
            if (++*tries < 30)
                return;
            timer->deleteLater();
            removeOwnedDirectory(target);
            if (guard) done({}, failed);
        });
        timer->start(100);
    });
}

void unmount(QObject *owner, const Device &device, std::function<void(bool, const QString &)> done)
{
    if (!owner || !done)
        return;
    const QString mountPoint = device.mountPoint;
    if (mountPoint.isEmpty() || confirmedUnmounted(mountPoint)) {
        done(true, {});
        return;
    }
    auto lease = DeviceOperationGuard::acquire({mountPoint}, true);
    if (!lease) {
        done(false, tr("The device is busy. Try again when the operation finishes."));
        return;
    }
    QList<QPair<QString, QStringList>> attempts;
    for (const char *name : {"fusermount3", "fusermount"}) {
        const QString program = geteuid() == 0 ? systemProgram(QString::fromLatin1(name)) : QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!program.isEmpty())
            attempts.append({program, {QStringLiteral("-u"), mountPoint}});
    }
    const QString umount = systemProgram(QStringLiteral("umount"));
    if (!umount.isEmpty())
        attempts.append({umount, {mountPoint}});

    auto chain = std::make_shared<UnmountChain>();
    chain->guard = owner;
    chain->lease = std::move(lease);
    chain->attempts = attempts;
    chain->mountPoint = mountPoint;
    chain->failed = tr("Could not unmount '%1'.").arg(displayName(device));
    chain->done = std::move(done);
    chain->step(0, QString());
}

// ----------------------------------------------------------------- Monitor

Monitor *Monitor::instance()
{
    static QPointer<Monitor> monitor;
    if (!monitor)
        monitor = new Monitor(QCoreApplication::instance());
    return monitor;
}

Monitor::Monitor(QObject *parent)
    : QObject(parent)
{
    m_devices = mounted();
    m_signature = signature(m_devices);
    auto *timer = new QTimer(this);
    timer->setInterval(2000);
    connect(timer, &QTimer::timeout, this, &Monitor::poll);
    timer->start();
    QTimer::singleShot(0, this, [this] { poll(); });

    // Linux kernel USB hotplug events (no extra library or daemon). If the
    // socket is unavailable in a container, the existing polling still works.
    m_usbEventFd = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                            NETLINK_KOBJECT_UEVENT);
    if (m_usbEventFd >= 0) {
        sockaddr_nl address {};
        address.nl_family = AF_NETLINK;
        address.nl_groups = 1;
        if (::bind(m_usbEventFd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
            ::close(m_usbEventFd);
            m_usbEventFd = -1;
        } else {
            auto *debounce = new QTimer(this);
            debounce->setSingleShot(true);
            debounce->setInterval(300);
            connect(debounce, &QTimer::timeout, this, &Monitor::requestScan);
            m_usbNotifier = new QSocketNotifier(m_usbEventFd, QSocketNotifier::Read, this);
            connect(m_usbNotifier, &QSocketNotifier::activated, this, [this, debounce] {
                char buffer[8192];
                for (int i = 0; i < 64; ++i) {
                    sockaddr_nl sender {};
                    socklen_t size = sizeof(sender);
                    const ssize_t n = ::recvfrom(m_usbEventFd, buffer, sizeof(buffer), 0,
                                                  reinterpret_cast<sockaddr *>(&sender), &size);
                    if (n < 0) {
                        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                            m_usbNotifier->setEnabled(false); // fall back to poll
                        break;
                    }
                    if (n == 0) break;
                    if (sender.nl_pid != 0) continue; // kernel events only
                    const auto fields = QByteArray(buffer, int(n)).split('\0');
                    if (fields.contains(QByteArray("SUBSYSTEM=usb"))) debounce->start();
                }
            });
        }
    }
}

Monitor::~Monitor()
{
    if (m_usbNotifier) m_usbNotifier->setEnabled(false);
    if (m_usbEventFd >= 0) ::close(m_usbEventFd);
    // Quitting while a helper is being probed: give it a moment, then let the
    // process exit take the thread (each helper has its own timeout).
    if (m_worker) {
        m_worker->disconnect(this);
        if (m_worker->wait(3000))
            delete m_worker;
        m_worker = nullptr;
    }
}

bool Monitor::find(const QString &keyOrId, Device *out) const
{
    for (const Device &d : m_devices) {
        if (d.key() == keyOrId || d.id == keyOrId || (!d.mountPoint.isEmpty() && d.mountPoint == keyOrId)) {
            if (out) *out = d;
            return true;
        }
    }
    return false;
}

void Monitor::poll()
{
    // Cheap checks every two seconds: the USB device list in sysfs and the
    // portable mounts.  The helpers only run when one of them changed, or
    // every 45 seconds as a safety net (GTK3 DRIVE_POLL_SECONDS).
    const QStringList usb = QDir(QStringLiteral("/sys/bus/usb/devices"))
        .entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System, QDir::Name);
    const QString usbSignature = usb.join(QLatin1Char(','));
    const QString mountSignature = signature(detail::parseMounts(readSmallFile(QStringLiteral("/proc/self/mounts"))));
    const bool first = m_ticks < 0;
    const bool changedNow = usbSignature != m_usbSignature || mountSignature != m_mountSignature;
    m_usbSignature = usbSignature;
    m_mountSignature = mountSignature;
    m_ticks = first ? 1 : (m_ticks + 1) % 23;
    if (first || changedNow || m_ticks == 0) requestScan();
}

void Monitor::requestScan()
{
    if (m_worker) {
        m_rescan = true;
        return;
    }
    auto result = std::make_shared<List>();
    m_worker = QThread::create([result] { *result = PortableDevices::scan(); });
    connect(m_worker, &QThread::finished, this, [this, result] {
        m_worker->deleteLater();
        m_worker = nullptr;
        finishScan(*result);
        if (m_rescan) {
            m_rescan = false;
            requestScan();
        }
    });
    m_worker->start(QThread::LowPriority);
}

void Monitor::finishScan(const List &result)
{
    List devices = mounted();
    for (const Device &candidate : result) {
        if (candidate.isMounted()) continue;
        bool already = false;
        for (const Device &m : std::as_const(devices))
            if (m.isMounted() && m.transport == candidate.transport &&
                m.mountPoint == detail::mountTarget(QFileInfo(m.mountPoint).absolutePath(), candidate)) {
                already = true; break;
            }
        if (!already) addUnique(devices, candidate);
    }
    for (auto it = mountedLabels().begin(); it != mountedLabels().end();) {
        if (confirmedUnmounted(it.key())) { removeOwnedDirectory(it.key()); it = mountedLabels().erase(it); }
        else ++it;
    }
    for (Device &d : devices) {
        const QString label = mountedLabels().value(d.mountPoint);
        if (!label.isEmpty())
            d.label = label;
    }
    const QString now = signature(devices);
    if (now == m_signature)
        return;
    m_devices = devices;
    m_signature = now;
    emit changed();
}

} // namespace PortableDevices
