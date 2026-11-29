#pragma once

// Only validated literal colours, font and a system Qt style name cross the
// privilege boundary. Never apply user QSS or read the caller's home as root.
#include "themebridge.h"
#include "sessiontheme.h"
#include <QFont>

namespace RoxRootPalette {
inline void apply(QApplication &app)
{
    const QString encoded = qEnvironmentVariable("ROX_QT_THEME_PALETTE");
    QPalette checked(app.palette());
    if (!SonicThemeBridge::apply(checked, encoded)) return;
    const QString name = qEnvironmentVariable("ROX_QT_THEME_STYLE");
    // Styles whose appearance depends on private user configuration (Kvantum)
    // cannot safely be cloned into root. Keep the resolved system style there.
    const bool allowed = RoxSessionTheme::safeName(name) && !RoxSessionTheme::gtkName(name) &&
        !name.startsWith(QStringLiteral("kvantum"), Qt::CaseInsensitive) &&
        !RoxSessionTheme::genericScrollStyle(name);
    // An active platform style can have an object name which is not a factory
    // key (e.g. LUVAREK's external style). Keep it if it already matches.
    const bool alreadyActive = allowed && app.style() &&
        app.style()->objectName().compare(name, Qt::CaseInsensitive) == 0;
    if (!alreadyActive) {
        QStyle *style = allowed ? QStyleFactory::create(name) : nullptr;
        // Do not force a generic style when the inherited key is unavailable.
        if (style) app.setStyle(style);
    }
    // setStyle can reset the palette; apply all groups after the style.
    app.setPalette(checked);
    const QString inheritedFont = qEnvironmentVariable("ROX_QT_THEME_FONT");
    QFont font;
    if (!inheritedFont.isEmpty() && font.fromString(inheritedFont)) app.setFont(font);
}
} // namespace RoxRootPalette
