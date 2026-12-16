#pragma once

#include "filepane.h"

#include <QMainWindow>
#include <QList>
#include <QStringList>

class QAction;
class BrowserPage;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QSplitter;
class QTabWidget;
class QTimer;
class QToolBar;
class QToolButton;
class PathBar;

class MainWindow final : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const QStringList &initialPaths = {}, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Used by RoxController (command line, other processes, -R).
    BrowserPage *activePage() const { return currentPage(); }
    QList<BrowserPage *> pages() const;
    void openInNewTab(const QString &path);
    void navigateCurrent(const QString &path);
    // GTK3 filer_close_recursive(): close what shows `path` or a subfolder.
    void closePagesUnder(const QString &path);
    // GTK3 examine(): `path` changed on disk, rescan what shows it.
    void examinePath(const QString &path);
    // GTK3 paired windows == the F3 split view of the Qt edition.
    void openPaired(const QString &left, const QString &right);
    void showOptions();
    // A hidden window used only for --config-rox must not save its geometry
    // or path over the real ones.
    void setPersistState(bool persist) { m_persistState = persist; }
    // 1.0.19: "classic" (menu bar, two toolbars, status bar) or "compact"
    // (single line-icon toolbar, ☰ menu, path and item count at the bottom).
    bool compactLayout() const { return m_compact; }
    void setCompactLayout(bool compact);
    static bool compactLayoutSetting();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct DeviceInfo {
        QString device;
        QString label;
        QString mountPoint;
        QString fsType;
        QString type;
        QString model;
        qint64 size = 0;
        bool removable = false;
        bool image = false;
        bool protectedImage = false;
        QString imagePath;
    };

    BrowserPage *currentPage() const;
    void buildActions();
    void buildUi();
    void buildPlaces();
    void buildMenus();
    void rebuildBookmarks();
    void rebuildDevices();
    bool handleEjectClick(QEvent *event);
    // 1.0.20: lsblk runs asynchronously; Places is built from the last result.
    QList<DeviceInfo> currentDevices() const;
    static QList<DeviceInfo> parseLsblk(const QByteArray &json);
    void requestDeviceScan();
    void applyStatusCounts(const QString &path, int count, bool hasFree, qint64 freeBytes);
    QString mountPointForDevice(const QString &device) const;
    void addTab(const QString &path, bool makeCurrent = true);
    void closeTab(int index);
    void closeOtherTabs();
    void closeTabsToRight();
    void duplicateCurrentTab();
    void openNewWindow();
    void syncUiFromCurrentPage();
    void updatePreview(const QString &path);
    void updateStatusBar(const QString &path);
    void launchTerminal();
    void openDevice(const QString &device, const QString &mountPoint);
    void mountDevice(const QString &device, bool openAfterMount = true);
    void unmountDevice(const QString &device);
    void openPortable(const QString &key);
    void unmountPortable(const QString &key);
    void addPortableRows();
    void connectSmb();
    void disconnectSmb();
    void showSharedFolders();
    void addCurrentBookmark();
    void addBookmark(const QString &path);
    void handleHostRequest(FilePane::HostAction action, const QString &argument);
    void editBookmarks();
    void showHelp();
    void showAbout();
    void copyOrMoveToOtherPane(bool move);
    void buildCompactChrome();
    void rebuildCompactMenu();
    void applyLayout();
    void applyViewFrames(BrowserPage *page);
    void updateCompactActions();
    void updateWindowTitle();
    void syncPlacesSelection();
    void showStatus(const QString &text, int timeout = 0);
    void clearStatus();
    QLineEdit *activeFilter() const;
    PathBar *activePathBar() const;
    void focusFilterField();

    QSplitter *m_rootSplitter = nullptr;
    QListWidget *m_places = nullptr;
    QString m_imageSnapshot;
    QString m_portableSnapshot;
    QTabWidget *m_tabs = nullptr;
    PathBar *m_pathBar = nullptr;
    QLineEdit *m_filter = nullptr;
    QMenu *m_bookmarksMenu = nullptr;
    QWidget *m_preview = nullptr;
    QLabel *m_previewImage = nullptr;
    QLabel *m_previewInfo = nullptr;

    QAction *m_back = nullptr;
    QAction *m_forward = nullptr;
    QAction *m_up = nullptr;
    QAction *m_refresh = nullptr;
    QAction *m_home = nullptr;
    QAction *m_newTab = nullptr;
    QAction *m_closeTab = nullptr;
    QAction *m_split = nullptr;
    QAction *m_icons = nullptr;
    QAction *m_details = nullptr;
    QAction *m_previewToggle = nullptr;
    QAction *m_sidebarToggle = nullptr;
    QAction *m_terminal = nullptr;
    bool m_persistState = true;
    QAction *m_undo = nullptr;

    // Asynchronous device scan and item count (1.0.20).
    QList<DeviceInfo> m_lsblkDevices;
    QString m_lsblkSignature;
    bool m_lsblkKnown = false;
    bool m_rescanPending = false;
    bool m_rebuildingFromScan = false;
    class QProcess *m_lsblkProcess = nullptr;
    quint64 m_statusGeneration = 0;
    QTimer *m_statusPendingTimer = nullptr;

    // Compact layout (1.0.19).
    bool m_compact = false;
    bool m_layoutApplied = false;
    int m_classicHandleWidth = -1;
    QSize m_classicPlacesIconSize;
    QToolBar *m_navToolbar = nullptr;
    QToolBar *m_filterToolbar = nullptr;
    QWidget *m_content = nullptr;
    QWidget *m_compactBar = nullptr;
    QWidget *m_compactBarLine = nullptr;
    QWidget *m_compactFooter = nullptr;
    QWidget *m_compactFooterLine = nullptr;
    PathBar *m_compactPath = nullptr;
    QLineEdit *m_compactFilter = nullptr;
    QLabel *m_footerInfo = nullptr;
    QString m_footerDefault;
    QTimer *m_footerTimer = nullptr;
    QMenu *m_compactMenu = nullptr;
    QAction *m_compactToggle = nullptr;
    QAction *m_cBack = nullptr;
    QAction *m_cForward = nullptr;
    QAction *m_cUp = nullptr;
    QAction *m_cNewFolder = nullptr;
    QAction *m_cCut = nullptr;
    QAction *m_cCopy = nullptr;
    QAction *m_cPaste = nullptr;
    QAction *m_cRename = nullptr;
    QAction *m_cTrash = nullptr;
    QAction *m_cView = nullptr;
    QAction *m_cInfo = nullptr;
    QAction *m_cSearch = nullptr;
    QAction *m_cSidebar = nullptr;
};
