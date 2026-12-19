# Changelog

## Rox-Filer2-QT 1.0.22 — Desktop icon customization and administrator access — 2026-12-19

This release consolidates all changes since the public 1.0.20 release, including the internal 1.0.21 development cycle.

### Desktop icon customization

- Add General and Desktop icons tabs to Desktop preferences. Configure visibility, icon and command independently for Home, Browser, Terminal and Trash.
- Choose an image with a live preview, restore the default icon, or browse for a command. Existing theme icon names are supported; a missing custom image falls back to the default icon.
- Add the "Icon and command…" action to each built-in desktop item's context menu. A custom command takes precedence; an empty command keeps the default action.
- Home opens ROX-Filer in the home directory. Browser and Terminal launch the first available application in their respective preference lists, starting in the user's home directory. If none can be launched, a message points to Desktop icons preferences.
- Browser priority: Essora Browser (`essorabrowser`, `essora-browser`), Firefox/Firefox ESR, Yandex Browser, then `defaultbrowser`, `x-www-browser`, `sensible-browser`, followed by LibreWolf, Waterfox, Pale Moon, Chromium, Ungoogled Chromium, Chrome, Brave, Vivaldi, Opera, Edge, SeaMonkey, Falkon, qutebrowser, Epiphany, Midori, NetSurf and Dillo.
- Terminal priority: `essoraterm`, `lxterminal`, `urxvt`, then `defaultterminal`, `x-terminal-emulator`, followed by rxvt, Sakura, Xfce Terminal, MATE Terminal, QTerminal, Konsole, Terminator, Tilix, Alacritty, Kitty, Foot, WezTerm, GNOME Terminal, st and xterm.
- Open Trash directly in ROX-Filer instead of relying on a `trash:///` URL handler.
- Import GTK3 `HomeCommand` and `TrashCommand` once from `desktop.conf`, including on existing installations that already imported the other GTK3 settings.

### Administrator access

- Keep Polkit (`pkexec`) as the preferred authorization method. If it is unavailable or returns status 127, use `sudo -A` as a fallback, provided sudo is installed and the user is authorized to use it. This is useful on Void and other lightweight Linux installations without a configured Polkit agent.
- Add a native Qt6 graphical askpass dialog, installed as `/usr/lib/rox-filer2-qt/rox-qt-askpass`. Preserve an existing executable `SUDO_ASKPASS` setting; the password is passed to sudo via its askpass interface.
- Do not fall back to sudo when the Polkit authentication dialog is cancelled (status 126).
- Accept `SUDO_UID` in addition to `PKEXEC_UID` when identifying the caller for X11 authentication and theme handling.
- Report launcher failures through `notify-send` or `xmessage` when available, in addition to stderr.
- Allow explicit selection of the authorization method with `ROX_QT_ROOT_METHOD=pkexec` or `ROX_QT_ROOT_METHOD=sudo`.

### Fixes, languages and packaging

- Fix an unintended action when closing a desktop item's context menu without selecting an option, which could previously trigger a mount request.
- Update the 11 translation catalogs with the desktop customization and administrator dialog strings.
- Update the English and Spanish README files and the dependency documentation.
- Include the askpass helper in CMake installation and validate its presence when generating the Debian package. Recommend `pkexec | sudo` in the DEB.
- Retain Qt 6.4+ compatibility requirements and the optional Essora Qt6 SDK, with the existing portable build scripts for Debian/Devuan/Essora, Void and Arch.

## Rox-Filer2-QT 1.0.20 — Compact layout, Undo and responsiveness — 2026-12-16

This release consolidates the changes developed since the public 1.0.18 release, including the internal 1.0.19 development cycle.

### Compact window layout

- Add an optional compact layout, selectable from Options → Appearance → Window layout or View → Compact Layout. Apply it live to every window; the classic layout remains the default.
- Introduce a single toolbar with line icons for navigation, new folders, cut, copy, paste, rename, Trash (or permanent deletion inside Trash), view mode, properties, search, sidebar and the main menu. Embedded SVG icons follow the active Qt palette; the icon theme is used when QtSvg is unavailable.
- Move the menu bar into the ☰ menu (also F10) while keeping keyboard shortcuts available.
- Add a full-height Places sidebar with rounded selection rows, palette-aware hover effects, discreet section headings, existing XDG folders only, and integrated eject indicators.
- Add a compact footer with location breadcrumbs, item count, free space and operation messages; collapse long paths and hide the tab bar when only one tab is open.
- Remove file-view frames in compact mode and show the current folder in the window title. Use the active Qt palette without stylesheets, including in LUVAREK, qt6ct and administrative windows. Window decorations remain managed by the window manager.

