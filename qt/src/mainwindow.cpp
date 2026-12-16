#include "mainwindow.h"
#include "roxoptions.h"
#include "roxcontroller.h"
#include "browserpage.h"
#include "filepane.h"
#include "filedrop.h"
#include "fileops.h"
#include "hoverpreview.h"
#include "thumbnailer.h"
#include "pathbar.h"
#include "drivemount.h"
#include "imagemounter.h"
#include "portabledevices.h"
#include "deviceoperationguard.h"
#include "compactchrome.h"
#include "fileundo.h"

#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QAbstractSpinBox>
#include <QClipboard>
#include <QCursor>
#include <QMimeDatabase>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QGroupBox>
#include <QStackedWidget>
#include <QSpinBox>
#include <QScrollArea>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLocale>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPointer>
#include <QPixmap>
#include <QRegularExpression>
#include <QSettings>
#include <QScreen>
#include <QSizePolicy>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStorageInfo>
#include <QStyle>
#include <QTabWidget>
#include <QTabBar>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QMouseEvent>
#include <QAbstractScrollArea>
#include <QPainterPath>
#include <QSignalBlocker>
#include <dirent.h>
#include <thread>
#include <QHelpEvent>
#include <QToolTip>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QtAlgorithms>
#include <algorithm>
#include <functional>
#include <unistd.h>

namespace {
enum PlaceRoles {
    PathRole = Qt::UserRole,
    DeviceRole,
    MountPointRole,
    DeviceRowRole,
    EjectRole,        // the row shows the unmount (eject) icon
    ImagePathRole,    // set for a ROX-managed disk image
    PortableRole      // key of a phone, camera or other portable device
};

// GTK3 drives list: a device is an ordinary row (icon + name) like the
// Places entries, with the eject icon at its right end. 1.0.13 and earlier
// put a QToolButton in each row, which drew a box around every partition.
constexpr int kEjectSize = 16;
constexpr int kEjectMargin = 6;

// The compact layout draws rows as inset "pills"; the eject icon moves in
// with them so painting and hit-testing stay identical.
constexpr int kCompactInset = 8;

QRect ejectRect(const QRect &row, bool compact = false)
{
    const int right = row.right() - (compact ? kCompactInset : 0);
    return QRect(right - kEjectMargin - kEjectSize + 1, row.center().y() - kEjectSize / 2 + 1,
                 kEjectSize, kEjectSize);
}

QIcon ejectIcon()
{
    QIcon icon = QIcon::fromTheme(QStringLiteral("media-eject-symbolic"));
    if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("media-eject"));
    return icon;
}

class PlacesDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static bool compact(const QStyleOptionViewItem &option)
    {
        return option.widget && option.widget->property("roxCompact").toBool();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!compact(option))
            return QStyledItemDelegate::sizeHint(option, index);
        const bool header = !(index.flags() & Qt::ItemIsEnabled);
        if (header)
            return QSize(0, index.row() == 0 ? 8 : 28);
        return QSize(0, 32);
    }

    // Compact layout: full-width "pill" rows painted from the palette
    // (Highlight for the current place, a faint Highlight wash on hover) and
    // discreet section headers; the first header ("Places") is only a gap.
    void paintCompact(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QPalette &pal = opt.palette;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const bool header = !(index.flags() & Qt::ItemIsEnabled);
        if (header) {
            if (index.row() != 0) {
                QFont f = opt.font;
                f.setBold(false);
                f.setWeight(QFont::DemiBold);
                f.setPointSizeF(qMax(6.0, f.pointSizeF() * 0.86));
                painter->setFont(f);
                QColor c = pal.color(QPalette::WindowText);
                c.setAlphaF(0.5);
                painter->setPen(c);
                const QRect r = opt.rect.adjusted(18, 0, -10, -4);
                painter->drawText(r, Qt::AlignLeft | Qt::AlignBottom,
                                  QFontMetrics(f).elidedText(opt.text, Qt::ElideRight, r.width()));
            }
            painter->restore();
            return;
        }
        const QRectF pill = QRectF(opt.rect).adjusted(kCompactInset, 1.5, -kCompactInset, -1.5);
        const bool selected = opt.state & QStyle::State_Selected;
        const bool hover = opt.state & QStyle::State_MouseOver;
        if (selected || hover) {
            QColor fill = pal.color(QPalette::Highlight);
            if (!selected) fill.setAlphaF(0.13);
            QPainterPath path;
            path.addRoundedRect(pill, 7, 7);
            painter->fillPath(path, fill);
        }
        const int iconSide = 18;
        const QRect iconRect(int(pill.left()) + 9, opt.rect.center().y() - iconSide / 2 + 1, iconSide, iconSide);
        opt.icon.paint(painter, iconRect, Qt::AlignCenter, QIcon::Normal);
        const bool eject = index.data(EjectRole).toBool();
        const int textLeft = iconRect.right() + 9;
        const int textRight = int(pill.right()) - (eject ? kEjectSize + kEjectMargin + 2 : 8);
        const QRect textRect(textLeft, opt.rect.top(), qMax(0, textRight - textLeft), opt.rect.height());
        painter->setFont(opt.font);
        painter->setPen(pal.color(selected ? QPalette::HighlightedText : QPalette::WindowText));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                          opt.fontMetrics.elidedText(opt.text, Qt::ElideRight, textRect.width()));
        if (eject)
            ejectIcon().paint(painter, ejectRect(opt.rect, true), Qt::AlignCenter,
                              selected ? QIcon::Selected : QIcon::Normal);
        painter->restore();
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (compact(option)) {
            paintCompact(painter, option, index);
            return;
        }
        if (!index.data(EjectRole).toBool()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QWidget *widget = opt.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        // Full-width selection/hover background, text kept clear of the icon.
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, widget);
        QStyleOptionViewItem content = opt;
        content.rect.setRight(opt.rect.right() - kEjectSize - 2 * kEjectMargin);
        style->drawControl(QStyle::CE_ItemViewItem, &content, painter, widget);
        const bool selected = opt.state & QStyle::State_Selected;
        ejectIcon().paint(painter, ejectRect(opt.rect), Qt::AlignCenter,
                          selected ? QIcon::Selected : QIcon::Normal);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override
    {
        if (event && view && index.data(EjectRole).toBool() &&
            ejectRect(option.rect, compact(option)).contains(event->pos())) {
            QToolTip::showText(event->globalPos(),
                               index.data(ImagePathRole).toString().isEmpty()
                                   ? QCoreApplication::translate("MainWindow", "Unmount")
                                   : QCoreApplication::translate("FilePane", "Unmount Image"),
                               view);
            return true;
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
};

QIcon icon(const QString &name, QStyle::StandardPixmap fallback)
{
    QIcon themed = QIcon::fromTheme(name);
    return themed.isNull() ? qApp->style()->standardIcon(fallback) : themed;
}

QListWidgetItem *addHeader(QListWidget *list, const QString &text)
{
    auto *item = new QListWidgetItem(text, list);
    item->setFlags(Qt::NoItemFlags);
    QFont f = item->font();
    f.setBold(true);
    item->setFont(f);
    item->setSizeHint(QSize(0, 27));
    return item;
}

void addPlace(QListWidget *list, const QString &text, const QString &iconName,
              const QString &path)
{
    if (path.isEmpty())
        return;
    auto *item = new QListWidgetItem(QIcon::fromTheme(iconName), text, list);
    item->setData(PathRole, QDir::cleanPath(path));
    item->setToolTip(path);
    item->setSizeHint(QSize(0, 31));
}

QString polkitErrorMessage(const QString &error)
{
    if (error.contains(QStringLiteral("NotAuthorizedCanObtain"), Qt::CaseInsensitive) ||
        error.contains(QStringLiteral("authentication agent"), Qt::CaseInsensitive) ||
        error.contains(QStringLiteral("/dev/tty"), Qt::CaseInsensitive)) {
        return QCoreApplication::translate("MainWindow",
                "No graphical Polkit authentication agent is running in SonicDE. Start a Polkit agent in your session and try again.")
                + (error.isEmpty() ? QString() : QStringLiteral("\n\n") + error);
    }
    return error.isEmpty()
       ? QCoreApplication::translate("MainWindow", "The operation could not be completed.")
       : error;
}

QString humanSize(qint64 size)
{
    return size > 0 ? QLocale().formattedDataSize(size) : QString();
}

bool copyPathRecursive(const QString &source, const QString &destination, QString *error)
{
    QFileInfo info(source);
    if (!info.exists()) {
        if (error) *error = QCoreApplication::translate("MainWindow", "Source does not exist: %1").arg(source);
        return false;
    }

    if (info.isDir() && !info.isSymLink()) {
        QDir destDir(destination);
        if (!destDir.exists() && !QDir().mkpath(destination)) {
            if (error) *error = QCoreApplication::translate("MainWindow", "Could not create: %1").arg(destination);
            return false;
        }
        QDir srcDir(source);
        const QFileInfoList entries = srcDir.entryInfoList(
            QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
        for (const QFileInfo &entry : entries) {
            const QString childDest = QDir(destination).filePath(entry.fileName());
            if (!copyPathRecursive(entry.absoluteFilePath(), childDest, error))
                return false;
        }
        return true;
    }

    if (QFileInfo::exists(destination)) {
        if (error) *error = QCoreApplication::translate("MainWindow", "Destination already exists: %1").arg(destination);
        return false;
    }
    if (!QFile::copy(source, destination)) {
        if (error) *error = QCoreApplication::translate("MainWindow", "Could not copy %1").arg(info.fileName());
        return false;
    }
    return true;
}

bool removePathRecursive(const QString &path)
{
    QFileInfo info(path);
    if (info.isDir() && !info.isSymLink())
        return QDir(path).removeRecursively();
    return QFile::remove(path);
}
}

MainWindow::MainWindow(const QStringList &initialPaths, QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(geteuid() == 0 ? tr("ROX-Filer2-QT (ROOT)") : tr("ROX-Filer2-QT"));
    setWindowIcon(qApp->windowIcon());
    resize(1040, 680);
    setMinimumSize(760, 480);

    m_compact = compactLayoutSetting();
    buildActions();
    buildUi();
    // rox -u (GTK3 show_user_message): "Running as user 'x'" in every window.
    const QString userMessage = RoxController::instance()->userMessage();
    if (!userMessage.isEmpty()) {
        auto *holder = new QWidget(this);
        auto *column = new QVBoxLayout(holder);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        auto *banner = new QLabel(userMessage, holder);
        banner->setObjectName(QStringLiteral("roxUserMessage"));
        banner->setAlignment(Qt::AlignCenter);
        banner->setContentsMargins(6, 3, 6, 3);
        column->addWidget(banner);
        takeCentralWidget();
        column->addWidget(m_rootSplitter, 1);
        setCentralWidget(holder);
    }
    buildPlaces();
    // Images mounted by ROX (this window, another ROX window, the GTK3 build or
    // the desktop icons) are recorded in the Image Mounter state files, like
    // GTK3 drives.c.  Poll them and rebuild Places only when they change.
    m_imageSnapshot = ImageMounter::signature(ImageMounter::managedMounts());
    auto *imageRefresh = new QTimer(this);
    imageRefresh->setInterval(3000);
    connect(imageRefresh, &QTimer::timeout, this, [this] {
        const QString current = ImageMounter::signature(ImageMounter::managedMounts());
        if (current != m_imageSnapshot) {
            m_imageSnapshot = current;
            buildPlaces();
        }
    });
    imageRefresh->start();
    // Phones, cameras and iPhones (GTK3 drives.c portable devices).  One
    // shared scanner per process; rebuild Places only when the list changes.
    connect(PortableDevices::Monitor::instance(), &PortableDevices::Monitor::changed, this, [this] {
        if (PortableDevices::signature(PortableDevices::Monitor::instance()->devices()) != m_portableSnapshot)
            buildPlaces();
    });

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    const QString saved = settings.value(QStringLiteral("session/lastPath"), QDir::homePath()).toString();

    if (initialPaths.isEmpty()) {
        addTab(saved);
    } else {
        for (const QString &path : initialPaths)
            addTab(path, false);
        m_tabs->setCurrentIndex(0);
    }

    m_sidebarToggle->setChecked(settings.value(QStringLiteral("ui/sidebar"), true).toBool());
    m_places->setVisible(m_sidebarToggle->isChecked());
    m_previewToggle->setChecked(settings.value(QStringLiteral("ui/preview"), false).toBool());
    m_preview->setVisible(m_previewToggle->isChecked());
    m_pathBar->setBreadcrumbMode(settings.value(QStringLiteral("ui/breadcrumbs"), true).toBool());
    applyLayout();

    syncUiFromCurrentPage();
    // The file view, not the toolbar or Places list, receives normal typing.
    QTimer::singleShot(0, this, [this] {
        if (BrowserPage *page = currentPage()) page->activePane()->focusFiles();
    });
}

MainWindow::~MainWindow()
{
    if (!m_persistState)
        return;
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("ui/sidebar"), m_sidebarToggle && m_sidebarToggle->isChecked());
    settings.setValue(QStringLiteral("ui/preview"), m_previewToggle && m_previewToggle->isChecked());
    settings.setValue(QStringLiteral("ui/breadcrumbs"), m_pathBar && m_pathBar->breadcrumbMode());
    if (currentPage())
        settings.setValue(QStringLiteral("session/lastPath"), currentPage()->currentPath());
}

