#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
bash -n build.sh build-void.sh package-deb.sh dependencies.sh qt/data/roxfiler-qt-root qt/data/qt-polkit-session qt/data/rox-qt
python3 - <<'PY'
from pathlib import Path
import xml.etree.ElementTree as ET
r=Path('qt')
assert not Path('ROX-Filer/src').exists(), 'unexpected GTK3 tree'
changelog = Path('CHANGELOG.md').read_text(encoding='utf-8')
assert '## Rox-Filer2-QT 1.0.16' in changelog and 'from 1.0.7 through 1.0.16' in changelog, 'consolidated release changelog missing'
assert sum(line.startswith('## ') for line in changelog.splitlines()) == 1, 'expected a single release entry'
assert Path('build-void.sh').exists() and Path('.gitignore').exists(), 'GitHub/Void support missing'
assert len(list((r/'translations').glob('rox-filer2-qt_*.ts'))) == 11, 'translation count'
for f in (r/'translations').glob('*.ts'):ET.parse(f)
for f in (r/'data/polkit').glob('*.policy'):ET.parse(f)
for e in ET.parse(r/'data/rox-qt.qrc').iter('file'):
    assert (r/'data'/e.text).is_file(), 'missing qrc file: '+e.text
s=(r/'src/main.cpp').read_text()
assert '--desktop' in s and 'DesktopShell desktop' in s
assert 'RoxRootPalette::applyChrome' in s
assert (r/'src/rootpalette.h').exists()
s=(r/'src/qt_drives.cpp').read_text()
assert 'm_force' in s and 'DesktopDriveController controller(force)' in s
s=(r/'CMakeLists.txt').read_text()
assert 'find_package(Qt6 6.4 REQUIRED' in s
assert 'VERSION 1.0.16' in s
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
# 1.0.12: unprivileged windows follow the user's GTK3 theme like the root one.
assert 'ROX_QT_KEEP_PLATFORMTHEME' in (r/'src/main.cpp').read_text()
assert 'connect(choose, &QPushButton::clicked, &dialog, [=]' not in shell
assert 'package-deb.sh' in Path('build.sh').read_text()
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
print('PASS: Qt-only source, 11 TS catalogs, Polkit XML, resources, desktop mode, Qt portability')
PY
for src in qt/src/rox_qt_mount_helper.c qt/src/rox_qt_root_launcher.c qt/src/rox_qt_smb_helper.c; do
   cc -std=c11 -Wall -Wextra -Wpedantic -fsyntax-only "$src"
done
echo 'PASS: all 3 native helpers parse cleanly.'