### Undo file operations

- Add Edit → Undo (Ctrl+Z), with up to 50 in-memory operations: copy, move, move to Trash, rename, new folders, new files (including templates) and links. The menu identifies the operation to undo; in compact mode it is under ☰ → Edit.
- Check device and inode identity before undoing; for regular-file copies and newly created files, also check size and modification time. Renames and moves preserve the current contents of the original item, including new files inside moved folders.
- Send undone copies to the Trash rather than permanently deleting them. Remove newly created folders only when empty and newly created files only if their recorded identity and metadata still match. Copied directory contents are not checked recursively.
- Exclude permanent deletion, replacement of existing items and folder merges from undo history. Keep Ctrl+Z available for normal text editing in location and filter fields.
- Record eligible copy and move operations after the job finishes. Preserve tracked transfer progress and destination flushing when moving files back across devices.

### Responsiveness

- Run `lsblk` asynchronously when refreshing Places, mounting devices or switching layouts. Reuse the most recent result and rebuild Places only when the device data changes.
- Discover new mount points from `/proc/self/mounts` instead of running another `lsblk` command.
- Move folder item counts and free-space queries to a background thread. Ignore outdated results when navigating and display “Counting items…” if a result takes more than 150 ms.

### Languages, build and tests

- Include the new compact layout and Undo strings in all 11 translation catalogs, with English as the source language.
- Add the `file_undo` regression test and extend the window smoke test for live layout switching and keyboard shortcuts. Undo test cases include copies, moves, edited copies, moved folders with new contents, Trash restoration, name conflicts, links, new folders, renaming, cross-device moves when available and the history limit.
- Retain the Qt 6.4+ build configuration, optional Essora Qt6 SDK, and Debian/Devuan/Essora, Void and Arch build support.
- Update the English and Spanish README files with a screenshot of the compact layout running in LUVAREK.

## Rox-Filer2-QT 1.0.18 — Theme and desktop entry icons

- Display the `Icon=` entry of `.desktop` files in file views and use the same resolver for desktop launchers.
- Extend Qt icon lookup to XDG, hicolor, pixmaps and Flatpak paths.
- Capture the Luvarek palette before deferred style initialization in root launcher snapshots.
- Preserve the native Luvarek style without forcing Fusion.
- Show desktop unmount/eject arrows on mounted drive icons, reusing the existing ROX-Filer2-QT unmount logic directly from the desktop.
- Draw the desktop unmount indicator as a clean transparent overlay instead of a theme-dependent dark button background, and make only the overlay itself clickable for unmounting.

## Rox-Filer2-QT 1.0.17 — 2026-11-29

This release focuses on native Qt6 appearance, consistent administrative windows, portable-device support and safer device operations.

### Native Qt6 appearance

- Prioritize LUVAREK in its own session and the active native Qt6 style, palette, font and icon theme in other Qt desktops. Use optional GTK3 platform integration only as a last resort in sessions without native Qt integration.
- Use configured qt6ct in lightweight sessions when available, without requiring KDE Frameworks.
- Add slim, rounded, palette-aware scrollbars for generic Qt6 styles and LUVAREK, including `luvarek-external`. Preserve native Breeze and Kvantum styles.
- Fix mouse dragging and track clicks on vertical and horizontal rounded scrollbars, while keeping wheel and keyboard scrolling.
- Apply a consistent Qt theme policy to the file manager, desktop and SonicDE drive helper.

### Recent files and folders

- Restore the classic ROX-style bold filenames for recent files and folders, including downloads and copies made outside ROX.
- Detect recent modification and metadata-change timestamps (mtime/ctime), including copies preserving the original modification date and newly created symbolic links. Do not use access times.
- Keep the indication for five minutes by default, configurable from Options → Appearance (0 disables it). Recognize recent files when reopening a folder or restarting the filer.
- Use the active Qt font without a forced background color in both icon and detailed views, split panes, and on the native Qt desktop. Refresh visible file views periodically and update desktop labels without rebuilding icons solely when the indication expires.
- Add regression checks for external file creation, preserved timestamps, expiration, disabled highlighting and bold font selection; translate the new preference into all supported languages.

### Administrative windows

- Pass the live Qt palette, style, font, icon theme and accent color from the user's session when opening folders as root.
- Remove administrative stylesheets that override native Qt widgets. Preserve available system styles, including LUVAREK's external style, where safe.
- Separate administrative processes by the authenticated caller and theme snapshot, including the platform theme and style override, to prevent windows with different appearances from sharing an instance.
- Remove the explicit Fusion fallback, including the internal LUVAREK scrollbar base. Preserve the resolved system style and validated user palette if the exact style is unavailable to root; do not load user-owned plugins or private theme configuration as root.
- Capture the current window palette for context-menu elevation and avoid forwarding stale style overrides for LUVAREK. Qt may still select its own default style if no integration is available.