void MainWindow::buildActions()
{
    m_back = new QAction(icon(QStringLiteral("go-previous"), QStyle::SP_ArrowBack), tr("Back"), this);
    m_forward = new QAction(icon(QStringLiteral("go-next"), QStyle::SP_ArrowForward), tr("Forward"), this);
    m_up = new QAction(icon(QStringLiteral("go-up"), QStyle::SP_ArrowUp), tr("Up"), this);
    m_refresh = new QAction(icon(QStringLiteral("view-refresh"), QStyle::SP_BrowserReload), tr("Refresh"), this);
    m_home = new QAction(QIcon::fromTheme(QStringLiteral("user-home")), tr("Home"), this);
    m_newTab = new QAction(QIcon::fromTheme(QStringLiteral("tab-new")), tr("New Tab"), this);
    m_closeTab = new QAction(QIcon::fromTheme(QStringLiteral("tab-close")), tr("Close Tab"), this);
    m_split = new QAction(QIcon::fromTheme(QStringLiteral("view-split-left-right")), tr("Split View"), this);
    m_split->setCheckable(true);
    m_icons = new QAction(QIcon::fromTheme(QStringLiteral("view-list-icons")), tr("Icons"), this);
    m_icons->setCheckable(true);
    m_details = new QAction(QIcon::fromTheme(QStringLiteral("view-list-details")), tr("Details"), this);
    m_details->setCheckable(true);
    m_previewToggle = new QAction(QIcon::fromTheme(QStringLiteral("document-preview")), tr("Show Preview Pane"), this);
    m_previewToggle->setCheckable(true);
    m_sidebarToggle = new QAction(QIcon::fromTheme(QStringLiteral("view-list-tree")), tr("Show Sidebar"), this);
    m_sidebarToggle->setCheckable(true);
    m_sidebarToggle->setChecked(true);
    m_terminal = new QAction(QIcon::fromTheme(QStringLiteral("utilities-terminal")), tr("Terminal Here"), this);
    m_undo = new QAction(QIcon::fromTheme(QStringLiteral("edit-undo")), FileUndo::instance()->undoText(), this);
    m_undo->setShortcut(QKeySequence::Undo);
    m_undo->setEnabled(FileUndo::instance()->canUndo());
    connect(m_undo, &QAction::triggered, this, [this] { FileUndo::instance()->undo(this); });
    connect(FileUndo::instance(), &FileUndo::changed, this, [this] {
        m_undo->setText(FileUndo::instance()->undoText());
        m_undo->setEnabled(FileUndo::instance()->canUndo());
    });

    m_newTab->setShortcut(QKeySequence::AddTab);
    m_closeTab->setShortcut(QKeySequence::Close);
    m_split->setShortcut(QKeySequence(Qt::Key_F3));
    m_terminal->setShortcut(QKeySequence(Qt::Key_F4));
    m_refresh->setShortcut(QKeySequence::Refresh);

    connect(m_back, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->goBack(); });
    connect(m_forward, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->goForward(); });
    connect(m_up, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->goUp(); });
    connect(m_refresh, &QAction::triggered, this, [this] { if (currentPage()) { currentPage()->refresh(); buildPlaces(); } });
    connect(m_home, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->navigateActive(QDir::homePath()); });
    connect(m_newTab, &QAction::triggered, this, [this] { addTab(currentPage() ? currentPage()->currentPath() : QDir::homePath()); });
    connect(m_closeTab, &QAction::triggered, this, [this] { closeTab(m_tabs ? m_tabs->currentIndex() : -1); });
    connect(m_split, &QAction::triggered, this, [this] { if (currentPage()) { currentPage()->toggleSplit(); syncUiFromCurrentPage(); } });
    connect(m_icons, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->setIconMode(true); syncUiFromCurrentPage(); });
    connect(m_details, &QAction::triggered, this, [this] { if (currentPage()) currentPage()->setIconMode(false); syncUiFromCurrentPage(); });
    connect(m_terminal, &QAction::triggered, this, &MainWindow::launchTerminal);
}

void MainWindow::buildUi()
{
    auto *toolbar = addToolBar(tr("Navigation"));
    m_navToolbar = toolbar;
    toolbar->setObjectName(QStringLiteral("navigationToolbar"));
    toolbar->setMovable(false);
    toolbar->addAction(m_back);
    toolbar->addAction(m_forward);
    toolbar->addAction(m_up);
    toolbar->addAction(m_refresh);
    toolbar->addAction(m_home);
    toolbar->addSeparator();

    m_pathBar = new PathBar(toolbar);
    m_pathBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(m_pathBar);
    toolbar->addSeparator();
    toolbar->addAction(m_newTab);
    toolbar->addAction(m_split);
    toolbar->addAction(m_icons);
    toolbar->addAction(m_details);
    toolbar->addAction(m_previewToggle);

    auto *filterBar = addToolBar(tr("Filter"));
    m_filterToolbar = filterBar;
    filterBar->setObjectName(QStringLiteral("filterToolbar"));
    filterBar->setMovable(false);
    auto *filterLabel = new QLabel(tr("Filter:"), filterBar);
    m_filter = new QLineEdit(filterBar);
    m_filter->setPlaceholderText(tr("Filter current folder…"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setMaximumWidth(300);
    filterBar->addWidget(filterLabel);
    filterBar->addWidget(m_filter);
    filterBar->addSeparator();
    filterBar->addAction(m_terminal);

    m_rootSplitter = new QSplitter(Qt::Horizontal, this);
    m_places = new QListWidget(m_rootSplitter);
    m_places->setMinimumWidth(180);
    m_places->setMaximumWidth(330);
    m_places->setFrameShape(QFrame::NoFrame);
    m_places->setSpacing(0);
    m_places->setItemDelegate(new PlacesDelegate(m_places));
    m_places->setMouseTracking(true);

    // Content column: [compact toolbar] tabs [compact footer]. In the classic
    // layout the compact parts are hidden and it looks exactly as before.
    m_content = new QWidget(m_rootSplitter);
    auto *contentColumn = new QVBoxLayout(m_content);
    contentColumn->setContentsMargins(0, 0, 0, 0);
    contentColumn->setSpacing(0);
    m_tabs = new QTabWidget(m_content);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);

    // Direct drops on bookmarks/places and tab headers, without GVfs.
    m_places->setAcceptDrops(true);
    m_places->viewport()->setAcceptDrops(true);
    m_places->viewport()->installEventFilter(this);
    m_tabs->tabBar()->setAcceptDrops(true);
    m_tabs->tabBar()->installEventFilter(this);

    m_preview = new QWidget(m_rootSplitter);
    auto *previewLayout = new QVBoxLayout(m_preview);
    m_previewImage = new QLabel(m_preview);
    m_previewImage->setAlignment(Qt::AlignCenter);
    m_previewImage->setMinimumSize(180, 160);
    m_previewInfo = new QLabel(m_preview);
    m_previewInfo->setWordWrap(true);
    m_previewInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewLayout->addWidget(m_previewImage);
    previewLayout->addWidget(m_previewInfo);
    previewLayout->addStretch(1);
    m_preview->setMinimumWidth(200);
    m_preview->setMaximumWidth(340);
    m_preview->hide();

    buildCompactChrome();
    contentColumn->addWidget(m_compactBar);
    contentColumn->addWidget(m_compactBarLine);
    contentColumn->addWidget(m_tabs, 1);
    contentColumn->addWidget(m_compactFooterLine);
    contentColumn->addWidget(m_compactFooter);

    m_rootSplitter->addWidget(m_places);
    m_rootSplitter->addWidget(m_content);
    m_rootSplitter->addWidget(m_preview);
    m_rootSplitter->setStretchFactor(0, 0);
    m_rootSplitter->setStretchFactor(1, 1);
    m_rootSplitter->setStretchFactor(2, 0);
    setCentralWidget(m_rootSplitter);

    buildMenus();

    auto *editLocation = new QAction(tr("Edit Location"), this);
    editLocation->setShortcut(QKeySequence(Qt::Key_F6));
    addAction(editLocation);
    connect(editLocation, &QAction::triggered, this, [this] { activePathBar()->beginEdit(); });

    auto *focusLocation = new QAction(this);
    focusLocation->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    addAction(focusLocation);
    connect(focusLocation, &QAction::triggered, this, [this] { activePathBar()->beginEdit(); });

    auto *focusFilter = new QAction(this);
    focusFilter->setShortcut(QKeySequence::Find);
    addAction(focusFilter);
    connect(focusFilter, &QAction::triggered, this, &MainWindow::focusFilterField);

    connect(m_pathBar, &PathBar::pathActivated, this,
            [this](const QString &path) { if (currentPage()) currentPage()->navigateActive(path); });
    connect(m_filter, &QLineEdit::textChanged, this,
            [this](const QString &text) { if (currentPage()) currentPage()->setFilterText(text); });
    connect(m_previewToggle, &QAction::toggled, m_preview, &QWidget::setVisible);
    connect(m_sidebarToggle, &QAction::toggled, m_places, &QWidget::setVisible);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        m_filter->clear();
        if (m_compactFilter) m_compactFilter->clear();
        syncUiFromCurrentPage();
    });
    connect(m_places, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        if (!item->data(PortableRole).toString().isEmpty()) {
            if (QGuiApplication::mouseButtons() == Qt::NoButton)
                openPortable(item->data(PortableRole).toString());
            return;
        }
        if (item->data(DeviceRowRole).toBool()) {
            // Mouse clicks are handled by itemClicked; this is Enter/Return.
            if (QGuiApplication::mouseButtons() == Qt::NoButton)
                openDevice(item->data(DeviceRole).toString(), item->data(MountPointRole).toString());
            return;
        }
        const QString path = item->data(PathRole).toString();
        if (!path.isEmpty() && currentPage())
            currentPage()->navigateActive(path);
    });
    connect(m_places, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!item->data(PortableRole).toString().isEmpty()) {
            openPortable(item->data(PortableRole).toString());
            return;
        }
        if (item->data(DeviceRowRole).toBool()) {
            openDevice(item->data(DeviceRole).toString(), item->data(MountPointRole).toString());
            return;
        }
        const QString path = item->data(PathRole).toString();
        if (!path.isEmpty() && currentPage())
            currentPage()->navigateActive(path);
    });

    statusBar()->showMessage(tr("Ready"));
    connect(HoverPreview::instance(), &HoverPreview::message, this,
            [this](const QString &text) { showStatus(text, 6000); });
}

void MainWindow::buildMenus()
{
    menuBar()->clear();

    auto *fileMenu = menuBar()->addMenu(tr("File"));
    QAction *newWindow = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("window-new")), tr("New Window"));
    fileMenu->addAction(m_newTab);
    QAction *duplicateTab = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("Duplicate Tab"));
    fileMenu->addAction(m_closeTab);
    QAction *closeOthers = fileMenu->addAction(tr("Close Other Tabs"));
    QAction *closeRight = fileMenu->addAction(tr("Close Tabs to the Right"));
    fileMenu->addSeparator();
    fileMenu->addAction(m_terminal);
    fileMenu->addSeparator();
    QAction *closeWindow = fileMenu->addAction(tr("Close"));
    closeWindow->setShortcut(QKeySequence::Quit);
    connect(newWindow, &QAction::triggered, this, &MainWindow::openNewWindow);
    connect(duplicateTab, &QAction::triggered, this, &MainWindow::duplicateCurrentTab);
    connect(closeOthers, &QAction::triggered, this, &MainWindow::closeOtherTabs);
    connect(closeRight, &QAction::triggered, this, &MainWindow::closeTabsToRight);
    connect(closeWindow, &QAction::triggered, this, &QWidget::close);

    auto *editMenu = menuBar()->addMenu(tr("Edit"));
    editMenu->addAction(m_undo);
    editMenu->addSeparator();
    QAction *selectAll = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-select-all")), tr("Select All"));
    selectAll->setShortcut(QKeySequence::SelectAll);
    selectAll->setShortcutContext(Qt::WindowShortcut);
    // A text editor may own Ctrl+A (notably the filter and path bar). If Qt
    // dispatches the menu shortcut first, select the text instead of files.
    connect(selectAll, &QAction::triggered, this, [this] {
        QWidget *focused = QApplication::focusWidget();
        if (auto *line = qobject_cast<QLineEdit *>(focused)) { line->selectAll(); return; }
        if (auto *edit = qobject_cast<QTextEdit *>(focused)) { edit->selectAll(); return; }
        if (auto *edit = qobject_cast<QPlainTextEdit *>(focused)) { edit->selectAll(); return; }
        if (auto *spin = qobject_cast<QAbstractSpinBox *>(focused)) {
            if (auto *line = spin->findChild<QLineEdit *>()) { line->selectAll(); return; }
        }
        if (BrowserPage *page = currentPage()) page->activePane()->selectAllFiles();
    });
    QAction *clearSelection = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear")), tr("Clear Selection"));
    connect(clearSelection, &QAction::triggered, this, [this] {
        if (BrowserPage *page = currentPage()) page->activePane()->clearFileSelection();
    });
    QAction *invertSelection = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-select-all")), tr("Invert Selection"));
    connect(invertSelection, &QAction::triggered, this, [this] {
        if (BrowserPage *page = currentPage()) page->activePane()->invertSelection();
    });
    QAction *selectByName = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-find")), tr("Select by Name…"));
    connect(selectByName, &QAction::triggered, this, [this] {
        if (BrowserPage *page = currentPage()) page->activePane()->selectByName();
    });
    editMenu->addSeparator();

    // Restore the fundamental file operations in the top-level Edit menu.
    // FilePane owns Del / Shift+Del / Ctrl+C etc. as widget shortcuts; do
    // NOT register a second copy of those shortcuts on MainWindow, since
    // Qt would then report ambiguous shortcuts in split and tab views.
    auto *cutFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-cut")),
        QCoreApplication::translate("FilePane", "Cut"));
    auto *copyFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")),
        QCoreApplication::translate("FilePane", "Copy"));
    auto *pasteFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-paste")),
        QCoreApplication::translate("FilePane", "Paste"));
    auto *renameFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")),
        QCoreApplication::translate("FilePane", "Rename…"));
    editMenu->addSeparator();
    auto *trashFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("user-trash")),
        QCoreApplication::translate("FilePane", "Move to Trash"));
    auto *deleteFiles = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")),
        QCoreApplication::translate("FilePane", "Delete Permanently…"));
    auto currentPane = [this]() -> FilePane * {
        BrowserPage *page = currentPage();
        return page ? page->activePane() : nullptr;
    };
    connect(cutFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->copyToClipboard(true);
    });
    connect(copyFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->copyToClipboard(false);
    });
    connect(pasteFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->paste();
    });
    connect(renameFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->renameSelected();
    });
    connect(trashFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->trashSelected();
    });
    connect(deleteFiles, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->deleteSelected();
    });
    connect(editMenu, &QMenu::aboutToShow, this,
        [currentPane, cutFiles, copyFiles, pasteFiles, renameFiles, trashFiles, deleteFiles] {
        FilePane *pane = currentPane();
        const int count = pane ? pane->selectedPaths().size() : 0;
        const bool inTrash = pane && pane->isTrashDirectory();
        cutFiles->setEnabled(count > 0 && !inTrash);
        copyFiles->setEnabled(count > 0);
        pasteFiles->setEnabled(pane && !inTrash);
        renameFiles->setEnabled(count == 1);
        trashFiles->setEnabled(count > 0 && !inTrash);
        deleteFiles->setEnabled(count > 0);
    });

    editMenu->addSeparator();
    QAction *copyOther = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("Copy to Other Pane (Shift+F5)"));
    QAction *moveOther = editMenu->addAction(QIcon::fromTheme(QStringLiteral("go-jump")), tr("Move to Other Pane (Shift+F6)"));
    copyOther->setShortcut(QKeySequence(QStringLiteral("Shift+F5")));
    moveOther->setShortcut(QKeySequence(QStringLiteral("Shift+F6")));
    editMenu->addSeparator();
    QAction *options = editMenu->addAction(QIcon::fromTheme(QStringLiteral("preferences-system")), tr("Options…"));
    connect(copyOther, &QAction::triggered, this, [this] { copyOrMoveToOtherPane(false); });
    connect(moveOther, &QAction::triggered, this, [this] { copyOrMoveToOtherPane(true); });
    connect(options, &QAction::triggered, this, &MainWindow::showOptions);

    auto *viewMenu = menuBar()->addMenu(tr("View"));
    viewMenu->addAction(m_sidebarToggle);
    viewMenu->addAction(m_previewToggle);
    QAction *breadcrumbs = viewMenu->addAction(tr("Breadcrumb Location Bar"));
    breadcrumbs->setCheckable(true);
    breadcrumbs->setChecked(m_pathBar->breadcrumbMode());
    connect(breadcrumbs, &QAction::toggled, this, [this](bool enabled) {
        m_pathBar->setBreadcrumbMode(enabled);
        QSettings().setValue(QStringLiteral("ui/breadcrumbs"), enabled);
    });
    viewMenu->addAction(m_split);
    QAction *quickFilter = viewMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-find")), tr("Quick Filter (Ctrl+I)"));
    quickFilter->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));
    connect(quickFilter, &QAction::triggered, this, &MainWindow::focusFilterField);
    viewMenu->addSeparator();
    viewMenu->addAction(m_icons);
    viewMenu->addAction(m_details);
    viewMenu->addSeparator();
    viewMenu->addAction(m_refresh);
    QAction *search = viewMenu->addAction(QIcon::fromTheme(QStringLiteral("system-search")), tr("Search"));
    connect(search, &QAction::triggered, this, &MainWindow::focusFilterField);
    viewMenu->addSeparator();
    viewMenu->addAction(m_compactToggle);

    auto *goMenu = menuBar()->addMenu(tr("Go"));
    goMenu->addAction(m_back);
    goMenu->addAction(m_forward);
    goMenu->addAction(m_up);
    goMenu->addAction(m_home);

    auto *sambaMenu = menuBar()->addMenu(tr("Samba"));
    QAction *connectShare = sambaMenu->addAction(QIcon::fromTheme(QStringLiteral("network-server")), tr("Connect to SMB Share…"));
    QAction *disconnectShare = sambaMenu->addAction(QIcon::fromTheme(QStringLiteral("media-eject")), tr("Disconnect SMB Share…"));
    QAction *sharedFolders = sambaMenu->addAction(QIcon::fromTheme(QStringLiteral("folder-remote")), tr("Shared Folders…"));
    connect(disconnectShare, &QAction::triggered, this, &MainWindow::disconnectSmb);
    connect(connectShare, &QAction::triggered, this, &MainWindow::connectSmb);
    connect(sharedFolders, &QAction::triggered, this, &MainWindow::showSharedFolders);

    m_bookmarksMenu = menuBar()->addMenu(tr("Bookmarks"));
    rebuildBookmarks();

    auto *helpMenu = menuBar()->addMenu(tr("Help"));
    QAction *helpFiles = helpMenu->addAction(QIcon::fromTheme(QStringLiteral("help-contents")), tr("Show Help Files"));
    helpMenu->addSeparator();
    QAction *about = helpMenu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), tr("About"));
    connect(helpFiles, &QAction::triggered, this, &MainWindow::showHelp);
    connect(about, &QAction::triggered, this, &MainWindow::showAbout);
    rebuildCompactMenu();
}

