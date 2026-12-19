/* Essora ROX-Filer2-Qt desktop layer, Qt6 + optional Xlib (no GTK/GIO).
 * X11 EWMH DESKTOP window + icon surface + root pixmap for pseudo-transparent
 * panels. Preferences are PRIVATE to Qt; legacy GTK3 configuration read only.
 */
#include "desktopshell.h"
#include "drivemount.h"
#include "imagemounter.h"
#include "portabledevices.h"
#include "roxopen.h"
#include "fileops.h"
#include "filemodel.h"
#include "iconprovider.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QImageReader>
#include <QAbstractButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <memory>
#include <QListWidget>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSpinBox>
#include <QGridLayout>
#include <QScrollArea>
#include <QTabWidget>
#include <QStandardPaths>
#include <QKeySequence>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

#ifdef ROX_QT_DESKTOP_X11
#  include <X11/Xlib.h>
#  include <X11/Xatom.h>
#  include <X11/Xutil.h>
#  include <cstdlib>
#  include <cstring>
#endif

namespace {
QString keyOf(const QString &uri) {
    return QString::fromLatin1(QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Sha256).toHex());
}
QString configRoot() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
        + QStringLiteral("/rox.sourceforge.net/ROX-Filer/");
}
QString desktopFolder() { return QDir::home().filePath(QStringLiteral("Desktop")); }
QIcon themed(const QString &name, QStyle::StandardPixmap fallback = QStyle::SP_FileIcon) {
    const QIcon icon = RoxIconProvider::launcherIcon(name);
    return icon.isNull() ? QApplication::style()->standardIcon(fallback) : icon;
}
QString fileUri(const QString &path) { return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded); }
constexpr int DesktopIconSizeRole = Qt::UserRole + 1;
constexpr int DesktopShowEjectRole = Qt::UserRole + 2;

QRect desktopIconRect(const QRect &row, int size)
{
    return QRect(row.center().x() - size / 2, row.y() + 8, size, size);
}

QRect desktopEjectRect(const QRect &row, int size)
{
    const QRect iconRect = desktopIconRect(row, size);
    const int ejectSize = qBound(12, size / 2, 20);
    const int x = qMin(row.right() - ejectSize - 4, iconRect.right() - ejectSize / 4);
    const int y = qBound(row.y() + 6, iconRect.center().y() - ejectSize / 2 + 1, row.bottom() - ejectSize - 18);
    return QRect(x, y, ejectSize, ejectSize);
}

void paintDesktopEject(QPainter *p, const QRect &rect)
{
    const QRectF body = QRectF(rect).adjusted(1.0, 1.0, -1.0, -1.0);
    const qreal top = body.top();
    const qreal bottom = body.bottom();
    const qreal mid = body.center().x();
    const qreal lineHeight = qMax<qreal>(2.2, body.height() * 0.14);
    const qreal lineWidth = body.width() * 0.68;
    const QRectF lineRect(mid - lineWidth / 2.0, bottom - lineHeight - 0.6, lineWidth, lineHeight);
    const qreal triBottom = lineRect.top() - 1.2;
    const qreal triTop = top + body.height() * 0.16;
    const qreal triHalf = body.width() * 0.24;

    auto paintShape = [&](const QPointF &delta, const QColor &color) {
        p->setPen(Qt::NoPen);
        p->setBrush(color);
        QPainterPath triangle;
        triangle.moveTo(mid + delta.x(), triTop + delta.y());
        triangle.lineTo(mid - triHalf + delta.x(), triBottom + delta.y());
        triangle.lineTo(mid + triHalf + delta.x(), triBottom + delta.y());
        triangle.closeSubpath();
        p->drawPath(triangle);
        p->drawRoundedRect(lineRect.translated(delta), lineHeight / 2.0, lineHeight / 2.0);
    };

    paintShape(QPointF(0.0, 1.0), QColor(0, 0, 0, 110));
    paintShape(QPointF(0.0, 0.0), Qt::white);
}

QListWidgetItem *desktopEjectItemAt(QListWidget *view, const QPoint &pos)
{
    if (!view) return nullptr;
    QListWidgetItem *item = view->itemAt(pos);
    if (!item || !item->data(DesktopShowEjectRole).toBool()) return nullptr;
    const int size = qBound(24, item->data(DesktopIconSizeRole).toInt(), 96);
    return desktopEjectRect(view->visualItemRect(item), size).contains(pos) ? item : nullptr;
}

class IconDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = option.rect;
        if (option.state & QStyle::State_Selected) {
            QColor fill = option.palette.color(QPalette::Highlight);
            fill.setAlpha(135);
            p->setPen(Qt::NoPen);
            p->setBrush(fill);
            p->drawRoundedRect(r.adjusted(3, 2, -3, -2), 9, 9);
        }
        const int size = qBound(24, index.data(DesktopIconSizeRole).toInt(), 96);
        const QRect iconRect = desktopIconRect(r, size);
        qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).paint(p, iconRect);
        if (index.data(DesktopShowEjectRole).toBool()) paintDesktopEject(p, desktopEjectRect(r, size));
        const QRect label(r.left() + 4, iconRect.bottom() + 7, r.width() - 8, 40);
        const QString text = index.data(Qt::DisplayRole).toString();
        const QFont font = index.data(RoxRecentRole).toBool()
            ? RoxItemDelegate::boldVariant(option.font) : option.font;
        const QFontMetrics metrics(font);
        const QStringList parts = text.split(QLatin1Char(' '));
        QStringList lines;
        QString line;
        for (const QString &part : parts) {
            const QString proposal = line.isEmpty() ? part : line + QLatin1Char(' ') + part;
            if (!line.isEmpty() && metrics.horizontalAdvance(proposal) > label.width()) {
                lines << line;
                line = part;
            } else line = proposal;
        }
        if (!line.isEmpty()) lines << line;
        if (lines.size() > 2) lines = {lines.first(), lines.mid(1).join(QLatin1Char(' '))};
        for (QString &s : lines) s = metrics.elidedText(s, Qt::ElideRight, label.width());
        const QString caption = lines.join(QLatin1Char('\n'));
        const int alignment = Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap;
        p->setFont(font);
        p->setPen(QColor(0, 0, 0, 220));
        p->drawText(label.translated(1, 2), alignment, caption);
        p->setPen(Qt::white);
        p->drawText(label, alignment, caption);
        p->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override {
        return QSize(qMax(100, index.data(DesktopIconSizeRole).toInt() + 52),
                     qMax(94, index.data(DesktopIconSizeRole).toInt() + 59));
    }
};

// Desktop and drive configurations are separately stored by QSettings.
// Only values without a Qt override are initially copied from the GTK file.
}

DesktopIconView::DesktopIconView(QWidget *parent) : QListWidget(parent) {
    setViewMode(QListView::IconMode);
    setMovement(QListView::Free);
    setFlow(QListView::TopToBottom);
    setResizeMode(QListView::Fixed);
    setWrapping(false);
    setAutoScroll(false);  // no edge auto-scroll while dragging icons
    setSpacing(8);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setFocusPolicy(Qt::StrongFocus);
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDropIndicatorShown(false);
    setDragDropMode(QAbstractItemView::InternalMove);
    setDefaultDropAction(Qt::MoveAction);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_TranslucentBackground);
    viewport()->setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    setStyleSheet(QStringLiteral("QListView { background: transparent; border: none; }"));
    setItemDelegate(new IconDelegate(this));
}
void DesktopIconView::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls() && event->source() != this) event->acceptProposedAction();
    else QListWidget::dragEnterEvent(event);
}
void DesktopIconView::dragMoveEvent(QDragMoveEvent *event) {
    if (event->mimeData()->hasUrls() && event->source() != this) event->acceptProposedAction();
    else QListWidget::dragMoveEvent(event);
}
void DesktopIconView::dropEvent(QDropEvent *event) {
    if (event->mimeData()->hasUrls() && event->source() != this) {
        if (externalDrop) externalDrop(event->mimeData()->urls(), event->proposedAction());
        event->acceptProposedAction();
    } else {
        QListWidget::dropEvent(event);
        if (positionsChanged) QTimer::singleShot(0, this, positionsChanged);
    }
}
void DesktopIconView::mousePressEvent(QMouseEvent *event) {
    if (QListWidgetItem *item = desktopEjectItemAt(this, event->pos())) {
        overlayPressedKey = item->data(Qt::UserRole).toString();
        event->accept();
        return;
    }
    overlayPressedKey.clear();
    QListWidget::mousePressEvent(event);
}

void DesktopIconView::mouseReleaseEvent(QMouseEvent *event) {
    if (!overlayPressedKey.isEmpty()) {
        QListWidgetItem *item = desktopEjectItemAt(this, event->pos());
        const QString key = item ? item->data(Qt::UserRole).toString() : QString();
        const bool matched = !key.isEmpty() && key == overlayPressedKey;
        overlayPressedKey.clear();
        if (matched) {
            if (ejectClicked) ejectClicked(item);
            event->accept();
            return;
        }
    }
    QListWidget::mouseReleaseEvent(event);
}

void DesktopIconView::mouseMoveEvent(QMouseEvent *event) {
    if (desktopEjectItemAt(this, event->pos())) viewport()->setCursor(Qt::PointingHandCursor);
    else viewport()->unsetCursor();
    QListWidget::mouseMoveEvent(event);
}

void DesktopIconView::leaveEvent(QEvent *event) {
    overlayPressedKey.clear();
    viewport()->unsetCursor();
    QListWidget::leaveEvent(event);
}

