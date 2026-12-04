#include "ui/motion_widgets.h"

#include "ui/assistant_art.h"
#include "ui/spring_physics.h"
#include "ui/theme_tokens.h"

#include <QEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <cmath>

namespace openoffice {

QString fadeHtmlTail(const QString& html, const QList<qreal>& alphas, const QColor& ink)
{
    if (alphas.isEmpty()) return html;
    struct Piece {
        int from;
        int length;
    };
    QList<Piece> visible; // positions of visible, non-space characters
    for (int i = 0; i < html.size();) {
        const QChar c = html.at(i);
        if (c == QLatin1Char('<')) {
            const int end = html.indexOf(QLatin1Char('>'), i);
            i = end < 0 ? html.size() : end + 1;
            continue;
        }
        int length = 1;
        if (c == QLatin1Char('&')) {
            const int end = html.indexOf(QLatin1Char(';'), i);
            if (end > i && end - i <= 10) length = end - i + 1;
        } else if (c.isHighSurrogate() && i + 1 < html.size()) {
            length = 2;
        }
        const QString piece = html.mid(i, length);
        if (!c.isSpace() && piece != QLatin1String("&nbsp;")) visible.append({i, length});
        i += length;
    }
    const int count = qMin<int>(alphas.size(), visible.size());
    if (count == 0) return html;
    QString out;
    out.reserve(html.size() + count * 40);
    int copied = 0;
    const int first = visible.size() - count;
    const int skip = alphas.size() - count; // more new characters than visible ones: use the newest
    for (int k = 0; k < count; ++k) {
        const Piece& piece = visible.at(first + k);
        out += html.mid(copied, piece.from - copied);
        QColor colour = ink;
        colour.setAlphaF(qBound<qreal>(0, alphas.at(skip + k), 1) * ink.alphaF());
        out += QStringLiteral("<span style=\"color:%1\">").arg(colour.name(QColor::HexArgb));
        out += html.mid(piece.from, piece.length);
        out += QStringLiteral("</span>");
        copied = piece.from + piece.length;
    }
    out += html.mid(copied);
    return out;
}

namespace {
QRectF springRect(const SpringAnimator* position, const SpringAnimator* size)
{
    const QPointF at = position->value();
    const QPointF extent = size->value();
    return QRectF(at, QSizeF(qMax<qreal>(0, extent.x()), qMax<qreal>(0, extent.y())));
}
} // namespace

SlidingHighlight::SlidingHighlight(QWidget* host) : QWidget(host)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    m_position = new SpringAnimator(springs::slide, 0.35, this);
    m_size = new SpringAnimator(springs::slide, 0.35, this);
    connect(m_position, &SpringAnimator::valueChanged, this, [this] { update(); });
    connect(m_size, &SpringAnimator::valueChanged, this, [this] { update(); });
    setGeometry(host->rect());
    host->installEventFilter(this);
    lower();
    show();
}

void SlidingHighlight::setColor(const QColor& color)
{
    m_color = color;
    update();
}

void SlidingHighlight::setRadius(qreal radius)
{
    m_radius = radius;
    update();
}

QRectF SlidingHighlight::highlightRect() const
{
    if (!m_placed) return {};
    return springRect(m_position, m_size);
}

void SlidingHighlight::track(QWidget* target, bool animate)
{
    if (target != m_target) {
        if (m_target) m_target->removeEventFilter(this);
        m_target = target;
        if (m_target) m_target->installEventFilter(this);
    }
    follow(animate);
}

void SlidingHighlight::follow(bool animate)
{
    lower();
    if (!m_target || !m_target->isVisibleTo(parentWidget())) {
        m_placed = false;
        update();
        return;
    }
    const QRectF target(m_target->mapTo(parentWidget(), QPoint(0, 0)), QSizeF(m_target->size()));
    if (!m_placed || !animate || !isVisible()) {
        m_position->setValue(target.topLeft());
        m_size->setValue(QPointF(target.width(), target.height()));
        m_placed = true;
        update();
        return;
    }
    m_position->animateTo(target.topLeft());
    m_size->animateTo(QPointF(target.width(), target.height()));
}