void MainWindow::buildPlaces()
{
    m_places->clear();
    addHeader(m_places, tr("Places"));
    addPlace(m_places, tr("Home"), QStringLiteral("user-home"), QDir::homePath());
    // The compact layout lists only the XDG folders that actually exist.
    auto addXdg = [this](const QString &text, const QString &iconName, QStandardPaths::StandardLocation location) {
        const QString path = QStandardPaths::writableLocation(location);
        if (m_compact && (path.isEmpty() || !QFileInfo(path).isDir() ||
                          QDir::cleanPath(path) == QDir::cleanPath(QDir::homePath())))
            return;
        addPlace(m_places, text, iconName, path);
    };
    addXdg(tr("Desktop"), QStringLiteral("user-desktop"), QStandardPaths::DesktopLocation);
    addXdg(tr("Documents"), QStringLiteral("folder-documents"), QStandardPaths::DocumentsLocation);
    addXdg(tr("Downloads"), QStringLiteral("folder-download"), QStandardPaths::DownloadLocation);
    addXdg(tr("Music"), QStringLiteral("folder-music"), QStandardPaths::MusicLocation);
    addXdg(tr("Pictures"), QStringLiteral("folder-pictures"), QStandardPaths::PicturesLocation);
    addXdg(tr("Videos"), QStringLiteral("folder-videos"), QStandardPaths::MoviesLocation);
    addXdg(tr("Templates"), QStringLiteral("folder-templates"), QStandardPaths::TemplatesLocation);

    const QString trashFiles = QDir::homePath() + QStringLiteral("/.local/share/Trash/files");
    if (QFileInfo::exists(trashFiles))
        addPlace(m_places, tr("Trash"), QStringLiteral("user-trash"), trashFiles);

    QSettings settings;
    const QStringList bookmarks = settings.value(QStringLiteral("bookmarks/paths")).toStringList();
    if (!bookmarks.isEmpty()) {
        addHeader(m_places, tr("Bookmarks"));
        for (const QString &path : bookmarks) {
            if (!QFileInfo(path).isDir())
                continue;
            QString label = QFileInfo(path).fileName();
            if (label.isEmpty()) label = path;
            addPlace(m_places, label, QStringLiteral("folder-bookmark"), path);
        }
    }

    addHeader(m_places, tr("Devices"));
    addPlace(m_places, tr("Filesystem"), QStringLiteral("drive-harddisk"), QDir::rootPath());
    rebuildDevices();
    m_imageSnapshot = ImageMounter::signature(ImageMounter::managedMounts());
    syncPlacesSelection();
}

QList<MainWindow::DeviceInfo> MainWindow::parseLsblk(const QByteArray &json)
{
    QList<DeviceInfo> result;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonArray roots = doc.object().value(QStringLiteral("blockdevices")).toArray();
    const QRegularExpression loop(QStringLiteral("^/dev/loop[0-9]+(?:p[0-9]+)?$"));
    std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &array) {
        for (const QJsonValue &value : array) {
            const QJsonObject o = value.toObject();
            DeviceInfo d;
            d.device = o.value(QStringLiteral("path")).toString();
            d.label = o.value(QStringLiteral("label")).toString();
            d.type = o.value(QStringLiteral("type")).toString();
            d.fsType = o.value(QStringLiteral("fstype")).toString();
            d.mountPoint = o.value(QStringLiteral("mountpoint")).toString();
            d.model = o.value(QStringLiteral("model")).toString().trimmed();
            d.size = o.value(QStringLiteral("size")).toVariant().toLongLong();
            d.removable = o.value(QStringLiteral("rm")).toVariant().toBool() ||
                          o.value(QStringLiteral("hotplug")).toVariant().toBool();

            const bool usefulType = d.type == QStringLiteral("part") ||
                                    d.type == QStringLiteral("crypt") ||
                                    d.type.startsWith(QStringLiteral("raid")) ||
                                    d.type == QStringLiteral("lvm");
            const bool filesystemOnDisk = d.type == QStringLiteral("disk") && !d.fsType.isEmpty();
            if ((usefulType || filesystemOnDisk) && !d.device.isEmpty() &&
                !loop.match(d.device).hasMatch() && d.fsType != QStringLiteral("swap")) {
                result.append(d);
            }
            walk(o.value(QStringLiteral("children")).toArray());
        }
    };
    walk(roots);
    return result;
}

