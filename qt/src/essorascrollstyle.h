#pragma once

#include <QApplication>
#include <QFont>
#include <QEvent>
#include <QScrollBar>
#include <QPalette>
#include <QPainter>
#include <QProxyStyle>
#include <QCommonStyle>
#include <QStyleFactory>
#include <QStyleOptionSlider>
#include <QtGlobal>

// Palette-aware Qt Widgets scrollbar style for generic styles and LUVAREK.
// Other themed styles remain native. No stylesheet or fixed colour is used.
class EssoraScrollStyle final : public QProxyStyle
{
public:
    explicit EssoraScrollStyle(QStyle *base) : QProxyStyle(base)
    {
        // Keep the original factory name for privileged theme snapshots.
        setObjectName(base->objectName());
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option = nullptr,
                    const QWidget *widget = nullptr) const override
    {
        if (metric == PM_ScrollBarExtent) return 14;
        if (metric == PM_ScrollBarSliderMin) return 26;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }

    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option,
                         SubControl part, const QWidget *widget = nullptr) const override
    {
        const auto *s = qstyleoption_cast<const QStyleOptionSlider *>(option);
        if (control != CC_ScrollBar || !s)
            return QProxyStyle::subControlRect(control, option, part, widget);

        const QRect r = s->rect;
        const bool horizontal = s->orientation == Qt::Horizontal;
        const int extent = horizontal ? r.width() : r.height();
        if (extent <= 0 || r.isEmpty()) return {};
        const qint64 range = qint64(s->maximum) - s->minimum;
        const qint64 page = qMax(0, s->pageStep);
        const int minimum = qMin(extent, pixelMetric(PM_ScrollBarSliderMin, s, widget));
        const int length = range <= 0 ? extent : qBound(minimum,
            int(qint64(extent) * page / (range + page)), extent);
        const int start = sliderPositionFromValue(s->minimum, s->maximum,
            s->sliderPosition, extent - length, s->upsideDown);
        auto axisRect = [&](int offset, int size) -> QRect {
            if (size <= 0) return {};
            const QRect logical = horizontal
                ? QRect(r.x() + offset, r.y(), size, r.height())
                : QRect(r.x(), r.y() + offset, r.width(), size);
            return horizontal ? visualRect(s->direction, r, logical) : logical;
        };
        switch (part) {
        case SC_ScrollBarGroove: return r;
        case SC_ScrollBarSlider: return axisRect(start, length);
        case SC_ScrollBarSubPage:
            return s->upsideDown ? axisRect(start + length, extent - start - length)
                                 : axisRect(0, start);
        case SC_ScrollBarAddPage:
            return s->upsideDown ? axisRect(0, start)
                                 : axisRect(start + length, extent - start - length);
        default: return {}; // No arrow buttons or invisible hit targets.
        }
    }

    SubControl hitTestComplexControl(ComplexControl control, const QStyleOptionComplex *option,
                                    const QPoint &pos, const QWidget *widget = nullptr) const override
    {
        if (control != CC_ScrollBar || !qstyleoption_cast<const QStyleOptionSlider *>(option))
            return QProxyStyle::hitTestComplexControl(control, option, pos, widget);
        // QScrollBar::mousePressEvent initializes subControls to SC_None.
        // That mask is for painting, not for deciding which part can be clicked.
        // Test the same geometry used for painting and native Qt dragging.
        for (const SubControl part : {SC_ScrollBarSlider, SC_ScrollBarSubPage, SC_ScrollBarAddPage})
            if (subControlRect(control, option, part, widget).contains(pos))
                return part;
        return SC_None;
    }

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
                            QPainter *painter, const QWidget *widget = nullptr) const override
    {
        const auto *s = qstyleoption_cast<const QStyleOptionSlider *>(option);
        if (control != CC_ScrollBar || !s) {
            QProxyStyle::drawComplexControl(control, option, painter, widget);
            return;
        }
        const bool horizontal = s->orientation == Qt::Horizontal;
        auto capsule = [horizontal](const QRect &bounds, qreal thickness, qreal endInset) -> QRectF {
            const QRectF r(bounds);
            if (r.isEmpty()) return {};
            if (horizontal) {
                const qreal h = qMin(thickness, r.height());
                return QRectF(r.x() + endInset, r.center().y() - h / 2,
                              qMax(qreal(0), r.width() - 2 * endInset), h);
            }
            const qreal w = qMin(thickness, r.width());
            return QRectF(r.center().x() - w / 2, r.y() + endInset, w,
                          qMax(qreal(0), r.height() - 2 * endInset));
        };
        const bool enabled = s->state & State_Enabled;
        const bool active = (s->activeSubControls & SC_ScrollBarSlider) &&
                            (s->state & (State_MouseOver | State_Sunken));
        const auto group = !enabled ? QPalette::Disabled :
            ((s->state & State_Active) ? QPalette::Active : QPalette::Inactive);
        QColor track = s->palette.color(group, QPalette::Mid);
        track.setAlphaF(enabled ? 0.24 : 0.13);
        QColor thumb = s->palette.color(group, QPalette::Highlight);
        thumb.setAlphaF(!enabled ? 0.32 : active ? 1.0 : 0.78);
        painter->save();
        painter->setClipRect(s->rect, Qt::IntersectClip);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        // The palette controls the track and thumb, including dark mode.
        if (s->subControls & (SC_ScrollBarGroove | SC_ScrollBarSubPage | SC_ScrollBarAddPage)) {
            const QRectF groove = capsule(s->rect, 3, 2);
            painter->setBrush(track);
            painter->drawRoundedRect(groove, 1.5, 1.5);
        }
        if (s->subControls & SC_ScrollBarSlider) {
            const qreal thickness = active ? 10 : 8;
            const QRectF handle = capsule(subControlRect(control, s, SC_ScrollBarSlider, widget), thickness, 2);
            painter->setBrush(thumb);
            painter->drawRoundedRect(handle, thickness / 2, thickness / 2);
        }
        painter->restore();
    }
};