DesktopShell::DesktopShell(QWidget *parent) : QWidget(parent), settings() {
#ifdef ROX_QT_DESKTOP_X11
    supported = QGuiApplication::platformName() == QStringLiteral("xcb");
#endif
    if (!supported) return;
    setObjectName(QStringLiteral("rox-filer2-qt-desktop"));
    setWindowTitle(QStringLiteral("ROX-Filer2-Qt Desktop"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground, false);
    setAutoFillBackground(false);
    desktopDir = desktopFolder();
    gtkSettingsPath = configRoot() + QStringLiteral("desktop.conf");
    gtkPositionsPath = configRoot() + QStringLiteral("desktop-positions.conf");
    QDir().mkpath(desktopDir);
    importGtkPreferencesOnce();
    // Drive group geometry (anchor, offsets, spacing, order) written by the
    // GTK3 desktop. Runs before the V2 block below so that block can never
    // overwrite a layout the user already configured in GTK3.
    importGtkDriveLayout();
    // Without any GTK3 drive layout the Qt6 native desktop keeps its own
    // right-hand partition area; on first upgrade give it a predictable layout.
    if (!settings.value(QStringLiteral("desktop-shell/drivePlacementV2"), false).toBool()) {
        settings.setValue(QStringLiteral("desktop-shell/driveAnchor"), QStringLiteral("top-right"));
        settings.setValue(QStringLiteral("desktop-shell/driveOrientation"), QStringLiteral("vertical"));
        settings.setValue(QStringLiteral("desktop-shell/autoArrangeDrives"), true);
        settings.setValue(QStringLiteral("desktop-shell/drivePlacementV2"), true);
        settings.sync();
    }
    loadPreferences();
    icons = new DesktopIconView(this);
    icons->setMovement(snapGrid ? QListView::Snap : QListView::Free);
    // QAbstractScrollArea forwards viewport context-menu events to the scroll
    // area itself, so the policy and the signal belong to `icons` (the point
    // is already in viewport coordinates). On the viewport nothing was emitted.
    icons->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(icons, &QWidget::customContextMenuRequested, this, [this](const QPoint &p) { showContextMenu(p); });
    connect(icons, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const QString key = item->data(Qt::UserRole).toString();
        if (entries.contains(key)) openEntry(entries.value(key));
    });
    connect(icons, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!singleClick || QApplication::keyboardModifiers() != Qt::NoModifier) return;
        const QString key = item->data(Qt::UserRole).toString();
        if (entries.contains(key)) openEntry(entries.value(key));
    });
    icons->positionsChanged = [this] { savePositions(); };
    icons->externalDrop = [this](const QList<QUrl> &urls, Qt::DropAction action) { receiveDrop(urls, action); };
    icons->ejectClicked = [this](QListWidgetItem *item) {
        if (!item) return;
        const QString key = item->data(Qt::UserRole).toString();
        if (entries.contains(key)) operateDrive(entries.value(key).drive, QStringLiteral("unmount"));
    };
    auto shortcut = [this](const QKeySequence &key, std::function<void()> action) {
        auto *s = new QShortcut(key, icons);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, std::move(action));
    };
    shortcut(QKeySequence(Qt::Key_F5), [this] { refresh(true); });
    shortcut(QKeySequence::SelectAll, [this] { icons->selectAll(); });
    shortcut(QKeySequence::Copy, [this] { FileOps::setClipboard(selectedFiles(), false); });
    shortcut(QKeySequence::Cut, [this] { FileOps::setClipboard(selectedFiles(), true); });
    shortcut(QKeySequence::Paste, [this] { pasteClipboard(); });
    shortcut(QKeySequence(Qt::Key_Delete), [this] { trashSelected(); });
    watcher = new QFileSystemWatcher(this);
    watcher->addPath(desktopDir);
    if (QFileInfo::exists(gtkSettingsPath)) watcher->addPath(gtkSettingsPath);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, [this] { refresh(true); });
    poll = new QTimer(this);
    poll->setInterval(4500);
    connect(poll, &QTimer::timeout, this, [this] {
        settings.sync();
        // Hand the wallpaper and desktop back to SonicDE only when explicitly
        // selected; no auto-detection of XDG_CURRENT_DESKTOP or binaries.
        if (settings.value(QStringLiteral("desktop/sonicMode"), false).toBool()) {
            QCoreApplication::quit();
            return;
        }
        const QRect rect = QGuiApplication::primaryScreen()->virtualGeometry();
        if (rect != screenRect) { applyGeometry(); refresh(true); }
        if (settings.value(QStringLiteral("desktop-shell/externalRefresh"), false).toBool()) loadPreferences();
        refresh();
    });
    poll->start();
    // Phones, cameras and iPhones: GTK3 shows them with the removable drives.
    connect(PortableDevices::Monitor::instance(), &PortableDevices::Monitor::changed,
            this, [this] { refresh(); });
    applyGeometry();
    refresh(true);
}
DesktopShell::~DesktopShell() = default;
bool DesktopShell::isSupported() const { return supported; }