bool SlidingHighlight::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget()) {
        if (event->type() == QEvent::Resize) setGeometry(parentWidget()->rect());
        // A widget added later would otherwise sit below the highlight.
        if (event->type() == QEvent::ChildAdded)
            QTimer::singleShot(0, this, [this] { lower(); });
        if (event->type() == QEvent::LayoutRequest)
            QTimer::singleShot(0, this, [this] { follow(true); });
    } else if (watched == m_target) {
        switch (event->type()) {
        case QEvent::Move:
        case QEvent::Resize:
            follow(true);
            break;
        case QEvent::Show:
        case QEvent::Hide:
            follow(false);
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SlidingHighlight::paintEvent(QPaintEvent*)
{
    if (!m_placed || !m_color.isValid()) return;
    const QRectF box = highlightRect();
    if (box.isEmpty()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_color);
    painter.drawPath(art::continuousRoundedRect(box, qMin(m_radius, box.height() / 2)));
}

ListHighlight::ListHighlight(QListWidget* list) : QObject(list), m_list(list)
{
    m_position = new SpringAnimator(springs::slide, 0.35, this);
    m_size = new SpringAnimator(springs::slide, 0.35, this);
    connect(m_position, &SpringAnimator::valueChanged, m_list->viewport(), [this] { m_list->viewport()->update(); });
    connect(m_size, &SpringAnimator::valueChanged, m_list->viewport(), [this] { m_list->viewport()->update(); });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { follow(true); });
    m_list->viewport()->installEventFilter(this);
}

void ListHighlight::setColor(const QColor& color)
{
    m_color = color;
    m_list->viewport()->update();
}

QRectF ListHighlight::highlightRect() const
{
    if (!m_placed) return {};
    return springRect(m_position, m_size);
}

QRectF ListHighlight::rowRect() const
{
    QListWidgetItem* item = m_list->currentItem();
    if (!item) return {};
    // The rows keep a one-pixel gap above and below (the style sheet's item margin).
    return QRectF(m_list->visualItemRect(item)).adjusted(0, 1, 0, -1);
}

void ListHighlight::follow(bool animate)
{
    const QRectF target = rowRect();
    if (target.isEmpty()) {
        m_placed = false;
        m_list->viewport()->update();
        return;
    }
    if (!m_placed || !animate || !m_list->isVisible()) {
        m_position->setValue(target.topLeft());
        m_size->setValue(QPointF(target.width(), target.height()));
        m_placed = true;
        m_list->viewport()->update();
        return;
    }
    m_position->animateTo(target.topLeft());
    m_size->animateTo(QPointF(target.width(), target.height()));
}

bool ListHighlight::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_list->viewport()) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show) follow(false);
        if (event->type() == QEvent::Paint && m_placed && m_color.isValid()) {
            // Drawn first; the list then draws its rows (text) over it.
            QPainter painter(m_list->viewport());
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(m_color);
            const QRectF box = highlightRect();
            painter.drawPath(art::continuousRoundedRect(box, qMin(m_radius, box.height() / 2)));
        }
    }
    return QObject::eventFilter(watched, event);
}

namespace {
constexpr qreal kTrackWidth = 38;
constexpr qreal kTrackHeight = 22;
constexpr qreal kKnobInset = 2.5;
constexpr qreal kTextGap = 10;
} // namespace

LiquidSwitch::LiquidSwitch(const QString& text, QWidget* parent) : QCheckBox(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    m_spring = new SpringAnimator(springs::bounce, 0.002, this);
    connect(m_spring, &SpringAnimator::valueChanged, this, [this](const QPointF& value) {
        const qreal speed = std::abs(value.x() - m_knob) * 60; // knob widths per second, roughly
        m_knob = value.x();
        m_stretch = qBound<qreal>(0, speed / 8, 1);
        update();
    });
    connect(m_spring, &SpringAnimator::settled, this, [this] {
        m_stretch = 0;
        update();
    });
    m_spring->setValue(0.0);
}

// Every change of state reaches here, also one made with signals blocked.
void LiquidSwitch::checkStateSet()
{
    QCheckBox::checkStateSet();
    followState();
}

void LiquidSwitch::nextCheckState()
{
    QCheckBox::nextCheckState();
    followState();
}

void LiquidSwitch::followState()
{
    if (m_dragging) return;
    const qreal end = isChecked() ? 1.0 : 0.0;
    if (!isVisible()) {
        m_spring->setValue(end);
        m_stretch = 0;
        return;
    }
    m_spring->animateTo(end);
}

void LiquidSwitch::setDark(bool dark)
{
    m_dark = dark;
    update();
}

