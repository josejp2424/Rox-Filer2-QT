# Rox-Filer2-QT 1.0.22

For Luvarek desktop integration, use Luvarek 0.1.3 or later. Desktop entry icons are resolved by name from the active icon theme, hicolor and XDG/Flatpak icon paths.

<p align="center">
  <img src="qt/data/rox-filer2-qt.svg" alt="Rox-Filer2-QT" width="180">
</p>

<p align="center">
  <strong>A modern Qt6 file manager built on the ROX-Filer philosophy.</strong>
</p>

**Rox-Filer2-QT** is an independent, Qt6-based edition of Rox-Filer2 developed as part of the **Essora Project**. It brings the speed and direct file-management workflow of ROX to a modern interface, with tabs, split views, a Places sidebar, file previews, device management and a native Qt6 desktop for X11/XLibre.

It is designed for **Essora, SonicDE, KDE Plasma** and other Linux desktops. It can be compiled using the distribution's Qt6 development packages; Essora's custom Qt installation is **not required**.

This is a **Qt6-only application with one modern interface**. It is not a GTK-to-Qt theme conversion, and it does not replace an existing ROX-Filer GTK installation.

## Screenshots

![Rox-Filer2-QT compact layout and Appearance preferences on LUVAREK](screenshot/compacta.webp)

*Compact layout on LUVAREK Desktop Environment, with Appearance preferences open.*

## Appearance

Native Qt6 styles such as Breeze and Kvantum remain in control when selected by the desktop. When Qt itself resolves a generic style (such as Windows or Fusion), Rox-Filer2-QT provides slim, rounded scrollbars drawn using the active Qt palette. LUVAREK (including `luvarek-external`) uses the same rounded scrollbars without replacing its application style. The same fallback is used for administrative windows. Explicit application stylesheets are not overridden.

Recently created, copied, renamed or modified files and folders are shown in **bold** for five minutes by default, including files created by other applications. The duration can be changed or disabled in Options → Appearance → Recent files in bold (minutes). Linux modification and metadata-change timestamps are used; the bold indication also works when a folder is reopened and on the native Qt desktop. Administrative sessions keep separate preferences.

### Compact layout

Besides the classic layout (menu bar, two toolbars and status bar) there is a **compact** layout: a single toolbar of line icons (back, forward, up, new folder, cut, copy, paste, rename, trash, view, properties, search, sidebar and ☰), a full-height sidebar that highlights the current place, and the location (Home › …) with the item count at the bottom. The usual menus live under ☰ (F10) and every shortcut keeps working.

Choose it in Options → Appearance → Window layout, or View → Compact Layout; it switches live in every window. It is painted only with the active Qt palette (no style sheets), so it follows LUVAREK themes, qt6ct and administrative windows. The window manager still draws the title bar. The classic layout remains the default and is unchanged.

## Undo

Edit → Undo (Ctrl+Z) reverts up to 50 recent file operations in the current process: copy, move, move to Trash, rename, new folders or files and links. ROX checks filesystem identity; for regular-file copies and newly created files it also checks size and modification time. Moves and renames preserve current contents. Undoing a copy sends it to the Trash, including copied folders (their contents are not checked recursively). Permanent deletion, replacements and folder merges cannot be undone. Tracked transfers retain destination flushing before completion.

## Responsiveness

Device discovery, folder item counts and free-space queries run in the background to reduce delays on large folders and network shares.

## Desktop icons

In Desktop preferences → Desktop icons, choose for Home, Browser, Terminal and Trash whether they are shown, their icon (an image file or a theme icon name) and the command they run. An empty command keeps the default action: Home opens ROX-Filer in the home folder, Browser opens the first installed of essorabrowser, firefox, yandex-browser and other common browsers, Terminal opens the first installed of essoraterm, lxterminal, urxvt and other common terminals, and Trash opens the Trash in ROX-Filer. Each item's right-click menu has "Icon and command…". Values from the GTK3 `desktop.conf` are imported once.

## ROX-Filer as administrator