void DesktopShell::importGtkPreferencesOnce() {
    // 1.0.21: Home and Trash commands were not imported before; bring them
    // once also for desktops that already imported everything else.
    if (!settings.value(QStringLiteral("desktop-shell/importedGTKCommands"), false).toBool()) {
        const QSettings gtk(gtkSettingsPath, QSettings::IniFormat);
        const QList<QPair<QString, QString>> commands = {
            {QStringLiteral("DesktopIcons/HomeCommand"), QStringLiteral("homeCommand")},
            {QStringLiteral("DesktopIcons/TrashCommand"), QStringLiteral("trashCommand")}
        };
        for (const auto &pair : commands) {
            const QString name = QStringLiteral("desktop-shell/") + pair.second;
            if (!settings.contains(name) && gtk.contains(pair.first)) settings.setValue(name, gtk.value(pair.first));
        }
        settings.setValue(QStringLiteral("desktop-shell/importedGTKCommands"), true);
    }
    if (settings.value(QStringLiteral("desktop-shell/importedGTK"), false).toBool()) return;
    QSettings gtk(gtkSettingsPath, QSettings::IniFormat);
    const QList<QPair<QString, QString>> keys = {
        {QStringLiteral("Desktop/Wallpaper"), QStringLiteral("wallpaper")},
        {QStringLiteral("Desktop/WallpaperMode"), QStringLiteral("wallpaperMode")},
        {QStringLiteral("Desktop/ShowVolumes"), QStringLiteral("showDrives")},
        {QStringLiteral("DesktopIcons/IconSize"), QStringLiteral("iconSize")},
        {QStringLiteral("DesktopIcons/SingleClick"), QStringLiteral("singleClick")},
        {QStringLiteral("DesktopIcons/SnapToGrid"), QStringLiteral("snapGrid")},
        {QStringLiteral("DesktopIcons/ShowHome"), QStringLiteral("showHome")},
        {QStringLiteral("DesktopIcons/ShowBrowser"), QStringLiteral("showBrowser")},
        {QStringLiteral("DesktopIcons/ShowConsole"), QStringLiteral("showConsole")},
        {QStringLiteral("DesktopIcons/ShowTrash"), QStringLiteral("showTrash")},
        {QStringLiteral("DesktopIcons/HomeIcon"), QStringLiteral("homeIcon")},
        {QStringLiteral("DesktopIcons/BrowserIcon"), QStringLiteral("browserIcon")},
        {QStringLiteral("DesktopIcons/ConsoleIcon"), QStringLiteral("consoleIcon")},
        {QStringLiteral("DesktopIcons/TrashIcon"), QStringLiteral("trashIcon")},
        {QStringLiteral("DesktopIcons/HomeCommand"), QStringLiteral("homeCommand")},
        {QStringLiteral("DesktopIcons/BrowserCommand"), QStringLiteral("browserCommand")},
        {QStringLiteral("DesktopIcons/ConsoleCommand"), QStringLiteral("consoleCommand")},
        {QStringLiteral("DesktopIcons/TrashCommand"), QStringLiteral("trashCommand")},
        {QStringLiteral("DesktopDrives/ShowRemovable"), QStringLiteral("showRemovable")},
        {QStringLiteral("DesktopDrives/ShowInternal"), QStringLiteral("showInternal")},
        {QStringLiteral("DesktopDrives/IconSize"), QStringLiteral("driveIconSize")},
        {QStringLiteral("DesktopDrives/Position"), QStringLiteral("driveAnchor")},
        {QStringLiteral("DesktopDrives/Orientation"), QStringLiteral("driveOrientation")}
    };
    for (const auto &pair : keys) {
        const QString name = QStringLiteral("desktop-shell/") + pair.second;
        if (!settings.contains(name) && gtk.contains(pair.first)) settings.setValue(name, gtk.value(pair.first));
    }
    settings.setValue(QStringLiteral("desktop-shell/importedGTK"), true);
    settings.sync();
}
// Reads the drive layout exactly the way the GTK3 desktop does: the
// [DesktopDrives] keys win, the EssoraWM-compatible [Main] keys are the
// fallback. GTK3 files are only read, never written.
void DesktopShell::importGtkDriveLayout() {
    if (settings.value(QStringLiteral("desktop-shell/gtkDriveLayoutV3"), false).toBool()) return;
    if (!QFileInfo::exists(gtkSettingsPath)) return;
    const QSettings gtk(gtkSettingsPath, QSettings::IniFormat);
    const auto pick = [&gtk](const QString &key, const QString &compat) -> QVariant {
        const QString primary = QStringLiteral("DesktopDrives/") + key;
        if (gtk.contains(primary)) return gtk.value(primary);
        if (!compat.isEmpty() && gtk.contains(QStringLiteral("Main/") + compat))
            return gtk.value(QStringLiteral("Main/") + compat);
        return QVariant();
    };
    const QVariant xpos = pick(QStringLiteral("XPos"), QStringLiteral("XPos"));
    const QVariant ypos = pick(QStringLiteral("YPos"), QStringLiteral("YPos"));
    const QVariant spacingX = pick(QStringLiteral("SpacingX"), QStringLiteral("SpacingX"));
    const QVariant spacingY = pick(QStringLiteral("SpacingY"), QStringLiteral("SpacingY"));
    const QVariant offsetX = pick(QStringLiteral("XOffset"), QStringLiteral("XOffset"));
    const QVariant offsetY = pick(QStringLiteral("YOffset"), QStringLiteral("YOffset"));
    const QVariant reverse = pick(QStringLiteral("ReversePack"), QStringLiteral("ReversePack"));
    const QVariant iconSizeValue = pick(QStringLiteral("IconSize"), QStringLiteral("desktop_drive_icon_size"));
    const QVariant orientation = gtk.contains(QStringLiteral("DesktopDrives/Orientation"))
        ? gtk.value(QStringLiteral("DesktopDrives/Orientation"))
        : (gtk.contains(QStringLiteral("Main/Vertical"))
               ? QVariant(gtk.value(QStringLiteral("Main/Vertical")).toBool()
                              ? QStringLiteral("vertical") : QStringLiteral("horizontal"))
               : QVariant());
    const QVariant position = gtk.value(QStringLiteral("DesktopDrives/Position"));
    const bool found = xpos.isValid() || ypos.isValid() || spacingX.isValid() || spacingY.isValid() ||
                       offsetX.isValid() || offsetY.isValid() || reverse.isValid() ||
                       orientation.isValid() || position.isValid();
    if (!found) return;  // nothing configured in GTK3: keep the Qt defaults

    // Same defaults as the GTK3 code when a key is absent.
    double x = xpos.isValid() ? xpos.toDouble() : -1.0;
    double y = ypos.isValid() ? ypos.toDouble() : -1.0;
    if (x < 0.0 || y < 0.0) {
        const QString name = position.toString();
        x = name.endsWith(QStringLiteral("right")) ? 1.0 : 0.0;
        y = name.startsWith(QStringLiteral("top")) ? 0.0 : 1.0;
    }
    x = qBound(0.0, x, 1.0);
    y = qBound(0.0, y, 1.0);
    const QString prefix = QStringLiteral("desktop-shell/");
    settings.setValue(prefix + QStringLiteral("driveXPos"), x);
    settings.setValue(prefix + QStringLiteral("driveYPos"), y);
    settings.setValue(prefix + QStringLiteral("driveAnchor"),
                      QString(y >= 0.5 ? QStringLiteral("bottom-") : QStringLiteral("top-")) +
                      (x >= 0.5 ? QStringLiteral("right") : QStringLiteral("left")));
    settings.setValue(prefix + QStringLiteral("driveOrientation"),
                      orientation.isValid() && orientation.toString() == QStringLiteral("vertical")
                          ? QStringLiteral("vertical") : QStringLiteral("horizontal"));
    settings.setValue(prefix + QStringLiteral("driveSpacingX"),
                      qBound(48, spacingX.isValid() ? spacingX.toInt() : 87, 320));
    settings.setValue(prefix + QStringLiteral("driveSpacingY"),
                      qBound(48, spacingY.isValid() ? spacingY.toInt() : 87, 320));
    settings.setValue(prefix + QStringLiteral("driveXOffset"),
                      qBound(-500, offsetX.isValid() ? offsetX.toInt() : 20, 500));
    settings.setValue(prefix + QStringLiteral("driveYOffset"),
                      qBound(-500, offsetY.isValid() ? offsetY.toInt() : -40, 500));
    settings.setValue(prefix + QStringLiteral("driveReversePack"),
                      reverse.isValid() ? reverse.toBool() : true);
    settings.setValue(prefix + QStringLiteral("driveIconSize"),
                      qBound(16, iconSizeValue.isValid() ? iconSizeValue.toInt() : 32, 128));
    settings.setValue(prefix + QStringLiteral("driveGroupLayout"), true);
    settings.setValue(prefix + QStringLiteral("drivePlacementV2"), true);
    settings.setValue(prefix + QStringLiteral("gtkDriveLayoutV3"), true);
    settings.sync();
}
void DesktopShell::loadPreferences() {
    wallpaperPath = settings.value(QStringLiteral("desktop-shell/wallpaper")).toString();
    wallpaperMode = settings.value(QStringLiteral("desktop-shell/wallpaperMode"), QStringLiteral("fill")).toString();
    showDrives = settings.value(QStringLiteral("desktop-shell/showDrives"), true).toBool();
    iconSize = qBound(24, settings.value(QStringLiteral("desktop-shell/iconSize"), 48).toInt(), 96);
    snapGrid = settings.value(QStringLiteral("desktop-shell/snapGrid"), true).toBool();
    singleClick = settings.value(QStringLiteral("desktop-shell/singleClick"), false).toBool();
    if (icons) {
        // setMovement() makes QListView forget every icon position, so only
        // call it when the mode really changes (not on each wallpaper change)
        // and rebuild the layout right after.
        const QListView::Movement wanted = snapGrid ? QListView::Snap : QListView::Free;
        if (icons->movement() != wanted) {
            icons->setMovement(wanted);
            fingerprint.clear();
            QTimer::singleShot(0, this, [this] { refresh(true); });
        }
    }
    reloadWallpaper();
}
void DesktopShell::reloadWallpaper() {
    wallpaper = QPixmap(wallpaperPath);
    wallpaperCache = QImage();
    update();
    if (isVisible()) publishRootWallpaper();
}
QImage DesktopShell::renderedWallpaper(const QSize &size) const {
    if (!size.isValid()) return {};
    if (wallpaperCache.size() == size) return wallpaperCache;
    QImage out(size, QImage::Format_RGB32);
    out.fill(settings.value(QStringLiteral("desktop-shell/background"), QColor(QStringLiteral("#203044"))).value<QColor>());
    if (wallpaper.isNull()) { wallpaperCache = out; return out; }
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRect area(QPoint(0, 0), size);
    if (wallpaperMode == QStringLiteral("tile")) {
        p.drawTiledPixmap(area, wallpaper);
    } else if (wallpaperMode == QStringLiteral("center")) {
        p.drawPixmap((size.width() - wallpaper.width()) / 2,
                     (size.height() - wallpaper.height()) / 2, wallpaper);
    } else if (wallpaperMode == QStringLiteral("stretch")) {
        p.drawPixmap(area, wallpaper);
    } else {
        const Qt::AspectRatioMode ratio = wallpaperMode == QStringLiteral("fit")
            ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding;
        const QSize target = wallpaper.size().scaled(size, ratio);
        p.drawPixmap((size.width() - target.width()) / 2,
                     (size.height() - target.height()) / 2,
                     wallpaper.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    }
    wallpaperCache = out;
    return out;
}
void DesktopShell::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.drawImage(rect(), renderedWallpaper(size()));
}
void DesktopShell::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (icons) icons->setGeometry(rect());
    QTimer::singleShot(200, this, [this] { publishRootWallpaper(); });
}
void DesktopShell::closeEvent(QCloseEvent *event) {
    if (icons) savePositions();
    QWidget::closeEvent(event);
}
void DesktopShell::applyGeometry() {
    if (!supported || !QGuiApplication::primaryScreen()) return;
    screenRect = QGuiApplication::primaryScreen()->virtualGeometry();
    setGeometry(screenRect);
    if (icons) icons->setGeometry(rect());
    // Create the native window, set EWMH type BEFORE mapping.
    (void)winId();
#ifdef ROX_QT_DESKTOP_X11
    Display *dpy = XOpenDisplay(nullptr);
    if (dpy) {
        const Window win = static_cast<Window>(winId());
        Atom kind = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
        Atom desktop = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
        XChangeProperty(dpy, win, kind, XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(&desktop), 1);
        XFlush(dpy);
        XCloseDisplay(dpy);
    }
#endif
    show();
#ifdef ROX_QT_DESKTOP_X11
    Display *lowerDisplay = XOpenDisplay(nullptr);
    if (lowerDisplay) {
        XLowerWindow(lowerDisplay, static_cast<Window>(winId()));
        XFlush(lowerDisplay);
        XCloseDisplay(lowerDisplay);
    }
#endif
    publishRootWallpaper();
}
void DesktopShell::publishRootWallpaper() {
#ifdef ROX_QT_DESKTOP_X11
    if (!supported || !isVisible() || screenRect.isEmpty()) return;
    // Keep the root pixmap on X server even after ROX exits. Pseudo-transparent
    // panels (tint2, wbar, etc) read _XROOTPMAP_ID / ESETROOT_PMAP_ID.
    const QImage source = renderedWallpaper(screenRect.size());
    Display *display = XOpenDisplay(nullptr);
    if (!display) return;
    const Window root = DefaultRootWindow(display);
    const int screen = DefaultScreen(display);
    const unsigned int width = static_cast<unsigned int>(source.width());
    const unsigned int height = static_cast<unsigned int>(source.height());
    const Pixmap pix = XCreatePixmap(display, root, width, height,
                                     static_cast<unsigned int>(DefaultDepth(display, screen)));
    if (pix == None) { XCloseDisplay(display); return; }
    XImage *image = XCreateImage(display, DefaultVisual(display, screen),
                                 static_cast<unsigned int>(DefaultDepth(display, screen)),
                                 ZPixmap, 0, nullptr, width, height, 32, 0);
    if (!image) { XFreePixmap(display, pix); XCloseDisplay(display); return; }
    image->data = static_cast<char *>(calloc(1, static_cast<size_t>(image->bytes_per_line) * height));
    if (!image->data) { XDestroyImage(image); XFreePixmap(display, pix); XCloseDisplay(display); return; }
    for (unsigned int y = 0; y < height; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(source.constScanLine(static_cast<int>(y)));
        for (unsigned int x = 0; x < width; ++x) {
            const QRgb rgb = row[x];
            const auto channel = [&](unsigned long mask, int component) -> unsigned long {
                if (!mask) return 0;
                unsigned long m = mask;
                int shift = 0;
                while ((m & 1UL) == 0) { m >>= 1; ++shift; }
                return ((static_cast<unsigned long>(component) * m + 127UL) / 255UL) << shift;
            };
            const unsigned long pixel = channel(image->red_mask, qRed(rgb)) |
                                        channel(image->green_mask, qGreen(rgb)) |
                                        channel(image->blue_mask, qBlue(rgb));
            XPutPixel(image, static_cast<int>(x), static_cast<int>(y), pixel);
        }
    }
    const GC gc = XCreateGC(display, root, 0, nullptr);
    XPutImage(display, pix, gc, image, 0, 0, 0, 0, width, height);
    XFreeGC(display, gc);
    XDestroyImage(image);
    const Atom rootPixmap = XInternAtom(display, "_XROOTPMAP_ID", False);
    const Atom esetroot = XInternAtom(display, "ESETROOT_PMAP_ID", False);
    XChangeProperty(display, root, rootPixmap, XA_PIXMAP, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&pix), 1);
    XChangeProperty(display, root, esetroot, XA_PIXMAP, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&pix), 1);
    // Reclaim only a PREVIOUS ROX-owned retained pixmap. Never kill an
    // external wallpaper client (feh, nitrogen, xwallpaper, GTK3 ROX).
    const Atom roxOwned = XInternAtom(display, "_ROX_QT_OWNED_ROOT_PIXMAP", False);
    Atom actual = None;
    int format = 0;
    unsigned long n = 0, remaining = 0;
    unsigned char *previous = nullptr;
    Pixmap previousPix = None;
    if (XGetWindowProperty(display, root, roxOwned, 0, 1, False, XA_PIXMAP,
                           &actual, &format, &n, &remaining, &previous) == Success &&
        actual == XA_PIXMAP && format == 32 && n == 1 && previous)
        previousPix = *reinterpret_cast<unsigned long *>(previous);
    if (previous) XFree(previous);
    XChangeProperty(display, root, roxOwned, XA_PIXMAP, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&pix), 1);
    XSetWindowBackgroundPixmap(display, root, pix);
    XClearWindow(display, root);
    XFlush(display);
    if (previousPix != None && previousPix != pix) {
        // XKillClient destroys the original RetainPermanent client's pixmaps;
        // this ID is exclusively ours thanks to the ROX-specific property.
        XKillClient(display, previousPix);
    }
    XSetCloseDownMode(display, RetainPermanent);
    XFlush(display);
    XCloseDisplay(display);
#endif
}

QList<DesktopShell::Drive> DesktopShell::enumerateDrives() const {
    QList<Drive> result;
    const QString command = QStandardPaths::findExecutable(QStringLiteral("lsblk"));
    if (!command.isEmpty()) {
        QProcess process;
        process.start(command, {QStringLiteral("-J"), QStringLiteral("-o"),
                                QStringLiteral("PATH,LABEL,TYPE,FSTYPE,MOUNTPOINT,RM,HOTPLUG")});
        if (process.waitForFinished(1400) && process.exitStatus() == QProcess::NormalExit &&
            process.exitCode() == 0) {
            const QJsonDocument json = QJsonDocument::fromJson(process.readAllStandardOutput());
            std::function<void(const QJsonArray &, bool)> visit = [&](const QJsonArray &devices, bool parentRemovable) {
                for (const QJsonValue &value : devices) {
                    const QJsonObject object = value.toObject();
                    const QString type = object.value(QStringLiteral("type")).toString();
                    const QString fs = object.value(QStringLiteral("fstype")).toString();
                    const QString path = object.value(QStringLiteral("path")).toString();
                    const bool removable = parentRemovable || object.value(QStringLiteral("rm")).toVariant().toBool()
                        || object.value(QStringLiteral("hotplug")).toVariant().toBool();
                    if ((type == QStringLiteral("part") || type == QStringLiteral("disk") ||
                         type == QStringLiteral("crypt") || type == QStringLiteral("lvm")) &&
                        path.startsWith(QStringLiteral("/dev/")) && !fs.isEmpty() &&
                        !path.startsWith(QStringLiteral("/dev/loop")) &&
                        fs != QStringLiteral("swap") && fs != QStringLiteral("crypto_LUKS")) {
                        Drive d;
                        d.path = path;
                        d.mount = object.value(QStringLiteral("mountpoint")).toString();
                        d.label = object.value(QStringLiteral("label")).toString();
                        if (d.label.isEmpty()) d.label = QFileInfo(path).fileName();
                        d.removable = removable;
                        if (d.mount != QStringLiteral("/") && d.mount != QStringLiteral("/boot") &&
                            d.mount != QStringLiteral("/boot/efi") &&
                            settings.value(QStringLiteral("desktop-shell/") +
                                           (removable ? QStringLiteral("showRemovable") : QStringLiteral("showInternal")),
                                           true).toBool()) result.append(d);
                    }
                    visit(object.value(QStringLiteral("children")).toArray(), removable);
                }
            };
            visit(json.object().value(QStringLiteral("blockdevices")).toArray(), false);
        } else {
            process.kill();
            process.waitForFinished(100);
        }
    }
    // Only ROX-managed images: NEVER present kernel/Puppy live loop layers.
    for (const ImageMounter::Managed &image : ImageMounter::managedMounts()) {
        Drive d;
        d.path = image.blockdev;
        d.imagePath = image.image;
        d.mount = image.mountpoint;
        d.label = QFileInfo(image.image).fileName();
        d.image = true;
        result.append(d);
    }
    std::sort(result.begin(), result.end(), [](const Drive &a, const Drive &b) {
        return QString::localeAwareCompare(a.label, b.label) < 0;
    });
    // Portable devices (MTP/PTP/iOS) follow the partitions; like GTK3 they
    // count as removable drives.  The shared monitor's snapshot never blocks.
    if (settings.value(QStringLiteral("desktop-shell/showRemovable"), true).toBool()) {
        for (const PortableDevices::Device &p : PortableDevices::Monitor::instance()->devices()) {
            Drive d;
            d.path = p.key();
            d.portableKey = p.key();
            d.label = p.label.isEmpty() ? p.id : p.label;
            d.mount = p.mountPoint;
            d.removable = true;
            d.portable = true;
            d.iconNames = p.iconNames();
            d.detail = d.label + QLatin1Char('\n') + p.transportName() +
                       (p.isMounted() ? QLatin1Char('\n') + p.mountPoint : QString());
            result.append(d);
        }
    }
    return result;
}

