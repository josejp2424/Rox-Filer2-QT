#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
for script in build.sh build-void.sh package-deb.sh dependencies.sh validate-source.sh tools/diagnose-images.sh qt/data/roxfiler-qt-root qt/data/rox-qt-askpass qt/data/qt-polkit-session qt/data/rox-qt; do
    bash -n "$script"
done
python3 - <<'PY'
from pathlib import Path
import xml.etree.ElementTree as ET
r=Path('qt')
assert not Path('ROX-Filer/src').exists(), 'unexpected GTK3 tree'
changelog = Path('CHANGELOG.md').read_text(encoding='utf-8')
assert '## Rox-Filer2-QT 1.0.16' in changelog and 'from 1.0.7 through 1.0.16' in changelog, 'consolidated release changelog missing'
assert '## Rox-Filer2-QT 1.0.17' in changelog, 'new release missing'
assert '## Rox-Filer2-QT 1.0.18' in changelog, 'new release missing'
assert '## Rox-Filer2-QT 1.0.19' not in changelog, 'internal version must be consolidated'
assert Path('screenshot/compacta.webp').is_file(), 'compact layout screenshot missing'
for readme in ('README.md', 'README-ES.md'):
    assert 'screenshot/compacta.webp' in Path(readme).read_text(encoding='utf-8'), 'screenshot link missing: '+readme
assert '## Rox-Filer2-QT 1.0.20' in changelog, 'new release missing'
assert '## Rox-Filer2-QT 1.0.21' not in changelog, 'internal version must be consolidated'
assert changelog.count('## Rox-Filer2-QT 1.0.22') == 1, 'expected one consolidated release'
assert 'since the public 1.0.20 release' in changelog, 'release baseline missing'
assert Path('build-void.sh').exists() and Path('.gitignore').exists(), 'GitHub/Void support missing'
assert len(list((r/'translations').glob('rox-filer2-qt_*.ts'))) == 11, 'translation count'
for f in (r/'translations').glob('*.ts'):ET.parse(f)
for f in (r/'data/polkit').glob('*.policy'):ET.parse(f)
for e in ET.parse(r/'data/rox-qt.qrc').iter('file'):
    assert (r/'data'/e.text).is_file(), 'missing qrc file: '+e.text