// lsblk used to run here, waiting up to 2.5 s on every Places rebuild,
// freezing the window. It now runs in the background (requestDeviceScan) and
// Places is rebuilt only when its answer differs from the previous one.
void MainWindow::requestDeviceScan()
{
    if (m_lsblkProcess) {
        m_rescanPending = true;
        return;
    }
    const QString lsblk = QStandardPaths::findExecutable(QStringLiteral("lsblk"));
    if (lsblk.isEmpty()) {
        if (!m_lsblkKnown) {
            m_lsblkKnown = true;  // use the mounted-volumes fallback
            m_rebuildingFromScan = true;
            buildPlaces();
            m_rebuildingFromScan = false;
        }
        return;
    }
    auto *process = new QProcess(this);
    m_lsblkProcess = process;
    auto complete = [this, process](const QByteArray &output, bool ok) {
        if (m_lsblkProcess != process)
            return;  // already handled (errorOccurred and finished)
        m_lsblkProcess = nullptr;
        process->deleteLater();
        const QList<DeviceInfo> parsed = ok ? parseLsblk(output) : QList<DeviceInfo>();
        QString signature;
        for (const DeviceInfo &d : parsed)
            signature += QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8\n")
                .arg(d.device, d.label, d.type, d.fsType, d.mountPoint, d.model)
                .arg(d.size).arg(d.removable);
        const bool changed = !m_lsblkKnown || signature != m_lsblkSignature;
        m_lsblkDevices = parsed;
        m_lsblkSignature = signature;
        m_lsblkKnown = true;
        if (changed) {
            m_rebuildingFromScan = true;
            buildPlaces();
            m_rebuildingFromScan = false;
        }
        if (m_rescanPending) {
            m_rescanPending = false;
            QTimer::singleShot(0, this, &MainWindow::requestDeviceScan);
        }
    };
    connect(process, &QProcess::finished, this, [process, complete](int code, QProcess::ExitStatus status) {
        complete(process->readAllStandardOutput(), status == QProcess::NormalExit && code == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            complete(QByteArray(), false);
    });
    QTimer::singleShot(5000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    process->start(lsblk, {QStringLiteral("-J"), QStringLiteral("-b"), QStringLiteral("-o"),
                           QStringLiteral("PATH,LABEL,TYPE,FSTYPE,MOUNTPOINT,RM,HOTPLUG,SIZE,MODEL")});
}

QList<MainWindow::DeviceInfo> MainWindow::currentDevices() const
{
    QList<DeviceInfo> result = m_lsblkDevices;

    // Without lsblk (or when it found nothing) list the mounted volumes.
    if (result.isEmpty() && m_lsblkKnown) {
        for (const QStorageInfo &storage : QStorageInfo::mountedVolumes()) {
            const QString device = QString::fromUtf8(storage.device());
            if (!storage.isValid() || !storage.isReady() || !device.startsWith(QStringLiteral("/dev/")) ||
                QRegularExpression(QStringLiteral("^/dev/loop[0-9]+(?:p[0-9]+)?$")).match(device).hasMatch())
                continue;
            DeviceInfo d;
            d.device = device;
            d.label = storage.displayName();
            d.mountPoint = storage.rootPath();
            d.fsType = QString::fromUtf8(storage.fileSystemType());
            d.size = storage.bytesTotal();
            result.append(d);
        }
    }

    // Loop devices are excluded by the lsblk partition filter above.  Like
    // GTK3 drives.c (append_managed_image_mounts), list ONLY the images ROX
    // itself mounted: never scan /dev/loop*, which Puppy/Essora use for their
    // own SFS layers.
    for (const ImageMounter::Managed &image : ImageMounter::managedMounts()) {
        DeviceInfo d;
        d.device = image.blockdev;
        d.mountPoint = image.mountpoint;
        d.imagePath = image.image;
        d.label = QFileInfo(image.image).fileName();
        d.fsType = image.image.endsWith(QStringLiteral(".iso"), Qt::CaseInsensitive)
            ? QStringLiteral("iso9660") : QString();
        d.size = QFileInfo(image.image).size();
        d.image = true;
        d.protectedImage = false;
        d.type = QStringLiteral("image");
        result.append(d);
    }
    std::sort(result.begin(), result.end(), [](const DeviceInfo &a, const DeviceInfo &b) {
        // Images follow ordinary drives as a dedicated Places section.
        if (a.image != b.image) return !a.image;
        const QString al = a.label.isEmpty() ? a.device : a.label;
        const QString bl = b.label.isEmpty() ? b.device : b.label;
        return QString::localeAwareCompare(al, bl) < 0;
    });
    return result;
}

void MainWindow::rebuildDevices()
{
    const QList<DeviceInfo> devices = currentDevices();
    if (!m_rebuildingFromScan)
        requestDeviceScan();
    QSettings deviceSettings;
    const bool showInternal = deviceSettings.value(QStringLiteral("devices/showInternal"), true).toBool();
    const bool showRemovable = deviceSettings.value(QStringLiteral("devices/showRemovable"), true).toBool();
    const bool onlyMounted = deviceSettings.value(QStringLiteral("devices/onlyMounted"), false).toBool();
    const bool showSystem = deviceSettings.value(QStringLiteral("devices/showSystem"), false).toBool();
    const bool showImages = deviceSettings.value(QStringLiteral("devices/showImages"), true).toBool();
    bool imageHeader = false;
    const auto addRow = [&](const DeviceInfo &d) {
        if (d.image) {
            if (!showImages) return; // Protected images are VISIBLE; only eject is restricted.
            if (!imageHeader) { addHeader(m_places, tr("Mounted images")); imageHeader = true; }
        } else if ((d.removable && !showRemovable) || (!d.removable && !showInternal)) return;
        if (onlyMounted && d.mountPoint.isEmpty()) return;
        if (!showSystem && (d.mountPoint == QStringLiteral("/") ||
                            d.mountPoint == QStringLiteral("/boot") ||
                            d.mountPoint == QStringLiteral("/boot/efi"))) return;
        const QString iconName = d.image
            ? (d.fsType == QStringLiteral("iso9660") || d.fsType == QStringLiteral("udf")
                ? QStringLiteral("media-optical") : QStringLiteral("drive-harddisk"))
            : (d.removable ? QStringLiteral("drive-removable-media")
                           : QStringLiteral("drive-harddisk"));
        QString label = d.label.trimmed();
        if (label.isEmpty() && !d.mountPoint.isEmpty() && d.mountPoint != QStringLiteral("/"))
            label = QFileInfo(d.mountPoint).fileName();
        if (label.isEmpty())
            label = QFileInfo(d.device).fileName();

        auto *item = new QListWidgetItem(QIcon::fromTheme(iconName), label, m_places);
        item->setData(DeviceRowRole, true);
        item->setData(DeviceRole, d.device);
        item->setData(MountPointRole, d.mountPoint);
        item->setSizeHint(QSize(0, 31));

        QStringList tip;
        if (d.image) tip << tr("Disk image") << d.imagePath;
        tip << d.device;
        if (!d.mountPoint.isEmpty()) tip << d.mountPoint;
        if (!d.fsType.isEmpty()) tip << d.fsType;
        if (d.size > 0) tip << humanSize(d.size);
        if (!d.model.isEmpty()) tip << d.model;
        if (d.image && d.protectedImage) tip << tr("System image (protected)");
        item->setToolTip(tip.join(QStringLiteral(" · ")));

        // Eject only for something mounted, never for "/" or a protected image.
        if (!d.mountPoint.isEmpty() && d.mountPoint != QStringLiteral("/") &&
            (!d.image || !d.protectedImage)) {
            item->setData(EjectRole, true);
            if (d.image)
                item->setData(ImagePathRole, d.imagePath);
        }
    };
    // GTK3 order: partitions, Portable Devices, Mounted Images.
    for (const DeviceInfo &d : devices)
        if (!d.image) addRow(d);
    if (showRemovable) addPortableRows();
    else m_portableSnapshot = PortableDevices::signature(PortableDevices::Monitor::instance()->devices());
    for (const DeviceInfo &d : devices)
        if (d.image) addRow(d);
}

void MainWindow::addPortableRows()
{
    const PortableDevices::List portable = PortableDevices::Monitor::instance()->devices();
    m_portableSnapshot = PortableDevices::signature(portable);
    if (portable.isEmpty())
        return;
    bool header = false;
    for (const PortableDevices::Device &p : portable) {
        if (QSettings().value(QStringLiteral("devices/onlyMounted"), false).toBool() && !p.isMounted()) continue;
        if (!header) { addHeader(m_places, PortableDevices::sectionTitle()); header = true; }
        QIcon picture;
        for (const QString &name : p.iconNames()) {
            if (QIcon::hasThemeIcon(name)) { picture = QIcon::fromTheme(name); break; }
        }
        if (picture.isNull())
            picture = qApp->style()->standardIcon(QStyle::SP_DriveHDIcon);
        auto *item = new QListWidgetItem(picture, p.label.isEmpty() ? p.id : p.label, m_places);
        item->setData(DeviceRowRole, true);
        item->setData(DeviceRole, p.id);
        item->setData(PortableRole, p.key());
        item->setData(MountPointRole, p.mountPoint);
        item->setSizeHint(QSize(0, 31));
        QStringList tip{p.transportName()};
        tip << (p.isMounted() ? p.mountPoint : tr("Not mounted"));
        item->setToolTip(tip.join(QStringLiteral(" · ")));
        // Same eject arrow as partitions: it is also the mounted indicator.
        if (p.isMounted())
            item->setData(EjectRole, true);
    }
}

// Click on the eject icon of a device row (drawn by PlacesDelegate).
bool MainWindow::handleEjectClick(QEvent *event)
{
    auto *mouse = static_cast<QMouseEvent *>(event);
    if (mouse->button() != Qt::LeftButton)
        return false;
    const QPoint pos = mouse->position().toPoint();
    QListWidgetItem *item = m_places->itemAt(pos);
    if (!item || !item->data(EjectRole).toBool() ||
        !ejectRect(m_places->visualItemRect(item), m_compact).contains(pos))
        return false;
    // Press and double-click are swallowed so the row is not selected/opened;
    // the release performs the unmount.
    if (event->type() != QEvent::MouseButtonRelease)
        return true;
    const QString portable = item->data(PortableRole).toString();
    if (!portable.isEmpty()) {
        QTimer::singleShot(0, this, [this, portable] { unmountPortable(portable); });
        return true;
    }
    const QString image = item->data(ImagePathRole).toString();
    if (!image.isEmpty()) {
        // Image Mounter: umount + detach the loop + remove the state.
        QPointer<MainWindow> self(this);
        ImageMounter::unmount(this, image, [self](bool) { if (self) self->buildPlaces(); });
    } else {
        // Deferred: unmounting rebuilds this list, which deletes `item`.
        const QString device = item->data(DeviceRole).toString();
        QTimer::singleShot(0, this, [this, device] { unmountDevice(device); });
    }
    return true;
}

QString MainWindow::mountPointForDevice(const QString &device) const
{
    // Read the kernel's mount table directly (no lsblk, no waiting).
    auto unescape = [](const QByteArray &field) {
        QByteArray out;
        for (int i = 0; i < field.size(); ++i) {
            if (field.at(i) == '\\' && i + 3 < field.size()) {
                bool ok = false;
                const int value = field.mid(i + 1, 3).toInt(&ok, 8);
                if (ok) { out.append(char(value)); i += 3; continue; }
            }
            out.append(field.at(i));
        }
        return QFile::decodeName(out);
    };
    const QString wanted = QFileInfo(device).canonicalFilePath().isEmpty()
        ? device : QFileInfo(device).canonicalFilePath();
    QFile mounts(QStringLiteral("/proc/self/mounts"));
    if (mounts.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> lines = mounts.readAll().split('\n');
        for (const QByteArray &line : lines) {
            const QList<QByteArray> fields = line.split(' ');
            if (fields.size() < 2)
                continue;
            const QString source = unescape(fields.at(0));
            const QString canonical = QFileInfo(source).canonicalFilePath();
            if (source == device || (!canonical.isEmpty() && canonical == wanted))
                return unescape(fields.at(1));
        }
    }
    for (const DeviceInfo &d : m_lsblkDevices) {
        if (d.device == device)
            return d.mountPoint;
    }
    return QString();
}

void MainWindow::openDevice(const QString &device, const QString &mountPoint)
{
    if (!mountPoint.isEmpty()) {
        if (currentPage()) currentPage()->navigateActive(mountPoint);
        return;
    }
    mountDevice(device, true);
}

void MainWindow::mountDevice(const QString &device, bool openAfterMount)
{
    if (!device.startsWith(QStringLiteral("/dev/"))) return;
    showStatus(tr("Mounting %1…").arg(device));
    SonicDriveMount::run(this, this, SonicDriveMount::Action::Mount, device,
        [this, device, openAfterMount](bool ok, const QString &mountPath) {
        if (!ok) { clearStatus(); return; }
        buildPlaces();
        if (openAfterMount) {
            const QString detected = mountPointForDevice(device);
            const QString destination = QFileInfo(mountPath).isDir() ? mountPath : detected;
            if (!destination.isEmpty() && currentPage())
                currentPage()->navigateActive(destination);
        }
        showStatus(tr("Mounted %1").arg(device), 3500);
    });
}

void MainWindow::unmountDevice(const QString &device)
{
    if (!device.startsWith(QStringLiteral("/dev/"))) return;
    showStatus(tr("Unmounting %1…").arg(device));
    SonicDriveMount::run(this, this, SonicDriveMount::Action::Unmount, device,
        [this](bool ok, const QString &) {
        if (!ok) { clearStatus(); return; }
        buildPlaces();
        showStatus(tr("Device unmounted safely."), 3500);
    });
}

// GTK3 portable_mount_drive(): mount with the helper, then open the folder.
void MainWindow::openPortable(const QString &key)
{
    PortableDevices::Device device;
    if (!PortableDevices::Monitor::instance()->find(key, &device))
        return;
    if (device.isMounted()) {
        if (currentPage()) currentPage()->navigateActive(device.mountPoint);
        return;
    }
    const QString name = device.label.isEmpty() ? device.id : device.label;
    showStatus(tr("Mounting %1…").arg(name));
    QPointer<MainWindow> self(this);
    PortableDevices::mount(this, device, [self, name](const QString &mountPoint, const QString &error) {
        if (!self) return;
        if (mountPoint.isEmpty()) {
            self->clearStatus();
            QMessageBox::warning(self, PortableDevices::sectionTitle(), error);
            return;
        }
        if (self->currentPage()) self->currentPage()->navigateActive(mountPoint);
        self->showStatus(tr("Mounted %1").arg(name), 3500);
    });
}

void MainWindow::unmountPortable(const QString &key)
{
    PortableDevices::Device device;
    if (!PortableDevices::Monitor::instance()->find(key, &device) || !device.isMounted())
        return;
    // Check for active transfers before moving any panes away.
    auto probe = DeviceOperationGuard::acquire({device.mountPoint}, true);
    if (!probe) {
        QMessageBox::warning(this, PortableDevices::sectionTitle(),
            QCoreApplication::translate("PortableDevices", "The device is busy. Try again when the operation finishes."));
        return;
    }
    // Every file-manager window and both sides of each split tab.
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        auto *window = qobject_cast<MainWindow *>(widget);
        if (!window) continue;
        for (BrowserPage *page : window->pages()) {
            for (FilePane *pane : {page->activePane(), page->otherPane()}) {
                if (pane && FileOps::isInside(pane->currentPath(), device.mountPoint))
                    pane->navigate(QDir::homePath());
            }
        }
    }
    probe.reset();
    showStatus(tr("Unmounting %1…").arg(device.label.isEmpty() ? device.id : device.label));
    QPointer<MainWindow> self(this);
    PortableDevices::unmount(this, device, [self](bool ok, const QString &error) {
        if (!self) return;
        if (!ok) {
            self->clearStatus();
            QMessageBox::warning(self, PortableDevices::sectionTitle(), error);
            return;
        }
        self->showStatus(tr("Device unmounted safely."), 3500);
    });
}

BrowserPage *MainWindow::currentPage() const
{
    return m_tabs ? qobject_cast<BrowserPage *>(m_tabs->currentWidget()) : nullptr;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const bool onPlaces = m_places && watched == m_places->viewport();
    const bool onTabs = m_tabs && watched == m_tabs->tabBar();
    if (!onPlaces && !onTabs)
        return QMainWindow::eventFilter(watched, event);

    auto destination = [this, onPlaces, onTabs](const QPoint &pos) -> QString {
        if (onPlaces) {
            QListWidgetItem *item = m_places->itemAt(pos);
            if (!item) return {};
            QString path = item->data(PathRole).toString();
            if (path.isEmpty() && item->data(DeviceRowRole).toBool())
                path = item->data(MountPointRole).toString();
            return QFileInfo(path).isDir() ? path : QString();
        }
        if (onTabs) {
            const int tab = m_tabs->tabBar()->tabAt(pos);
            auto *page = tab >= 0 ? qobject_cast<BrowserPage *>(m_tabs->widget(tab)) : nullptr;
            return page ? page->currentPath() : QString();
        }
        return {};
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
        if (onPlaces && handleEjectClick(event))
            return true;
        break;
    case QEvent::DragEnter: {
        auto *e = static_cast<QDragEnterEvent *>(event);
        FileDrop::allow(e);
        FileDrop::log(QStringLiteral("sidebar/tab drag-enter source=%1 accepted=%2 actions=%3")
            .arg(onPlaces ? QStringLiteral("places") : QStringLiteral("tabs"),
                 e->isAccepted() ? QStringLiteral("yes") : QStringLiteral("no"))
            .arg(int(e->possibleActions())));
        return true;
    }
    case QEvent::DragMove: {
        auto *e = static_cast<QDragMoveEvent *>(event);
        const QString dest = destination(e->position().toPoint());
        if (!dest.isEmpty()) FileDrop::allow(e);
        else e->ignore();
        FileDrop::traceMove(onPlaces ? m_places->viewport() : m_tabs->tabBar(),
                            dest, e->isAccepted());
        return true;
    }
    case QEvent::Drop: {
        auto *e = static_cast<QDropEvent *>(event);
        FileDrop::handle(e, this, destination(e->position().toPoint()));
        FileDrop::log(QStringLiteral("sidebar/tab drop accepted=%1")
            .arg(e->isAccepted() ? QStringLiteral("yes") : QStringLiteral("no")));
        return true;
    }
    default:
        break;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::addTab(const QString &path, bool makeCurrent)
{
    QString target = path;
    if (target.startsWith(QStringLiteral("file:")))
        target = QUrl(target).toLocalFile();
    QFileInfo info(target);
    if (!info.exists())
        target = QDir::homePath();
    else if (info.isFile())
        target = info.absolutePath();

    auto *page = new BrowserPage(target, m_tabs);
    applyViewFrames(page);
    QSettings settings;
    page->setIconMode(settings.value(QStringLiteral("ui/iconMode"), true).toBool());
    const int index = m_tabs->addTab(page, QIcon::fromTheme(QStringLiteral("folder")),
                                     QFileInfo(target).fileName().isEmpty() ? target : QFileInfo(target).fileName());
    m_tabs->setTabToolTip(index, target);

    connect(page, &BrowserPage::currentPathChanged, this, [this, page](const QString &newPath) {
        const int tab = m_tabs->indexOf(page);
        if (tab >= 0) {
            const QString label = QFileInfo(newPath).fileName().isEmpty() ? newPath : QFileInfo(newPath).fileName();
            m_tabs->setTabText(tab, label);
            m_tabs->setTabToolTip(tab, newPath);
        }
        if (page == currentPage()) {
            m_pathBar->setPath(newPath);
            syncUiFromCurrentPage();
        }
    });
    connect(page, &BrowserPage::selectionPathChanged, this, [this, page](const QString &selected) {
        if (page == currentPage()) {
            updatePreview(selected);
            updateCompactActions();
        }
    });
    connect(page, &BrowserPage::requestNewTab, this, [this](const QString &newPath) { addTab(newPath); });
    connect(page, &BrowserPage::hostRequest, this, &MainWindow::handleHostRequest);
    connect(page, &BrowserPage::viewSettingsChanged, this, [this, page] {
        if (page == currentPage())
            syncUiFromCurrentPage();
    });

    if (makeCurrent) {
        m_tabs->setCurrentIndex(index);
        page->activePane()->focusFiles();
    }
}

void MainWindow::closeTab(int index)
{
    if (!m_tabs || index < 0)
        return;
    if (m_tabs->count() == 1) {
        close();
        return;
    }
    QWidget *page = m_tabs->widget(index);
    m_tabs->removeTab(index);
    page->deleteLater();
}

void MainWindow::closeOtherTabs()
{
    if (!m_tabs) return;
    QWidget *keep = m_tabs->currentWidget();
    for (int i = m_tabs->count() - 1; i >= 0; --i) {
        if (m_tabs->widget(i) == keep) continue;
        QWidget *page = m_tabs->widget(i);
        m_tabs->removeTab(i);
        page->deleteLater();
    }
}

void MainWindow::closeTabsToRight()
{
    if (!m_tabs) return;
    const int current = m_tabs->currentIndex();
    for (int i = m_tabs->count() - 1; i > current; --i) {
        QWidget *page = m_tabs->widget(i);
        m_tabs->removeTab(i);
        page->deleteLater();
    }
}

void MainWindow::duplicateCurrentTab()
{
    if (currentPage()) addTab(currentPage()->currentPath());
}

void MainWindow::openNewWindow()
{
    // GTK3: the explicit New Window command is always a real separate window
    // of this same process, whatever "New Rox-Filer2 instances" says.
    const QString path = currentPage() ? currentPage()->currentPath() : QDir::homePath();
    RoxController::instance()->newWindow(path);
}

QList<BrowserPage *> MainWindow::pages() const
{
    QList<BrowserPage *> result;
    for (int i = 0; m_tabs && i < m_tabs->count(); ++i) {
        if (auto *page = qobject_cast<BrowserPage *>(m_tabs->widget(i)))
            result << page;
    }
    return result;
}

void MainWindow::openInNewTab(const QString &path)
{
    addTab(path, true);
}

void MainWindow::navigateCurrent(const QString &path)
{
    if (BrowserPage *page = currentPage())
        page->navigateActive(path);
    else
        addTab(path, true);
}

namespace {
QString realOrClean(const QString &path)
{
    const QString real = QFileInfo(path).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(path) : real;
}

// GTK3 filer_close_recursive(): `shown` is `dir` itself or below it.
bool isUnder(const QString &shown, const QString &dir)
{
    if (dir == QStringLiteral("/"))
        return true;
    return shown == dir || shown.startsWith(dir + QLatin1Char('/'));
}
} // namespace

void MainWindow::closePagesUnder(const QString &path)
{
    const QString dir = realOrClean(path);
    const QList<BrowserPage *> all = pages();
    for (BrowserPage *page : all) {
        // The left pane is the tab itself; the right pane only exists in F3:
        // it closes the split, not the tab.
        const QString leftPath = realOrClean(page->leftPanePath());
        if (isUnder(leftPath, dir)) {
            const int index = m_tabs->indexOf(page);
            if (m_tabs->count() == 1) {
                close();
                return;
            }
            m_tabs->removeTab(index);
            page->deleteLater();
            continue;
        }
        if (page->splitEnabled() && isUnder(realOrClean(page->rightPanePath()), dir))
            page->toggleSplit();
    }
    syncUiFromCurrentPage();
}

void MainWindow::examinePath(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    const QString parent = QFileInfo(clean).absolutePath();
    for (BrowserPage *page : pages()) {
        const QStringList shown = page->splitEnabled()
            ? QStringList{page->leftPanePath(), page->rightPanePath()}
            : QStringList{page->leftPanePath()};
        for (const QString &where : shown) {
            const QString current = QDir::cleanPath(where);
            if (current == parent || isUnder(current, clean)) {
                page->refresh();
                break;
            }
        }
    }
    buildPlaces();
}

void MainWindow::openPaired(const QString &left, const QString &right)
{
    BrowserPage *page = currentPage();
    if (!page)
        return;
    page->setSplitPaths(left, right);
    syncUiFromCurrentPage();
}

void MainWindow::syncUiFromCurrentPage()
{
    BrowserPage *page = currentPage();
    if (!page)
        return;
    m_pathBar->setPath(page->currentPath());
    if (m_compactPath) m_compactPath->setPath(page->currentPath());
    m_split->setChecked(page->splitEnabled());
    m_icons->setChecked(page->activePane()->iconMode());
    m_details->setChecked(!page->activePane()->iconMode());
    m_back->setEnabled(page->activePane()->canGoBack());
    m_forward->setEnabled(page->activePane()->canGoForward());
    QSettings().setValue(QStringLiteral("ui/iconMode"), page->activePane()->iconMode());
    updateStatusBar(page->currentPath());
    updatePreview(page->selectedPath());
    applyViewFrames(page);
    updateCompactActions();
    updateWindowTitle();
    syncPlacesSelection();
}

// Counting a folder (and asking its filesystem for free space) can take long
// on SMB/NFS shares or huge folders: it runs in a worker thread and only the
// answer for the folder still shown is used. Until then the previous text
// stays; after 150 ms "Counting items…" is shown.
void MainWindow::updateStatusBar(const QString &path)
{
    const quint64 generation = ++m_statusGeneration;
    if (!m_statusPendingTimer) {
        m_statusPendingTimer = new QTimer(this);
        m_statusPendingTimer->setSingleShot(true);
        m_statusPendingTimer->setInterval(150);
        connect(m_statusPendingTimer, &QTimer::timeout, this, [this] {
            statusBar()->showMessage(tr("Counting items…"));
            m_footerDefault = tr("Counting items…");
            if (m_footerInfo && !(m_footerTimer && m_footerTimer->isActive()))
                m_footerInfo->setText(m_footerDefault);
        });
    }
    m_statusPendingTimer->start();
    QPointer<MainWindow> self(this);
    // Detached: a hung network filesystem must not keep the window, or the
    // process at exit, waiting for this thread.
    std::thread([self, path, generation] {
        int count = 0;
        if (DIR *dir = ::opendir(QFile::encodeName(path).constData())) {
            while (const dirent *entry = ::readdir(dir)) {
                const char *name = entry->d_name;
                if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0')))
                    continue;
                ++count;
            }
            ::closedir(dir);
        }
        QStorageInfo storage(path);
        const bool hasFree = storage.isValid() && storage.isReady() && storage.bytesAvailable() >= 0;
        const qint64 freeBytes = hasFree ? storage.bytesAvailable() : 0;
        QCoreApplication *app = QCoreApplication::instance();
        if (!app)
            return;
        QMetaObject::invokeMethod(app, [self, path, generation, count, hasFree, freeBytes] {
            if (self && self->m_statusGeneration == generation)
                self->applyStatusCounts(path, count, hasFree, freeBytes);
        }, Qt::QueuedConnection);
    }).detach();
}

void MainWindow::applyStatusCounts(const QString &, int count, bool hasFree, qint64 freeBytes)
{
    if (m_statusPendingTimer)
        m_statusPendingTimer->stop();
    QString message = tr("%1 items").arg(count);
    if (hasFree)
        message += tr("  |  Free space: %1").arg(QLocale().formattedDataSize(freeBytes));
    statusBar()->showMessage(message);
    m_footerDefault = hasFree
        ? tr("%1 items · %2 free").arg(count).arg(QLocale().formattedDataSize(freeBytes))
        : tr("%1 items").arg(count);
    if (m_footerInfo && !(m_footerTimer && m_footerTimer->isActive()))
        m_footerInfo->setText(m_footerDefault);
}

void MainWindow::updatePreview(const QString &path)
{
    m_previewImage->clear();
    if (path.isEmpty()) {
        m_previewInfo->setText(tr("No selection"));
        return;
    }

    const QFileInfo info(path);
    QString text = QStringLiteral("<b>%1</b><br>%2<br><br>%3: %4<br>%5: %6")
        .arg(info.fileName().toHtmlEscaped(), info.absoluteFilePath().toHtmlEscaped(),
             tr("Type"), info.isDir() ? tr("Folder") : info.suffix().toHtmlEscaped(),
             tr("Size"), info.isDir() ? QStringLiteral("—") : QLocale().formattedDataSize(info.size()));
    m_previewInfo->setText(text);

    if (!info.isFile())
        return;
    static const QMimeDatabase mimeDb;
    const bool image = mimeDb.mimeTypeForFile(info, QMimeDatabase::MatchExtension).name()
                           .startsWith(QLatin1String("image/")) || QImageReader(path).canRead();
    if (!image)
        return;
    const QImage preview = Thumbnailer::loadImageScaled(path, QSize(260, 200));
    if (!preview.isNull())
        m_previewImage->setPixmap(QPixmap::fromImage(preview));
}

void MainWindow::launchTerminal()
{
    const QString path = currentPage() ? currentPage()->currentPath() : QDir::homePath();
    const QStringList terminals = {
        QStringLiteral("x-terminal-emulator"), QStringLiteral("konsole"),
        QStringLiteral("xterm"), QStringLiteral("urxvt")
    };
    for (const QString &terminal : terminals) {
        if (!QStandardPaths::findExecutable(terminal).isEmpty()) {
            QProcess::startDetached(terminal, {}, path);
            return;
        }
    }
    showStatus(tr("No terminal emulator was found."), 5000);
}

void MainWindow::copyOrMoveToOtherPane(bool move)
{
    BrowserPage *page = currentPage();
    if (!page || !page->splitEnabled() || !page->otherPane()) {
        QMessageBox::information(this, tr("Split View"), tr("Open Split View with F3 before using this action."));
        return;
    }
    const QStringList sources = page->activePane()->selectedPaths();
    if (sources.isEmpty()) {
        QMessageBox::information(this, tr("File operation"), tr("Select a file or folder first."));
        return;
    }
    const QString destination = page->otherPane()->currentPath();
    QPointer<BrowserPage> guard(page);
    FileOps::transfer(this, sources, destination, move, [guard](bool ok) {
        if (ok && guard) {
            guard->refresh();
            if (guard->otherPane()) guard->otherPane()->refresh();
        }
    });
}

void MainWindow::connectSmb()
{
    const QString helper = QStringLiteral("/usr/lib/rox-filer2-qt/rox-qt-smb-helper");
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (!QFileInfo(helper).isExecutable() || (geteuid() != 0 && pkexec.isEmpty())) {
        QMessageBox::warning(this, tr("Samba"),
                             tr("The SonicDE SMB helper or pkexec is missing. Please reinstall ROX-Filer2-QT."));
        return;
    }
    if (QStandardPaths::findExecutable(QStringLiteral("mount.cifs")).isEmpty() &&
        !QFileInfo::exists(QStringLiteral("/usr/sbin/mount.cifs")) &&
        !QFileInfo::exists(QStringLiteral("/sbin/mount.cifs"))) {
        QMessageBox::warning(this, tr("Samba"), tr("Native SMB mounting requires cifs-utils (mount.cifs)."));
        return;
    }
    bool ok = false;
    QString address = QInputDialog::getText(this, tr("Connect to SMB Share"),
                                            tr("Server and share (smb://server/share):"),
                                            QLineEdit::Normal, QStringLiteral("smb://"), &ok).trimmed();
    if (!ok || address.isEmpty()) return;
    if (!address.startsWith(QStringLiteral("smb://"), Qt::CaseInsensitive))
        address.prepend(QStringLiteral("smb://"));
    const QUrl url(address);
    const QString host = url.host();
    const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    static const QRegularExpression safeName(QStringLiteral("^[a-zA-Z0-9_.-]{1,100}$"));
    if (!url.isValid() || url.scheme().compare(QStringLiteral("smb"), Qt::CaseInsensitive) != 0 ||
        !safeName.match(host).hasMatch() || parts.size() != 1 ||
        !safeName.match(parts.first()).hasMatch() ||
        host == QStringLiteral(".") || host == QStringLiteral("..") ||
        parts.first() == QStringLiteral(".") || parts.first() == QStringLiteral("..") ||
        !url.userName().isEmpty() || !url.password().isEmpty() || url.hasQuery() || url.hasFragment()) {
        QMessageBox::warning(this, tr("Samba"), tr("Use smb://server/share. Folder paths and credentials in the URL are not supported."));
        return;
    }
    const QString username = QInputDialog::getText(this, tr("Connect to SMB Share"),
                                                    tr("SMB username (empty for guest):"),
                                                    QLineEdit::Normal, QString(), &ok);
    if (!ok) return;
    if (username.contains(QLatin1Char('\n')) || username.contains(QLatin1Char('\r')))
        return;
    const QString password = QInputDialog::getText(this, tr("Connect to SMB Share"),
                                                    tr("SMB password (not saved):"),
                                                    QLineEdit::Password, QString(), &ok);
    if (!ok) return;
    if (password.contains(QLatin1Char('\n')) || password.contains(QLatin1Char('\r'))) return;

    auto *p = new QProcess(this);
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            QMessageBox::warning(this, tr("Samba"), tr("Could not launch the SMB helper."));
            p->deleteLater();
        }
    });
    connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, p](int code, QProcess::ExitStatus status) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        const QString target = QString::fromUtf8(p->readAllStandardOutput()).trimmed().section(QLatin1Char('\n'), -1);
        p->deleteLater();
        if (status != QProcess::NormalExit || code != 0) {
            QMessageBox::warning(this, tr("Samba"), polkitErrorMessage(err));
            return;
        }
        if (QFileInfo(target).isDir() && currentPage()) {
            currentPage()->navigateActive(target);
            addBookmark(target);
        } else {
            QMessageBox::warning(this, tr("Samba"), tr("The SMB share was mounted but its folder could not be opened."));
        }
    });
    if (geteuid() == 0) p->start(helper, {host, parts.first(), username});
    else p->start(pkexec, {helper, host, parts.first(), username});
    // Send credentials over stdin, never as command-line arguments or in a URL.
    // QProcess queues the bytes until the graphical Polkit authentication finishes.
    QByteArray credentials = password.toUtf8();
    credentials.append('\n');
    p->write(credentials);
    credentials.fill(0);
    p->closeWriteChannel();
    showStatus(tr("Connecting to SMB share…"));
}