namespace {
struct BuiltinLook {
    QStringList names;
    QStyle::StandardPixmap fallback;
};
// Same fallback chains as the GTK3 desktop (g_themed_icon_append_name).
BuiltinLook builtinLook(const QString &special)
{
    if (special == QStringLiteral("home"))
        return {{QStringLiteral("user-home"), QStringLiteral("folder-home"), QStringLiteral("inode-directory"),
                 QStringLiteral("folder")}, QStyle::SP_DirHomeIcon};
    if (special == QStringLiteral("browser"))
        return {{QStringLiteral("web-browser"), QStringLiteral("internet-web-browser"),
                 QStringLiteral("applications-internet")}, QStyle::SP_FileIcon};
    if (special == QStringLiteral("console"))
        return {{QStringLiteral("utilities-terminal"), QStringLiteral("terminal"), QStringLiteral("xterm")},
                QStyle::SP_FileIcon};
    return {{QStringLiteral("user-trash"), QStringLiteral("trash-empty"), QStringLiteral("user-trash-full")},
            QStyle::SP_TrashIcon};
}
} // namespace

QIcon DesktopShell::builtinPicture(const QString &special, const QString &custom)
{
    const BuiltinLook look = builtinLook(special);
    // A custom icon is an absolute file or a theme name, like in GTK3. A
    // custom file that was removed falls back to the theme default.
    if (!custom.isEmpty() && (!QDir::isAbsolutePath(custom) || QFileInfo::exists(custom))) {
        const QIcon icon = themed(custom, look.fallback);
        if (!icon.isNull()) return icon;
    }
    // If the theme has none of the names, use Qt's built-in icon for that
    // role instead of a blank document.
    for (const QString &name : look.names) {
        if (QIcon::hasThemeIcon(name)) return QIcon::fromTheme(name);
    }
    return QApplication::style()->standardIcon(look.fallback);
}

void DesktopShell::enumerate(QList<Entry> *result) const {
    const auto addBuiltin = [&](const QString &enabled, const QString &key,
                                const QString &label, const QString &uri) {
        if (!settings.value(QStringLiteral("desktop-shell/show") + enabled, true).toBool()) return;
        Entry e;
        e.key = uri;
        e.title = label;
        e.special = key;
        const QString custom = settings.value(QStringLiteral("desktop-shell/") + key + QStringLiteral("Icon")).toString();
        e.icon = custom.isEmpty() ? builtinLook(key).names.first() : custom;
        e.picture = builtinPicture(key, custom);
        result->append(e);
    };
    addBuiltin(QStringLiteral("Home"), QStringLiteral("home"), tr("Home"), fileUri(QDir::homePath()));
    addBuiltin(QStringLiteral("Browser"), QStringLiteral("browser"), tr("Browser"),
               QStringLiteral("rox-special://browser"));
    addBuiltin(QStringLiteral("Console"), QStringLiteral("console"), tr("Terminal"),
               QStringLiteral("rox-special://console"));
    addBuiltin(QStringLiteral("Trash"), QStringLiteral("trash"), tr("Trash"), QStringLiteral("trash:///"));

    QFileIconProvider iconProvider;
    QDir folder(desktopDir);
    for (const QFileInfo &info : folder.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot |
                                                       QDir::Hidden | QDir::System,
                                                     QDir::Name | QDir::IgnoreCase)) {
        Entry e;
        e.path = info.absoluteFilePath();
        e.key = fileUri(e.path);
        e.title = info.fileName();
        e.picture = iconProvider.icon(info);
        if (e.path.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
            QSettings launcher(e.path, QSettings::IniFormat);
            const QString title = launcher.value(QStringLiteral("Desktop Entry/Name")).toString();
            const QString icon = launcher.value(QStringLiteral("Desktop Entry/Icon")).toString();
            if (!title.isEmpty()) e.title = title;
            if (!icon.isEmpty()) e.picture = themed(icon);
        }
        const QString customIcon = settings.value(QStringLiteral("desktop-shell/iconOverrides/") +
                                                  keyOf(e.key)).toString();
        if (!customIcon.isEmpty()) e.picture = themed(customIcon);
        result->append(e);
    }

    if (showDrives) {
        for (const Drive &d : enumerateDrives()) {
            Entry e;
            e.key = QStringLiteral("rox-drive://") + (d.image ? d.imagePath : d.path);
            e.title = d.label;
            e.special = QStringLiteral("drive");
            e.drive = d;
            e.picture = themed(d.image ? QStringLiteral("media-optical") :
                 (d.removable ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk")),
                 QStyle::SP_DriveHDIcon);
            if (d.portable) {
                for (const QString &name : d.iconNames) {
                    if (QIcon::hasThemeIcon(name)) { e.picture = QIcon::fromTheme(name); break; }
                }
            }
            result->append(e);
        }
    }
}

QPoint DesktopShell::getPosition(const QString &key, const QSize &tile) const {
    const QString hash = keyOf(key);
    const QString config = QStringLiteral("desktop-shell/positions/") + hash;
    const QVariant savedX = settings.value(config + QStringLiteral("/x"));
    const QVariant savedY = settings.value(config + QStringLiteral("/y"));
    if (savedX.isValid() && savedY.isValid())
        return QPoint(qBound(0, savedX.toInt(), qMax(0, width() - tile.width())),
                      qBound(0, savedY.toInt(), qMax(0, height() - tile.height())));
    // GTK3 desktop-positions.conf uses SHA256(uri), same URI for native files
    // and special builtins. Reading is safe: this code NEVER writes GTK files.
    QSettings gtk(gtkPositionsPath, QSettings::IniFormat);
    const QString oldKey = QStringLiteral("DesktopIcon-") + hash;
    if (gtk.contains(oldKey + QStringLiteral("/X")) && gtk.contains(oldKey + QStringLiteral("/Y"))) {
        return QPoint(qBound(0, gtk.value(oldKey + QStringLiteral("/X")).toInt(), qMax(0, width() - tile.width())),
                      qBound(0, gtk.value(oldKey + QStringLiteral("/Y")).toInt(), qMax(0, height() - tile.height())));
    }
    return QPoint(-1, -1);
}