QSize LiquidSwitch::sizeHint() const
{
    const QFontMetrics metrics(font());
    const int textWidth = text().isEmpty() ? 0 : int(kTextGap) + metrics.horizontalAdvance(text());
    return QSize(int(kTrackWidth) + textWidth + 4, qMax(int(kTrackHeight) + 6, metrics.height() + 6));
}

QRectF LiquidSwitch::trackRect() const
{
    return QRectF(1, (height() - kTrackHeight) / 2.0, kTrackWidth, kTrackHeight);
}

bool LiquidSwitch::hitButton(const QPoint& position) const
{
    return rect().contains(position);
}

void LiquidSwitch::paintEvent(QPaintEvent*)
{
    const ThemeTokens& t = themeTokens(m_dark);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF track = trackRect();
    const qreal on = qBound<qreal>(0, m_knob, 1);
    const QColor off = t.surface3.darker(m_dark ? 80 : 108);
    QColor fill = isEnabled() ? QColor::fromRgbF(off.redF() + (t.accent.redF() - off.redF()) * on,
                                                 off.greenF() + (t.accent.greenF() - off.greenF()) * on,
                                                 off.blueF() + (t.accent.blueF() - off.blueF()) * on)
                              : t.surface3;
    if (hasFocus()) { // two rings, as the other inputs
        painter.setPen(Qt::NoPen);
        painter.setBrush(t.focusOuter);
        painter.drawRoundedRect(track.adjusted(-4, -4, 4, 4), (kTrackHeight + 8) / 2, (kTrackHeight + 8) / 2);
        painter.setBrush(t.focusInner);
        painter.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5), (kTrackHeight + 3) / 2, (kTrackHeight + 3) / 2);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(track, kTrackHeight / 2, kTrackHeight / 2);
    // The knob stretches along its path while it moves, then settles round.
    const qreal diameter = kTrackHeight - 2 * kKnobInset;
    const qreal stretch = (m_pressed ? 0.25 : 0) + m_stretch * 0.45;
    const qreal width = diameter * (1 + qMin<qreal>(stretch, 0.5));
    const qreal travel = kTrackWidth - 2 * kKnobInset - width;
    const qreal x = track.left() + kKnobInset + travel * qBound<qreal>(-0.08, m_knob, 1.08);
    const QRectF knob(x, track.top() + kKnobInset, width, diameter);
    painter.setBrush(QColor(0, 0, 0, m_dark ? 70 : 38));
    painter.drawRoundedRect(knob.translated(0, 0.8), diameter / 2, diameter / 2);
    painter.setBrush(isEnabled() ? QColor(Qt::white) : t.surface1);
    painter.drawRoundedRect(knob, diameter / 2, diameter / 2);
    if (!text().isEmpty()) {
        painter.setPen(isEnabled() ? palette().color(QPalette::WindowText) : t.inkMuted);
        painter.setFont(font());
        painter.drawText(QRectF(track.right() + kTextGap, 0, this->width() - track.right() - kTextGap, height()),
                         Qt::AlignLeft | Qt::AlignVCenter, text());
    }
}

void LiquidSwitch::mousePressEvent(QMouseEvent* event)
{
    QCheckBox::mousePressEvent(event);
    if (event->button() != Qt::LeftButton) return;
    m_pressed = true;
    m_dragging = false;
    m_pressX = event->position().x();
    m_pressKnob = m_knob;
    update();
}

void LiquidSwitch::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_pressed) {
        QCheckBox::mouseMoveEvent(event);
        return;
    }
    const qreal dx = event->position().x() - m_pressX;
    if (!m_dragging && std::abs(dx) > 3) m_dragging = true;
    if (m_dragging) { // the knob follows the pointer one to one
        const qreal travel = kTrackWidth - kTrackHeight;
        m_spring->setValue(qBound<qreal>(0, m_pressKnob + dx / travel, 1));
        m_stretch = 0.3;
        update();
    }
}

void LiquidSwitch::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_dragging) {
        m_pressed = false;
        QCheckBox::mouseReleaseEvent(event);
        update();
        return;
    }
    // Dropped: it ends on whichever side the knob is nearer.
    m_pressed = false;
    m_dragging = false;
    setDown(false);
    const bool on = m_knob >= 0.5;
    if (on != isChecked()) setChecked(on); // animates from where the knob was let go
    else m_spring->animateTo(on ? 1.0 : 0.0);
    event->accept();
}

} // namespace openoffice