### Portable devices

- Add Android/MTP support (`simple-mtpfs` or `jmtpfs`), PTP cameras (`gphoto2` and `gphotofs`), and iPhone/iPad (`idevice_id`, `ideviceinfo` and `ifuse`).
- Integrate the Portable Devices group into the file manager, native Qt desktop and SonicDE drive helper. Devices are mounted on demand, never automatically.
- Discover explicitly addressed MTP devices using `jmtpfs` bus/device IDs and enumerate iOS devices individually. Retain legacy helper fallbacks when explicit addressing is unavailable.
- Use Linux USB hotplug notifications with a shared background scanner and periodic polling fallback. Refresh mounted entries from the current mount table.
- Keep the original mount directory layout and human-readable device labels during a mount. No GVfs or mobile development libraries are required.

### Stability and safety

- Serialize mount and eject operations using path leases, with advisory locks between cooperating ROX processes of the same effective user.
- Protect copy/move operations against simultaneous eject requests from cooperating ROX processes while a transfer is running.
- Verify actual mount-table state before reporting a successful unmount. Keep ordinary (non-forced) unmount behavior.
- Only remove empty mount directories created and tracked by the current process; never infer ownership from their names or filesystem type. Reject pre-existing mount targets rather than reusing them blindly.
- Leave both panes of split tabs and other file-manager windows in the same process before ejecting a portable device. Respect removable-device and mounted-only sidebar preferences.
- Keep device operations alive if their initiating window closes. Restrict administrative helper lookup to system directories.

### Build, languages and testing

- Preserve Qt 6.4+ / C++20 compatibility, Debian/Devuan/Essora/Arch/Void build scripts, and optional Essora Qt6 SDK support.
- Retain English and all 11 translation catalogs, including the new busy-device message.
- Extend regression coverage for Qt theme inheritance, scrollbar mouse events, addressed MTP discovery, concurrent operations and protection of pre-existing mount directories.

### Known limitations

- Native desktop support remains X11/XLibre only.
- Multiple MTP devices require explicit addressing from the available helper; legacy index-based helpers and PTP retain their existing limitations. Physical-device testing is still needed.
- Transfer locks coordinate cooperating ROX processes running as the same effective user; other applications or users rely on the filesystem's normal unmount protection. An unmounted directory from an older process is not automatically deleted.
- The source was statically validated; a full Qt6 build, graphical checks and tests with physical devices are still required.

Thanks to Sofiya for testing the Qt appearance and pointing out the visual regression.

**License:** GPL-3.0

## Rox-Filer2-QT 1.0.16 — 2026-11-25

Consolidated release covering changes from 1.0.7 through 1.0.16.

### File management and device handling

- Standalone C++20/Qt6 file manager with the modern ROX-Filer2 interface, tabs, split view, Places, quick filtering, thumbnails, MIME-aware application launching and drag-and-drop file operations. The GTK3 edition remains independent.
- Copy and move progress tracks destination writes, transferred bytes and estimated remaining time. The destination filesystem is flushed before the transfer is reported complete.
- ISO, SFS/SquashFS and IMG mounting, including supported partitions in raw disk images, with managed mounts available in Places and on the desktop.
- UDisks2/D-Bus drive management, restricted Polkit helpers, SMB/CIFS connections and Samba user-share tools.
- Redesigned Devices list: ordinary selectable rows with theme-aware highlighting, keyboard navigation, inline eject icons and file drops onto mounted partitions. Removed the unwanted button backgrounds in root windows.

### Native Qt6 desktop

- Added a full native X11/XLibre desktop with `rox-filer2-qt --desktop`, designed for Fluxbox2-Qt and compatible window managers.
- Manages wallpapers, desktop files, application launchers, Home, Browser, Terminal, Trash, removable drives and managed disk images, with contextual actions and Qt6 preferences.
- Desktop copy/move operations use the same tracked transfer and final filesystem synchronization as the file manager.
- Added an explicit **Force SonicDE mode** option, disabled by default. When enabled, only the independent drive-icon process runs; it does not manage the wallpaper or the rest of the desktop. Installed SonicDE binaries and session variables no longer select this mode automatically. `rox-qt-drives --force` remains available as a manual override.
- Improved automatic drive placement using available screen geometry and collision checks. Imported GTK3 drive-group anchors, offsets, spacing, orientation, packing order and icon size when available; otherwise drives use the automatic right-side layout.
- Added preferences for drive-group layout, cell dimensions, offsets and automatic arrangement. Existing GTK3 desktop configuration and icon positions are read without modifying the original files; subsequent changes are stored in Qt settings.
- Added a wallpaper chooser with thumbnails from `/usr/share/backgrounds` and immediate application of wallpaper, style and background color. Fixed the Qt6 wallpaper dialog callback compilation error.
- Fixed desktop and icon context menus, unwanted mouse-wheel and drag scrolling, icon repositioning when changing wallpapers, and missing default desktop icons.
- Added the desktop launcher and removed the About dialog's SonicDE-only wording.

