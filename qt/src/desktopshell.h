#pragma once

// Native X11/XLibre Qt6 desktop for Fluxbox2-Qt. This component never runs in
// SonicDE's drive-only mode and never writes to the GTK3 ROX configuration.
#include <QListWidget>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QUrl>
#include <QMap>
#include <QSettings>
#include <QWheelEvent>
#include <QWidget>
#include <QString>
#include <functional>

class QDropEvent;
class QDragEnterEvent;
class QDragMoveEvent;
class QPaintEvent;
class QResizeEvent;
class QTimer;
class QFileSystemWatcher;
class QMouseEvent;
class QEvent;

class DesktopIconView final : public QListWidget {
public:
    explicit DesktopIconView(QWidget *parent = nullptr);
    void positionIcon(QListWidgetItem *item, const QPoint &pos) {
        setPositionForIndex(pos, indexFromItem(item));
    }
    // Items must be laid out once before setPositionForIndex() sticks;
    // otherwise only some icons keep the position they were given.
    void layoutNow() { doItemsLayout(); }
    std::function<void()> positionsChanged;
    std::function<void(const QList<QUrl> &, Qt::DropAction)> externalDrop;
    // A desktop has no scrolling: icons that touch the screen edge must not
    // make the whole surface move with the mouse wheel.
    void scrollTo(const QModelIndex &, ScrollHint = EnsureVisible) override {}
protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
    void dropEvent(QDropEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
private:
    QString overlayPressedKey;
public:
    std::function<void(QListWidgetItem *)> ejectClicked;
};

class DesktopShell final : public QWidget {
    Q_OBJECT
public:
    explicit DesktopShell(QWidget *parent = nullptr);
    ~DesktopShell() override;
    bool isSupported() const;
    // Commands sent by another rox-filer2-qt process (GTK3 --desktop-refresh,
    // --desktop-wallpaper, --desktop-apps, --desktop-preferences,
    // --desktop-drive-icon-layout, and a second --desktop). Returns false
    // for an unknown tool.
    bool runTool(const QString &tool);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    struct Drive {
        QString path;
        QString label;
        QString mount;
        QString imagePath;
        QString portableKey;   // PortableDevices::Device::key()
        QString detail;        // tooltip of a portable device
        QStringList iconNames; // portable device icon chain
        bool removable = false;
        bool image = false;
        bool portable = false;
    };
    struct Entry {
        QString key;
        QString title;
        QString path;
        QString icon;
        QString special;
        QIcon picture;
        Drive drive;
    };
    QSettings settings;
    DesktopIconView *icons = nullptr;
    QFileSystemWatcher *watcher = nullptr;
    QTimer *poll = nullptr;
    QString desktopDir;
    QString gtkSettingsPath;
    QString gtkPositionsPath;
    QString fingerprint;
    QString wallpaperPath;
    QString wallpaperMode;
    QPixmap wallpaper;
    mutable QImage wallpaperCache;
    QMap<QString, Entry> entries;
    QMap<QString, QPoint> positions;
    QRect screenRect;
    bool supported = false;
    bool showDrives = true;
    int iconSize = 48;
    bool snapGrid = true;
    bool singleClick = false;
    QStringList activeDeviceOperations;
    void importGtkPreferencesOnce();
    void importGtkDriveLayout();
    void loadPreferences();
    void reloadWallpaper();
    void publishRootWallpaper();
    void enumerate(QList<Entry> *result) const;
    QList<Drive> enumerateDrives() const;
    void refresh(bool force = false);
    void savePositions();
    QPoint getPosition(const QString &key, const QSize &tile) const;
    void applyGeometry();
    void openEntry(const Entry &entry);
    void showContextMenu(const QPoint &point);
    // page 1 = "Desktop icons" (Home, Browser, Terminal, Trash).
    void settingsDialog(int page = 0);
    void wallpaperDialog();
    void setWallpaper(const QString &path, const QString &mode);
    void addLauncher();
    void newFolder();
    void receiveDrop(const QList<QUrl> &urls, Qt::DropAction action);
    void pasteClipboard();
    void trashSelected();
    QStringList selectedFiles() const;
    void operateDrive(const Drive &drive, const QString &action);
    void launch(const QString &command);
    // Starts the first program of the list that exists; false if none does.
    bool launchFirst(const QStringList &programs, const QStringList &arguments = {});
    // Icon of a built-in item: the user's choice or the theme fallbacks.
    static QIcon builtinPicture(const QString &special, const QString &custom);
    void openFolder(const QString &folder);
    QImage renderedWallpaper(const QSize &size) const;
};