`roxfiler-qt-root` (the "ROX-Filer2-QT (Administrator)" launcher) tries Polkit (`pkexec`) first. When it cannot be used — pkexec missing, the `polkitd` service not running or no authentication agent, as often on Void — it uses `sudo` with its own graphical password dialog; your user must be allowed to use sudo. On Void, to use Polkit: `ln -s /etc/sv/polkitd /var/service/` and a graphical agent in the session. `ROX_QT_ROOT_METHOD=pkexec` or `=sudo` forces one method.

## Command line

Rox-Filer2-QT accepts the command line of Rox-Filer2 2.14 (`rox-filer2-qt --help`).
A second call hands its request to the filer that is already running and
exits; `-n` starts a separate instance. Examples:

```sh
rox-filer2-qt ~/Downloads            # open a folder (or run/open a file)
rox-filer2-qt -s ~/notes/todo.txt    # open the folder and select the file
rox-filer2-qt -x ~/notes             # the folder changed: rescan it
rox-filer2-qt -D /media/usb          # close what shows /media/usb
rox-filer2-qt --pair ~/a ~/b         # two folders side by side
rox-filer2-qt --desktop-refresh      # refresh the running desktop
echo '<SOAP envelope>' | rox-filer2-qt -R
```

Options → General → *New Rox-Filer2-QT instances* chooses New Window
(default) or New Tab, like the GTK3 option. Legacy panels (`-t/-B/-l/-r/-b`)
are not implemented yet and say so.

## Highlights

### Modern file browsing

- Tabbed browsing and **split view (`F3`)** for working with two locations side by side.
- Places sidebar for convenient access to folders, devices and mounted images.
- Path navigation, file search and **quick filtering (`Ctrl+I`)**.
- Icon and detailed file views, image thumbnails and an optional preview pane.
- Drag-and-drop operations, context menus, MIME-aware opening and application selection.
- Copy, move, rename, delete, create links and folders, and advanced file selection.

### Audio and video previews

With `mpv` installed, audio files can be previewed by resting the pointer on a file for one second. Options → Preview and media also provides an optional video preview with sound, disabled by default. The video popup is available on X11/XLibre when embedding is supported; Wayland and root sessions using `run-as-spot` fall back to audio-only playback.

### File transfers you can follow

Copy and move operations have a dedicated progress interface with transferred data, progress and estimated time remaining. For copied data, Rox-Filer2-QT also performs destination filesystem synchronization before reporting the operation complete, rather than closing the progress window while buffered writes are still pending.

### Drives, disk images and network shares

- Mount and unmount removable drives using **UDisks2 and D-Bus**, with Polkit authorization when needed.
- Open and manage **ISO, SFS, SquashFS and IMG** images, including supported partitions in raw disk images.
- Show ROX-managed mounted images in Places and, when enabled, among desktop drive icons.
- Connect to **SMB/CIFS** shares and work with Samba user shares when the required system utilities are available.
- No mandatory GVfs dependency for the main file-management and mounting workflows.

### Two separate desktop modes (Fluxbox2-Qt / SonicDE)

**Full native Qt6 desktop for Fluxbox2-Qt**: `rox-filer2-qt --desktop` opens a
long-running, native X11/XLibre EWMH desktop window. The Qt shell manages the
wallpaper (Fill/Fit/Center/Stretch/Tile), file and `.desktop` launchers in
`~/Desktop`, four built-in icons (Home, Browser, Terminal, Trash), mounted
images, removable disks, icon placement and preferences. The wallpaper is
published to `_XROOTPMAP_ID` for pseudo-transparent X11 panels. Its context
menus, settings, prompts and icon chooser are Qt Widgets, not GTK dialogs.

Drag external files onto the desktop to copy/move/link them, or use Ctrl+C,
Ctrl+X and Ctrl+V. Copies/moves go through the **existing Qt FileOps transfer
engine with byte progress and destination flush**. Right-click on empty space
to change the wallpaper, arrange icons, add an application, create a folder or
open desktop preferences. F5 refreshes; Ctrl+A selects all; Delete moves
selected files to Trash (after confirmation).

**SonicDE / KDE drive-only mode**: Enable **Force SonicDE mode** in Options
or desktop preferences to make `--desktop` start only the independent drive-icon
process, without claiming the wallpaper. The switch is off by default and is
not enabled automatically by installed SonicDE components. The manual command
`rox-qt-drives --force` remains available. Only enable one desktop owner per X11 session.