void DesktopShell::refresh(bool force) {
    if (!icons) return;
    QList<Entry> items;
    enumerate(&items);
    QStringList markers;
    QHash<QString, bool> recent;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const int minutes = RoxRecent::minutes(settings);
    markers.reserve(items.size());
    for (const Entry &e : items) {
        const QFileInfo info(e.path);
        recent.insert(e.key, RoxRecent::fileIsRecent(e.path, nowMs, minutes));
        markers << e.key + QLatin1Char('|') + e.title + QLatin1Char('|') + e.drive.mount +
                   QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
    }
    const QString now = markers.join(QLatin1Char('\n'));
    if (!force && fingerprint == now) {
        // Expiry or metadata-only changes should not rebuild desktop icons or
        // disturb their positions/selection.
        for (int i = 0; i < icons->count(); ++i) {
            auto *item = icons->item(i);
            const bool bold = recent.value(item->data(Qt::UserRole).toString());
            if (item->data(RoxRecentRole).toBool() != bold)
                item->setData(RoxRecentRole, bold);
        }
        return;
    }
    fingerprint = now;
    const QList<QListWidgetItem *> selected = icons->selectedItems();
    QSet<QString> previouslySelected;
    for (const auto *item : selected) previouslySelected.insert(item->data(Qt::UserRole).toString());
    icons->clear();
    entries.clear();
    const int tileWidth = qMax(100, iconSize + 52);
    const int tileHeight = qMax(94, iconSize + 59);
    const QSize tile(tileWidth, tileHeight);
    const int stepX = tileWidth + 10;
    const int stepY = tileHeight + 10;
    // Use X11's available desktop rectangle, not the entire screen. This
    // respects a correctly registered Fluxbox panel/dock and keeps drive
    // labels from disappearing under the bottom panel.
    QRect usable = rect();
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect freeArea = screen->availableGeometry().translated(-geometry().topLeft());
        const QRect clipped = rect().intersected(freeArea);
        if (clipped.isValid() && clipped.width() >= tileWidth && clipped.height() >= tileHeight)
            usable = clipped;
    }
    const QRect workArea = usable;  // like GTK3: the full work area, no inset
    usable.adjust(14, 14, -14, -14);
    if (usable.width() < tileWidth || usable.height() < tileHeight) usable = rect();
    const int left = usable.left();
    const int top = usable.top();
    const int right = qMax(left, usable.right() - tileWidth + 1);
    const int bottom = qMax(top, usable.bottom() - tileHeight + 1);
    const int columns = qMax(1, (right - left) / stepX + 1);
    const int rows = qMax(1, (bottom - top) / stepY + 1);
    const int maxSlots = columns * rows;
    const bool autoDrives = settings.value(QStringLiteral("desktop-shell/autoArrangeDrives"), true).toBool();
    const QString driveAnchor = settings.value(QStringLiteral("desktop-shell/driveAnchor"),
                                               QStringLiteral("top-right")).toString();
    const bool drivesFromRight = driveAnchor.endsWith(QStringLiteral("right"));
    const bool drivesFromBottom = driveAnchor.startsWith(QStringLiteral("bottom"));
    const bool driveHorizontal = settings.value(QStringLiteral("desktop-shell/driveOrientation"),
                                                QStringLiteral("vertical")).toString() == QStringLiteral("horizontal");
    const int driveLine = driveHorizontal ? columns : rows;
    QList<QRect> occupied;
    int normalIndex = 0;
    int nextDriveSlot = 0;
    // GTK3-compatible drive group: one block anchored with XPos/YPos plus
    // XOffset/YOffset, every drive in its own SpacingX x SpacingY cell.
    const bool groupLayout = settings.value(QStringLiteral("desktop-shell/driveGroupLayout"), false).toBool();
    const int cellX = qBound(48, settings.value(QStringLiteral("desktop-shell/driveSpacingX"), 87).toInt(), 320);
    const int cellY = qBound(48, settings.value(QStringLiteral("desktop-shell/driveSpacingY"), 87).toInt(), 320);
    const int driveIcon = qBound(16, settings.value(QStringLiteral("desktop-shell/driveIconSize"), 32).toInt(), 96);
    QHash<QString, QPoint> groupPositions;
    QList<QPair<QListWidgetItem *, QPoint>> pending;
    if (groupLayout) {
        QStringList driveKeys;
        for (const Entry &e : items)
            if (e.special == QStringLiteral("drive")) driveKeys << e.key;
        const int count = driveKeys.size();
        if (count > 0) {
            const bool horizontal = settings.value(QStringLiteral("desktop-shell/driveOrientation"),
                                                   QStringLiteral("horizontal")).toString() == QStringLiteral("horizontal");
            const double xPos = qBound(0.0, settings.value(QStringLiteral("desktop-shell/driveXPos"),
                                                          drivesFromRight ? 1.0 : 0.0).toDouble(), 1.0);
            const double yPos = qBound(0.0, settings.value(QStringLiteral("desktop-shell/driveYPos"),
                                                          drivesFromBottom ? 1.0 : 0.0).toDouble(), 1.0);
            const int xOffset = settings.value(QStringLiteral("desktop-shell/driveXOffset"), 20).toInt();
            const int yOffset = settings.value(QStringLiteral("desktop-shell/driveYOffset"), -40).toInt();
            const bool reversePack = settings.value(QStringLiteral("desktop-shell/driveReversePack"), true).toBool();
            const int groupW = horizontal ? count * cellX : cellX;
            const int groupH = horizontal ? cellY : count * cellY;
            const int anchorX = workArea.left() + int(xPos * workArea.width()) + xOffset;
            const int anchorY = workArea.top() + int(yPos * workArea.height()) + yOffset;
            int gx = xPos > 0.5 ? anchorX - groupW : anchorX;
            int gy = yPos > 0.5 ? anchorY - groupH : anchorY;
            gx = qBound(workArea.left(), gx, qMax(workArea.left(), workArea.left() + workArea.width() - groupW));
            gy = qBound(workArea.top(), gy, qMax(workArea.top(), workArea.top() + workArea.height() - groupH));
            // Same packing order as GTK3: horizontal follows the anchored
            // side, vertical follows ReversePack.
            const bool reversed = horizontal ? xPos > 0.5 : reversePack;
            for (int n = 0; n < count; ++n) {
                const int slot = reversed ? count - 1 - n : n;
                groupPositions.insert(driveKeys.at(n), horizontal ? QPoint(gx + slot * cellX, gy)
                                                                 : QPoint(gx, gy + slot * cellY));
            }
            occupied.append(QRect(gx, gy, groupW, groupH));
        }
    }
    auto overlaps = [&](const QPoint &pos) {
        const QRect r(pos, tile);
        for (const QRect &used : occupied) {
            if (used.intersects(r.adjusted(-4, -4, 4, 4))) return true;
        }
        return false;
    };
    auto available = [&](const QPoint &pos) {
        return pos.x() >= left && pos.x() <= right &&
               pos.y() >= top && pos.y() <= bottom && !overlaps(pos);
    };
    for (const Entry &e : items) {
        const bool drive = e.special == QStringLiteral("drive");
        auto *item = new QListWidgetItem(e.picture, e.title, icons);
        item->setData(Qt::UserRole, e.key);
        item->setData(RoxRecentRole, recent.value(e.key));
        item->setData(DesktopIconSizeRole, iconSize);
        item->setData(DesktopShowEjectRole, drive && !e.drive.mount.isEmpty());
        item->setToolTip(e.path.isEmpty() ? (drive
            ? (e.drive.detail.isEmpty() ? e.drive.path : e.drive.detail) : e.title) : e.path);
        item->setSizeHint(tile);
        item->setFlags(item->flags() | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
        if (previouslySelected.contains(e.key)) item->setSelected(true);
        entries.insert(e.key, e);
        QPoint position(-1, -1);
        if (drive && groupLayout && groupPositions.contains(e.key)) {
            item->setSizeHint(QSize(cellX, cellY));
            item->setData(DesktopIconSizeRole, driveIcon);
            pending.append({item, groupPositions.value(e.key)});
            continue;  // the whole group is already reserved in `occupied`
        }
        if (drive && autoDrives) {
            // Give partitions a separate right-hand area by default, never
            // reuse legacy GTK per-device coordinates or saved Qt coordinates.
            // Direction and anchor still follow the user's Qt preferences.
            for (; nextDriveSlot < maxSlots; ++nextDriveSlot) {
                const int along = nextDriveSlot % driveLine;
                const int across = nextDriveSlot / driveLine;
                const int cx = driveHorizontal ? along : across;
                const int cy = driveHorizontal ? across : along;
                const QPoint proposal(drivesFromRight ? right - cx * stepX : left + cx * stepX,
                                      drivesFromBottom ? bottom - cy * stepY : top + cy * stepY);
                if (available(proposal)) {
                    position = proposal;
                    ++nextDriveSlot;
                    break;
                }
            }
        } else {
            const QPoint saved = getPosition(e.key, tile);
            if (available(saved)) position = saved;
            if (!drive) ++normalIndex;
            if (position.x() < 0) {
                // Ordinary shortcuts start on the left. Move a stale saved
                // icon to the next free slot instead of overlapping a drive.
                for (int slot = 0; slot < maxSlots; ++slot) {
                    const int candidate = (normalIndex - 1 + slot) % maxSlots;
                    const QPoint proposal(left + candidate / rows * stepX,
                                          top + candidate % rows * stepY);
                    if (available(proposal)) { position = proposal; break; }
                }
            }
        }
        if (position.x() < 0) {
            // Never stack an overflowing partition over another icon.
            item->setHidden(true);
            continue;
        }
        occupied.append(QRect(position, tile));
        pending.append({item, position});
    }
    icons->layoutNow();
    for (const auto &entry : std::as_const(pending)) icons->positionIcon(entry.first, entry.second);
    icons->viewport()->update();
}

void DesktopShell::savePositions() {
    if (!icons) return;
    for (int index = 0; index < icons->count(); ++index) {
        const QListWidgetItem *item = icons->item(index);
        const QString key = item->data(Qt::UserRole).toString();
        const QRect rectangle = icons->visualItemRect(item);
        if (!rectangle.isValid()) continue;
        const QString prefix = QStringLiteral("desktop-shell/positions/") + keyOf(key);
        settings.setValue(prefix + QStringLiteral("/x"), rectangle.x());
        settings.setValue(prefix + QStringLiteral("/y"), rectangle.y());
    }
    settings.sync();
}

void DesktopShell::launch(const QString &command) {
    const QStringList argv = QProcess::splitCommand(command);
    if (argv.isEmpty() || !QProcess::startDetached(argv.first(), argv.mid(1), QDir::homePath()))
        QMessageBox::warning(this, tr("Unable to launch"), tr("Could not launch: %1").arg(command));
}
bool DesktopShell::launchFirst(const QStringList &programs, const QStringList &arguments) {
    for (const QString &program : programs) {
        if (!QStandardPaths::findExecutable(program).isEmpty() &&
            QProcess::startDetached(program, arguments, QDir::homePath()))
            return true;
    }
    return false;
}
bool DesktopShell::runTool(const QString &tool) {
    // Dialogs run from the event loop, after the requesting process got its
    // answer (they are modal and would otherwise block the reply).
    if (tool == QStringLiteral("refresh")) {
        QTimer::singleShot(0, this, [this] { reloadWallpaper(); refresh(true); });
        return true;
    }
    if (tool == QStringLiteral("wallpaper")) {
        QTimer::singleShot(0, this, [this] { wallpaperDialog(); });
        return true;
    }
    if (tool == QStringLiteral("apps")) {
        QTimer::singleShot(0, this, [this] { addLauncher(); });
        return true;
    }
    if (tool == QStringLiteral("preferences") || tool == QStringLiteral("drive-icon-layout")) {
        QTimer::singleShot(0, this, [this] { settingsDialog(); });
        return true;
    }
    return false;
}
void DesktopShell::openFolder(const QString &folder) {
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {folder}))
        QMessageBox::warning(this, tr("Unable to open"), tr("Could not open: %1").arg(folder));
}
void DesktopShell::openEntry(const Entry &e) {
    // 1.0.21, as in Rox-Filer2 GTK3: each built-in item may run the user's
    // own command (Desktop preferences → Desktop icons). Empty = default.
    if (!e.special.isEmpty() && e.special != QStringLiteral("drive")) {
        const QString custom = settings.value(QStringLiteral("desktop-shell/") + e.special +
                                              QStringLiteral("Command")).toString().trimmed();
        if (!custom.isEmpty()) { launch(custom); return; }
    }
    if (e.special == QStringLiteral("home")) { openFolder(QDir::homePath()); return; }
    // 1.0.22: fixed order of preference; the first one installed is used.
    // Essora's own programs come first, then the user's choice in the
    // system wrappers, then the common ones.
    if (e.special == QStringLiteral("browser")) {
        static const QStringList browsers = {
            QStringLiteral("essorabrowser"), QStringLiteral("essora-browser"),
            QStringLiteral("firefox"), QStringLiteral("firefox-esr"),
            QStringLiteral("yandex-browser"), QStringLiteral("yandex-browser-stable"),
            QStringLiteral("defaultbrowser"), QStringLiteral("x-www-browser"), QStringLiteral("sensible-browser"),
            QStringLiteral("librewolf"), QStringLiteral("waterfox"), QStringLiteral("palemoon"),
            QStringLiteral("chromium"), QStringLiteral("chromium-browser"), QStringLiteral("ungoogled-chromium"),
            QStringLiteral("google-chrome"), QStringLiteral("google-chrome-stable"),
            QStringLiteral("brave"), QStringLiteral("brave-browser"),
            QStringLiteral("vivaldi"), QStringLiteral("vivaldi-stable"), QStringLiteral("opera"),
            QStringLiteral("microsoft-edge"), QStringLiteral("microsoft-edge-stable"),
            QStringLiteral("seamonkey"), QStringLiteral("falkon"), QStringLiteral("qutebrowser"),
            QStringLiteral("epiphany"), QStringLiteral("midori"), QStringLiteral("netsurf-gtk"),
            QStringLiteral("dillo")
        };
        if (!launchFirst(browsers))
            QMessageBox::warning(this, tr("Browser"),
                tr("No web browser was found. Choose a command in Desktop preferences → Desktop icons."));
        return;
    }
    if (e.special == QStringLiteral("console")) {
        static const QStringList terminals = {
            QStringLiteral("essoraterm"), QStringLiteral("lxterminal"), QStringLiteral("urxvt"),
            QStringLiteral("defaultterminal"), QStringLiteral("x-terminal-emulator"),
            QStringLiteral("rxvt"), QStringLiteral("sakura"), QStringLiteral("xfce4-terminal"),
            QStringLiteral("mate-terminal"), QStringLiteral("qterminal"), QStringLiteral("konsole"),
            QStringLiteral("terminator"), QStringLiteral("tilix"), QStringLiteral("alacritty"),
            QStringLiteral("kitty"), QStringLiteral("foot"), QStringLiteral("wezterm"),
            QStringLiteral("gnome-terminal"), QStringLiteral("st"), QStringLiteral("xterm")
        };
        if (!launchFirst(terminals))
            QMessageBox::warning(this, tr("Terminal"),
                tr("No terminal was found. Choose a command in Desktop preferences → Desktop icons."));
        return;
    }
    if (e.special == QStringLiteral("trash")) {
        // Like GTK3 (rox_trash_open): the Trash opens in ROX-Filer itself.
        const QString trashFiles = QDir::homePath() + QStringLiteral("/.local/share/Trash/files");
        QDir().mkpath(trashFiles);
        openFolder(trashFiles);
        return;
    }
    if (e.special == QStringLiteral("drive")) { operateDrive(e.drive, QStringLiteral("open")); return; }
    if (e.path.isEmpty()) return;
    const QFileInfo info(e.path);
    if (info.isDir()) {
        if (RoxOpen::isAppDir(e.path)) {
            QString err;
            if (!RoxOpen::runAppDir(e.path, &err)) QMessageBox::warning(this, tr("Error"), err);
        } else openFolder(e.path);
        return;
    }
    QString err;
    if (RoxOpen::isDesktopFile(e.path)) {
        if (!RoxOpen::runDesktopFile(e.path, desktopDir, &err))
            QMessageBox::warning(this, tr("Error"), err);
    } else if (RoxOpen::isExecutableFile(e.path)) {
        if (!RoxOpen::runExecutable(e.path, desktopDir, &err))
            QMessageBox::warning(this, tr("Error"), err);
    } else if (ImageMounter::canHandle(e.path)) {
        ImageMounter::mount(this, e.path, [this](const QString &mount) {
            if (!mount.isEmpty()) openFolder(mount);
            refresh(true);
        });
    } else if (!QDesktopServices::openUrl(QUrl::fromLocalFile(e.path))) {
        QMessageBox::warning(this, tr("Unable to open"), tr("No application is associated with this file."));
    }
}
void DesktopShell::operateDrive(const Drive &d, const QString &action) {
    const QString id = d.image ? d.imagePath : d.path;
    if (activeDeviceOperations.contains(id)) return;
    if (action == QStringLiteral("open") && !d.mount.isEmpty()) { openFolder(d.mount); return; }
    if (d.portable) {
        PortableDevices::Device device;
        if (!PortableDevices::Monitor::instance()->find(d.portableKey, &device)) return;
        activeDeviceOperations << id;
        if (action == QStringLiteral("unmount")) {
            PortableDevices::unmount(this, device, [this, id](bool ok, const QString &error) {
                activeDeviceOperations.removeAll(id);
                if (!ok) QMessageBox::warning(this, PortableDevices::sectionTitle(), error);
                refresh(true);
            });
            return;
        }
        PortableDevices::mount(this, device, [this, id, action](const QString &mountPoint, const QString &error) {
            activeDeviceOperations.removeAll(id);
            if (mountPoint.isEmpty()) QMessageBox::warning(this, PortableDevices::sectionTitle(), error);
            else if (action == QStringLiteral("open")) openFolder(mountPoint);
            refresh(true);
        });
        return;
    }
    if (d.image) {
        if (action != QStringLiteral("unmount")) return;
        activeDeviceOperations << id;
        ImageMounter::unmount(this, d.imagePath, [this, id](bool) {
            activeDeviceOperations.removeAll(id);
            refresh(true);
        });
        return;
    }
    activeDeviceOperations << id;
    const SonicDriveMount::Action operation = action == QStringLiteral("unmount")
        ? SonicDriveMount::Action::Unmount : SonicDriveMount::Action::Mount;
    SonicDriveMount::run(this, this, operation, d.path,
                        [this, id, action, d](bool ok, const QString &mountPath) {
        activeDeviceOperations.removeAll(id);
        if (ok && action == QStringLiteral("open")) {
            QString mounted = mountPath;
            if (mounted.isEmpty()) {
                for (const Drive &current : enumerateDrives())
                    if (current.path == d.path) { mounted = current.mount; break; }
            }
            if (!mounted.isEmpty()) openFolder(mounted);
        }
        refresh(true);
    });
}