s=(r/'src/main.cpp').read_text()
assert '--desktop' in s and 'DesktopShell desktop' in s
assert 'RoxRootPalette::apply(app)' in s
assert 'RoxSessionTheme::prepareEnvironment()' in s
assert 'RoxSessionTheme::configureIcons()' in s
assert (r/'src/rootpalette.h').exists()
s=(r/'src/qt_drives.cpp').read_text()
assert 'm_force' in s and 'DesktopDriveController controller(force)' in s
s=(r/'CMakeLists.txt').read_text()
assert 'find_package(Qt6 6.4 REQUIRED' in s
assert 'VERSION 1.0.22' in s
assert 'src/portabledevices.cpp src/portabledevices.h' in s and 'tests/test_portable.cpp' in s
assert 'src/rootpalette.h' in s
assert 'src/desktopshell.cpp src/desktopshell.h' in s
assert 'find_package(X11 QUIET)' in s
shell=(r/'src/desktopshell.cpp').read_text()
assert 'XChangeProperty' in shell and '_NET_WM_WINDOW_TYPE_DESKTOP' in shell
assert '_XROOTPMAP_ID' in shell and 'ImageMounter::managedMounts()' in shell
assert 'desktop-positions.conf' in shell and 'rox-qt-drives' not in shell
assert 'settingsDialog()' in shell and 'wallpaperDialog()' in shell
assert 'desktop/sonicMode' in shell and 'desktop/sonicMode' in (r/'src/main.cpp').read_text()
assert 'desktop/sonicMode' in (r/'src/qt_drives.cpp').read_text()
assert 'desktop/sonicMode' in (r/'src/mainwindow.cpp').read_text()
assert 'desktop-shell/autoArrangeDrives' in shell and 'QList<QRect> occupied' in shell
assert 'QScreen::availableGeometry' not in shell or 'availableGeometry()' in shell
assert 'deskEnabled' not in (r/'src/mainwindow.cpp').read_text()
# Qt6 build regression: QDialog is non-copyable and must not be
# implicitly captured by value in the wallpaper Browse callback.
assert 'connect(choose, &QPushButton::clicked, &dialog, [this, &dialog, mode]' in shell
# 1.0.11: the desktop never scrolls and its context menu lives on the view.
assert 'void wheelEvent(QWheelEvent *event) override { event->ignore(); }' in (r/'src/desktopshell.h').read_text()
assert 'icons->setContextMenuPolicy(Qt::CustomContextMenu)' in shell
# 1.0.17: palette-aware generic Qt scrollbar.
assert 'RoxSessionTheme::applyEssoraScrollStyle(app)' in (r/'src/main.cpp').read_text()
assert 'RoxSessionTheme::applyEssoraScrollStyle(app)' in (r/'src/qt_drives.cpp').read_text()
scroll=(r/'src/essorascrollstyle.h').read_text()
assert 'QProxyStyle' in scroll and 'drawRoundedRect' in scroll and 'QPalette::Highlight' in scroll
assert 'hitTestComplexControl' in scroll and 'subControlRect' in scroll and 'setStyleSheet' not in scroll
# 1.0.17: LUVAREK external style keeps the application style intact.
assert 'LuvarekScrollPolicy' in scroll and 'bar->setStyle(m_style)' in scroll
assert 'scrollbarPolicyName(app)' in (r/'src/main.cpp').read_text()
assert 'luvarek-external' in (r/'tests/test_theme.cpp').read_text()
# 1.0.17: mouse events must hit the actual thumb and track even with SC_None.
hit=scroll.split('SubControl hitTestComplexControl',1)[1].split('void drawComplexControl',1)[0]
assert 'option->subControls' not in hit
assert 'subControlRect(control, option, part, widget).contains(pos)' in hit
theme_tests=(r/'tests/test_theme.cpp').read_text()
assert 'opt.subControls = QStyle::SC_None;' in theme_tests
assert 'checkMouseScroll(existing' in theme_tests and 'checkMouseScroll(genericVertical' in theme_tests
assert 'QEvent::MouseButtonPress' in theme_tests and 'QEvent::MouseMove' in theme_tests
# 1.0.17: native Qt priority and isolated root theme snapshots.
assert 'qputenv("QT_QPA_PLATFORMTHEME", "gtk3")' not in (r/'src/main.cpp').read_text()
assert 'setStyleSheet' not in (r/'src/rootpalette.h').read_text()
for name in ('sessiontheme.h', 'rootpalette.h', 'essorascrollstyle.h'):
    assert 'QStyleFactory::create(QStringLiteral("Fusion"))' not in (r/'src'/name).read_text()
assert 'preferredPlatform' in (r/'src/sessiontheme.h').read_text()
assert 'preferredPlatform("gtk3", "LUVAREK"' in theme_tests
assert 'SonicThemeBridge::encode(window()->palette())' in (r/'src/filepane.cpp').read_text()
assert 'setStyleSheet' not in (r/'src/mainwindow.cpp').read_text()
assert 'ROX_QT_THEME_STYLE' in (r/'src/rox_qt_root_launcher.c').read_text()
assert 'QCryptographicHash' in (r/'src/roxipc.cpp').read_text()
assert 'RoxSessionTheme::configureIcons()' in (r/'src/qt_drives.cpp').read_text()
assert 'connect(choose, &QPushButton::clicked, &dialog, [=]' not in shell
assert 'package-deb.sh' in Path('build.sh').read_text()
# 1.0.17: portable devices as GTK3 drives.c, runtime helpers only, no GVfs.
pd=(r/'src/portabledevices.cpp').read_text()
for helper in ('simple-mtpfs', 'jmtpfs', 'gphotofs', 'gphoto2', 'idevice_id', 'ifuse', 'fusermount3'):
    assert helper in pd, 'portable helper missing: '+helper
