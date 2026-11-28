# Changelog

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
- Android MTP, camera PTP and Apple iOS workflows are not yet fully integrated in the Qt UI. Optional dependencies alone do not enable them.
- Thumbnail, SVG and media support depend on available Qt image plugins and runtime helpers; some strings and console messages remain in English.
- Compilation and graphical integration testing on the target distributions are recommended before deploying for critical file operations.