void MainWindow::disconnectSmb()
{
    // The privileged helper only accepts SMB mounts below its own per-user
    // mount prefix, so it cannot be used to unmount arbitrary system paths.
    const QString base = QStringLiteral("/mnt/rox-filer2-qt-smb/%1").arg(geteuid() == 0 ? 0 : getuid());
    QDir folder(base);
    QStringList shares;
    for (const QString &name : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = folder.filePath(name);
        if (QStorageInfo(path).isValid() && QStorageInfo(path).rootPath() == path)
            shares << name;
    }
    if (shares.isEmpty()) {
        QMessageBox::information(this, tr("Samba"), tr("No mounted SonicDE SMB shares were found."));
        return;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Disconnect SMB Share…"),
                                                   tr("Mounted network share:"), shares, 0, false, &ok);
    if (!ok || chosen.isEmpty()) return;
    const QString helper = QStringLiteral("/usr/lib/rox-filer2-qt/rox-qt-smb-helper");
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (!QFileInfo(helper).isExecutable() || (geteuid() != 0 && pkexec.isEmpty())) return;
    // Explicit host length avoids ambiguity if host/share contain underscores.
    const qsizetype first = chosen.indexOf(QLatin1Char('_'));
    bool validLength = false;
    const qsizetype hostLength = chosen.left(first).toLongLong(&validLength);
    if (!validLength || first < 1 || hostLength < 1 || hostLength > 100 ||
        chosen.size() <= first + 1 + hostLength ||
        chosen.at(first + 1 + hostLength) != QLatin1Char('_')) return;
    const QString host = chosen.mid(first + 1, hostLength);
    const QString share = chosen.mid(first + hostLength + 2);
    auto *p = new QProcess(this);
    connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, p](int code, QProcess::ExitStatus status) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        if (status != QProcess::NormalExit || code != 0)
            QMessageBox::warning(this, tr("Samba"), polkitErrorMessage(err));
        else {
            buildPlaces();
            showStatus(tr("SMB share disconnected."), 3500);
        }
    });
    if (geteuid() == 0) p->start(helper, {host, share});
    else p->start(pkexec, {helper, host, share});
}

void MainWindow::showSharedFolders()
{
    const QString net = QStandardPaths::findExecutable(QStringLiteral("net"));
    if (net.isEmpty()) {
        QMessageBox::information(this, tr("Shared Folders"), tr("Samba 'net' is not installed, so usershares cannot be listed."));
        return;
    }
    QProcess p;
    p.start(net, {QStringLiteral("usershare"), QStringLiteral("info")});
    p.waitForFinished(3000);
    QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
    if (out.isEmpty()) out = err.isEmpty() ? tr("No shared folders were found.") : err;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Shared Folders"));
    dialog.resize(620, 420);
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QTextEdit(&dialog);
    text->setReadOnly(true);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text->setPlainText(out);
    layout->addWidget(text);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::rebuildBookmarks()
{
    if (!m_bookmarksMenu) return;
    m_bookmarksMenu->clear();
    QAction *add = m_bookmarksMenu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), tr("Add Current Folder"));
    QAction *edit = m_bookmarksMenu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")), tr("Edit Bookmarks…"));
    connect(add, &QAction::triggered, this, &MainWindow::addCurrentBookmark);
    connect(edit, &QAction::triggered, this, &MainWindow::editBookmarks);

    QSettings settings;
    const QStringList bookmarks = settings.value(QStringLiteral("bookmarks/paths")).toStringList();
    if (!bookmarks.isEmpty()) m_bookmarksMenu->addSeparator();
    for (const QString &path : bookmarks) {
        if (!QFileInfo(path).isDir()) continue;
        QString label = QFileInfo(path).fileName();
        if (label.isEmpty()) label = path;
        QAction *a = m_bookmarksMenu->addAction(QIcon::fromTheme(QStringLiteral("folder-bookmark")), label);
        a->setToolTip(path);
        connect(a, &QAction::triggered, this, [this, path] { if (currentPage()) currentPage()->navigateActive(path); });
    }
}

void MainWindow::addCurrentBookmark()
{
    if (currentPage())
        addBookmark(currentPage()->currentPath());
}