assert 'gvfs' not in pd.lower() and 'libmtp.h' not in pd
assert 'PortableDevices::Monitor' in (r/'src/mainwindow.cpp').read_text()
assert 'PortableDevices::Monitor' in shell
assert 'PortableDevices::Monitor' in (r/'src/qt_drives.cpp').read_text()
assert '!d.portable' in (r/'src/qt_drives.cpp').read_text(), 'portable devices must never be automounted'
for f in (r/'translations').glob('*.ts'):
    assert '<name>PortableDevices</name>' in f.read_text(encoding='utf-8'), 'portable strings missing: '+f.name
assert 'gvfs' not in Path('dependencies.sh').read_text(), 'GVfs must not be installed'
assert 'confirmedUnmounted(mountPoint)' in pd and 'ok || !detail::isMountPoint' not in pd
assert 'ownedDirectories()' in pd and 'createOwnedDirectory(target)' in pd and 'ourMountDirectory' not in pd
assert 'NETLINK_KOBJECT_UEVENT' in pd and 'parseJmtpfsDevices' in pd
assert 'DeviceOperationGuard::acquire' in pd and 'DeviceOperationGuard::acquire' in (r/'src/fileops.cpp').read_text()
assert 'LOCK_NB' in (r/'src/deviceoperationguard.h').read_text()
assert 'page->otherPane()' in (r/'src/mainwindow.cpp').read_text()
for ts in (r/'translations').glob('*.ts'):
    assert 'The device is busy. Try again when the operation finishes.' in ts.read_text(encoding='utf-8')
fileops=(r/'src/fileops.cpp').read_text()
filepane=(r/'src/filepane.cpp').read_text()
# 1.0.5: image mounting is a port of GTK3 image_mounter.c (imagemounter.cpp).
mounter=(r/'src/imagemounter.cpp').read_text()
assert 'namespace ImageMounter' not in fileops.replace('moved to imagemounter.cpp', '')
assert 'isPartitionableRaw(job.image)' in mounter, 'ISO/SFS must mount the whole loop device'
assert 'statePathForImage' in mounter and 'QCryptographicHash::Sha256' in mounter, 'GTK3 state files'
assert '"ro,nosuid,nodev"' in mounter and 'kHelperDirs' in mounter
assert 'readProcMounts' in mounter and 'atEnd()' not in mounter, 'procfs must be read with readAll()'
assert 'atEnd()' not in (r/'src/imagevolumes.cpp').read_text()
assert 'ImageMounter::managedMounts()' in (r/'src/mainwindow.cpp').read_text()
assert 'ImageMounter::managedMounts()' in (r/'src/qt_drives.cpp').read_text()
assert 'NotAuthorizedDismissed' in (r/'src/drivemount.cpp').read_text()
assert 'Retry with administrator authentication?' not in (r/'src/drivemount.cpp').read_text()
assert 'ImageMounter::canHandle(path)' in filepane and 'requestNewTab(mountPoint)' in filepane
# 1.0.6: like GTK3 action.c, a destination without Unix owners (FAT, exFAT,
# NTFS, SMB, FUSE) must not turn a good copy into an error when run as root.
assert 'destinationLacksOwnership(destDir)' in fileops
assert '--no-preserve=ownership' in fileops and '0x2011BAB0UL' in fileops and '0x4d44UL' in fileops
# 1.0.7: copy/move progress follows bytes confirmed on the device, and the
# job ends only after the destination filesystem has been flushed.
tp=(r/'src/transferprogress.cpp').read_text()
assert 'sync_file_range' in tp and 'syncfs' in tp and '/sys/dev/block/' in tp
assert 'FileJob::runTracked' in fileops and 'new TransferProgress(tracked)' in fileops
assert 'm_tracker->commandsFinished()' in fileops
cm=(r/'CMakeLists.txt').read_text()
assert cm.count('src/transferprogress.cpp') >= 5 and 'transfer_progress' in cm
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    for msg in ('Calculating size…', '%1 of %2', 'Remaining: %1',
                'Writing to the device. Do not remove it until this window closes.'):
        assert f'<source>{msg}</source>' in t, (ts.name, msg)

# 1.0.13: GTK3 command line, single instance, -R/SOAP and diagnostic log.
cli=(r/'src/roxcli.cpp').read_text()
assert 'getopt_long' in cli and '"c:d:t:b:l:r:B:os:hvnux:m:D:RU:"' in cli, 'GTK3 option table'
for opt in ('"dir"','"show"','"examine"','"close"','"mime-type"','"url"','"RPC"','"new"','"user"',
            '"desktop-refresh"','"desktop-wallpaper"','"config-rox"','"pair"','"debug"','"log-level"'):
    assert opt in cli, opt