void DesktopShell::setWallpaper(const QString &path, const QString &mode) {
    if (!path.isEmpty() && (QImageReader(path).canRead() == false)) {
        QMessageBox::warning(this, tr("Wallpaper"), tr("The selected image cannot be opened."));
        return;
    }
    settings.setValue(QStringLiteral("desktop-shell/wallpaper"), path);
    settings.setValue(QStringLiteral("desktop-shell/wallpaperMode"), mode);
    settings.sync();
    loadPreferences();
}
void DesktopShell::wallpaperDialog() {
    // Same idea as the GTK3 chooser: thumbnails of /usr/share/backgrounds
    // (up to two sub-folder levels); one click applies the wallpaper and the
    // dialog stays open so several can be tried in a row.
    const QString root = QStringLiteral("/usr/share/backgrounds");
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Desktop wallpaper"));
    dialog.resize(800, 560);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Click a wallpaper to apply it (images in %1)").arg(root), &dialog));

    auto *controls = new QHBoxLayout;
    controls->addWidget(new QLabel(tr("Appearance"), &dialog));
    auto *mode = new QComboBox(&dialog);
    const QList<QPair<QString, QString>> modes = {
        {tr("Fill"), QStringLiteral("fill")}, {tr("Fit"), QStringLiteral("fit")},
        {tr("Center"), QStringLiteral("center")}, {tr("Stretch"), QStringLiteral("stretch")},
        {tr("Tile"), QStringLiteral("tile")}
    };
    for (const auto &entry : modes) mode->addItem(entry.first, entry.second);
    const int index = mode->findData(wallpaperMode);
    if (index >= 0) mode->setCurrentIndex(index);
    controls->addWidget(mode);
    auto *color = new QPushButton(tr("Background color…"), &dialog);
    const auto paintColorButton = [this, color] {
        const QColor current = settings.value(QStringLiteral("desktop-shell/background"),
                                              QColor(QStringLiteral("#203044"))).value<QColor>();
        color->setStyleSheet(QStringLiteral("border-left: 14px solid %1;").arg(current.name()));
    };
    paintColorButton();
    controls->addWidget(color);
    controls->addStretch(1);
    auto *choose = new QPushButton(tr("Choose image…"), &dialog);
    controls->addWidget(choose);
    layout->addLayout(controls);

    auto *list = new QListWidget(&dialog);
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setWrapping(true);
    list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setIconSize(QSize(180, 110));
    list->setGridSize(QSize(204, 150));
    list->setSpacing(4);
    list->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(list, 1);

    // Collect the image files first; thumbnails are decoded afterwards in
    // small batches so the dialog opens at once even with many wallpapers.
    static const QStringList suffixes = {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
                                         QStringLiteral("svg"), QStringLiteral("webp")};
    std::function<void(const QString &, int)> scan = [&](const QString &folder, int depth) {
        if (depth > 2) return;
        const QFileInfoList found = QDir(folder).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                                              QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &info : found) {
            if (info.isDir()) scan(info.absoluteFilePath(), depth + 1);
            else if (suffixes.contains(info.suffix().toLower())) {
                auto *item = new QListWidgetItem(info.fileName(), list);
                item->setData(Qt::UserRole, info.absoluteFilePath());
                item->setToolTip(info.absoluteFilePath());
                item->setSizeHint(QSize(204, 150));
                item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
                if (info.absoluteFilePath() == wallpaperPath) list->setCurrentItem(item);
            }
        }
    };
    scan(root, 0);
    if (list->count() == 0) {
        layout->insertWidget(1, new QLabel(tr("No images found in %1.").arg(root), &dialog));
    }
    if (list->currentItem()) list->scrollToItem(list->currentItem(), QAbstractItemView::PositionAtCenter);

    auto *loader = new QTimer(&dialog);
    loader->setInterval(0);
    auto next = std::make_shared<int>(0);
    connect(loader, &QTimer::timeout, &dialog, [list, loader, next] {
        QElapsedTimer budget;
        budget.start();
        while (*next < list->count() && budget.elapsed() < 40) {
            QListWidgetItem *item = list->item(*next);
            const QString file = item->data(Qt::UserRole).toString();
            QImageReader reader(file);
            reader.setAutoTransform(true);
            // Decoding straight to the thumbnail size is only a speed-up for
            // JPEG. Other formats are read whole and reduced afterwards:
            // Qt's scaled read garbles some PNG variants.
            const QString suffix = QFileInfo(file).suffix().toLower();
            const bool jpeg = suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg");
            const QSize original = reader.size();
            if (jpeg && original.isValid()) reader.setScaledSize(original.scaled(180, 110, Qt::KeepAspectRatio));
            QImage image = reader.read();
            if (!image.isNull() && image.format() != QImage::Format_ARGB32)
                image = image.convertToFormat(QImage::Format_ARGB32);  // 1-bit/palette scale badly
            if (!image.isNull() && (image.width() > 180 || image.height() > 110))
                image = image.scaled(180, 110, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (image.isNull()) {
                delete list->takeItem(*next);  // unreadable file: do not offer it
                continue;
            }
            item->setIcon(QIcon(QPixmap::fromImage(image)));
            ++*next;
        }
        if (*next >= list->count()) loader->stop();
    });
    loader->start();

    // Every change is applied at once and saved by setWallpaper().
    const auto apply = [this, mode](const QString &file) {
        if (!file.isEmpty()) setWallpaper(file, mode->currentData().toString());
    };
    connect(list, &QListWidget::itemClicked, &dialog, [apply](QListWidgetItem *item) {
        apply(item->data(Qt::UserRole).toString());
    });
    connect(list, &QListWidget::itemActivated, &dialog, [apply](QListWidgetItem *item) {
        apply(item->data(Qt::UserRole).toString());
    });
    connect(mode, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog, [this, mode](int) {
        if (!wallpaperPath.isEmpty()) setWallpaper(wallpaperPath, mode->currentData().toString());
    });
    connect(color, &QPushButton::clicked, &dialog, [this, &dialog, paintColorButton] {
        const QColor start = settings.value(QStringLiteral("desktop-shell/background"),
                                            QColor(QStringLiteral("#203044"))).value<QColor>();
        const QColor chosen = QColorDialog::getColor(start, &dialog);
        if (!chosen.isValid()) return;
        settings.setValue(QStringLiteral("desktop-shell/background"), chosen);
        settings.sync();
        paintColorButton();
        loadPreferences();
    });
    // Explicit captures only: QDialog is non-copyable, so [=] cannot be used.
    connect(choose, &QPushButton::clicked, &dialog, [this, &dialog, mode] {
        const QString folder = QFileInfo(wallpaperPath).exists()
            ? QFileInfo(wallpaperPath).absolutePath() : QStringLiteral("/usr/share/backgrounds");
        const QString name = QFileDialog::getOpenFileName(&dialog, tr("Choose wallpaper"),
            folder, tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg)"));
        if (!name.isEmpty()) setWallpaper(name, mode->currentData().toString());
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
}
void DesktopShell::settingsDialog(int page) {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("ROX-Filer2-Qt Desktop preferences"));
    dialog.resize(640, 560);
    auto *layout = new QVBoxLayout(&dialog);
    auto *pages = new QTabWidget(&dialog);
    layout->addWidget(pages, 1);
    auto *generalPage = new QWidget;
    auto *generalLayout = new QVBoxLayout(generalPage);
    auto *form = new QFormLayout;
    auto *showHome = new QCheckBox(tr("Show Home"), &dialog);
    auto *showBrowser = new QCheckBox(tr("Show Browser"), &dialog);
    auto *showConsole = new QCheckBox(tr("Show Terminal"), &dialog);
    auto *showTrash = new QCheckBox(tr("Show Trash"), &dialog);
    auto *drives = new QCheckBox(tr("Show disk and image icons"), &dialog);
    auto *sonicMode = new QCheckBox(tr("Force SonicDE mode (drive icons only)"), &dialog);
    sonicMode->setChecked(settings.value(QStringLiteral("desktop/sonicMode"), false).toBool());
    auto *removable = new QCheckBox(tr("Show removable drives"), &dialog);
    auto *internal = new QCheckBox(tr("Show internal drives"), &dialog);
    auto *single = new QCheckBox(tr("Open icons with a single click"), &dialog);
    auto *snap = new QCheckBox(tr("Snap icons to grid"), &dialog);
    const QList<QPair<QCheckBox *, QString>> toggles = {
        {showHome, QStringLiteral("showHome")}, {showBrowser, QStringLiteral("showBrowser")},
        {showConsole, QStringLiteral("showConsole")}, {showTrash, QStringLiteral("showTrash")},
        {drives, QStringLiteral("showDrives")}, {removable, QStringLiteral("showRemovable")},
        {internal, QStringLiteral("showInternal")}, {single, QStringLiteral("singleClick")},
        {snap, QStringLiteral("snapGrid")}
    };
    for (const auto &toggle : toggles) {
        toggle.first->setChecked(settings.value(QStringLiteral("desktop-shell/") + toggle.second,
            toggle.second != QStringLiteral("singleClick")).toBool());
        // The four built-in items get their own rows in "Desktop icons".
        if (toggle.first == showHome || toggle.first == showBrowser ||
            toggle.first == showConsole || toggle.first == showTrash)
            continue;
        form->addRow(toggle.first);
    }
    auto *size = new QComboBox(&dialog);
    for (int n : {24, 32, 48, 64, 96}) size->addItem(QString::number(n), n);
    size->setCurrentIndex(qMax(0, size->findData(iconSize)));
    form->addRow(tr("Icon size"), size);
    auto *anchor = new QComboBox(&dialog);
    anchor->addItem(tr("Bottom left"), QStringLiteral("bottom-left"));
    anchor->addItem(tr("Bottom right"), QStringLiteral("bottom-right"));
    anchor->addItem(tr("Top left"), QStringLiteral("top-left"));
    anchor->addItem(tr("Top right"), QStringLiteral("top-right"));
    const QString selectedAnchor = settings.value(QStringLiteral("desktop-shell/driveAnchor"),
        QStringLiteral("bottom-right")).toString();
    anchor->setCurrentIndex(qMax(0, anchor->findData(selectedAnchor)));
    form->addRow(tr("Drive icon position"), anchor);
    auto *direction = new QComboBox(&dialog);
    direction->addItem(tr("Vertical"), QStringLiteral("vertical"));
    direction->addItem(tr("Horizontal"), QStringLiteral("horizontal"));
    direction->setCurrentIndex(qMax(0, direction->findData(settings.value(
        QStringLiteral("desktop-shell/driveOrientation"), QStringLiteral("vertical")))));
    form->addRow(tr("Drive layout"), direction);
    auto *arrangeDrives = new QCheckBox(tr("Arrange partition icons automatically (avoid overlap)"), &dialog);
    arrangeDrives->setChecked(settings.value(QStringLiteral("desktop-shell/autoArrangeDrives"), true).toBool());
    form->addRow(arrangeDrives);
    // Same geometry model as the GTK3 desktop: one anchored block of cells.
    auto *groupLayout = new QCheckBox(tr("Place partition icons as one group (same layout as Rox-Filer2 GTK3)"), &dialog);
    groupLayout->setChecked(settings.value(QStringLiteral("desktop-shell/driveGroupLayout"), false).toBool());
    form->addRow(groupLayout);
    const auto groupSpin = [&](const QString &key, int fallback, int low, int high) {
        auto *spin = new QSpinBox(&dialog);
        spin->setRange(low, high);
        spin->setSingleStep(8);
        spin->setValue(settings.value(QStringLiteral("desktop-shell/") + key, fallback).toInt());
        return spin;
    };
    auto *driveSpacingX = groupSpin(QStringLiteral("driveSpacingX"), 87, 48, 320);
    auto *driveSpacingY = groupSpin(QStringLiteral("driveSpacingY"), 87, 48, 320);
    auto *driveOffsetX = groupSpin(QStringLiteral("driveXOffset"), 20, -500, 500);
    auto *driveOffsetY = groupSpin(QStringLiteral("driveYOffset"), -40, -500, 500);
    form->addRow(tr("Drive cell width"), driveSpacingX);
    form->addRow(tr("Drive cell height"), driveSpacingY);
    form->addRow(tr("Drive horizontal offset"), driveOffsetX);
    form->addRow(tr("Drive vertical offset"), driveOffsetY);
    const auto setGroupEnabled = [=](bool on) {
        driveSpacingX->setEnabled(on); driveSpacingY->setEnabled(on);
        driveOffsetX->setEnabled(on); driveOffsetY->setEnabled(on);
    };
    // With the group layout the automatic arrangement is not used at all.
    const auto syncGroup = [=](bool on) {
        setGroupEnabled(on);
        arrangeDrives->setEnabled(!on);
    };
    syncGroup(groupLayout->isChecked());
    connect(groupLayout, &QCheckBox::toggled, &dialog, syncGroup);
    form->addRow(sonicMode);
    generalLayout->addLayout(form);
    auto *wallpaperButton = new QPushButton(tr("Change wallpaper…"), &dialog);
    connect(wallpaperButton, &QPushButton::clicked, &dialog, [this] { wallpaperDialog(); });
    generalLayout->addWidget(wallpaperButton);
    generalLayout->addStretch(1);
    auto *generalScroll = new QScrollArea;
    generalScroll->setWidgetResizable(true);
    generalScroll->setFrameShape(QFrame::NoFrame);
    generalScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    generalScroll->setWidget(generalPage);
    pages->addTab(generalScroll, tr("General"));

    // 1.0.21 — "Desktop icons", as in Rox-Filer2 GTK3: for Home, Browser,
    // Terminal and Trash choose whether it is shown, its icon and the
    // command it runs. An empty command keeps the default action.
    struct BuiltinRow {
        QString special;
        QCheckBox *show = nullptr;
        QLabel *preview = nullptr;
        QLineEdit *command = nullptr;
        QString icon;
    };
    BuiltinRow rows[4] = {
        {QStringLiteral("home"), showHome, nullptr, nullptr, QString()},
        {QStringLiteral("browser"), showBrowser, nullptr, nullptr, QString()},
        {QStringLiteral("console"), showConsole, nullptr, nullptr, QString()},
        {QStringLiteral("trash"), showTrash, nullptr, nullptr, QString()}
    };
    auto *iconsPage = new QWidget;
    auto *iconsLayout = new QVBoxLayout(iconsPage);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    const auto paintPreview = [](BuiltinRow *row) {
        row->preview->setPixmap(builtinPicture(row->special, row->icon).pixmap(32, 32));
    };
    for (int i = 0; i < 4; ++i) {
        BuiltinRow *row = &rows[i];
        row->icon = settings.value(QStringLiteral("desktop-shell/") + row->special + QStringLiteral("Icon")).toString();
        row->preview = new QLabel(iconsPage);
        row->preview->setFixedSize(36, 36);
        row->preview->setAlignment(Qt::AlignCenter);
        paintPreview(row);
        auto *chooseIcon = new QPushButton(tr("Choose icon…"), iconsPage);
        auto *resetIcon = new QPushButton(tr("Use default icon"), iconsPage);
        row->command = new QLineEdit(iconsPage);
        row->command->setPlaceholderText(tr("(use default)"));
        row->command->setText(settings.value(QStringLiteral("desktop-shell/") + row->special +
                                             QStringLiteral("Command")).toString());
        row->command->setClearButtonEnabled(true);
        auto *browse = new QPushButton(tr("Browse…"), iconsPage);
        auto *commandLabel = new QLabel(tr("Command:"), iconsPage);
        commandLabel->setBuddy(row->command);
        const int r = i * 3;
        grid->addWidget(row->preview, r, 0, 2, 1, Qt::AlignTop);
        grid->addWidget(row->show, r, 1);
        grid->addWidget(chooseIcon, r, 2);
        grid->addWidget(resetIcon, r, 3);
        auto *commandRow = new QHBoxLayout;
        commandRow->addWidget(commandLabel);
        commandRow->addWidget(row->command, 1);
        commandRow->addWidget(browse);
        grid->addLayout(commandRow, r + 1, 1, 1, 3);
        if (i < 3) grid->setRowMinimumHeight(r + 2, 10);
        connect(chooseIcon, &QPushButton::clicked, &dialog, [&dialog, row, paintPreview] {
            QString folder = QStringLiteral("/usr/share/pixmaps");
            if (QDir::isAbsolutePath(row->icon) && QFileInfo(QFileInfo(row->icon).absolutePath()).isDir())
                folder = QFileInfo(row->icon).absolutePath();
            else if (!QFileInfo(folder).isDir())
                folder = QDir::homePath();
            const QString chosen = QFileDialog::getOpenFileName(&dialog, tr("Choose icon"), folder,
                tr("Images (*.png *.svg *.jpg *.jpeg *.webp *.xpm)"));
            if (chosen.isEmpty()) return;
            row->icon = chosen;
            paintPreview(row);
        });
        connect(resetIcon, &QPushButton::clicked, &dialog, [row, paintPreview] {
            row->icon.clear();
            paintPreview(row);
        });
        connect(browse, &QPushButton::clicked, &dialog, [&dialog, row] {
            const QString folder = QFileInfo(QStringLiteral("/usr/bin")).isDir() ? QStringLiteral("/usr/bin")
                                                                                 : QDir::homePath();
            const QString chosen = QFileDialog::getOpenFileName(&dialog, tr("Choose command"), folder);
            if (chosen.isEmpty()) return;
            // QProcess::splitCommand() rules: quote a path that has spaces.
            QString quoted = chosen;
            if (quoted.contains(QLatin1Char(' ')) || quoted.contains(QLatin1Char('\t')))
                quoted = QLatin1Char('"') + quoted + QLatin1Char('"');
            row->command->setText(quoted);
        });
    }
    iconsLayout->addLayout(grid);
    auto *iconsNote = new QLabel(tr("Leave the command empty to keep the default action: Home opens ROX-Filer in "
                                    "your home folder; Browser opens the first one installed of essorabrowser, "
                                    "firefox, yandex-browser and other common browsers; Terminal opens the first "
                                    "one installed of essoraterm, lxterminal, urxvt and other common terminals; "
                                    "Trash opens the Trash in ROX-Filer. The icon can also be changed from the "
                                    "item's right-click menu."), iconsPage);
    iconsNote->setWordWrap(true);
    iconsNote->setForegroundRole(QPalette::PlaceholderText);
    iconsLayout->addSpacing(8);
    iconsLayout->addWidget(iconsNote);
    iconsLayout->addStretch(1);
    auto *iconsScroll = new QScrollArea;
    iconsScroll->setWidgetResizable(true);
    iconsScroll->setFrameShape(QFrame::NoFrame);
    iconsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    iconsScroll->setWidget(iconsPage);
    pages->addTab(iconsScroll, tr("Desktop icons"));
    pages->setCurrentIndex(qBound(0, page, pages->count() - 1));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    savePositions();
    for (const auto &toggle : toggles)
        settings.setValue(QStringLiteral("desktop-shell/") + toggle.second, toggle.first->isChecked());
    for (const BuiltinRow &row : rows) {
        const QString iconKey = QStringLiteral("desktop-shell/") + row.special + QStringLiteral("Icon");
        const QString commandKey = QStringLiteral("desktop-shell/") + row.special + QStringLiteral("Command");
        if (row.icon.isEmpty()) settings.remove(iconKey);
        else settings.setValue(iconKey, row.icon);
        const QString command = row.command->text().trimmed();
        if (command.isEmpty()) settings.remove(commandKey);
        else settings.setValue(commandKey, command);
    }
    settings.setValue(QStringLiteral("desktop-shell/iconSize"), size->currentData());
    // A fractional XPos/YPos imported from GTK3 is kept unless the corner is
    // changed here; picking a corner resets the anchor to that corner.
    if (anchor->currentData().toString() != selectedAnchor) {
        const QString corner = anchor->currentData().toString();
        settings.setValue(QStringLiteral("desktop-shell/driveXPos"), corner.endsWith(QStringLiteral("right")) ? 1.0 : 0.0);
        settings.setValue(QStringLiteral("desktop-shell/driveYPos"), corner.startsWith(QStringLiteral("bottom")) ? 1.0 : 0.0);
    }
    settings.setValue(QStringLiteral("desktop-shell/driveAnchor"), anchor->currentData());
    settings.setValue(QStringLiteral("desktop-shell/driveOrientation"), direction->currentData());
    settings.setValue(QStringLiteral("desktop-shell/autoArrangeDrives"), arrangeDrives->isChecked());
    settings.setValue(QStringLiteral("desktop-shell/driveGroupLayout"), groupLayout->isChecked());
    settings.setValue(QStringLiteral("desktop-shell/driveSpacingX"), driveSpacingX->value());
    settings.setValue(QStringLiteral("desktop-shell/driveSpacingY"), driveSpacingY->value());
    settings.setValue(QStringLiteral("desktop-shell/driveXOffset"), driveOffsetX->value());
    settings.setValue(QStringLiteral("desktop-shell/driveYOffset"), driveOffsetY->value());
    settings.setValue(QStringLiteral("desktop/sonicMode"), sonicMode->isChecked());
    settings.setValue(QStringLiteral("desktop/drivesEnabled"), sonicMode->isChecked());
    settings.sync();
    if (sonicMode->isChecked()) {
        // main.cpp will release the desktop lock and start the helper.
        QCoreApplication::quit();
        return;
    }
    loadPreferences();
    refresh(true);
}

void DesktopShell::newFolder() {
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New folder"), tr("Name"),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    if (name == QStringLiteral(".") || name == QStringLiteral("..") ||
        name.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, tr("Invalid name"), tr("The name must not contain a slash."));
        return;
    }
    if (!QDir(desktopDir).mkdir(name))
        QMessageBox::warning(this, tr("New folder"), tr("Could not create this folder."));
    refresh(true);
}
void DesktopShell::addLauncher() {
    const QString source = QFileDialog::getOpenFileName(this, tr("Add an application"),
        QStringLiteral("/usr/share/applications"), tr("Application launchers (*.desktop)"));
    if (source.isEmpty()) return;
    const QString dest = QDir(desktopDir).absoluteFilePath(QFileInfo(source).fileName());
    if (QFileInfo::exists(dest) || !QFile::copy(source, dest)) {
        QMessageBox::warning(this, tr("Add an application"), tr("The launcher already exists or cannot be copied."));
        return;
    }
    // A copied, trusted distro launcher is not arbitrarily executed by a shell:
    // RoxOpen parses Exec and preserves the normal .desktop launch rules.
    QFile(dest).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                               QFile::ReadGroup | QFile::ReadOther);
    refresh(true);
}

