#include "home_widgets.h"

#include "assistant/model_catalog.h"
#include "engine/office_engine.h"

#include <QDir>
#include <QToolButton>
#include <QHBoxLayout>
#include <algorithm>
#include <QEnterEvent>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QMouseEvent>
#include <QVariantAnimation>
#include <QWindow>

namespace openoffice {
namespace {

QString settingsKey() { return QStringLiteral("recent/documents"); }

// A soft shadow under a rounded card: a few widening, fainter outlines (no hard border).
void drawSoftShadow(QPainter& painter, const QRectF& rect, double radius, bool dark, double strength)
{
    painter.save();
    painter.setPen(Qt::NoPen);
    for (int i = 6; i >= 1; --i) {
        QColor shade = dark ? QColor(4, 6, 12) : QColor(18, 28, 45);
        shade.setAlphaF((dark ? 0.050 : 0.012) * strength * (7 - i) / 6.0);
        painter.setBrush(shade);
        painter.drawRoundedRect(rect.adjusted(-i * 0.8, -i * 0.4 + 2, i * 0.8, i * 1.2 + 2), radius + i, radius + i);
    }
    painter.restore();
}

QColor kindColour(CreateCard::Kind kind, const ThemeTokens& tokens)
{
    switch (kind) {
    case CreateCard::Kind::Spreadsheet: return tokens.sheetGreen;
    case CreateCard::Kind::Presentation: return tokens.slideAmber;
    default: return tokens.docBlue;
    }
}

QColor soft(QColor colour, double alpha)
{
    colour.setAlphaF(alpha);
    return colour;
}

QFont weighted(QFont font, int pixels, int weight)
{
    font.setPixelSize(pixels);
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

} // namespace

CreateCard::CreateCard(Kind kind, const QString& title, const QString& description, QWidget* parent)
    : QAbstractButton(parent), m_kind(kind), m_description(description)
{
    setText(title);
    setAccessibleName(title);
    setAccessibleDescription(description);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    connect(&m_jelly, &Spring2DAnimator::onUpdate, this, [this](double x, double y) { m_sx = x; m_sy = y; update(); });
    m_jelly.setImmediate(1, 1);
    m_enter = new QVariantAnimation(this);
    m_enter->setDuration(240);
    m_enter->setEasingCurve(QEasingCurve::OutCubic);
    m_enter->setStartValue(0.0); m_enter->setEndValue(1.0);
    connect(m_enter, &QVariantAnimation::valueChanged, this, [this](QVariant v) { m_entrance = v.toDouble(); update(); });
    m_delay.setSingleShot(true);
    connect(&m_delay, &QTimer::timeout, m_enter, [this] { m_enter->start(); });
    m_hover = new QVariantAnimation(this);
    m_hover->setDuration(240);
    m_hover->setEasingCurve(QEasingCurve::OutBack);
    connect(m_hover, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        m_lift = value.toDouble();
        update();
    });
}

void CreateCard::playEntrance(int delayMs)
{
    m_enter->stop(); m_delay.stop();
    m_entrance = motionDisabled() ? 1 : 0;
    if (!m_entrance) m_delay.start(delayMs);
    update();
}

void CreateCard::mousePressEvent(QMouseEvent* event)
{
    QAbstractButton::mousePressEvent(event);
    if (isDown() && !motionDisabled()) m_jelly.animateTo(1.025, 0.955);
}

void CreateCard::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_hovered && rect().contains(event->position().toPoint())) {
        animateHover(true);
        // When Qt skips the enter it also skips putting up this card's cursor (it stays an
        // arrow); put it up the way Qt does on an enter. The next widget's enter resets it.
        QWidget* native = internalWinId() ? this : nativeParentWidget();
        if (QWindow* handle = native ? native->windowHandle() : nullptr) handle->setCursor(cursor());
    }
    QAbstractButton::mouseMoveEvent(event);
}

void CreateCard::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && isDown() && hitButton(event->position().toPoint()))
        m_jelly.animateTo(1, 1, -0.6, 0.7);
    else
        m_jelly.animateTo(1, 1);
    QAbstractButton::mouseReleaseEvent(event);
}

void CreateCard::setDark(bool dark)
{
    m_dark = dark;
    update();
}

QSize CreateCard::sizeHint() const
{
    return {260, 188};
}

void CreateCard::enterEvent(QEnterEvent* event)
{
    animateHover(true);
    QAbstractButton::enterEvent(event);
}

