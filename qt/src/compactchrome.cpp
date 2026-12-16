#include "compactchrome.h"

#include <QGuiApplication>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QPixmap>

#ifdef ROX_QT_HAVE_QTSVG
#include <QSvgRenderer>
#endif

namespace RoxCompact {
namespace {

// 24x24 stroke icons drawn for Rox-Filer2-QT (GPL like the rest of the
// project). "currentColor" is replaced with the palette colour when painted.
const QHash<QString, QByteArray> &iconSources()
{
    static const QHash<QString, QByteArray> sources = [] {
        QHash<QString, QByteArray> s;
        auto add = [&](const char *name, const char *body) {
            s.insert(QString::fromLatin1(name),
                     QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" "
                                "fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.7\" "
                                "stroke-linecap=\"round\" stroke-linejoin=\"round\">")
                         + body + "</svg>");
        };
        add("back", "<path d=\"M15 18l-6-6 6-6\"/>");
        add("forward", "<path d=\"M9 18l6-6-6-6\"/>");
        add("up", "<path d=\"M12 19V5\"/><path d=\"M5.5 11.5L12 5l6.5 6.5\"/>");
        add("folder-new",
            "<path d=\"M3 7.5A1.5 1.5 0 0 1 4.5 6H9l2 2h8.5A1.5 1.5 0 0 1 21 9.5v8a1.5 1.5 0 0 1-1.5 1.5h-15"
            "A1.5 1.5 0 0 1 3 17.5z\"/><path d=\"M12 11v5\"/><path d=\"M9.5 13.5h5\"/>");
        add("cut",
            "<circle cx=\"6\" cy=\"6\" r=\"2.6\"/><circle cx=\"6\" cy=\"18\" r=\"2.6\"/>"
            "<path d=\"M8.2 7.6L20 17.5\"/><path d=\"M8.2 16.4L20 6.5\"/>");
        add("copy",
            "<rect x=\"9\" y=\"9\" width=\"12\" height=\"12\" rx=\"2\"/>"
            "<path d=\"M5.5 15H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h8a2 2 0 0 1 2 2v.5\"/>");
        add("paste",
            "<rect x=\"8\" y=\"2.5\" width=\"8\" height=\"4\" rx=\"1\"/>"
            "<path d=\"M16 4.5h1.5A1.5 1.5 0 0 1 19 6v13.5a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 5 19.5V6"
            "a1.5 1.5 0 0 1 1.5-1.5H8\"/><path d=\"M12 11v6\"/><path d=\"M9.5 14.5L12 17l2.5-2.5\"/>");
        add("rename",
            "<path d=\"M16.6 3.6a2.1 2.1 0 0 1 3 3L8 18.2l-4 1 1-4z\"/><path d=\"M14.6 5.6l3 3\"/>");
        add("trash",
            "<path d=\"M4 7h16\"/><path d=\"M10 11v6\"/><path d=\"M14 11v6\"/>"
            "<path d=\"M6 7l1 12.5A1.5 1.5 0 0 0 8.5 21h7a1.5 1.5 0 0 0 1.5-1.5L18 7\"/>"
            "<path d=\"M9 7V4.5A1.5 1.5 0 0 1 10.5 3h3A1.5 1.5 0 0 1 15 4.5V7\"/>");
        add("view-list",
            "<path d=\"M9 6h12\"/><path d=\"M9 12h12\"/><path d=\"M9 18h12\"/>"
            "<path d=\"M4 6h.01\"/><path d=\"M4 12h.01\"/><path d=\"M4 18h.01\"/>");
        add("view-grid",
            "<rect x=\"3.5\" y=\"3.5\" width=\"7\" height=\"7\" rx=\"1.5\"/>"
            "<rect x=\"13.5\" y=\"3.5\" width=\"7\" height=\"7\" rx=\"1.5\"/>"
            "<rect x=\"3.5\" y=\"13.5\" width=\"7\" height=\"7\" rx=\"1.5\"/>"
            "<rect x=\"13.5\" y=\"13.5\" width=\"7\" height=\"7\" rx=\"1.5\"/>");
        add("info", "<circle cx=\"12\" cy=\"12\" r=\"9\"/><path d=\"M12 16.5v-5\"/><path d=\"M12 8h.01\"/>");
        add("search", "<circle cx=\"11\" cy=\"11\" r=\"6.5\"/><path d=\"M20 20l-4.2-4.2\"/>");
        add("sidebar", "<rect x=\"3\" y=\"4\" width=\"18\" height=\"16\" rx=\"2\"/><path d=\"M9 4v16\"/>");
        add("menu", "<path d=\"M4 7h16\"/><path d=\"M4 12h16\"/><path d=\"M4 17h16\"/>");
        return s;
    }();
    return sources;
}

#ifdef ROX_QT_HAVE_QTSVG
class LineIconEngine final : public QIconEngine
{
public:
    explicit LineIconEngine(QByteArray svg) : m_svg(std::move(svg)) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QPalette palette = QGuiApplication::palette();
        QColor color;
        qreal opacity = 0.85;
        if (mode == QIcon::Disabled) {
            color = palette.color(QPalette::Active, QPalette::WindowText);
            opacity = 0.32;
        } else if (mode == QIcon::Selected) {
            color = palette.color(QPalette::Active, QPalette::HighlightedText);
            opacity = 1.0;
        } else {
            color = palette.color(QPalette::Active, QPalette::WindowText);
        }
        QByteArray data = m_svg;
        data.replace("currentColor", color.name(QColor::HexRgb).toLatin1());
        QSvgRenderer renderer(data);
        if (!renderer.isValid())
            return;
        const qreal side = qMin(rect.width(), rect.height());
        const QRectF target(rect.x() + (rect.width() - side) / 2.0,
                            rect.y() + (rect.height() - side) / 2.0, side, side);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setOpacity(painter->opacity() * opacity);
        renderer.render(painter, target);
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const QSize device = size * scale;
        QPixmap pm(device);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            paint(&p, QRect(QPoint(0, 0), device), mode, state);
        }
        pm.setDevicePixelRatio(scale);
        return pm;
    }

    QSize actualSize(const QSize &size, QIcon::Mode, QIcon::State) override { return size; }
    QIconEngine *clone() const override { return new LineIconEngine(m_svg); }
    QString key() const override { return QStringLiteral("RoxLineIcon"); }

private:
    QByteArray m_svg;
};
#endif

} // namespace

QIcon lineIcon(const QString &name, const QString &themeFallback)
{
#ifdef ROX_QT_HAVE_QTSVG
    const auto it = iconSources().constFind(name);
    if (it != iconSources().constEnd())
        return QIcon(new LineIconEngine(it.value()));
#else
    Q_UNUSED(name);
#endif
    return QIcon::fromTheme(themeFallback);
}

QColor separatorColor(const QPalette &palette)
{
    const QColor base = palette.color(QPalette::Base);
    const QColor text = palette.color(QPalette::WindowText);
    const qreal t = 0.13;
    return QColor::fromRgbF(base.redF() + (text.redF() - base.redF()) * t,
                            base.greenF() + (text.greenF() - base.greenF()) * t,
                            base.blueF() + (text.blueF() - base.blueF()) * t);
}

HairLine::HairLine(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent), m_orientation(orientation)
{
    if (orientation == Qt::Horizontal) {
        setFixedHeight(1);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    } else {
        setFixedWidth(1);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    }
}

void HairLine::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.fillRect(event->rect(), separatorColor(palette()));
}

} // namespace RoxCompact