assert 'stripQtOptions' in (r/'src/main.cpp').read_text()
ipc=(r/'src/roxipc.cpp').read_text()
assert 'SO_PEERCRED' in ipc and 'UserAccessOption' in ipc and 'removeServer' in ipc
main=(r/'src/main.cpp').read_text()
assert 'RoxIpc::send(RoxIpc::filerServerName()' in main and 'setQuitOnLastWindowClosed(false)' in main
assert 'desktop.runTool(' in main
ctl=(r/'src/roxcontroller.cpp').read_text()
assert 'NewInstanceMode::NewTab' in ctl and 'closePagesUnder' in ctl and 'examinePath' in ctl
assert 'QProcess::startDetached(QCoreApplication::applicationFilePath()' not in (r/'src/mainwindow.cpp').read_text(), \
    'new windows belong to the same process'
assert 'rox-qt-cli-test' in cm and 'gtk3_command_line' in cm
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    assert '<name>RoxController</name>' in t and '<source>New Rox-Filer2-QT instances:</source>' in t, ts.name

# 1.0.14: device rows are plain list rows (no QToolButton box), eject drawn by the delegate.
mw=(r/'src/mainwindow.cpp').read_text()
assert 'class PlacesDelegate' in mw and 'handleEjectClick' in mw
assert 'm_places->setItemWidget' not in mw, 'device rows must not be item widgets'

# 1.0.15: audio hover preview is GTK3's mpv --no-video.
# 1.0.16: optional video preview (off by default) embedded with --wid; the
# spurious Leave caused by showing the box must not stop it.
hp=(r/'src/hoverpreview.cpp').read_text()
assert '"--no-video"' in hp and 'audio_hover_preview' in hp
assert 'kVideoKey' in hp and 'value(QLatin1String(kVideoKey), false)' in hp, 'video preview must default to off'
assert '--vo=gpu,x11' in hp and 'canEmbedVideo' in hp
assert 'Qt::WindowDoesNotAcceptFocus);' in hp, 'WindowTransparentForInput stops mpv mapping its video window'
assert 'Leave ignored' in (r/'src/filepane.cpp').read_text()
assert 'rox-qt-hover-test' in cm and 'hover_preview' in cm

assert 'Qt6 6.11.2 EXACT' not in s
for term in ['Qt6::Core','Qt6::Gui','Qt6::Widgets','Qt6::DBus','Qt6::Network']:
    assert term in s
assert 'alreadyActive' in (r/'src/rootpalette.h').read_text()
assert 'SonicThemeBridge::encode(window()->palette())' in filepane
assert 'launcher.setProcessEnvironment(env)' in filepane
assert 'snapshot_platform' in (r/'data/roxfiler-qt-root').read_text()
# 1.0.17: recent names from filesystem timestamps, external changes, and expiry.
recent=(r/'src/recentfiles.h').read_text()
assert 'st_ctim' in recent and 'st_mtim' in recent and 'defaultMinutes = 5' in recent
assert 'RoxRecent::fileIsRecent' in (r/'src/filemodel.cpp').read_text()
assert 'RoxRecent::fileIsRecent' in shell and 'RoxRecentRole' in shell
assert 'external-download.txt' in (r/'tests/test_clicks.cpp').read_text()
for ts in (r/'translations').glob('*.ts'):
    assert 'Recent files in bold (minutes):' in ts.read_text(encoding='utf-8')
# 1.0.19: optional compact layout, palette-painted, switchable live.
cc=(r/'src/compactchrome.cpp').read_text()
assert 'setStyleSheet' not in cc and 'QPalette::WindowText' in cc and 'currentColor' in cc
assert 'src/compactchrome.cpp' in cm and cm.count('src/compactchrome.cpp') >= 2
assert 'ui/layout' in mw and 'void MainWindow::applyLayout()' in mw
assert 'addAction(m_compactMenu->menuAction())' in mw, 'shortcuts must survive the hidden menu bar'
assert 'roxCompactToolbar' in (r/'tests/test_mainwindow.cpp').read_text()
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    for msg in ('Compact Layout', 'Window layout:', '%1 items · %2 free'):
        assert f'<source>{msg}</source>' in t, (ts.name, msg)