void CreateCard::leaveEvent(QEvent* event)
{
    animateHover(false);
    QAbstractButton::leaveEvent(event);
}

void CreateCard::animateHover(bool on)
{
    if (on == m_hovered) return;
    m_hovered = on;
    m_hover->stop();
    if (motionDisabled()) { m_lift = on ? 1 : 0; update(); return; }
    m_hover->setStartValue(m_lift);
    m_hover->setEndValue(on ? 1.0 : 0.0);
    m_hover->start();
}

void CreateCard::paintEvent(QPaintEvent*)
{
    if (m_entrance < 1 && motionDisabled()) {
        m_delay.stop();
        m_enter->stop();
        m_entrance = 1;
    }
    const ThemeTokens& t = themeTokens(m_dark);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(m_entrance);
    painter.translate(0, 12 * (1 - m_entrance));
    const QPointF centre = QRectF(rect()).center();
    painter.translate(centre); painter.scale(m_sx, m_sy); painter.translate(-centre);
    const double lift = qBound(-0.2, m_lift, 1.3) * 3.0;
    const QRectF card = QRectF(rect()).adjusted(6, 4 - lift, -6, -8 - lift);
    drawSoftShadow(painter, card, 16, m_dark, 1.0 + m_lift);
    painter.setPen(Qt::NoPen);
    painter.setBrush(isEnabled() ? t.surface2 : t.surface1);
    painter.drawRoundedRect(card, 16, 16);
    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(t.focusOuter, 4.5));
        painter.drawRoundedRect(card.adjusted(-1, -1, 1, 1), 17, 17);
        painter.setPen(QPen(t.focusInner, 1.5));
        painter.drawRoundedRect(card, 16, 16);
        painter.setPen(Qt::NoPen);
    }
    const QColor colour = kindColour(m_kind, t);
    // The preview: a badge and a few plain shapes of the kind (no made-up text).
    const QRectF preview(card.left() + 20, card.top() + 20, card.width() - 40, 82);
    painter.setBrush(t.surface0);
    painter.drawRoundedRect(preview, 12, 12);
    const QString badge = m_kind == Kind::Spreadsheet ? QStringLiteral("XLSX")
        : m_kind == Kind::Presentation ? QStringLiteral("PPTX") : QStringLiteral("DOCX");
    painter.setFont(weighted(font(), 11, t.weightSemibold));
    const QFontMetricsF badgeMetrics(painter.font());
    const QRectF pill(preview.left() + 14, preview.top() + 12, badgeMetrics.horizontalAdvance(badge) + 18, 20);
    painter.setBrush(soft(colour, m_dark ? 0.15 : 0.10));
    painter.drawRoundedRect(pill, 10, 10);
    painter.setPen(colour);
    painter.drawText(pill, Qt::AlignCenter, badge);
    painter.setPen(Qt::NoPen);
    const QRectF shapes(preview.left() + 14, pill.bottom() + 10, preview.width() - 28, preview.bottom() - pill.bottom() - 20);
    if (m_kind == Kind::Text) {
        painter.setBrush(soft(colour, 0.55));
        painter.drawRoundedRect(QRectF(shapes.left(), shapes.top(), shapes.width() * 0.42, 6), 3, 3);
        painter.setBrush(t.surface3);
        painter.drawRoundedRect(QRectF(shapes.left(), shapes.top() + 12, shapes.width() * 0.84, 5), 2.5, 2.5);
        painter.drawRoundedRect(QRectF(shapes.left(), shapes.top() + 23, shapes.width() * 0.62, 5), 2.5, 2.5);
    } else if (m_kind == Kind::Spreadsheet) {
        const double cell = (shapes.width() - 12) / 4.0;
        for (int row = 0; row < 2; ++row)
            for (int column = 0; column < 4; ++column) {
                painter.setBrush(row == 0 ? soft(colour, 0.45) : t.surface3);
                painter.drawRoundedRect(QRectF(shapes.left() + column * (cell + 4), shapes.top() + row * 14, cell, 10), 3, 3);
            }
    } else {
        painter.setBrush(soft(colour, 0.45));
        painter.drawRoundedRect(QRectF(shapes.left(), shapes.top(), 34, 24), 5, 5);
        painter.setBrush(t.surface3);
        painter.drawRoundedRect(QRectF(shapes.left() + 44, shapes.top() + 3, shapes.width() * 0.5, 5), 2.5, 2.5);
        painter.drawRoundedRect(QRectF(shapes.left() + 44, shapes.top() + 14, shapes.width() * 0.32, 5), 2.5, 2.5);
    }
    // Title, one line about it, and the round "+" (filled with the accent under the mouse).
    const QRectF plus(card.right() - 20 - 28, card.bottom() - 20 - 28, 28, 28);
    painter.setPen(t.inkPrimary);
    painter.setFont(weighted(font(), 16, t.weightSemibold));
    painter.drawText(QRectF(card.left() + 20, preview.bottom() + 14, plus.left() - card.left() - 28, 22),
                     Qt::AlignLeft | Qt::AlignVCenter, text());
    painter.setPen(t.inkSecondary);
    painter.setFont(weighted(font(), 12, t.weightRegular));
    painter.drawText(QRectF(card.left() + 20, preview.bottom() + 38, plus.left() - card.left() - 28, 18),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(painter.font()).elidedText(m_description, Qt::ElideRight, int(plus.left() - card.left() - 28)));
    const double grown = qBound(0.0, m_lift, 1.0);
    QColor plate = t.surface0;
    if (grown > 0) plate = QColor::fromRgbF(plate.redF() + (t.accent.redF() - plate.redF()) * grown,
                                            plate.greenF() + (t.accent.greenF() - plate.greenF()) * grown,
                                            plate.blueF() + (t.accent.blueF() - plate.blueF()) * grown);
    painter.setPen(Qt::NoPen);
    painter.setBrush(plate);
    painter.drawEllipse(plus);
    painter.setPen(QPen(grown > 0.5 ? QColor(Qt::white) : t.inkSecondary, 1.7, Qt::SolidLine, Qt::RoundCap));
    painter.save();
    painter.translate(plus.center());
    painter.rotate(90 * grown);
    painter.drawLine(QPointF(-5, 0), QPointF(5, 0));
    painter.drawLine(QPointF(0, -5), QPointF(0, 5));
    painter.restore();
}

