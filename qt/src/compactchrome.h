#pragma once

// Rox-Filer2-QT 1.0.19: building blocks of the optional "Compact" window
// layout (single toolbar, full-height sidebar, path and item count at the
// bottom). Everything here paints with the live QPalette, never with a style
// sheet, so the layout follows LUVAREK themes, qt6ct and root windows exactly
// like the classic layout does.

#include <QColor>
#include <QIcon>
#include <QWidget>

class QPalette;

namespace RoxCompact {

// Monochrome line icon from an embedded SVG, tinted at paint time with the
// palette's WindowText (HighlightedText when selected), so it follows light
// and dark themes without restarting. Falls back to the icon theme when the
// build has no QtSvg.
QIcon lineIcon(const QString &name, const QString &themeFallback);

// Hairline separator colour: WindowText blended into Base.
QColor separatorColor(const QPalette &palette);

// One pixel separator that paints separatorColor() (no QFrame bevels).
class HairLine final : public QWidget
{
public:
    explicit HairLine(Qt::Orientation orientation, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Qt::Orientation m_orientation;
};

} // namespace RoxCompact
