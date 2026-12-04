#pragma once

#include <QColor>
#include <QString>

namespace openoffice {

// The window's colours, light and dark (the design of frontend-v2-prototype/styles/tokens.css):
// surfaces one to three percent apart in lightness instead of borders, never pure black, one
// accent, and a colour for each kind of document.
struct ThemeTokens {
    QColor surface0; // the window's base
    QColor surface1; // side rail, title and status bars
    QColor surface2; // cards, docked panels
    QColor surface3; // hover, pills, insets
    QColor paper;
    QColor inkPrimary;
    QColor inkSecondary;
    QColor inkMuted;
    QColor hairline;       // the few lines that are structural
    QColor hairlineStrong;
    QColor accent;
    QColor accentHover;
    QColor accentSoft;     // selected and active backgrounds
    QColor docBlue;
    QColor sheetGreen;
    QColor slideAmber;
    QColor ok;
    QColor warn;
    QColor danger;
    QColor focusInner;     // the two rings of a focused control
    QColor focusOuter;
    int weightRegular = 400; // dark text is drawn a little lighter (weight -40)
    int weightMedium = 500;
    int weightSemibold = 600;
    int weightBold = 700;
};

const ThemeTokens& themeTokens(bool dark);

// "rgba(r, g, b, a)" for style sheets (QColor::name drops the alpha).
QString cssColor(const QColor& color);

} // namespace openoffice