void MainWindow::addBookmark(const QString &path)
{
    if (path.isEmpty())
        return;
    QSettings settings;
    QStringList bookmarks = settings.value(QStringLiteral("bookmarks/paths")).toStringList();
    if (!bookmarks.contains(path))
        bookmarks.append(path);
    settings.setValue(QStringLiteral("bookmarks/paths"), bookmarks);
    rebuildBookmarks();
    buildPlaces();
    showStatus(tr("Bookmark added: %1").arg(path), 4000);
}

void MainWindow::handleHostRequest(FilePane::HostAction action, const QString &argument)
{
    switch (action) {
    case FilePane::HostAction::NewWindow:
        // Ordinary new-window navigation follows "New Rox-Filer2 instances"
        // (a tab in the first window when set to New Tab), as in GTK3.
        RoxController::instance()->openDir(
            argument.isEmpty() && currentPage() ? currentPage()->currentPath() : argument);
        break;
    case FilePane::HostAction::NewWindowExplicit:
        RoxController::instance()->newWindow(
            argument.isEmpty() && currentPage() ? currentPage()->currentPath() : argument);
        break;
    case FilePane::HostAction::EditLocation:
        m_pathBar->beginEdit();
        break;
    case FilePane::HostAction::FocusFilter:
        m_filter->setFocus(Qt::ShortcutFocusReason);
        m_filter->selectAll();
        break;
    case FilePane::HostAction::Options:
        showOptions();
        break;
    case FilePane::HostAction::OpenTerminal:
        launchTerminal();
        break;
    case FilePane::HostAction::AddBookmark:
        addBookmark(argument);
        break;
    case FilePane::HostAction::ShowBookmarks:
        m_bookmarksMenu->popup(QCursor::pos());
        break;
    case FilePane::HostAction::ConnectSmb:
        connectSmb();
        break;
    case FilePane::HostAction::SharedFolders:
        showSharedFolders();
        break;
    case FilePane::HostAction::CloseWindow:
        close();
        break;
    case FilePane::HostAction::ResizeToFit: {
        FilePane *pane = currentPage() ? currentPage()->activePane() : nullptr;
        const QStringList parts = argument.split(QLatin1Char('x'));
        if (!pane || parts.size() != 2 || isMaximized() || isFullScreen())
            break;
        const QSize wanted(parts.at(0).toInt(), parts.at(1).toInt());
        const QSize delta = wanted - pane->currentViewSize();
        QSize target = size() + delta;
        const QScreen *screenForWindow = screen() ? screen() : QGuiApplication::primaryScreen();
        if (screenForWindow)
            target = target.boundedTo(screenForWindow->availableGeometry().size());
        resize(target.expandedTo(minimumSizeHint()));
        break;
    }
    case FilePane::HostAction::PairedWindows:
        if (currentPage() && !currentPage()->splitEnabled())
            m_split->trigger();
        break;
    case FilePane::HostAction::CloseAfterOpen:
        // Deferred: this is raised from inside a mouse/key handler of the pane
        // that is about to be destroyed.
        QTimer::singleShot(0, this, [this] { closeTab(m_tabs ? m_tabs->currentIndex() : -1); });
        break;
    case FilePane::HostAction::StatusMessage:
        showStatus(argument, 5000);
        break;
    }
}

void MainWindow::editBookmarks()
{
    QSettings settings;
    QStringList bookmarks = settings.value(QStringLiteral("bookmarks/paths")).toStringList();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Edit Bookmarks"));
    dialog.resize(520, 380);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->addItems(bookmarks);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(list);
    auto *row = new QHBoxLayout;
    auto *add = new QToolButton(&dialog);
    add->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    add->setToolTip(tr("Add Current Folder"));
    auto *remove = new QToolButton(&dialog);
    remove->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
    remove->setToolTip(tr("Remove"));
    row->addWidget(add);
    row->addWidget(remove);
    row->addStretch(1);
    layout->addLayout(row);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(add, &QToolButton::clicked, this, [this, list] {
        if (!currentPage()) return;
        const QString path = currentPage()->currentPath();
        if (list->findItems(path, Qt::MatchExactly).isEmpty()) list->addItem(path);
    });
    connect(remove, &QToolButton::clicked, list, [list] { qDeleteAll(list->selectedItems()); });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    bookmarks.clear();
    for (int i = 0; i < list->count(); ++i) bookmarks << list->item(i)->text();
    settings.setValue(QStringLiteral("bookmarks/paths"), bookmarks);
    rebuildBookmarks();
    buildPlaces();
}

void MainWindow::showHelp()
{
    const QString lang = QLocale::system().name().section(QLatin1Char('_'), 0, 0);
    const QString base = QStringLiteral("/usr/share/rox-filer2-qt/help/");
    const QString localBase = QCoreApplication::applicationDirPath() + QStringLiteral("/../share/rox-filer2-qt/help/");
    const QStringList candidates = {
        base + QStringLiteral("Manual-") + lang + QStringLiteral(".html"),
        base + QStringLiteral("Manual.html"),
        localBase + QStringLiteral("Manual-") + lang + QStringLiteral(".html"),
        localBase + QStringLiteral("Manual.html")
    };
    for (const QString &path : candidates) {
        if (QFileInfo::exists(path)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            return;
        }
    }
    QMessageBox::information(this, tr("Help"), tr("The ROX-Filer2 help files are not installed."));
}