void DesktopShell::receiveDrop(const QList<QUrl> &urls, Qt::DropAction) {
    if (urls.isEmpty()) return;
    QStringList sources;
    for (const QUrl &url : urls) {
        if (!url.isLocalFile()) {
            QMessageBox::warning(this, tr("Desktop file operation"),
                                 tr("Only local files can be dropped on the desktop."));
            return;
        }
        sources << url.toLocalFile();
    }
    QMessageBox choose(this);
    choose.setWindowTitle(tr("Drop files on Desktop"));
    choose.setText(tr("How would you like to add these files to the Desktop?"));
    QPushButton *copy = choose.addButton(tr("Copy"), QMessageBox::AcceptRole);
    QPushButton *move = choose.addButton(tr("Move"), QMessageBox::ActionRole);
    QPushButton *link = choose.addButton(tr("Link"), QMessageBox::ActionRole);
    choose.addButton(QMessageBox::Cancel);
    choose.exec();
    const QAbstractButton *decision = choose.clickedButton();
    if (decision == copy || decision == move) {
        // Reuse the EXISTING Qt6 byte-tracked transfer engine. In particular,
        // wait for the filesystem flush before reporting completion: no
        // synchronous QFile::copy or unsafe premature "100%" on USB media.
        QPointer<DesktopShell> alive(this);
        FileOps::transfer(this, sources, desktopDir, decision == move,
                          [alive](bool) { if (alive) alive->refresh(true); });
    } else if (decision == link) {
        FileOps::createLinksIn(this, sources, desktopDir, false);
        refresh(true);
    }
}

