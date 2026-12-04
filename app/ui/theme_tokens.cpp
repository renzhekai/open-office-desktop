#include "theme_tokens.h"

namespace openoffice {
namespace {

QColor hsl(int hue, int saturation, double lightness, double alpha = 1.0)
{
    QColor color = QColor::fromHslF(hue / 360.0, saturation / 100.0, lightness / 100.0);
    color.setAlphaF(alpha);
    return color;
}

QColor rgba(int red, int green, int blue, double alpha)
{
    QColor color(red, green, blue);
    color.setAlphaF(alpha);
    return color;
}

ThemeTokens lightTokens()
{
    ThemeTokens t;
    t.surface0 = hsl(220, 22, 95.5);
    t.surface1 = hsl(220, 20, 93.5);
    t.surface2 = hsl(220, 30, 98.5);
    t.surface3 = hsl(220, 18, 90.8);
    t.paper = QColor(0xFF, 0xFF, 0xFF);
    t.inkPrimary = QColor(0x1D, 0x24, 0x34);
    t.inkSecondary = QColor(0x58, 0x62, 0x74);
    t.inkMuted = QColor(0x7D, 0x86, 0x96);
    t.hairline = rgba(25, 38, 64, 0.06);
    t.hairlineStrong = rgba(25, 38, 64, 0.11);
    t.accent = QColor(0x26, 0x63, 0xEB);
    t.accentHover = hsl(221, 86, 48);
    t.accentSoft = hsl(221, 86, 54, 0.10);
    t.docBlue = QColor(0x2F, 0x6B, 0xFF);
    t.sheetGreen = QColor(0x0F, 0x9D, 0x73);
    t.slideAmber = QColor(0xD9, 0x72, 0x26);
    t.ok = QColor(0x1E, 0x9E, 0x5A);
    t.warn = QColor(0xD9, 0x77, 0x06);
    t.danger = QColor(0xD6, 0x45, 0x45);
    t.focusInner = hsl(221, 86, 54, 0.85);
    t.focusOuter = hsl(221, 86, 54, 0.18);
    return t;
}

ThemeTokens darkTokens()
{
    ThemeTokens t;
    t.surface0 = QColor(0x16, 0x18, 0x1F);
    t.surface1 = QColor(0x1A, 0x1E, 0x26);
    t.surface2 = QColor(0x20, 0x25, 0x2F);
    t.surface3 = QColor(0x27, 0x2D, 0x39);
    t.paper = hsl(222, 13, 15.8);
    t.inkPrimary = QColor(0xE6, 0xEA, 0xF1);
    t.inkSecondary = QColor(0xA1, 0xA9, 0xB8);
    t.inkMuted = QColor(0x71, 0x7A, 0x8A);
    t.hairline = rgba(230, 238, 255, 0.06);
    t.hairlineStrong = rgba(230, 238, 255, 0.11);
    t.accent = QColor(0x4E, 0x8D, 0xFB);
    t.accentHover = hsl(217, 94, 70);
    t.accentSoft = hsl(217, 94, 64, 0.15);
    t.docBlue = QColor(0x63, 0x96, 0xFF);
    t.sheetGreen = QColor(0x2E, 0xCC, 0x96);
    t.slideAmber = QColor(0xF2, 0x9B, 0x56);
    t.ok = QColor(0x38, 0xD3, 0x7D);
    t.warn = QColor(0xFB, 0xBF, 0x24);
    t.danger = QColor(0xF8, 0x71, 0x71);
    t.focusInner = hsl(217, 94, 66, 0.90);
    t.focusOuter = hsl(217, 94, 64, 0.24);
    t.weightRegular = 360;
    t.weightMedium = 460;
    t.weightSemibold = 560;
    t.weightBold = 660;
    return t;
}

} // namespace

const ThemeTokens& themeTokens(bool dark)
{
    static const ThemeTokens light = lightTokens();
    static const ThemeTokens night = darkTokens();
    return dark ? night : light;
}

QString cssColor(const QColor& color)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(color.red()).arg(color.green()).arg(color.blue())
        .arg(QString::number(color.alphaF(), 'f', 3));
}

} // namespace openoffice