The full desktop reads GTK3 ROX's original drive-group layout, `desktop.conf` and
`desktop-positions.conf` once for initial preferences and loads legacy icon
positions by their SHA256 URI identifiers, but **never writes** to GTK3 config.
The new mode saves its own values under Qt `QSettings` in the
`ROX-Filer2/rox-filer2-qt` namespace. Existing GTK3 ROX installs remain
intact. The desktop folder is `~/Desktop` (as in the latest GTK3 edition).

The 11 translation catalogs now contain the Qt desktop's string keys; the
main desktop actions have localized translations, and some newly introduced
advanced prompts currently fall back to English pending review.

### Administrative access and appearance

Normal windows and the desktop prioritize the active Qt6 session style, palette and icons. LUVAREK is preferred in its own session; SonicDE, KDE Plasma and LXQt retain their native integration. In lightweight sessions without a native style, configured qt6ct is preferred, followed by the optional GTK3 platform plugin. ROX never explicitly selects Fusion as a fallback; if no integration is found Qt chooses its own default.

A dedicated **`roxfiler-qt-root`** launcher opens an administrative file-manager window using the configured authorization mechanism. It carries over a validated snapshot of the user's Qt palette, font, style and icon theme, while keeping root's own permissions and configuration separate. Administrative instances reuse a process only when the authenticated caller, inherited theme snapshot, platform theme and style override match. If the exact style depends on private user configuration or cannot be recreated safely, root keeps the resolved system style with the inherited palette; no user-owned plugin or stylesheet is loaded. Exact visual parity depends on the installed Qt runtime and theme.

Generic Qt6 styles and LUVAREK use slim, palette-aware rounded scrollbars with native mouse, wheel and keyboard handling. Breeze and Kvantum retain their own scrollbars.

### Languages

English is the default interface language. Eleven additional Qt translation catalogs are included: **Arabic, Catalan, German, Spanish, French, Hungarian, Italian, Japanese, Portuguese, Russian and Chinese**. Untranslated strings fall back to English.

## Supported platforms and requirements

Rox-Filer2-QT targets Linux systems with **Qt 6.4 or newer**, a C++20 compiler, CMake 3.22 or newer, Qt Widgets, Qt D-Bus, Qt Network and Qt translation tools (`lrelease`). Qt SVG is recommended for improved SVG rendering.

Build helpers are included for **Debian, Devuan, Essora, Void Linux and Arch Linux**. Other distributions can build the project when the required Qt6 development SDK and supporting tools are available. Neither systemd nor GTK3 is a compile-time requirement.

The application is written for Qt6; **Qt5 is not supported**.

## Build from source

Clone or download the source, then run these commands from the project directory. **Compilation does not require root privileges.**

### Debian, Devuan, Essora and other supported distributions

```bash
./dependencies.sh --check
JOBS=4 ./build.sh
./build-qt/rox-filer2-qt "$HOME"
```

### Void Linux

The Void build script selects the **system Qt6 SDK** and does not build a Debian package:

```bash
./dependencies.sh --check
JOBS=4 ./build-void.sh
./build-qt/rox-filer2-qt "$HOME"
```

If development packages or runtime tools are missing, run one of the following **as root**, then return to your regular user account to compile:

```bash
./dependencies.sh --install-build   # Compiler, Qt6 and development libraries
./dependencies.sh --install-full    # Also install available runtime/device tools
```

The dependency installer uses the package names appropriate for APT, XBPS or pacman. It includes optional development libraries and tools for **libmtp, libgphoto2, libimobiledevice, Samba/libsmbclient, FUSE 2/3** and related devices. See [Dependency details](docs/DEPENDENCIES.md).

### Select your Qt6 installation

`build.sh` automatically detects a suitable SDK. On Essora it can use `/opt/essora/qt6`; on Void the system SDK is selected by default. You can override the selection:

```bash
QT_MODE=system JOBS=4 ./build.sh           # Distribution Qt6
QT_MODE=essora JOBS=4 ./build.sh           # /opt/essora/qt6
QT_PREFIX=/path/to/qt6 JOBS=4 ./build.sh  # Custom Qt6 prefix
```