void MainWindow::showAbout()
{
    QMessageBox box(this);
    box.setWindowTitle(tr("About ROX-Filer2-QT"));
    box.setIconPixmap(qApp->windowIcon().pixmap(96, 96));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral("<h2>ROX-Filer2-QT %1</h2>").arg(QCoreApplication::applicationVersion()) +
                tr("<p>Qt6 file manager and desktop.</p>") +
                tr("<p>Built with Essora Qt %1.<br>Icon theme: essora-dark-teal.</p>").arg(QString::fromLatin1(qVersion())) +
                tr("<p>Based on ROX-Filer2 and distributed under its free software license.</p>"));
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void MainWindow::showOptions()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("ROX-Filer2-QT Preferences"));
    dialog.setWindowIcon(qApp->windowIcon());
    dialog.resize(940, 610);
    dialog.setMinimumSize(780, 500);
    auto *outer = new QVBoxLayout(&dialog);
    auto *columns = new QHBoxLayout;
    auto *categories = new QListWidget(&dialog);
    categories->setFixedWidth(205);
    categories->setIconSize(QSize(22, 22));
    auto *pages = new QStackedWidget(&dialog);
    columns->addWidget(categories);
    columns->addWidget(pages, 1);
    outer->addLayout(columns, 1);

    auto addPage = [&](const QString &name, const QString &iconName) -> QVBoxLayout * {
        auto *item = new QListWidgetItem(QIcon::fromTheme(iconName), name, categories);
        item->setSizeHint(QSize(0, 46));
        auto *scroll = new QScrollArea(pages);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *inner = new QWidget(scroll);
        auto *layout = new QVBoxLayout(inner);
        layout->setContentsMargins(16, 10, 16, 10);
        layout->setSpacing(12);
        scroll->setWidget(inner);
        pages->addWidget(scroll);
        return layout;
    };
    auto addCheck = [&](QVBoxLayout *page, const QString &label, bool checked) -> QCheckBox * {
        auto *check = new QCheckBox(label, &dialog);
        check->setChecked(checked);
        page->addWidget(check);
        return check;
    };
    auto note = [&](QVBoxLayout *page, const QString &message) {
        auto *text = new QLabel(message, &dialog);
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        page->addWidget(text);
    };

    QSettings settings;
    auto *general = addPage(tr("General"), QStringLiteral("preferences-system"));
    auto *sidebar = addCheck(general, tr("Show sidebar"), m_sidebarToggle->isChecked());
    auto *preview = addCheck(general, tr("Show preview pane"), m_previewToggle->isChecked());
    note(general, tr("These settings affect the file manager window only."));
    auto *instanceRow = new QHBoxLayout;
    auto *instanceLabel = new QLabel(tr("New Rox-Filer2-QT instances:"), &dialog);
    auto *instanceMode = new QComboBox(&dialog);
    instanceMode->addItem(tr("New Window"), int(RoxOptions::NewInstanceMode::NewWindow));
    instanceMode->addItem(tr("New Tab"), int(RoxOptions::NewInstanceMode::NewTab));
    const RoxOptions::NewInstanceMode initialInstanceMode = RoxOptions::newInstanceMode();
    instanceMode->setCurrentIndex(instanceMode->findData(int(initialInstanceMode)));
    instanceRow->addWidget(instanceLabel);
    instanceRow->addWidget(instanceMode, 1);
    general->addLayout(instanceRow);
    note(general, tr("New Tab: folders opened from other programs, from the command line or in a new window "
                     "appear as tabs of the first window. The New Window menu command always opens a "
                     "separate window."));
    general->addStretch();

    auto *navigation = addPage(tr("Navigation"), QStringLiteral("go-jump"));
    auto *breadcrumbs = addCheck(navigation, tr("Use breadcrumb location bar"), m_pathBar->breadcrumbMode());
    note(navigation, tr("You can also edit a path directly in the location bar."));
    navigation->addStretch();

    // ROX behaviour options (GTK3 "bind_*"): the initial values come from the
    // GTK3 build's Options file when it exists, so both filers start out alike.
    auto *mouse = addPage(tr("Mouse and opening"), QStringLiteral("input-mouse"));
    auto *clickRow = new QHBoxLayout;
    auto *clickLabel = new QLabel(tr("Open items with:"), &dialog);
    auto *clickMode = new QComboBox(&dialog);
    clickMode->addItem(tr("A single click"), int(RoxOptions::ClickMode::Single));
    clickMode->addItem(tr("A double click"), int(RoxOptions::ClickMode::Double));
    clickMode->addItem(tr("A single click on folders, a double click on files"),
                       int(RoxOptions::ClickMode::SingleDirs));
    const RoxOptions::ClickMode initialClickMode = RoxOptions::clickMode();
    clickMode->setCurrentIndex(clickMode->findData(int(initialClickMode)));
    clickRow->addWidget(clickLabel);
    clickRow->addWidget(clickMode, 1);
    mouse->addLayout(clickRow);
    const bool initialNewButton1 = RoxOptions::newButton1();
    auto *newButton1 = addCheck(mouse, tr("A left click on a folder opens it in a new window"), initialNewButton1);
    const bool initialDclick = RoxOptions::dclickResizes();
    auto *dclickResizes = addCheck(mouse, tr("Double click on empty space resizes the window to fit its items"),
                                   initialDclick);
    note(mouse, tr("Middle click on a folder opens it in a new tab; on a file or program it opens it and closes the "
                   "tab. Ctrl+click toggles the selection, Shift+click (or Shift+Enter) opens a folder to look "
                   "inside, a file as text, or unmounts a mount point. Application directories (with an AppRun) "
                   "and executable files run when opened."));
    mouse->addStretch();

    auto *appearance = addPage(tr("Appearance"), QStringLiteral("preferences-desktop-theme"));
    auto *icons = addCheck(appearance, tr("Use icon view by default"),
                           currentPage() ? currentPage()->activePane()->iconMode() : true);
    auto *thumbs = addCheck(appearance, tr("Show thumbnails for images"),
                           currentPage() ? currentPage()->activePane()->thumbnails()
                           : settings.value(QStringLiteral("display/thumbnails"), true).toBool());
    auto *hidden = addCheck(appearance, tr("Show hidden files by default"),
                            currentPage() ? currentPage()->activePane()->showHidden()
                            : settings.value(QStringLiteral("display/showHidden"), false).toBool());
    auto *recentRow = new QHBoxLayout;
    auto *recentLabel = new QLabel(tr("Recent files in bold (minutes):"), &dialog);
    auto *recentMinutes = new QSpinBox(&dialog);
    recentMinutes->setRange(0, RoxRecent::maxMinutes);
    recentMinutes->setSpecialValueText(tr("Disabled"));
    recentMinutes->setValue(RoxRecent::minutes(settings));
    recentLabel->setBuddy(recentMinutes);
    recentRow->addWidget(recentLabel);
    recentRow->addWidget(recentMinutes);
    recentRow->addStretch();
    appearance->addLayout(recentRow);
    auto *layoutModeRow = new QHBoxLayout;
    auto *layoutModeLabel = new QLabel(tr("Window layout:"), &dialog);
    auto *layoutMode = new QComboBox(&dialog);
    layoutMode->addItem(tr("Classic"), false);
    layoutMode->addItem(tr("Compact"), true);
    layoutMode->setCurrentIndex(m_compact ? 1 : 0);
    layoutModeLabel->setBuddy(layoutMode);
    layoutModeRow->addWidget(layoutModeLabel);
    layoutModeRow->addWidget(layoutMode, 1);
    appearance->addLayout(layoutModeRow);
    note(appearance, tr("Compact: a single toolbar, the menus under the ☰ button, the location and the "
                        "number of items at the bottom of the window. It uses the colors of the current "
                        "theme. Also available from View → Compact Layout."));
    appearance->addStretch();

    auto *volumes = addPage(tr("Drives and partitions"), QStringLiteral("drive-harddisk"));
    auto *internal = addCheck(volumes, tr("Show internal partitions"),
                              settings.value(QStringLiteral("devices/showInternal"), true).toBool());
    auto *removable = addCheck(volumes, tr("Show USB and removable devices"),
                               settings.value(QStringLiteral("devices/showRemovable"), true).toBool());
    auto *onlyMounted = addCheck(volumes, tr("Show only mounted volumes"),
                                 settings.value(QStringLiteral("devices/onlyMounted"), false).toBool());
    auto *showSystem = addCheck(volumes, tr("Show system partitions (/, /boot, EFI)"),
                                settings.value(QStringLiteral("devices/showSystem"), false).toBool());
    auto *showImages = addCheck(volumes, tr("Show mounted images (ISO, SFS, IMG)"),
                                settings.value(QStringLiteral("devices/showImages"), true).toBool());
    note(volumes, tr("Mount and unmount actions use the existing Polkit helper, without GVfs."));
    volumes->addStretch();

    auto *desktop = addPage(tr("Desktop drive icons"), QStringLiteral("user-desktop"));
    auto *sonicMode = addCheck(desktop, tr("Force SonicDE mode (drive icons only)"),
                               settings.value(QStringLiteral("desktop/sonicMode"), false).toBool());
    note(desktop, tr("OFF: ROX manages the full Qt6 desktop when started with --desktop, "
                     "regardless of SonicDE being installed. ON: only partition and "
                     "drive icons are shown; ROX does not manage the wallpaper. "
                     "Changing modes takes effect for running ROX processes."));
    auto *deskInternal = addCheck(desktop, tr("Include internal partitions"),
                                  settings.value(QStringLiteral("desktop/showInternal"), false).toBool());
    auto *deskRemovable = addCheck(desktop, tr("Include removable devices"),
                                   settings.value(QStringLiteral("desktop/showRemovable"), true).toBool());
    auto *deskMounted = addCheck(desktop, tr("Show only mounted volumes on the desktop"),
                                 settings.value(QStringLiteral("desktop/onlyMounted"), false).toBool());
    auto *deskSystem = addCheck(desktop, tr("Show system partitions on the desktop"),
                                settings.value(QStringLiteral("desktop/showSystem"), false).toBool());
    auto *deskImages = addCheck(desktop, tr("Show mounted image icons (ISO, SFS, IMG)"),
                                settings.value(QStringLiteral("desktop/showImages"), true).toBool());
    auto *deskAutoMount = addCheck(desktop, tr("Try mounting removable devices automatically at login (no password prompt)"),
                                   settings.value(QStringLiteral("desktop/autoMountRemovable"), false).toBool());
    auto *placement = new QHBoxLayout;
    auto *placementLabel = new QLabel(tr("Icon position:"), &dialog);
    auto *edge = new QComboBox(&dialog);
    edge->addItem(tr("Right"), QStringLiteral("right"));
    edge->addItem(tr("Left"), QStringLiteral("left"));
    edge->addItem(tr("Top"), QStringLiteral("top"));
    edge->addItem(tr("Bottom"), QStringLiteral("bottom"));
    const int idx = edge->findData(settings.value(QStringLiteral("desktop/edge"), QStringLiteral("right")).toString());
    edge->setCurrentIndex(idx < 0 ? 0 : idx);
    placement->addWidget(placementLabel);
    placement->addWidget(edge);
    desktop->addLayout(placement);
    auto *layoutRow = new QHBoxLayout;
    auto *layoutLabel = new QLabel(tr("Icon layout:"), &dialog);
    auto *layout = new QComboBox(&dialog);
    layout->addItem(tr("Vertical"), QStringLiteral("vertical"));
    layout->addItem(tr("Horizontal"), QStringLiteral("horizontal"));
    const int layoutIndex = layout->findData(settings.value(QStringLiteral("desktop/layout"),
                                              QStringLiteral("vertical")).toString());
    layout->setCurrentIndex(layoutIndex < 0 ? 0 : layoutIndex);
    layoutRow->addWidget(layoutLabel);
    layoutRow->addWidget(layout);
    desktop->addLayout(layoutRow);
    auto *showBackground = addCheck(desktop, tr("Show icon background"),
                                    settings.value(QStringLiteral("desktop/showBackground"), false).toBool());
    auto *marginRow = new QHBoxLayout;
    auto *marginLabel = new QLabel(tr("Distance from top:"), &dialog);
    auto *topMargin = new QSpinBox(&dialog);
    topMargin->setRange(0, 2000);
    topMargin->setSingleStep(8);
    topMargin->setSuffix(QStringLiteral(" px"));
    topMargin->setValue(settings.value(QStringLiteral("desktop/topMargin"), 96).toInt());
    marginRow->addWidget(marginLabel);
    marginRow->addWidget(topMargin);
    desktop->addLayout(marginRow);
    auto *edgeMarginRow = new QHBoxLayout;
    auto *edgeMarginLabel = new QLabel(tr("Edge distance:"), &dialog);
    auto *edgeMargin = new QSpinBox(&dialog);
    edgeMargin->setRange(0, 400);
    edgeMargin->setSingleStep(4);
    edgeMargin->setSuffix(QStringLiteral(" px"));
    edgeMargin->setValue(settings.value(QStringLiteral("desktop/edgeMargin"), 18).toInt());
    edgeMarginRow->addWidget(edgeMarginLabel);
    edgeMarginRow->addWidget(edgeMargin);
    desktop->addLayout(edgeMarginRow);
    auto *horizontalOffsetRow = new QHBoxLayout;
    auto *horizontalOffsetLabel = new QLabel(tr("Horizontal start offset:"), &dialog);
    auto *horizontalOffset = new QSpinBox(&dialog);
    horizontalOffset->setRange(0, 2000);
    horizontalOffset->setSingleStep(8);
    horizontalOffset->setSuffix(QStringLiteral(" px"));
    horizontalOffset->setValue(settings.value(QStringLiteral("desktop/horizontalOffset"), 18).toInt());
    horizontalOffsetRow->addWidget(horizontalOffsetLabel);
    horizontalOffsetRow->addWidget(horizontalOffset);
    desktop->addLayout(horizontalOffsetRow);
    auto *sizeRow = new QHBoxLayout;
    auto *sizeLabel = new QLabel(tr("Icon size:"), &dialog);
    auto *size = new QSpinBox(&dialog);
    size->setRange(32, 96);
    size->setSingleStep(8);
    size->setSuffix(QStringLiteral(" px"));
    size->setValue(settings.value(QStringLiteral("desktop/iconSize"), 64).toInt());
    sizeRow->addWidget(sizeLabel);
    sizeRow->addWidget(size);
    desktop->addLayout(sizeRow);
    note(desktop, tr("In SonicDE mode the icons run in a separate process. "
                     "To use the full Qt6 desktop, disable SonicDE mode and start "
                     "rox-filer2-qt --desktop from Fluxbox2-Qt. X11/XLibre only."));
    if (geteuid() == 0) {
        for (QCheckBox *control : {sonicMode, deskInternal, deskRemovable,
                                   deskMounted, deskSystem, deskImages, deskAutoMount})
            control->setEnabled(false);
        edge->setEnabled(false);
        layout->setEnabled(false);
        showBackground->setEnabled(false);
        topMargin->setEnabled(false);
        edgeMargin->setEnabled(false);
        horizontalOffset->setEnabled(false);
        size->setEnabled(false);
        note(desktop, tr("Configure desktop icons from your normal user session, not from ROX as administrator."));
    }
    desktop->addStretch();

    auto *operations = addPage(tr("File operations"), QStringLiteral("edit-copy"));
    note(operations, tr("Drag and drop: choose Copy, Move, Absolute Link or Relative Link. Shortcuts: Ctrl=Copy, Shift=Move, Alt=Absolute Link, Ctrl+Shift=Relative Link."));
    note(operations, tr("The working drag-and-drop engine from 2.14.0-8 is preserved."));
    operations->addStretch();

    auto *media = addPage(tr("Preview and media"), QStringLiteral("image-x-generic"));
    auto *hover = addCheck(media, tr("Preview audio when the pointer rests on a file (requires mpv)"),
                           HoverPreview::instance()->isEnabled());
    auto *hoverVideo = addCheck(media, tr("Preview video when the pointer rests on a file (requires mpv)"),
                                HoverPreview::instance()->isVideoEnabled());
    note(media, tr("Video preview is an addition of the Qt edition and is off by default. The video plays "
                   "with sound in a small box next to the pointer and stops when the pointer moves away. "
                   "On Wayland, and in root windows that play through run-as-spot, video files are "
                   "previewed as sound only."));
    media->addStretch();

    QObject::connect(categories, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    categories->setCurrentRow(0);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    m_sidebarToggle->setChecked(sidebar->isChecked());
    m_previewToggle->setChecked(preview->isChecked());
    m_pathBar->setBreadcrumbMode(breadcrumbs->isChecked());
    if (currentPage()) currentPage()->setIconMode(icons->isChecked());
    settings.setValue(QStringLiteral("ui/sidebar"), sidebar->isChecked());
    settings.setValue(QStringLiteral("ui/preview"), preview->isChecked());
    settings.setValue(QStringLiteral("ui/breadcrumbs"), breadcrumbs->isChecked());
    settings.setValue(QStringLiteral("ui/iconMode"), icons->isChecked());
    // Only values the user actually changed are stored: an untouched option
    // keeps following the GTK3 Options file.
    if (RoxOptions::ClickMode(clickMode->currentData().toInt()) != initialClickMode)
        RoxOptions::setClickMode(RoxOptions::ClickMode(clickMode->currentData().toInt()));
    if (newButton1->isChecked() != initialNewButton1)
        RoxOptions::setNewButton1(newButton1->isChecked());
    if (dclickResizes->isChecked() != initialDclick)
        RoxOptions::setDclickResizes(dclickResizes->isChecked());
    if (RoxOptions::NewInstanceMode(instanceMode->currentData().toInt()) != initialInstanceMode)
        RoxOptions::setNewInstanceMode(RoxOptions::NewInstanceMode(instanceMode->currentData().toInt()));
    settings.setValue(QStringLiteral("display/thumbnails"), thumbs->isChecked());
    settings.setValue(QStringLiteral("display/showHidden"), hidden->isChecked());
    settings.setValue(QLatin1String(RoxRecent::settingsKey), recentMinutes->value());
    settings.setValue(QStringLiteral("devices/showInternal"), internal->isChecked());
    settings.setValue(QStringLiteral("devices/showRemovable"), removable->isChecked());
    settings.setValue(QStringLiteral("devices/onlyMounted"), onlyMounted->isChecked());
    settings.setValue(QStringLiteral("devices/showSystem"), showSystem->isChecked());
    settings.setValue(QStringLiteral("devices/showImages"), showImages->isChecked());
    if (geteuid() != 0) {
        settings.setValue(QStringLiteral("desktop/sonicMode"), sonicMode->isChecked());
        // Legacy key remains synchronized for older config readers. It is NOT
        // used by this version to detect a SonicDE session automatically.
        settings.setValue(QStringLiteral("desktop/drivesEnabled"), sonicMode->isChecked());
        settings.setValue(QStringLiteral("desktop/showInternal"), deskInternal->isChecked());
        settings.setValue(QStringLiteral("desktop/showRemovable"), deskRemovable->isChecked());
        settings.setValue(QStringLiteral("desktop/onlyMounted"), deskMounted->isChecked());
        settings.setValue(QStringLiteral("desktop/showSystem"), deskSystem->isChecked());
        settings.setValue(QStringLiteral("desktop/showImages"), deskImages->isChecked());
        settings.setValue(QStringLiteral("desktop/autoMountRemovable"), deskAutoMount->isChecked());
        settings.setValue(QStringLiteral("desktop/edge"), edge->currentData());
        settings.setValue(QStringLiteral("desktop/layout"), layout->currentData());
        settings.setValue(QStringLiteral("desktop/showBackground"), showBackground->isChecked());
        settings.setValue(QStringLiteral("desktop/topMargin"), topMargin->value());
        settings.setValue(QStringLiteral("desktop/edgeMargin"), edgeMargin->value());
        settings.setValue(QStringLiteral("desktop/horizontalOffset"), horizontalOffset->value());
        settings.setValue(QStringLiteral("desktop/iconSize"), size->value());
    }
    settings.sync();
    buildPlaces();
    if (layoutMode->currentData().toBool() != m_compact)
        m_compactToggle->setChecked(layoutMode->currentData().toBool());
    HoverPreview::instance()->setEnabled(hover->isChecked());
    HoverPreview::instance()->setVideoEnabled(hoverVideo->isChecked());
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto *page = qobject_cast<BrowserPage *>(m_tabs->widget(i))) {
            page->activePane()->setThumbnails(thumbs->isChecked());
            page->activePane()->setShowHidden(hidden->isChecked());
            page->activePane()->refreshRecent();
            if (FilePane *other = page->otherPane()) {
                other->setThumbnails(thumbs->isChecked());
                other->setShowHidden(hidden->isChecked());
                other->refreshRecent();
            }
        }
    }
    buildPlaces();
    syncUiFromCurrentPage();
    if (geteuid() != 0 && sonicMode->isChecked()) {
        const QString executable = QStringLiteral("/usr/bin/rox-qt-drives");
        if (QFileInfo(executable).isExecutable())
            QProcess::startDetached(executable, {});
        else
            QMessageBox::warning(this, tr("Desktop drive icons"),
                                 tr("The drive-icon companion is not installed. Reinstall the Sonic package."));
    }
}

// ---------------------------------------------------------------------------
// Compact layout (1.0.19)
// ---------------------------------------------------------------------------

bool MainWindow::compactLayoutSetting()
{
    return QSettings().value(QStringLiteral("ui/layout"), QStringLiteral("classic")).toString()
           == QStringLiteral("compact");
}