### Appearance and administrative windows

- Normal windows and the desktop use the user's GTK3 platform theme when `qt6-gtk-platformtheme` is installed, with icon theme selection from GTK3 settings.
- Administrative windows inherit a validated snapshot of the calling user's palette, style, font and icon theme rather than loading root's GTK3 platform theme. Root permissions and configuration remain separate.
- `ROX_QT_KEEP_PLATFORMTHEME=1` allows opting out of automatic platform theme selection.

### Command line, single instance and diagnostics

- Added GTK3-style command-line parsing with `getopt_long()`, including abbreviated long options, grouped short options and options after file arguments.
- Added directory opening, file selection and examination, window closing, MIME queries, URL handling, separate instances, user labels, desktop commands, split-view pairing and diagnostic options. See `rox-filer2-qt --help`.
- Command-line file arguments now follow ROX run semantics: open folders, run application directories and executables, launch `.desktop` files, mount supported images or fstab mount points, and open other files in their MIME applications.
- Single-instance request forwarding through a user-only socket with peer UID verification. `-n` explicitly starts a separate instance; a busy or unresponsive owner is not replaced.
- Multiple file-manager windows now run in one process. Added the **New Window / New Tab** preference for incoming navigation requests, while the New Window menu command always opens a window.
- Added `-R/--RPC` support for GTK3 SOAP requests: Version, FileType, Run, OpenDir, CloseDir, Examine, Show, RunURI, PairWindows and PairRealign. Unsupported methods return an explicit fault.
- Desktop commands are forwarded to the running desktop; another `--desktop` invocation refreshes it instead of creating a duplicate.
- Added GTK3-style diagnostic logging with five-file rotation and a 2 MiB cap, stored separately under `~/.local/state/rox-filer2-qt/`.
- Added Qt6 Network support for local IPC.

### Audio and video previews

- GTK3-style audio hover preview using mpv: audio plays after one second over a file and stops when the pointer moves away. It respects the GTK3 `audio_hover_preview` setting until overridden in Qt Options.
- Added optional video hover preview under Options → Preview and media, disabled by default. Videos play with sound in a 320 × 180 popup after one second on X11/XLibre when embedding is available.
- mpv runs as a separate process with safe automatic hardware decoding and GPU/X11 output fallback. Fixed the black preview box by waiting for the final exposed window ID and ignoring spurious Leave events while the pointer remains over the same item.
- The video popup avoids the pointer, adjusts near screen edges, does not take focus, and closes on pointer movement to another item, leaving the view, scrolling or clicking.
- Wayland and root sessions using `run-as-spot` fall back to audio-only playback with a status message when video cannot be embedded. Added hover preview diagnostics.

### Build, translations and tests

- Qt 6.4 or newer, C++20, CMake and Qt translation tools; supports the system Qt6 SDK or the optional Essora SDK. Qt5 is not supported.
- Build and dependency scripts for Debian, Devuan, Essora, Void and Arch; Debian package generation and a Void-specific build wrapper.
- Updated all 11 translation catalogs, desktop launchers, icons and documentation. English remains the fallback language.
- Regression tests include transfer progress, image mounting, file operations, drag-and-drop, device rows, GTK3 command-line handling, single-instance behavior and hover previews. Source validation also checks translation XML, resources, shell syntax and native helpers.

### Known limitations

- The native desktop requires X11/XLibre and Xlib development headers. No Wayland desktop layer or legacy PuppyPin XML support is provided.
- The Qt edition keeps only the Modern interface. Legacy ROX panels, GTK3 `--diagnose-*` options, some SOAP methods and full session-tab restoration are not implemented. `--pair` uses split view rather than paired windows.
- Android MTP, camera PTP and Apple iOS workflows were not integrated in the Qt UI in this release.
- Thumbnail, SVG and media support depend on available Qt image plugins and runtime helpers; some strings and console messages remain in English.
- Compilation and graphical integration testing on the target distributions are recommended before deploying for critical file operations.