namespace RoxSessionTheme {
inline bool luvarekScrollStyle(const QString &name)
{
    const QString key = name.trimmed().toLower();
    return key == QStringLiteral("luvarek") || key.startsWith(QStringLiteral("luvarek-"));
}

// LUVAREK can expose an external style object which is not a QStyleFactory
// key. Do not replace it or take ownership of it. Instead give only the
// QScrollBar widgets their own palette-aware Qt style, including those
// created later in new windows, tabs and dialogs.
class LuvarekScrollPolicy final : public QObject
{
public:
    explicit LuvarekScrollPolicy(QApplication &app, QStyle *base)
        : QObject(&app), m_style(new EssoraScrollStyle(base))
    {
        setObjectName(QStringLiteral("rox-luvarek-scroll-policy"));
        m_style->setParent(this);
        app.installEventFilter(this);
        for (QWidget *widget : QApplication::allWidgets())
            apply(widget);
    }
protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Polish || event->type() == QEvent::Show)
            apply(object);
        return false;
    }
private:
    void apply(QObject *object)
    {
        auto *bar = qobject_cast<QScrollBar *>(object);
        if (bar && bar->style() != m_style && bar->styleSheet().isEmpty())
            bar->setStyle(m_style);
    }
    EssoraScrollStyle *m_style;
};

inline bool hasLuvarekScrollPolicy(const QApplication &app)
{
    return app.findChild<QObject *>(QStringLiteral("rox-luvarek-scroll-policy"),
                                    Qt::FindDirectChildrenOnly) != nullptr;
}
inline QString scrollbarPolicyName(const QApplication &app)
{
    return dynamic_cast<EssoraScrollStyle *>(app.style()) || hasLuvarekScrollPolicy(app)
        ? QStringLiteral("essora-rounded") : QStringLiteral("theme-native");
}
inline bool genericScrollStyle(const QString &name)
{
    return name.compare(QStringLiteral("Fusion"), Qt::CaseInsensitive) == 0 ||
           name.compare(QStringLiteral("Windows"), Qt::CaseInsensitive) == 0 ||
           name.compare(QStringLiteral("WindowsVista"), Qt::CaseInsensitive) == 0;
}

inline void applyEssoraScrollStyle(QApplication &app)
{
    if (!app.style() || !app.styleSheet().isEmpty() ||
        dynamic_cast<EssoraScrollStyle *>(app.style()) ||
        hasLuvarekScrollPolicy(app)) return;
    if (luvarekScrollStyle(app.style()->objectName())) {
        // The scrollbar paints its own controls; no Fusion dependency.
        QStyle *base = QStyleFactory::create(QStringLiteral("Windows"));
        new LuvarekScrollPolicy(app, base ? base : new QCommonStyle);
        return;
    }
    if (!genericScrollStyle(app.style()->objectName())) return;
    // Create a fresh base style rather than taking ownership of the current
    // QApplication style. Preserve the actual user/root palette and font.
    QStyle *base = QStyleFactory::create(app.style()->objectName());
    if (!base) return;
    const QPalette palette = app.palette();
    const QFont font = app.font();
    app.setStyle(new EssoraScrollStyle(base));
    app.setPalette(palette);
    app.setFont(font);
}
} // namespace RoxSessionTheme