static QString recentPath(const QString& path)
{
    return QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
}

bool isPinnedDocument(const QString& path)
{
    return aiSettings().value("recent/pinned").toStringList().contains(recentPath(path), Qt::CaseInsensitive);
}

void togglePinnedDocument(const QString& path)
{
    auto settings = aiSettings();
    auto pins = settings.value("recent/pinned").toStringList();
    const auto clean = recentPath(path);
    if (!pins.removeIf([&](const QString& item) { return !item.compare(clean, Qt::CaseInsensitive); })
        && QFileInfo(clean).isFile()) pins.append(clean);
    settings.setValue("recent/pinned", pins);
}

QList<RecentDocument> recentDocuments()
{
    QList<RecentDocument> documents;
    QSettings settings = aiSettings();
    const QStringList entries = settings.value(settingsKey()).toStringList();
    const auto pins = settings.value("recent/pinned").toStringList();
    for (const QString& entry : entries) {
        const QString path = entry.section(QLatin1Char('|'), 1);
        const QDateTime opened = QDateTime::fromString(entry.section(QLatin1Char('|'), 0, 0), Qt::ISODate);
        if (QFileInfo(path).isFile()) documents.append({path, opened, pins.contains(path, Qt::CaseInsensitive)});
    }
    std::stable_sort(documents.begin(), documents.end(), [](const RecentDocument& a, const RecentDocument& b) {
        return a.pinned != b.pinned ? a.pinned : a.opened > b.opened;
    });
    return documents;
}

void rememberDocument(const QString& path)
{
    const QString clean = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (clean.isEmpty() || !QFileInfo(clean).isFile()) return;
    QSettings settings = aiSettings();
    QStringList entries = settings.value(settingsKey()).toStringList();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&clean](const QString& entry) {
        return entry.section(QLatin1Char('|'), 1).compare(clean, Qt::CaseInsensitive) == 0;
    }), entries.end());
    entries.prepend(QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char('|') + clean);
    const auto pins = settings.value("recent/pinned").toStringList();
    int unpinned = 0;
    entries.removeIf([&](const QString& entry) {
        return !pins.contains(entry.section('|', 1), Qt::CaseInsensitive) && ++unpinned > 12;
    });
    settings.setValue(settingsKey(), entries);
}