# 1.0.20: undo with identity checks; no lsblk or folder count on the GUI thread.
undo=(r/'src/fileundo.cpp').read_text()
assert 'sameObject' in undo and 'st_ino' in (r/'src/fileundo.cpp').read_text()
assert 'FileOps::moveToTrash(copies, false)' in undo, 'undoing a copy must use the Trash'
assert 'FileJob::runTracked' in undo, 'moving back between devices keeps the flushed progress'
assert 'FileUndo::instance()->record' in fileops and 'FileUndo::instance()->record' in filepane
assert 'waitForFinished(2500)' not in mw, 'lsblk must not block the window'
assert 'void MainWindow::requestDeviceScan()' in mw and 'std::thread(' in mw
assert 'dir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries' not in mw
assert cm.count('src/fileundo.cpp') >= 6 and 'file_undo' in cm
# The copy itself is unchanged: synced progress, flush before finishing.
assert 'sync_file_range' in tp and 'syncfs' in tp and 'm_tracker->commandsFinished()' in fileops
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    assert '<name>FileUndo</name>' in t and '<source>Undo Move to Trash</source>' in t, ts.name
    assert '<source>Counting items…</source>' in t, ts.name
# 1.0.21: built-in desktop items (Home, Browser, Terminal, Trash) with
# editable visibility, icon and command, as in Rox-Filer2 GTK3 2.14.0.
assert 'tr("Desktop icons")' in shell and 'desktop-shell/") + e.special' in shell
assert 'QStringLiteral("Command")' in shell and 'DesktopIcons/HomeCommand' in shell and 'DesktopIcons/TrashCommand' in shell
assert 'importedGTKCommands' in shell, 'Home/Trash commands must import once for existing desktops'
assert 'QUrl(QStringLiteral("trash:///"))' not in shell, 'Trash opens in ROX-Filer like GTK3'
assert 'if (!chosen) return;' in shell, 'closing a desktop item menu must not run an action'
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    for msg in ('Desktop icons', 'Icon and command…', '(use default)'):
        assert f'<source>{msg}</source>' in t, (ts.name, msg)
# 1.0.22: browser/terminal preference order on the desktop; root window
# through Polkit first and sudo with a graphical askpass as fallback.
assert '"essorabrowser"' in shell and shell.index('"essorabrowser"') < shell.index('"firefox"') < shell.index('"yandex-browser"')
assert shell.index('"essoraterm"') < shell.index('"lxterminal"') < shell.index('"urxvt"')
rootsh=(r/'data/roxfiler-qt-root').read_text()
assert 'pkexec "$HELPER" "$@"' in rootsh and 'sudo -A -- "$HELPER" "$@"' in rootsh
assert rootsh.index('pkexec "$HELPER"') < rootsh.index('sudo -A'), 'Polkit stays the first method'
assert '126) exit 126' in rootsh, 'a cancelled Polkit dialog must not fall back to sudo'
assert 'exec /usr/bin/rox-filer2-qt --askpass' in (r/'data/rox-qt-askpass').read_text()
assert 'getenv("SUDO_UID")' in (r/'src/rox_qt_root_launcher.c').read_text()
assert 'data/rox-qt-askpass' in cm
assert '"--askpass"' in (r/'src/main.cpp').read_text()
for ts in (r/'translations').glob('*.ts'):
    t=ts.read_text(encoding='utf-8')
    assert '<name>RoxAskpass</name>' in t, ts.name
print('PASS: Qt-only source, 11 TS catalogs, Polkit XML, resources, desktop mode, Qt portability')
PY
for src in qt/src/rox_qt_mount_helper.c qt/src/rox_qt_root_launcher.c qt/src/rox_qt_smb_helper.c; do
   cc -std=c11 -Wall -Wextra -Wpedantic -fsyntax-only "$src"
done
echo 'PASS: all 3 native helpers parse cleanly.'