void MainWindow::buildCompactChrome()
{
    using RoxCompact::lineIcon;
    auto currentPane = [this]() -> FilePane * {
        BrowserPage *page = currentPage();
        return page ? page->activePane() : nullptr;
    };
    auto makeAction = [this](const QString &iconName, const QString &fallback, const QString &text) {
        return new QAction(lineIcon(iconName, fallback), text, this);
    };
    // Navigation buttons mirror the classic actions (state and command).
    auto mirror = [](QAction *compact, QAction *source) {
        QObject::connect(compact, &QAction::triggered, source, [source] { source->trigger(); });
        QObject::connect(source, &QAction::changed, compact,
                         [compact, source] { compact->setEnabled(source->isEnabled()); });
        compact->setEnabled(source->isEnabled());
    };

    m_cBack = makeAction(QStringLiteral("back"), QStringLiteral("go-previous"), m_back->text());
    m_cForward = makeAction(QStringLiteral("forward"), QStringLiteral("go-next"), m_forward->text());
    m_cUp = makeAction(QStringLiteral("up"), QStringLiteral("go-up"), m_up->text());
    mirror(m_cBack, m_back);
    mirror(m_cForward, m_forward);
    mirror(m_cUp, m_up);

    m_cNewFolder = makeAction(QStringLiteral("folder-new"), QStringLiteral("folder-new"),
                              QCoreApplication::translate("FilePane", "New Directory"));
    m_cCut = makeAction(QStringLiteral("cut"), QStringLiteral("edit-cut"),
                        QCoreApplication::translate("FilePane", "Cut"));
    m_cCopy = makeAction(QStringLiteral("copy"), QStringLiteral("edit-copy"),
                         QCoreApplication::translate("FilePane", "Copy"));
    m_cPaste = makeAction(QStringLiteral("paste"), QStringLiteral("edit-paste"),
                          QCoreApplication::translate("FilePane", "Paste"));
    m_cRename = makeAction(QStringLiteral("rename"), QStringLiteral("document-edit"),
                           QCoreApplication::translate("FilePane", "Rename…"));
    m_cTrash = makeAction(QStringLiteral("trash"), QStringLiteral("user-trash"),
                          QCoreApplication::translate("FilePane", "Move to Trash"));
    m_cView = makeAction(QStringLiteral("view-list"), QStringLiteral("view-list-details"), m_details->text());
    m_cInfo = makeAction(QStringLiteral("info"), QStringLiteral("document-properties"),
                         QCoreApplication::translate("FilePane", "Properties"));
    m_cSearch = makeAction(QStringLiteral("search"), QStringLiteral("system-search"), tr("Search"));
    m_cSearch->setCheckable(true);
    m_cSidebar = makeAction(QStringLiteral("sidebar"), QStringLiteral("view-list-tree"), m_sidebarToggle->text());
    m_cSidebar->setCheckable(true);
    m_cSidebar->setChecked(m_sidebarToggle->isChecked());

    connect(m_cNewFolder, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->createDirectory();
    });
    connect(m_cCut, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->copyToClipboard(true);
    });
    connect(m_cCopy, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->copyToClipboard(false);
    });
    connect(m_cPaste, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->paste();
    });
    connect(m_cRename, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->renameSelected();
    });
    // Outside the trash this moves to the trash; inside it, deletes for good
    // (FilePane asks for confirmation, as from the Edit menu).
    connect(m_cTrash, &QAction::triggered, this, [currentPane] {
        FilePane *pane = currentPane();
        if (!pane) return;
        if (pane->isTrashDirectory()) pane->deleteSelected();
        else pane->trashSelected();
    });
    connect(m_cView, &QAction::triggered, this, [this, currentPane] {
        FilePane *pane = currentPane();
        if (pane && pane->iconMode()) m_details->trigger();
        else m_icons->trigger();
    });
    connect(m_cInfo, &QAction::triggered, this, [currentPane] {
        if (FilePane *pane = currentPane()) pane->showProperties();
    });
    connect(m_cSidebar, &QAction::toggled, m_sidebarToggle, &QAction::setChecked);
    connect(m_sidebarToggle, &QAction::toggled, m_cSidebar, &QAction::setChecked);

    m_compactToggle = new QAction(tr("Compact Layout"), this);
    m_compactToggle->setCheckable(true);
    m_compactToggle->setChecked(m_compact);
    connect(m_compactToggle, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("ui/layout"),
                             on ? QStringLiteral("compact") : QStringLiteral("classic"));
        QList<MainWindow *> windows = RoxController::instance()->windows();
        if (!windows.contains(this)) windows.append(this);
        for (MainWindow *window : windows)
            if (window) window->setCompactLayout(on);
    });

    // ---- toolbar
    m_compactBar = new QWidget(m_content);
    m_compactBar->setObjectName(QStringLiteral("roxCompactToolbar"));
    m_compactBar->setBackgroundRole(QPalette::Base);
    m_compactBar->setAutoFillBackground(true);
    auto *row = new QHBoxLayout(m_compactBar);
    row->setContentsMargins(8, 5, 8, 5);
    row->setSpacing(2);
    auto addButton = [this, row](QAction *action) {
        auto *button = new QToolButton(m_compactBar);
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setIconSize(QSize(18, 18));
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setFocusPolicy(Qt::NoFocus);
        row->addWidget(button);
        return button;
    };
    addButton(m_cBack);
    addButton(m_cForward);
    addButton(m_cUp);
    row->addSpacing(12);
    addButton(m_cNewFolder);
    addButton(m_cCut);
    addButton(m_cCopy);
    addButton(m_cPaste);
    addButton(m_cRename);
    addButton(m_cTrash);
    row->addSpacing(12);
    addButton(m_cView);
    addButton(m_cInfo);
    row->addStretch(1);

    m_compactFilter = new QLineEdit(m_compactBar);
    m_compactFilter->setPlaceholderText(tr("Filter current folder…"));
    m_compactFilter->setClearButtonEnabled(true);
    m_compactFilter->setMinimumWidth(140);
    m_compactFilter->setMaximumWidth(240);
    m_compactFilter->hide();
    row->addWidget(m_compactFilter);
    connect(m_compactFilter, &QLineEdit::textChanged, this,
            [this](const QString &text) { if (currentPage()) currentPage()->setFilterText(text); });
    auto *closeFilter = new QAction(m_compactFilter);
    closeFilter->setShortcut(QKeySequence(Qt::Key_Escape));
    closeFilter->setShortcutContext(Qt::WidgetShortcut);
    m_compactFilter->addAction(closeFilter);
    connect(closeFilter, &QAction::triggered, this, [this] {
        m_cSearch->setChecked(false);
        if (BrowserPage *page = currentPage()) page->activePane()->focusFiles();
    });
    connect(m_cSearch, &QAction::toggled, this, [this](bool on) {
        m_compactFilter->setVisible(on);
        if (on) {
            m_compactFilter->setFocus(Qt::OtherFocusReason);
        } else {
            m_compactFilter->clear();
        }
    });
    addButton(m_cSearch);
    addButton(m_cSidebar);

    // ☰: the classic menu bar menus. The QMenu's menuAction is attached to
    // the window so shortcuts of hidden-menu-bar actions keep working.
    m_compactMenu = new QMenu(this);
    m_compactMenu->menuAction()->setText(tr("Menu"));
    addAction(m_compactMenu->menuAction());
    auto *menuButton = new QToolButton(m_compactBar);
    menuButton->setIcon(lineIcon(QStringLiteral("menu"), QStringLiteral("open-menu")));
    menuButton->setToolTip(tr("Menu"));
    menuButton->setAutoRaise(true);
    menuButton->setIconSize(QSize(18, 18));
    menuButton->setFocusPolicy(Qt::NoFocus);
    row->addWidget(menuButton);
    auto popupMenu = [this, menuButton] {
        if (m_compact) {
            m_compactMenu->popup(menuButton->mapToGlobal(QPoint(menuButton->width() - m_compactMenu->sizeHint().width(),
                                                                 menuButton->height())));
        } else if (!menuBar()->actions().isEmpty()) {
            menuBar()->setActiveAction(menuBar()->actions().constFirst());
        }
    };
    connect(menuButton, &QToolButton::clicked, this, popupMenu);
    auto *menuKey = new QAction(this);
    menuKey->setShortcut(QKeySequence(Qt::Key_F10));
    addAction(menuKey);
    connect(menuKey, &QAction::triggered, this, popupMenu);

    m_compactBarLine = new RoxCompact::HairLine(Qt::Horizontal, m_content);

    // ---- footer: path (Home › …) on the left, item count / messages right.
    m_compactFooterLine = new RoxCompact::HairLine(Qt::Horizontal, m_content);
    m_compactFooter = new QWidget(m_content);
    m_compactFooter->setObjectName(QStringLiteral("roxCompactFooter"));
    m_compactFooter->setBackgroundRole(QPalette::Base);
    m_compactFooter->setAutoFillBackground(true);
    QFont small = m_compactFooter->font();
    if (small.pointSizeF() > 0)
        small.setPointSizeF(small.pointSizeF() * 0.92);
    m_compactFooter->setFont(small);
    auto *footer = new QHBoxLayout(m_compactFooter);
    footer->setContentsMargins(6, 1, 12, 2);
    footer->setSpacing(8);
    m_compactPath = new PathBar(m_compactFooter);
    m_compactPath->setCompact(true);
    m_compactPath->setBreadcrumbMode(true);
    m_compactPath->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_footerInfo = new QLabel(m_compactFooter);
    m_footerInfo->setForegroundRole(QPalette::PlaceholderText);
    m_footerInfo->setTextInteractionFlags(Qt::NoTextInteraction);
    footer->addWidget(m_compactPath, 1);
    footer->addWidget(m_footerInfo, 0, Qt::AlignRight | Qt::AlignVCenter);
    connect(m_compactPath, &PathBar::pathActivated, this,
            [this](const QString &path) { if (currentPage()) currentPage()->navigateActive(path); });
    m_footerTimer = new QTimer(this);
    m_footerTimer->setSingleShot(true);
    connect(m_footerTimer, &QTimer::timeout, this, [this] { m_footerInfo->setText(m_footerDefault); });
}

void MainWindow::rebuildCompactMenu()
{
    if (!m_compactMenu)
        return;
    m_compactMenu->clear();
    for (QAction *action : menuBar()->actions())
        m_compactMenu->addAction(action);
}

void MainWindow::setCompactLayout(bool compact)
{
    if (compact == m_compact && m_layoutApplied)
        return;
    m_compact = compact;
    buildPlaces();
    applyLayout();
}

void MainWindow::applyLayout()
{
    m_layoutApplied = true;
    const bool c = m_compact;
    if (m_classicHandleWidth < 0) {
        m_classicHandleWidth = m_rootSplitter->handleWidth();
        m_classicPlacesIconSize = m_places->iconSize();
        m_places->setProperty("roxClassicBg", int(m_places->backgroundRole()));
        m_places->setProperty("roxClassicViewportBg", int(m_places->viewport()->backgroundRole()));
        m_places->setProperty("roxClassicHover", m_places->viewport()->testAttribute(Qt::WA_Hover));
    }
    setUpdatesEnabled(false);
    // A slimmer sidebar in the compact layout; the classic width comes back
    // when switching back during the same session.
    const QList<int> sizes = m_rootSplitter->sizes();
    if (c && !isVisible()) {
        // Not laid out yet (window being created): sizes are relative.
        m_rootSplitter->setSizes({210, 100000, m_preview->isHidden() ? 0 : 260});
    } else if (sizes.size() >= 2 && m_places->isVisible()) {
        QList<int> next = sizes;
        if (c && sizes.at(0) > 210) {
            m_places->setProperty("roxClassicWidth", sizes.at(0));
            next[1] += sizes.at(0) - 210;
            next[0] = 210;
            m_rootSplitter->setSizes(next);
        } else if (!c && m_places->property("roxClassicWidth").isValid()) {
            const int classic = m_places->property("roxClassicWidth").toInt();
            next[1] = qMax(100, next[1] - (classic - sizes.at(0)));
            next[0] = classic;
            m_rootSplitter->setSizes(next);
        }
    }
    menuBar()->setVisible(!c);
    m_navToolbar->setVisible(!c);
    m_filterToolbar->setVisible(!c);
    statusBar()->setVisible(!c);
    m_compactBar->setVisible(c);
    m_compactBarLine->setVisible(c);
    m_compactFooter->setVisible(c);
    m_compactFooterLine->setVisible(c);
    m_tabs->setTabBarAutoHide(c);
    m_rootSplitter->setHandleWidth(c ? 1 : m_classicHandleWidth);

    m_places->setProperty("roxCompact", c);
    m_places->setIconSize(c ? QSize(18, 18) : m_classicPlacesIconSize);
    m_places->setBackgroundRole(c ? QPalette::Window
                                  : QPalette::ColorRole(m_places->property("roxClassicBg").toInt()));
    m_places->viewport()->setBackgroundRole(c ? QPalette::Window
                                  : QPalette::ColorRole(m_places->property("roxClassicViewportBg").toInt()));
    m_places->viewport()->setAttribute(Qt::WA_Hover, c || m_places->property("roxClassicHover").toBool());
    if (!c) {
        QSignalBlocker blocker(m_places);
        m_places->clearSelection();
        m_places->setCurrentItem(nullptr);
    }
    m_places->doItemsLayout();
    m_places->viewport()->update();

    // The filter field changes place; start the new layout unfiltered.
    m_filter->clear();
    m_cSearch->setChecked(false);
    m_compactFilter->clear();
    {
        QSignalBlocker blocker(m_compactToggle);
        m_compactToggle->setChecked(c);
    }
    for (int i = 0; i < m_tabs->count(); ++i)
        applyViewFrames(qobject_cast<BrowserPage *>(m_tabs->widget(i)));
    setUpdatesEnabled(true);

    if (BrowserPage *page = currentPage()) {
        m_compactPath->setPath(page->currentPath());
        updateStatusBar(page->currentPath());
    }
    updateCompactActions();
    updateWindowTitle();
    syncPlacesSelection();
}

void MainWindow::applyViewFrames(BrowserPage *page)
{
    if (!page)
        return;
    for (QAbstractScrollArea *area : page->findChildren<QAbstractScrollArea *>()) {
        if (!area->property("roxClassicFrame").isValid())
            area->setProperty("roxClassicFrame", int(area->frameShape()));
        const auto shape = m_compact ? QFrame::NoFrame
                                     : QFrame::Shape(area->property("roxClassicFrame").toInt());
        if (area->frameShape() != shape)
            area->setFrameShape(shape);
    }
}

void MainWindow::updateCompactActions()
{
    if (!m_cNewFolder)
        return;
    BrowserPage *page = currentPage();
    FilePane *pane = page ? page->activePane() : nullptr;
    const int count = pane ? pane->selectedPaths().size() : 0;
    const bool inTrash = pane && pane->isTrashDirectory();
    m_cNewFolder->setEnabled(pane && !inTrash);
    m_cCut->setEnabled(count > 0 && !inTrash);
    m_cCopy->setEnabled(count > 0);
    m_cPaste->setEnabled(pane && !inTrash);
    m_cRename->setEnabled(count == 1);
    m_cTrash->setEnabled(count > 0);
    m_cTrash->setText(inTrash ? QCoreApplication::translate("FilePane", "Delete Permanently…")
                              : QCoreApplication::translate("FilePane", "Move to Trash"));
    m_cInfo->setEnabled(pane != nullptr);
    const bool icons = pane ? pane->iconMode() : true;
    const bool listIcon = m_cView->property("roxListIcon").toBool();
    if (!m_cView->property("roxListIcon").isValid() || listIcon != icons) {
        m_cView->setIcon(RoxCompact::lineIcon(icons ? QStringLiteral("view-list") : QStringLiteral("view-grid"),
                                              icons ? QStringLiteral("view-list-details")
                                                    : QStringLiteral("view-list-icons")));
        m_cView->setProperty("roxListIcon", icons);
    }
    m_cView->setText(icons ? m_details->text() : m_icons->text());
}

void MainWindow::updateWindowTitle()
{
    const QString base = geteuid() == 0 ? tr("ROX-Filer2-QT (ROOT)") : tr("ROX-Filer2-QT");
    BrowserPage *page = currentPage();
    if (!m_compact || !page) {
        if (windowTitle() != base) setWindowTitle(base);
        return;
    }
    const QString path = QDir::cleanPath(page->currentPath());
    QString name;
    if (path == QDir::cleanPath(QDir::homePath())) {
        name = tr("Home");
    } else {
        name = QFileInfo(path).fileName();
        if (name.isEmpty()) name = path;
    }
    setWindowTitle(QStringLiteral("%1 · %2").arg(name, base));
}

void MainWindow::syncPlacesSelection()
{
    if (!m_compact || !m_places)
        return;
    BrowserPage *page = currentPage();
    const QString path = page ? QDir::cleanPath(page->currentPath()) : QString();
    QListWidgetItem *match = nullptr;
    for (int i = 0; i < m_places->count() && !path.isEmpty(); ++i) {
        QListWidgetItem *item = m_places->item(i);
        QString target = item->data(PathRole).toString();
        if (target.isEmpty())
            target = item->data(MountPointRole).toString();
        if (!target.isEmpty() && QDir::cleanPath(target) == path) {
            match = item;
            break;
        }
    }
    QSignalBlocker blocker(m_places);
    if (match) {
        m_places->setCurrentItem(match);
    } else {
        m_places->clearSelection();
        m_places->setCurrentItem(nullptr);
    }
    m_places->viewport()->update();
}

void MainWindow::showStatus(const QString &text, int timeout)
{
    statusBar()->showMessage(text, timeout);
    if (!m_footerInfo)
        return;
    m_footerInfo->setText(text);
    if (timeout > 0)
        m_footerTimer->start(timeout);
    else
        m_footerTimer->stop();
}

void MainWindow::clearStatus()
{
    statusBar()->clearMessage();
    if (!m_footerInfo)
        return;
    m_footerTimer->stop();
    m_footerInfo->setText(m_footerDefault);
}

QLineEdit *MainWindow::activeFilter() const
{
    return m_compact && m_compactFilter ? m_compactFilter : m_filter;
}

PathBar *MainWindow::activePathBar() const
{
    return m_compact && m_compactPath ? m_compactPath : m_pathBar;
}

void MainWindow::focusFilterField()
{
    if (m_compact && m_cSearch)
        m_cSearch->setChecked(true);
    QLineEdit *field = activeFilter();
    field->setFocus(Qt::ShortcutFocusReason);
    field->selectAll();
}