void forgetDocument(const QString& path)
{
    if (isPinnedDocument(path)) togglePinnedDocument(path);
    QSettings settings = aiSettings();
    QStringList entries = settings.value(settingsKey()).toStringList();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&path](const QString& entry) {
        return entry.section(QLatin1Char('|'), 1).compare(QDir::toNativeSeparators(path), Qt::CaseInsensitive) == 0;
    }), entries.end());
    settings.setValue(settingsKey(), entries);
}

RecentRow::RecentRow(const RecentDocument& document, QWidget* parent) : QAbstractButton(parent), m_document(document)
{
    setText(QFileInfo(document.path).fileName());
    setToolTip(document.path);
    setAccessibleName(text());
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 6, 0);
    auto* star = new QToolButton(this);
    m_pin = star;
    star->setObjectName("recentPinButton");
    star->setFixedSize(32, 32);
    star->setText(document.pinned ? "★" : "☆");
    star->setToolTip(document.pinned ? "取消置顶" : "置顶");
    star->setAccessibleName(star->toolTip());
    star->setFocusPolicy(Qt::StrongFocus);
    layout->addStretch();
    layout->addWidget(star);
    setDark(false);
}

void RecentRow::setDark(bool dark)
{
    m_dark = dark;
    const auto& t = themeTokens(dark);
    m_pin->setStyleSheet(QString("QToolButton { color:%1; background:transparent; border:none; font-size:19px; }"
                                 "QToolButton:hover,QToolButton:focus {color:%2;background:%3;border-radius:6px;}")
                             .arg((m_document.pinned ? t.accent : t.inkMuted).name(), t.accent.name(), t.surface3.name()));
    update();
}

QSize RecentRow::sizeHint() const
{
    return {400, 44};
}

void RecentRow::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void RecentRow::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void RecentRow::paintEvent(QPaintEvent*)
{
    const ThemeTokens& t = themeTokens(m_dark);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF row = QRectF(rect()).adjusted(0, 2, 0, -2);
    painter.setPen(Qt::NoPen);
    if (m_hovered || hasFocus()) {
        painter.setBrush(t.surface0);
        painter.drawRoundedRect(row, 8, 8);
    }
    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(t.focusInner, 1.5));
        painter.drawRoundedRect(row.adjusted(1, 1, -1, -1), 8, 8);
        painter.setPen(Qt::NoPen);
    }
    const DocumentKind kind = classifyFileName(m_document.path);
    const QColor colour = kind == DocumentKind::Spreadsheet ? t.sheetGreen
        : kind == DocumentKind::Presentation ? t.slideAmber
        : kind == DocumentKind::Pdf ? t.danger : t.docBlue;
    const QString badge = QFileInfo(m_document.path).suffix().toUpper();
    const QRectF mark(row.left() + 12, row.center().y() - 12, 42, 24);
    painter.setBrush(soft(colour, m_dark ? 0.15 : 0.10));
    painter.drawRoundedRect(mark, 6, 6);
    painter.setPen(colour);
    painter.setFont(weighted(font(), 10, t.weightSemibold));
    painter.drawText(mark, Qt::AlignCenter, badge.left(4));
    // Name, then its folder; the time it was last opened on the right (digits of equal width).
    const QString when = m_document.opened.isValid() ? m_document.opened.toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
    QFont times = weighted(font(), 12, t.weightRegular);
    times.setFeature(QFont::Tag("tnum"), 1);
    const double timeWidth = QFontMetricsF(times).horizontalAdvance(QStringLiteral("0000-00-00 00:00")) + 8;
    const double textLeft = mark.right() + 12;
    const double textWidth = row.right() - 46 - timeWidth - textLeft;
    painter.setPen(t.inkPrimary);
    painter.setFont(weighted(font(), 13, t.weightMedium));
    painter.drawText(QRectF(textLeft, row.top(), textWidth * 0.5, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(painter.font()).elidedText(text(), Qt::ElideRight, int(textWidth * 0.5)));
    painter.setPen(t.inkMuted);
    painter.setFont(weighted(font(), 12, t.weightRegular));
    const QString folder = QDir::toNativeSeparators(QFileInfo(m_document.path).absolutePath());
    painter.drawText(QRectF(textLeft + textWidth * 0.5 + 8, row.top(), textWidth * 0.5 - 8, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(painter.font()).elidedText(folder, Qt::ElideMiddle, int(textWidth * 0.5 - 8)));
    painter.setFont(times);
    painter.drawText(QRectF(row.right() - 46 - timeWidth, row.top(), timeWidth, row.height()), Qt::AlignRight | Qt::AlignVCenter, when);
}

} // namespace openoffice
