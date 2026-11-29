#include "rootpalette.h"
#include "roxipc.h"
#include <QWidget>
#include <QScrollBar>
#include <QMouseEvent>
#include <QImage>
#include <QPainter>
#include <QStyleOptionSlider>
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

// Exercise QScrollBar's actual mouse handlers, not just the drawing mask.
// No QtTest dependency or real mouse/display is needed.
static bool checkMouseScroll(QScrollBar &bar, Qt::LayoutDirection direction)
{
    bar.setLayoutDirection(direction);
    const bool horizontal = bar.orientation() == Qt::Horizontal;
    bar.resize(horizontal ? 200 : 14, horizontal ? 14 : 200);
    bar.setRange(0, 100);
    bar.setPageStep(25);
    bar.setTracking(true);
    bar.setInvertedAppearance(false);
    bar.setValue(50);
    bar.show();
    QApplication::processEvents();
    auto mouse = [&](QEvent::Type type, const QPoint &pos, Qt::MouseButton button,
                     Qt::MouseButtons buttons) {
        QMouseEvent event(type, QPointF(pos), QPointF(bar.mapToGlobal(pos)),
                          button, buttons, Qt::NoModifier);
        QApplication::sendEvent(&bar, &event);
    };
    auto point = [&](int axis) { return horizontal ? QPoint(axis, 7) : QPoint(7, axis); };
    const bool reversed = horizontal && direction == Qt::RightToLeft;
    const QPoint center = point(100);
    const QPoint moved = point(reversed ? 60 : 140);
    mouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    const bool pressed = bar.isSliderDown();
    mouse(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
    const int after = bar.value();
    mouse(QEvent::MouseMove, center, Qt::NoButton, Qt::LeftButton);
    const int back = bar.value();
    mouse(QEvent::MouseButtonRelease, center, Qt::LeftButton, Qt::NoButton);
    if (!pressed || after <= 50 || back != 50 || bar.isSliderDown()) return false;
    // Clicking the empty track must also move the scrollbar.
    const QPoint page = point(reversed ? 5 : 195);
    mouse(QEvent::MouseButtonPress, page, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, page, Qt::LeftButton, Qt::NoButton);
    if (bar.value() <= 50 || bar.isSliderDown()) return false;
    bar.hide();
    return true;
}

int main(int argc, char **argv)
{
    // The tests run offscreen; never require a KDE or GTK installation.
    using RoxSessionTheme::preferredPlatform;
    CHECK(preferredPlatform("gtk3", "LUVAREK", false, true, true).isEmpty());
    CHECK(preferredPlatform("gtk3", "KDE", false, true, true).isEmpty());
    CHECK(preferredPlatform("gtk3", "SonicDE", false, true, true).isEmpty());
    CHECK(preferredPlatform("gtk3", "LXQt", false, true, true).isEmpty());
    CHECK(preferredPlatform("qt6ct", "LUVAREK", false, false, true) == "qt6ct");
    CHECK(preferredPlatform("", "JWM", true, true, true).isEmpty());
    CHECK(preferredPlatform("", "JWM", false, true, true) == "qt6ct");
    CHECK(preferredPlatform("", "XFCE", false, false, true) == "gtk3");
    CHECK(preferredPlatform("", "JWM", false, false, false).isEmpty());
    qputenv("XDG_CURRENT_DESKTOP", "LUVAREK");
    qputenv("QT_QPA_PLATFORMTHEME", "gtk3");
    qputenv("QT_STYLE_OVERRIDE", "gtk3");
    RoxSessionTheme::prepareEnvironment();
    CHECK(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME"));
    CHECK(qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE"));
    QApplication app(argc, argv);
    // Use a known test-only generic style to exercise the scrollbar geometry.
    QStyle *testBase = QStyleFactory::create(QStringLiteral("Windows"));
    CHECK(testBase != nullptr);
    app.setStyle(testBase);
    QPalette chosen = app.palette();
    for (auto group : SonicThemeBridge::groups) {
        chosen.setColor(group, QPalette::Window, QColor("#24252b"));
        chosen.setColor(group, QPalette::Highlight, QColor("#658e55"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        chosen.setColor(group, QPalette::Accent, QColor("#819966"));
#endif
    }
    const QString encoded = SonicThemeBridge::encode(chosen);
    QPalette restored;
    CHECK(SonicThemeBridge::apply(restored, encoded));
    for (auto group : SonicThemeBridge::groups) {
        for (auto role : SonicThemeBridge::roles)
            CHECK(restored.color(group, role) == chosen.color(group, role));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        CHECK(restored.color(group, QPalette::Accent) == chosen.color(group, QPalette::Accent));
#endif
    }
    const QPalette before = restored;
    CHECK(!SonicThemeBridge::apply(restored, encoded.chopped(1) + QStringLiteral("z")));
    CHECK(restored == before);
    // Native root-style fallback and palette inheritance in two independent windows.
    qputenv("ROX_QT_THEME_PALETTE", encoded.toLatin1());
    qputenv("ROX_QT_THEME_STYLE", "not-an-installed-style");
    RoxRootPalette::apply(app);
    CHECK(app.style() == testBase); // No forced fallback style.
    CHECK(app.style()->objectName().compare(QStringLiteral("windows"), Qt::CaseInsensitive) == 0);
    CHECK(app.styleSheet().isEmpty());
    RoxSessionTheme::applyEssoraScrollStyle(app);
    CHECK(dynamic_cast<EssoraScrollStyle *>(app.style()) != nullptr);
    CHECK(app.style()->objectName().compare(QStringLiteral("windows"), Qt::CaseInsensitive) == 0);
    CHECK(!RoxSessionTheme::genericScrollStyle(QStringLiteral("Breeze")));
    CHECK(!RoxSessionTheme::genericScrollStyle(QStringLiteral("Kvantum")));
    QStyle *style = app.style();
    RoxSessionTheme::applyEssoraScrollStyle(app);
    CHECK(app.style() == style); // Installing twice must not wrap again.
    // Geometry, page hit-testing and palette-aware painting in both axes.
    QStyleOptionSlider opt;
    opt.rect = QRect(0, 0, 14, 200);
    opt.orientation = Qt::Vertical;
    opt.minimum = 0;
    opt.maximum = 100;
    opt.pageStep = 25;
    opt.sliderPosition = opt.sliderValue = 50;
    opt.direction = Qt::LeftToRight;
    opt.upsideDown = false;
    opt.palette = app.palette();
    opt.state = QStyle::State_Enabled | QStyle::State_Active;
    opt.subControls = QStyle::SC_All;
    const auto cc = QStyle::CC_ScrollBar;
    const auto slider = QStyle::SC_ScrollBarSlider;
    CHECK(style->pixelMetric(QStyle::PM_ScrollBarExtent) == 14);
    CHECK(style->subControlRect(cc, &opt, QStyle::SC_ScrollBarAddLine).isEmpty());
    CHECK(style->subControlRect(cc, &opt, QStyle::SC_ScrollBarSubLine).isEmpty());
    const QRect handle = style->subControlRect(cc, &opt, slider);
    CHECK(handle == QRect(0, 80, 14, 40));
    CHECK(style->hitTestComplexControl(cc, &opt, handle.center()) == slider);
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(7, 5)) == QStyle::SC_ScrollBarSubPage);
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(7, 195)) == QStyle::SC_ScrollBarAddPage);
    // Qt's mouse press path supplies SC_None, unlike the paint path.
    opt.subControls = QStyle::SC_None;
    CHECK(style->hitTestComplexControl(cc, &opt, handle.center()) == slider);
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(7, 5)) == QStyle::SC_ScrollBarSubPage);
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(7, 195)) == QStyle::SC_ScrollBarAddPage);
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(-1, 100)) == QStyle::SC_None);
    opt.subControls = QStyle::SC_All;
    QImage image(opt.rect.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        style->drawComplexControl(cc, &opt, &painter);
    }
    CHECK(image.pixelColor(handle.center()).alpha() > 0);
    CHECK(image.pixelColor(0, handle.center().y()).alpha() == 0);
    const QColor painted = image.pixelColor(4, handle.center().y());
    const QColor accent = chosen.color(QPalette::Active, QPalette::Highlight);
    CHECK(qAbs(painted.red() - accent.red()) <= 2);
    CHECK(qAbs(painted.green() - accent.green()) <= 2);
    CHECK(qAbs(painted.blue() - accent.blue()) <= 2);
    opt.orientation = Qt::Horizontal;
    opt.rect = QRect(0, 0, 200, 14);
    opt.sliderPosition = 0;
    CHECK(style->subControlRect(cc, &opt, slider) == QRect(0, 0, 40, 14));
    opt.direction = Qt::RightToLeft;
    CHECK(style->subControlRect(cc, &opt, slider) == QRect(160, 0, 40, 14));
    CHECK(style->hitTestComplexControl(cc, &opt, QPoint(5, 7)) == QStyle::SC_ScrollBarAddPage);
    opt.upsideDown = true;
    CHECK(style->subControlRect(cc, &opt, slider) == QRect(0, 0, 40, 14));
    opt.maximum = opt.minimum;
    CHECK(style->subControlRect(cc, &opt, slider) == opt.rect);
    QWidget first;
    first.show();
    QApplication::processEvents();
    QWidget second;
    second.show();
    QApplication::processEvents();
    QScrollBar scrollbar(&second);
    CHECK(first.palette().color(QPalette::Window) == chosen.color(QPalette::Window));
    CHECK(second.palette().color(QPalette::Window) == first.palette().color(QPalette::Window));
    CHECK(scrollbar.palette().color(QPalette::Highlight) == chosen.color(QPalette::Highlight));
    CHECK(first.style() == second.style());
    QScrollBar genericVertical(Qt::Vertical);
    QScrollBar genericHorizontal(Qt::Horizontal);
    CHECK(checkMouseScroll(genericVertical, Qt::LeftToRight));
    CHECK(checkMouseScroll(genericHorizontal, Qt::LeftToRight));
    CHECK(checkMouseScroll(genericHorizontal, Qt::RightToLeft));
    // When executed as root, different snapshots must not share a socket.
    const QString themed = RoxIpc::filerServerName();
    const QString desktop = RoxIpc::desktopServerName();
    qputenv("ROX_QT_THEME_STYLE", "Fusion");
    const QString changed = RoxIpc::filerServerName();
    qunsetenv("ROX_QT_THEME_PALETTE");
    const QString plain = RoxIpc::filerServerName();
    if (geteuid() == 0 && !plain.isEmpty()) {
        CHECK(!themed.isEmpty() && themed != changed && changed != plain);
        CHECK(RoxIpc::desktopServerName() == desktop);
    } else {
        CHECK(themed == changed && changed == plain);
    }
    // Simulate the exact externally named LUVAREK style without depending
    // on an installed LUVAREK plugin. The app style must remain untouched.
    QStyle *external = QStyleFactory::create(QStringLiteral("Windows"));
    CHECK(external != nullptr);
    external->setObjectName(QStringLiteral("luvarek-external"));
    app.setStyle(external);
    app.setPalette(chosen);
    // Root must not replace a matching active external style just because its
    // object name is not registered with QStyleFactory.
    qputenv("ROX_QT_THEME_PALETTE", encoded.toLatin1());
    qputenv("ROX_QT_THEME_STYLE", "luvarek-external");
    RoxRootPalette::apply(app);
    CHECK(app.style() == external);
    CHECK(app.palette().color(QPalette::Window) == chosen.color(QPalette::Window));
    qunsetenv("ROX_QT_THEME_PALETTE");
    QWidget luvarekWindow;
    QScrollBar existing(Qt::Vertical, &luvarekWindow);
    RoxSessionTheme::applyEssoraScrollStyle(app);
    CHECK(app.style() == external);
    CHECK(RoxSessionTheme::scrollbarPolicyName(app) == QStringLiteral("essora-rounded"));
    CHECK(dynamic_cast<EssoraScrollStyle *>(existing.style()) != nullptr);
    QScrollBar later(Qt::Horizontal, &luvarekWindow);
    later.ensurePolished();
    CHECK(later.style() == existing.style());
    CHECK(luvarekWindow.style() == external);
    CHECK(later.palette().color(QPalette::Highlight) == chosen.color(QPalette::Highlight));
    CHECK(later.style()->pixelMetric(QStyle::PM_ScrollBarExtent) == 14);
    RoxSessionTheme::applyEssoraScrollStyle(app);
    CHECK(app.style() == external);
    CHECK(app.findChildren<QObject *>(QStringLiteral("rox-luvarek-scroll-policy"),
                                     Qt::FindDirectChildrenOnly).size() == 1);
    luvarekWindow.resize(240, 240);
    luvarekWindow.show();
    CHECK(checkMouseScroll(existing, Qt::LeftToRight));
    CHECK(checkMouseScroll(later, Qt::LeftToRight));
    CHECK(checkMouseScroll(later, Qt::RightToLeft));
    CHECK(!RoxSessionTheme::luvarekScrollStyle(QStringLiteral("Breeze")));
    CHECK(!RoxSessionTheme::luvarekScrollStyle(QStringLiteral("Kvantum")));
    return 0;
}