QStringList DesktopShell::selectedFiles() const {
    QStringList files;
    if (!icons) return files;
    for (QListWidgetItem *item : icons->selectedItems()) {
        const Entry entry = entries.value(item->data(Qt::UserRole).toString());
        if (entry.special.isEmpty() && !entry.path.isEmpty()) files << entry.path;
    }
    return files;
}
void DesktopShell::trashSelected() {
    const QStringList files = selectedFiles();
    if (files.isEmpty()) return;
    if (QMessageBox::question(this, tr("Move to Trash"),
        tr("Move %1 selected items to Trash?").arg(files.size())) != QMessageBox::Yes) return;
    FileOps::moveToTrash(files);
    refresh(true);
}
void DesktopShell::pasteClipboard() {
    bool cut = false;
    const QStringList files = FileOps::clipboardPaths(&cut);
    if (files.isEmpty()) return;
    QPointer<DesktopShell> alive(this);
    FileOps::transfer(this, files, desktopDir, cut, [alive, cut, files](bool ok) {
        if (ok && cut && FileOps::clipboardPaths(nullptr) == files)
            FileOps::setClipboard({}, false);
        if (alive) alive->refresh(true);
    });
}

void DesktopShell::showContextMenu(const QPoint &point) {
    if (!icons) return;
    QListWidgetItem *hit = icons->itemAt(point);
    QMenu menu(this);
    if (hit) {
        const QString key = hit->data(Qt::UserRole).toString();
        if (!entries.contains(key)) return;
        const Entry entry = entries.value(key);
        QAction *open = menu.addAction(themed(QStringLiteral("document-open")), tr("Open"));
        QAction *mount = nullptr;
        QAction *unmount = nullptr;
        QAction *trash = nullptr;
        QAction *rename = nullptr;
        QAction *changeIcon = nullptr;
        QAction *resetIcon = nullptr;
        QAction *customize = nullptr;
        if (entry.special == QStringLiteral("drive")) {
            if (!entry.drive.image) {
                mount = menu.addAction(tr("Mount"));
                mount->setEnabled(entry.drive.mount.isEmpty());
            }
            unmount = menu.addAction(tr("Unmount"));
            unmount->setEnabled(!entry.drive.mount.isEmpty());
        } else if (entry.special.isEmpty()) {
            rename = menu.addAction(tr("Rename…"));
            trash = menu.addAction(themed(QStringLiteral("user-trash")), tr("Move to Trash"));
        }
        if (entry.special != QStringLiteral("drive")) {
            menu.addSeparator();
            changeIcon = menu.addAction(tr("Change icon…"));
            resetIcon = menu.addAction(tr("Use default icon"));
            resetIcon->setEnabled(!entry.special.isEmpty() || settings.contains(
                QStringLiteral("desktop-shell/iconOverrides/") + keyOf(entry.key)));
            if (!entry.special.isEmpty())
                customize = menu.addAction(themed(QStringLiteral("preferences-desktop")), tr("Icon and command…"));
        }
        QAction *chosen = menu.exec(icons->viewport()->mapToGlobal(point));
        // Closing the menu returns nullptr, which is also the value of every
        // action this item does not have (mount, customize…).
        if (!chosen) return;
        if (chosen == open) openEntry(entry);
        else if (chosen == mount) operateDrive(entry.drive, QStringLiteral("mount"));
        else if (chosen == unmount) operateDrive(entry.drive, QStringLiteral("unmount"));
        else if (chosen == customize) settingsDialog(1);
        else if (chosen == changeIcon) {
            const QString selected = QFileDialog::getOpenFileName(this, tr("Choose icon"), QDir::homePath(),
                tr("Images (*.png *.svg *.jpg *.jpeg *.webp *.xpm)"));
            if (!selected.isEmpty()) {
                if (!entry.special.isEmpty())
                    settings.setValue(QStringLiteral("desktop-shell/") + entry.special + QStringLiteral("Icon"), selected);
                else
                    settings.setValue(QStringLiteral("desktop-shell/iconOverrides/") + keyOf(entry.key), selected);
                settings.sync();
                refresh(true);
            }
        } else if (chosen == resetIcon) {
            if (!entry.special.isEmpty())
                settings.remove(QStringLiteral("desktop-shell/") + entry.special + QStringLiteral("Icon"));
            else
                settings.remove(QStringLiteral("desktop-shell/iconOverrides/") + keyOf(entry.key));
            settings.sync();
            refresh(true);
        } else if (chosen == rename) {
            bool accepted = false;
            const QString next = QInputDialog::getText(this, tr("Rename"), tr("New name"),
                QLineEdit::Normal, QFileInfo(entry.path).fileName(), &accepted).trimmed();
            if (accepted && !next.isEmpty() && next != QStringLiteral(".") && next != QStringLiteral("..") &&
                !next.contains(QLatin1Char('/'))) {
                const QString target = QDir(desktopDir).absoluteFilePath(next);
                if (QFileInfo::exists(target) || !QDir().rename(entry.path, target))
                    QMessageBox::warning(this, tr("Rename"), tr("Could not rename this item."));
                refresh(true);
            }
        } else if (chosen == trash) {
            if (QMessageBox::question(this, tr("Move to Trash"), tr("Move '%1' to Trash?").arg(entry.title))
                == QMessageBox::Yes) {
                FileOps::moveToTrash({entry.path});
            }
            refresh(true);
        }
        return;
    }
    QAction *wallpaper = menu.addAction(themed(QStringLiteral("preferences-desktop-wallpaper")), tr("Change wallpaper…"));
    QAction *preferences = menu.addAction(themed(QStringLiteral("preferences-desktop")), tr("Desktop preferences…"));
    menu.addSeparator();
    QAction *folder = menu.addAction(themed(QStringLiteral("folder-new")), tr("New folder…"));
    QAction *launcher = menu.addAction(themed(QStringLiteral("application-x-desktop")), tr("Add application…"));
    QAction *openDesktop = menu.addAction(tr("Open Desktop folder"));
    QAction *paste = menu.addAction(tr("Paste"));
    paste->setEnabled(FileOps::clipboardHasFiles());
    menu.addSeparator();
    QAction *arrange = menu.addAction(tr("Arrange icons"));
    QAction *reload = menu.addAction(tr("Refresh"));
    QAction *chosen = menu.exec(icons->viewport()->mapToGlobal(point));
    if (chosen == wallpaper) wallpaperDialog();
    else if (chosen == preferences) settingsDialog();
    else if (chosen == folder) newFolder();
    else if (chosen == launcher) addLauncher();
    else if (chosen == openDesktop) openFolder(desktopDir);
    else if (chosen == paste) pasteClipboard();
    else if (chosen == reload) { fingerprint.clear(); refresh(true); }
    else if (chosen == arrange) {
        settings.remove(QStringLiteral("desktop-shell/positions"));
        settings.sync();
        refresh(true);
        savePositions();
    }
}