On Debian-family systems, `build.sh` also creates a `.deb` in `output/` when packaging tools are available. To compile without generating a package:

```bash
PACKAGE_DEB=0 ./build.sh
```

A package built against Essora's Qt in `/opt` needs a compatible Essora Qt runtime on the destination computer. **Use `QT_MODE=system` when building for the distribution's own Qt6 packages.**

## Installation and usage

Install the compiled application through its generated distribution package where possible. Alternatively, as root:

```bash
cmake --install build-qt
```

Useful commands after installation:

```bash
rox-filer2-qt "$HOME"       # Open the file manager
rox-filer2-qt --desktop     # Full native Qt6 desktop in Fluxbox2-Qt (X11/XLibre)
rox-qt-drives --force       # Drive icons only, for SonicDE/KDE
rox-filer2-qt --list-images # List detected mounted images
roxfiler-qt-root            # Open an administrative window
```

The installation also provides `rox-qt` and `rox-qt-drives`. It does **not** overwrite an existing `/usr/bin/rox` command by default, so the GTK version and this Qt edition can coexist.

### Start in Fluxbox2-Qt

Add **one** line to Fluxbox2-Qt's own session startup (not SonicDE's):

```sh
rox-filer2-qt --desktop &
```

Do not enable the GTK3 ROX desktop or another wallpaper/desktop owner in the
same session. To test from a terminal in Fluxbox2-Qt, simply run
`rox-filer2-qt --desktop` and use Ctrl+C in that terminal to exit; the
application stays active while the desktop window is open. The program
protects against two Qt desktop instances using a per-user session lock.

## Current scope

Rox-Filer2-QT is a usable, separately developed Qt frontend, not a promise of exact GTK3 feature parity:

- **Portable devices** (Android/MTP, PTP cameras, iPhone/iPad) work as in Rox-Filer2 GTK3: they appear under *Portable Devices* in the Devices list, on the Qt desktop and in the SonicDE drive helper, and are mounted with the runtime helpers `simple-mtpfs` or `jmtpfs`, `gphoto2` + `gphotofs`, and `idevice_id` + `ifuse`. No GVfs and no mobile development library is used; a missing helper only hides that kind of device. An iPhone must be unlocked and trusted (paired) first; an Android phone must be in *File transfer* mode. Addressed MTP devices can be selected individually with `jmtpfs`; older helpers and PTP retain their existing limitations. USB hotplug notifications trigger a background refresh, with polling as a fallback. Copy/move and eject operations coordinate across ROX processes of the same effective user; the mount table is checked before reporting a successful eject. Only empty mount directories created by the current process are cleaned up. Existing directories are not reused automatically.
- **Native desktop** requires X11/XLibre and `libX11` development headers
  at build time. The file browser still builds without X11, but full
  `--desktop` is unavailable. No Wayland desktop layer is implemented.
- This is a native desktop compatible with `~/Desktop`, not an interpreter
  for historic ROX `PuppyPin` XML. Widgets, per-monitor wallpaper layouts,
  network-drive icons and advanced GTK3 Desktop configuration may require
  future work; test visually on Fluxbox2-Qt before daily deployment.
- Available thumbnails and previews depend on Qt image formats and installed runtime helpers.

For important files, test copy, move and delete operations with disposable data before putting a new build into daily use.

## Development and testing

```bash
./validate-source.sh
WITH_TESTS=1 PACKAGE_DEB=0 ./build.sh
```

The Qt regression suite covers file operations, Undo, compact layout switching, transfer progress, drag and drop, application opening, selections, extended attributes, command-line handling, hover previews and UI interactions. Build tests run through CTest.

See [README en español](README-ES.md), [dependency documentation](docs/DEPENDENCIES.md) and [CHANGELOG.md](CHANGELOG.md) for further information.

## Project and credits

Rox-Filer2-QT is developed as part of the **Essora Project** and builds on the work of the original **ROX-Filer / Rox-Filer2** authors and subsequent contributors. Their authorship, copyright notices and applicable licensing are retained. See [LICENSE](LICENSE) and the source headers.

This project is an independent Qt edition; it is **not an official SonicDE release** or a replacement for the GTK3 Rox-Filer2 codebase.
