#include "assistant_ball.h"

#include "assistant_art.h"
#include "theme_tokens.h"
#include "spring_physics.h"

#include "assistant/markdown_html.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QStyleOptionButton>
#include <QTextDocument>
#include <QTextBoundaryFinder>
#include <QTextBlock>
#include <QAbstractTextDocumentLayout>
#include <QtMath>
#include <algorithm>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QTimer>

#include <cmath>
#include <QVBoxLayout>
#include <QVariantAnimation>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace openoffice {
namespace {

constexpr int kBall = 58;     // visible ball diameter
constexpr int kBox = 116;     // window square around the ball: aura, ring, hover growth
constexpr int kWidth = 500;   // expanded window
constexpr int kHeight = 580;
constexpr int kTextWidth = 330; // widest reply text in a bubble
constexpr int kCapsuleHeight = 46;

// Apple-inspired system colours (light / dark), chosen by this project.
struct Colors {
    QColor surface, hairline, text, secondary, chip, chipHover, bubble, accentA, accentB, ok, warn, quote, disabled,
        history, danger;
};

Colors colorsFor(bool dark)
{
    const auto& t = themeTokens(dark);
    return {t.surface2, t.hairline, t.inkPrimary, t.inkSecondary, t.surface2, t.surface3, t.surface2,
            t.accent, t.accentHover, t.ok, t.warn, t.surface0, t.inkMuted, t.surface1, t.danger};
}

// While an answer has not started: three dots that hop one after another, squashing as they
// land and stretching as they rise (0.15 s apart), and how long it has been, in digits of equal
// width. Nothing is made up about what the model is doing: it only says it is thinking.
class ThinkingDots final : public QWidget {
public:
    ThinkingDots(bool dark, QWidget* parent) : QWidget(parent), m_dark(dark)
    {
        setObjectName(QStringLiteral("assistantThinking"));
        setFixedHeight(38);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumWidth(40 + fontMetrics().horizontalAdvance(QStringLiteral("正在思考 · 000.0 秒")) + 12);
        m_clock.start();
        m_timer = new QTimer(this);
        m_timer->setInterval(16);
        connect(m_timer, &QTimer::timeout, this, [this] { update(); });
        refreshMotion();
    }
    void refreshMotion()
    {
        if (motionDisabled()) m_timer->stop();
        else m_timer->start();
        update();
    }
    void setText(const QString& text)
    {
        m_text = text;
        update();
    }
    QString text() const { return m_text; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal t = m_timer->isActive() ? m_clock.elapsed() / 1000.0 : 0;
        const QColor colours[3] = {QColor("#2F6BFF"), QColor("#0FB383"), QColor("#FF8633")};
        for (int i = 0; i < 3; ++i) {
            // A hop of 0.6 s: up on a sine, a short squash on landing.
            const qreal phase = std::fmod(t - i * 0.15 + 3.0, 0.9) / 0.9;
            const qreal hop = !m_timer->isActive() ? 0 : qMax<qreal>(0, std::sin(phase * 3.14159265358979 * 1.5));
            const qreal squash = !m_timer->isActive() ? 0 : (phase > 0.66 ? std::sin((phase - 0.66) / 0.34 * 3.14159265358979) : 0);
            const qreal width = 7 * (1 + 0.28 * squash - 0.12 * hop);
            const qreal height = 7 * (1 - 0.30 * squash + 0.16 * hop);
            const QPointF centre(6 + i * 12, 15 - hop * 6);
            QColor colour = colours[i];
            colour.setAlphaF(m_dark ? 0.95 : 0.85);
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour);
            painter.drawEllipse(QRectF(centre.x() - width / 2, centre.y() + 3.5 - height, width, height));
        }
        QFont font = this->font();
        font.setFeature(QFont::Tag("tnum"), 1);
        painter.setFont(font);
        const auto& tokens = themeTokens(m_dark);
        const double sweep = std::fmod(t * 90, width() + 80.0) - 40;
        QLinearGradient shine(sweep - 32, 0, sweep + 32, 0);
        shine.setColorAt(0, tokens.inkSecondary);
        shine.setColorAt(0.5, tokens.inkPrimary);
        shine.setColorAt(1, tokens.inkSecondary);
        painter.setPen(QPen(QBrush(shine), 1));
        painter.drawText(QRectF(40, 0, width() - 40, 22), Qt::AlignLeft | Qt::AlignVCenter, m_text);
        painter.setPen(Qt::NoPen);
        painter.setBrush(tokens.accent);
        for (int i = 0; i < 2; ++i) {
            painter.setOpacity(0.15 + 0.05 * std::sin(t * 3 + i));
            painter.drawRoundedRect(QRectF(40, 24 + i * 6, (width() - 48) * (0.82 - 0.27 * i), 3), 1.5, 1.5);
        }
    }

private:
    bool m_dark = false;
    QString m_text = QStringLiteral("正在思考");
    QElapsedTimer m_clock;
    QTimer* m_timer = nullptr;
};

QString rgba(const QColor& color)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue())
        .arg(QString::number(color.alphaF(), 'f', 3));
}

// A floating window activates normally; this also covers the case where Qt
// already counts it active while Win32 focus sits in the CEF editor window.
void claimKeyboardFocus(QWidget* widget)
{
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(widget->window()->winId());
    if (::GetFocus() != window) ::SetFocus(window);
#else
    Q_UNUSED(widget);
#endif
}

struct PanelCommand {
    QString word;
    QString usage;
    QString description;
};

const QList<PanelCommand>& panelCommands()
{
    static const QList<PanelCommand> commands{
        {QStringLiteral("新对话"), QStringLiteral("/新对话"), QStringLiteral("开始一个新对话；现在这个留在历史里")},
        {QStringLiteral("历史"), QStringLiteral("/历史"), QStringLiteral("查看、打开、重命名或删除以前的对话")},
    };
    return commands;
}

// Two clicks to delete: the first turns the button into "确认删除" for a few seconds.
void confirmTwice(QPushButton* button, const std::function<void()>& action)
{
    const QString resting = button->text();
    QObject::connect(button, &QPushButton::clicked, button, [button, resting, action] {
        if (button->property("armed").toBool()) {
            action();
            return;
        }
        button->setProperty("armed", true);
        button->setText(QStringLiteral("确认删除"));
        QTimer::singleShot(3000, button, [button, resting] {
            button->setProperty("armed", false);
            button->setText(resting);
        });
    });
}

QString slashExample(const QString& name)
{
    for (const SlashHint& hint : slashHints())
        if (hint.command == name) return hint.usage;
    return {};
}

class CopyFeedbackButton final : public QPushButton {
public:
    static constexpr int kCopyFeedbackHoldMs = 2500, kCopyFeedbackFadeMs = 380;
    CopyFeedbackButton(const QString& title, QWidget* parent) : QPushButton(title, parent)
    {
        setProperty("copyFeedbackState", "idle");
        hold.setSingleShot(true);
        hold.setTimerType(Qt::PreciseTimer);
        fade.setDuration(kCopyFeedbackFadeMs);
        fade.setStartValue(1.0); fade.setEndValue(0.0);
        connect(&fade, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) { alpha = value.toReal(); update(); });
        connect(&fade, &QVariantAnimation::finished, this, [this] { setProperty("copyFeedbackState", "idle"); update(); });
        connect(&hold, &QTimer::timeout, this, [this] { setProperty("copyFeedbackState", "fading"); fade.start(); });
        connect(&pop, &Spring2DAnimator::onUpdate, this, [this](double x, double y) { checkScale = x; plateScale = y; update(); });
        connect(this, &QPushButton::clicked, this, [this] {
            fade.stop(); alpha = 1;
            setProperty("copyFeedbackState", "copied");
            pop.setImmediate(0.45, 0.94); pop.animateTo(1, 1, 2.4);
            hold.start(kCopyFeedbackHoldMs);
        });
    }
protected:
    void paintEvent(QPaintEvent* event) override
    {
        if (alpha <= 0) { QPushButton::paintEvent(event); return; }
        QStyleOptionButton opt;
        initStyleOption(&opt);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF centre = QRectF(rect()).center();
        p.translate(centre); p.scale(plateScale, plateScale); p.translate(-centre);
        style()->drawControl(QStyle::CE_PushButtonBevel, &opt, &p, this);
        p.setOpacity(1 - alpha);
        style()->drawControl(QStyle::CE_PushButtonLabel, &opt, &p, this);
        p.setOpacity(alpha); p.translate(centre); p.scale(checkScale, checkScale);
        p.setPen(QPen(palette().color(foregroundRole()), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{-6, 0}, {-2, 4}, {6, -4}});
    }
private:
    Spring2DAnimator pop{kSpringPop};
    QTimer hold;
    QVariantAnimation fade;
    double alpha = 0, checkScale = 1, plateScale = 1;
};

// The QLabel owns the selectable text throughout. Only its transitional paint is replaced.
class StreamingReplyLabel final : public QLabel {
public:
    StreamingReplyLabel(const QString& text, QWidget* parent) : QLabel(text, parent)
    {
        setObjectName(QStringLiteral("assistantBody"));
        setTextFormat(Qt::PlainText);
        setWordWrap(true);
        document.setDocumentMargin(0);
        clock.start();
        frames.setParent(this);
        frames.setObjectName(QStringLiteral("streamingRevealTimer"));
        frames.setInterval(16);
        connect(&frames, &QTimer::timeout, this, [this] {
            if (clock.elapsed() >= deadline) settle();
            else update();
        });
    }
    void settle() { frames.stop(); cells.clear(); update(); }
    void finish() { deadline = qMin(deadline, clock.elapsed() + 120); }
    void appendVisual(const QString& content, qsizetype previousLength, bool rich)
    {
        const bool animate = !motionDisabled() && !selecting && !hasSelectedText();
        setTextFormat(rich ? Qt::RichText : Qt::PlainText);
        setText(content);
        if (!animate) { settle(); return; }
        document.setDefaultFont(font());
        if (rich) document.setHtml(content); else document.setPlainText(content);
        const QString plain = rich ? document.toPlainText() : content;
        qsizetype start = qMin(previousLength, plain.size());
        if (rich) {
            // Re-parsing Markdown can change the final block or table, not just append glyphs.
            start = 0;
            while (start < previous.size() && start < plain.size() && previous[start] == plain[start]) ++start;
            previous = plain;
        }
        const qint64 now = clock.elapsed();
        cells.erase(std::remove_if(cells.begin(), cells.end(), [&](const Cell& c) {
            return c.start >= start || now >= c.time + 90;
        }), cells.end());
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, plain);
        boundaries.setPosition(start);
        if (!boundaries.isAtBoundary()) start = qMax<qsizetype>(0, boundaries.toPreviousBoundary());
        if (rich && start == plain.size()) { settle(); return; }
        const qsizetype first = cells.size();
        for (qsizetype i = start, end; (end = boundaries.toNextBoundary()) >= 0; i = end)
            cells.append({int(i), int(end), now});
        if (cells.isEmpty()) return;
        const double interval = rich ? 0 : qMin(30.0, 260.0 / qMax<qsizetype>(1, cells.size() - first - 1));
        for (qsizetype i = first; i < cells.size(); ++i) cells[i].time += qRound((i - first) * interval);
        deadline = std::max_element(cells.cbegin(), cells.cend(), [](const Cell& a, const Cell& b) {
            return a.time < b.time;
        })->time + 90;
        frames.start(); update();
    }
protected:
    void mousePressEvent(QMouseEvent* e) override { selecting = true; settle(); QLabel::mousePressEvent(e); }
    void mouseReleaseEvent(QMouseEvent* e) override { QLabel::mouseReleaseEvent(e); selecting = false; }
    void paintEvent(QPaintEvent* event) override
    {
        if (!frames.isActive()) { QLabel::paintEvent(event); return; }
        const QRect area = contentsRect().adjusted(margin(), margin(), -margin(), -margin());
        document.setTextWidth(area.width());
        const int offset = alignment().testFlag(Qt::AlignVCenter) ? qMax(0, int((area.height() - document.size().height()) / 2)) : 0;
        QPainter p(this);
        p.translate(area.topLeft() + QPoint(0, offset));
        const QRect visible = event->rect().translated(-area.topLeft() - QPoint(0, offset));
        QRegion steady(visible), layers[8];
        const qint64 now = clock.elapsed();
        for (const Cell& c : cells) {
            const double progress = qBound(0.0, (now - c.time) / 90.0, 1.0);
            if (progress >= 1) continue;
            const QTextBlock block = document.findBlock(c.start);
            if (!block.isValid()) continue;
            const QRectF box = document.documentLayout()->blockBoundingRect(block);
            if (!box.intersects(visible)) continue;
            const int at = c.start - block.position();
            const QTextLine line = block.layout()->lineForTextPosition(at);
            if (!line.isValid()) continue;
            const double a = line.cursorToX(at), b = line.cursorToX(qMin(c.end - block.position(), int(block.length()-1)));
            QRect cell(qRound(box.x() + qMin(a,b)), qFloor(box.y()+line.y()), qAbs(qRound(box.x()+a)-qRound(box.x()+b)), qCeil(line.height()));
            if (cell.isEmpty()) continue;
            steady -= cell;
            if (progress > 0) layers[qMin(7, int(progress * 8))] += cell;
        }
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.palette = palette();
        ctx.palette.setColor(QPalette::Text, palette().color(foregroundRole()));
        ctx.clip = visible;
        auto draw = [&](const QRegion& region, double opacity, QPointF shift) {
            if (region.isEmpty()) return;
            p.save(); p.translate(shift); p.setClipRegion(region); p.setOpacity(opacity);
            document.documentLayout()->draw(&p, ctx); p.restore();
        };
        draw(steady, 1, {});
        for (int i = 0; i < 8; ++i) {
            const double a = (i + 0.5) / 8, remaining = 1-a;
            for (const QPointF dir : {QPointF(-1,0), QPointF(1,0), QPointF(0,1), QPointF(0,-1)})
                draw(layers[i], a * remaining * 0.12, dir * (4 * remaining));
            draw(layers[i], a, {0, 1.5 * remaining});
        }
    }
private:
    struct Cell { int start, end; qint64 time; };
    QList<Cell> cells;
    QString previous;
    QTextDocument document;
    QElapsedTimer clock;
    QTimer frames;
    qint64 deadline = 0;
    bool selecting = false;
};

QLabel* label(const QString& text, const char* name, QWidget* parent)
{
    auto* widget = new QLabel(text, parent);
    widget->setObjectName(QString::fromLatin1(name));
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    return widget;
}

// Rounded bubble: accent gradient for the person, frosted fill for replies.
class Bubble final : public QFrame {
public:
    Bubble(bool fromUser, const bool* dark, QWidget* parent)
        : QFrame(parent), m_user(fromUser), m_dark(dark)
    {
        setMaximumWidth(kTextWidth + 30);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    }

protected:
    // 行布局的可用宽度可能大于气泡。按气泡实际宽度计算换行后的高度。
    bool event(QEvent* event) override
    {
        const bool handled = QFrame::event(event);
        if ((event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize) && layout() && width() > 0) {
            const int needed = layout()->totalHeightForWidth(width());
            if (needed >= 0 && minimumHeight() != needed) setMinimumHeight(needed);
        }
        return handled;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF shape = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const Colors colors = colorsFor(*m_dark);
        if (m_user) {
            QLinearGradient fill(rect().topLeft(), rect().bottomRight());
            fill.setColorAt(0, colors.accentA);
            fill.setColorAt(1, colors.accentB);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
        } else {
            painter.setPen(QPen(colors.hairline, 1));
            painter.setBrush(colors.bubble);
        }
        painter.drawPath(art::continuousRoundedRect(shape, 18));
    }

private:
    bool m_user;
    const bool* m_dark;
};

// Quoted text sits on its own smooth-cornered surface inside the bubble.
class QuoteFrame final : public QFrame {
public:
    QuoteFrame(const bool* dark, QWidget* parent) : QFrame(parent), m_dark(dark) {}

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Colors colors = colorsFor(*m_dark);
        painter.setPen(QPen(colors.hairline, 1));
        painter.setBrush(colors.quote);
        painter.drawPath(art::continuousRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12));
    }

private:
    const bool* m_dark;
};

// Word-wrapped labels otherwise pick a narrow heuristic width; give each the
// width of its longest line, up to the bubble's limit.
void fitWidth(QLabel* label, int limit)
{
    QFont font = label->font();
    font.setPixelSize(13); // the bubble text size in the style sheet
    const QFontMetrics metrics(font);
    int widest = 0;
    for (const QString& line : label->text().split(QLatin1Char('\n')))
        widest = qMax(widest, metrics.horizontalAdvance(line));
    label->setMinimumWidth(qMin(widest + 6, qMin(235, limit)));
}

// 主行最多两个操作，更多操作与主行共用同一组 QAction 和互斥状态。
class CardButtons final : public QWidget {
public:
    explicit CardButtons(QWidget* parent) : QWidget(parent)
    {
        setObjectName("assistantActions");
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_row = new QHBoxLayout(this);
        m_row->setContentsMargins(0, 0, 0, 0);
        m_row->setSpacing(6);
        m_row->addStretch();
    }

    void add(const AssistantBall::ReplyAction& item, int index)
    {
        auto* action = new QAction(item.title, this);
        if (item.once) m_exclusive << action;
        connect(action, &QAction::triggered, this, [this, item] {
            if (item.once)
                for (auto* other : m_exclusive) other->setEnabled(false);
            if (item.run) item.run();
        });
        if (index < 2) {
            QPushButton* button = item.once ? new QPushButton(item.title, this) : new CopyFeedbackButton(item.title, this);
            button->setObjectName(index ? "assistantSecondary" : "assistantPrimary");
            button->setCursor(Qt::PointingHandCursor);
            connect(button, &QPushButton::clicked, action, &QAction::trigger);
            connect(action, &QAction::changed, button, [button, action] { button->setEnabled(action->isEnabled()); });
            m_row->insertWidget(index, button);
            return;
        }
        if (!m_more) {
            auto* more = new QPushButton("···", this);
            more->setObjectName("assistantCardMore");
            more->setToolTip("更多操作");
            more->setAccessibleName(more->toolTip());
            more->setCursor(Qt::PointingHandCursor);
            m_more = new QMenu(more);
            m_more->setObjectName("assistantCardMenu");
            connect(more, &QPushButton::clicked, m_more, [more, menu = m_more] {
                menu->popup(more->mapToGlobal(QPoint(0, more->height())));
            });
            m_row->insertWidget(2, more);
        }
        m_more->addAction(action);
    }

private:
    QHBoxLayout* m_row;
    QMenu* m_more = nullptr;
    QList<QAction*> m_exclusive;
};

class StatusMark final : public QWidget {
public:
    StatusMark(bool ok, bool completed, const Colors& colors, QWidget* parent)
        : QWidget(parent), m_ok(ok && completed), m_info(ok && !completed), m_color(!ok ? colors.danger : completed ? colors.ok : colors.accentA)
    {
        setFixedSize(16, 16);
        setObjectName(QStringLiteral("assistantStatusMark"));
        setAccessibleName(!ok ? QStringLiteral("失败") : completed ? QStringLiteral("成功") : QStringLiteral("提示"));
    }

    void fail(const Colors& colors)
    {
        m_ok = m_info = false;
        m_color = colors.danger;
        setAccessibleName(QStringLiteral("失败"));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_color);
        painter.drawEllipse(QRectF(0.5, 0.5, 15, 15));
        painter.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (m_ok) {
            painter.drawPolyline(QPolygonF{{4.6, 8.2}, {7.0, 10.6}, {11.4, 5.6}});
        } else if (m_info) {
            painter.drawPoint(QPointF(8, 4.5));
            painter.drawLine(QPointF(8, 7.4), QPointF(8, 11.4));
        } else {
            painter.drawLine(QPointF(8, 4.4), QPointF(8, 8.8));
            painter.drawPoint(QPointF(8, 11.4));
        }
    }

private:
    bool m_ok, m_info;
    QColor m_color;
};

} // namespace

// Circular send button with an up arrow; dips when pressed, springs back.
class SendButton final : public QAbstractButton {
public:
    explicit SendButton(QWidget* parent) : QAbstractButton(parent)
    {
        setFixedSize(32, 32);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(QStringLiteral("发送"));
        setToolTip(QStringLiteral("发送（Enter）"));
        connect(&pop, &Spring2DAnimator::onUpdate, this, [this](double x, double y) { morph = x; scale = y; update(); });
        connect(&bounce, &Spring2DAnimator::onUpdate, this, [this](double x) { pressScale = x; update(); });
        pop.setImmediate(0, 1);
        bounce.setImmediate(1, 0);
        connect(this, &QAbstractButton::pressed, this, [this] { bounce.animateTo(0.86, 0); });
        connect(this, &QAbstractButton::released, this, [this] { bounce.animateTo(1, 0); });
    }
    void setColors(const Colors& colors)
    {
        m_colors = colors;
        update();
    }
    void setStopMode(bool stop)
    {
        if (m_stop == stop) return;
        m_stop = stop;
        pop.setImmediate(morph, 0.78);
        pop.animateTo(stop ? 1 : 0, 1);
        setAccessibleName(stop ? QStringLiteral("停止") : QStringLiteral("发送"));
        setToolTip(stop ? QStringLiteral("停止回答") : QStringLiteral("发送（Enter）"));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPointF c = QRectF(rect()).center();
        painter.translate(c);
        painter.scale(scale * pressScale, scale * pressScale);
        painter.translate(-c);
        painter.setPen(Qt::NoPen);
        if (isEnabled()) {
            QLinearGradient fill(rect().topLeft(), rect().bottomRight());
            auto blend = [&](QColor from) {
                const double p = qBound(0.0, morph, 1.0);
                const QColor to = m_colors.danger;
                return QColor::fromRgbF(from.redF() * (1-p) + to.redF()*p, from.greenF()*(1-p) + to.greenF()*p,
                                        from.blueF()*(1-p) + to.blueF()*p);
            };
            fill.setColorAt(0, blend(m_colors.accentA));
            fill.setColorAt(1, blend(m_colors.accentB));
            painter.setBrush(fill);
        } else {
            painter.setBrush(m_colors.disabled);
        }
        painter.drawEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
        if (morph > 0) {
            painter.setOpacity(qMin(1.0, morph));
            painter.setBrush(Qt::white);
            painter.drawPath(art::continuousRoundedRect(QRectF(c.x() - 5.5, c.y() - 5.5, 11, 11), 2.5));
        }
        painter.setOpacity(qBound(0.0, 1.0 - morph, 1.0));
        painter.setPen(QPen(Qt::white, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(QPointF(c.x(), c.y() + 6.5), QPointF(c.x(), c.y() - 6));
        painter.drawPolyline(QPolygonF{{c.x() - 5, c.y() - 1}, {c.x(), c.y() - 6}, {c.x() + 5, c.y() - 1}});
    }

private:
    Colors m_colors = colorsFor(false);
    bool m_stop = false;
    double morph = 0, scale = 1, pressScale = 1;
    Spring2DAnimator pop{kSpringPop}, bounce{kSpringBounce};
};

AssistantBall::AssistantBall(QWidget* anchor)
    : QWidget(anchor, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), m_anchor(anchor)
{
    setObjectName(QStringLiteral("assistantBall"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("助手"));
    setAccessibleDescription(QStringLiteral("点按展开助手；拖动可移动位置。"));
    resize(kBox, kBox);

    m_content = new QWidget(this);
    m_content->setObjectName(QStringLiteral("assistantContent"));
    m_content->hide();

    m_scroll = new QScrollArea(m_content);
    m_scroll->setObjectName(QStringLiteral("assistantScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    auto* list = new QWidget(m_scroll);
    list->setObjectName(QStringLiteral("assistantMessages"));
    list->setAutoFillBackground(false);
    list->installEventFilter(this); // the history card follows the content height
    m_messages = new QVBoxLayout(list);
    m_messages->setContentsMargins(4, 4, 4, 4);
    m_messages->setSpacing(10);
    m_messages->addStretch(1); // moved by setMessageFlow so replies sit next to the capsule

    m_welcome = new QWidget(list);
    m_welcome->setObjectName(QStringLiteral("assistantWelcome"));
    auto* welcome = new QVBoxLayout(m_welcome);
    welcome->setContentsMargins(16, 14, 16, 14);
    welcome->setSpacing(8);
    welcome->addWidget(label(QStringLiteral("有什么可以帮你？"), "assistantHeadline", m_welcome));
    m_caption = label(QStringLiteral("正在检测模型，可直接输入指令"), "assistantCaption", m_welcome);
    m_caption->setWordWrap(false);
    welcome->addWidget(m_caption);
    m_messages->addWidget(m_welcome);
    m_scroll->setWidget(list);
    auto* scroll = m_scroll->verticalScrollBar();
    m_scrollAnimation = new QVariantAnimation(this);
    m_scrollAnimation->setEasingCurve(QEasingCurve::OutCubic);
    m_scrollAnimation->setDuration(145);
    connect(m_scrollAnimation, &QVariantAnimation::valueChanged, scroll, [scroll](const QVariant& value) {
        scroll->setValue(value.toInt());
    });
    connect(scroll, &QScrollBar::actionTriggered, this, [this, scroll](int) {
        if (m_messagesPage) return;
        m_scrollAnimation->stop();
        m_followBottom = scroll->sliderPosition() >= scroll->maximum() - 2;
    });
    connect(scroll, &QScrollBar::rangeChanged, this, [this] { followBottom(); });

    // Quick actions next to the capsule: what they act on, then the chips.
    m_actionBar = new QWidget(m_content);
    m_actionBar->setObjectName(QStringLiteral("assistantActionBar"));
    auto* bar = new QVBoxLayout(m_actionBar);
    bar->setContentsMargins(6, 2, 6, 2);
    bar->setSpacing(6);
    auto* contextRow = new QHBoxLayout;
    contextRow->setSpacing(2);
    m_actionContext = label(QString(), "assistantContext", m_actionBar);
    m_actionContext->setWordWrap(false);
    contextRow->addWidget(m_actionContext, 1);
    // Which model answers: a list to switch, grouped 本机 / 云端 / Ollama.
    m_modelButton = new QPushButton(QStringLiteral("模型"), m_actionBar);
    m_modelButton->setObjectName(QStringLiteral("assistantLink"));
    m_modelButton->setCursor(Qt::PointingHandCursor);
    m_modelButton->setToolTip(QStringLiteral("切换模型：本机模型、云端模型"));
    m_modelButton->setMaximumWidth(120);
    contextRow->addWidget(m_modelButton);
    connect(m_modelButton, &QPushButton::clicked, this, [this] {
        if (!m_working) showModelMenu();
    });
    m_newConversation = new QPushButton(QStringLiteral("新对话"), m_actionBar);
    m_history = new QPushButton(QStringLiteral("历史"), m_actionBar);
    for (QPushButton* link : {m_newConversation, m_history}) {
        link->setObjectName(QStringLiteral("assistantLink"));
        link->setCursor(Qt::PointingHandCursor);
        contextRow->addWidget(link);
    }
    m_dockButton = new QPushButton(QStringLiteral("停靠"), m_actionBar);
    m_dockButton->setObjectName(QStringLiteral("assistantLink"));
    m_dockButton->setCursor(Qt::PointingHandCursor);
    m_dockButton->setToolTip(QStringLiteral("停靠到窗口右侧"));
    contextRow->addWidget(m_dockButton);
    connect(m_dockButton, &QPushButton::clicked, this, [this] { emit dockRequested(true); });
    m_newConversation->setToolTip(QStringLiteral("开始一个新对话（/新对话）"));
    m_history->setToolTip(QStringLiteral("以前的对话（/历史）"));
    connect(m_newConversation, &QPushButton::clicked, this, [this] {
        if (!m_working) emit newConversationRequested();
    });
    connect(m_history, &QPushButton::clicked, this, [this] {
        if (m_listShown) hideConversationList();
        else if (!m_working) emit conversationListRequested();
    });
    bar->addLayout(contextRow);
    m_actionRows = new QVBoxLayout;
    m_actionRows->setSpacing(6);
    bar->addLayout(m_actionRows);
    m_actionBar->installEventFilter(this);

    m_dockHeader = new QWidget(m_content);
    m_dockHeader->setObjectName(QStringLiteral("assistantDockHeader"));
    auto* header = new QHBoxLayout(m_dockHeader);
    header->setContentsMargins(52, 8, 12, 6);
    header->addWidget(label(QStringLiteral("AI 助手"), "assistantHeadline", m_dockHeader));
    header->addStretch(1);
    auto* floatButton = new QPushButton(QStringLiteral("浮出"), m_dockHeader);
    floatButton->setObjectName(QStringLiteral("assistantLink"));
    floatButton->setCursor(Qt::PointingHandCursor);
    floatButton->setToolTip(QStringLiteral("改成悬浮球"));
    header->addWidget(floatButton);
    connect(floatButton, &QPushButton::clicked, this, [this] { emit dockRequested(false); });
    m_dockHeader->hide();

    m_input = new QLineEdit(m_content);
    m_input->setObjectName(QStringLiteral("assistantInput"));
    m_input->setAccessibleName(QStringLiteral("助手输入框"));
    m_idlePlaceholder = QStringLiteral("输入指令，如 /插入 你好");
    m_input->setPlaceholderText(m_idlePlaceholder);
    m_input->setFrame(false);
    m_input->setMaxLength(20000 + 8); // the insert limit plus the command word
    connect(m_input, &QLineEdit::returnPressed, this, &AssistantBall::submit);
    connect(m_input, &QLineEdit::textChanged, this, &AssistantBall::updateSendState);
    connect(m_input, &QLineEdit::textChanged, this, &AssistantBall::updateSlashList);
    m_input->installEventFilter(this); // arrow keys, Tab and Enter for the "/" list

    // The "/" list: every command with what it does, narrowed as the person types.
    m_slashList = new QListWidget(m_content);
    m_slashList->setObjectName(QStringLiteral("assistantSlashList"));
    m_slashList->setFocusPolicy(Qt::NoFocus); // typing stays in the capsule
    m_slashList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_slashList->setUniformItemSizes(true);
    m_slashList->hide();
    connect(m_slashList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        m_slashList->setCurrentItem(item);
        acceptSlash(true);
    });

    // The conversation list takes the bubbles' place in the scroll area while shown.
    m_listPage = new QWidget(m_content);
    m_listPage->setObjectName(QStringLiteral("assistantConversations"));
    m_listPage->hide();
    m_listPage->installEventFilter(this);
    m_listRows = new QVBoxLayout(m_listPage);
    m_listRows->setContentsMargins(4, 4, 4, 4);
    m_listRows->setSpacing(8);
    m_send = new SendButton(m_content);
    connect(m_send, &QAbstractButton::clicked, this, &AssistantBall::submit);

    m_waitTimer = new QTimer(this);
    m_waitTimer->setInterval(1000);
    connect(m_waitTimer, &QTimer::timeout, this, &AssistantBall::updateWaitText);

    m_timer = new QTimer(this);
    m_timer->setInterval(33);
    connect(m_timer, &QTimer::timeout, this, &AssistantBall::tick);

    m_expandAnimation = new QVariantAnimation(this);
    connect(m_expandAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        m_progress = value.toReal();
        layoutContent();
        update();
    });
    m_scaleAnimation = new Spring2DAnimator(kSpringBounce, this);
    connect(m_scaleAnimation, &Spring2DAnimator::onUpdate, this, [this](double x) { m_scale = x; update(); });
    m_scaleAnimation->setImmediate(1, 0);
    m_jelly = new Spring2DAnimator(kSpringJelly, this);
    connect(m_jelly, &Spring2DAnimator::onUpdate, this, [this](double x, double y) {
        m_stretch = x; m_squash = y; update();
    });
    m_jelly->setImmediate(1, 1);
    m_snapAnimation = new Spring2DAnimator(kSpringDrag, this);
    connect(m_snapAnimation, &Spring2DAnimator::onUpdate, this, [this](double x, double y) { move(qRound(x), qRound(y)); });

    applyStyle();
    updateSendState();
}

QRect AssistantBall::anchorArea() const
{
    QWidget* area = m_area ? m_area.data() : m_anchor.data();
    if (!area) return {};
    if (!m_area)
        if (auto* window = qobject_cast<QMainWindow*>(area); window && window->centralWidget())
            area = window->centralWidget();
    return QRect(area->mapToGlobal(QPoint(0, 0)), area->size());
}

QPoint AssistantBall::clampToArea(const QPoint& centre) const
{
    const QRect area = anchorArea();
    const int margin = kBall / 2 + 8;
    const int right = qMax(area.left() + margin, area.right() - margin);
    const int bottom = qMax(area.top() + margin, area.bottom() - margin);
    return {qBound(area.left() + margin, centre.x(), right), qBound(area.top() + margin, centre.y(), bottom)};
}

QPoint AssistantBall::restingCentre() const
{
    const QRect area = anchorArea();
    return clampToArea(area.topLeft() + QPoint(qRound(m_position.x() * area.width()),
                                                qRound(m_position.y() * area.height())));
}

QRectF AssistantBall::ballBox() const
{
    if (m_docked) return QRectF(14, 9, 30, 30);
    if (width() <= kBox) return QRectF(0, 0, kBox, kBox);
    const qreal top = m_openUp ? height() - kBox : 0;
    return m_dockRight ? QRectF(width() - kBox, top, kBox, kBox) : QRectF(0, top, kBox, kBox);
}

QRectF AssistantBall::capsuleRect() const
{
    if (m_docked) return QRectF(12, height() - 12 - kCapsuleHeight, width() - 24, kCapsuleHeight);
    if (width() <= kBox) return {};
    // The capsule grows out of the ball; the spring may overshoot slightly.
    const qreal full = width() - kBox - 10;
    const qreal span = qMax<qreal>(0, full * qMin<qreal>(m_progress, 1.04));
    const qreal centreY = m_openUp ? height() - kBox / 2.0 : kBox / 2.0;
    const qreal top = centreY - kCapsuleHeight / 2.0;
    return m_dockRight ? QRectF(width() - kBox + 2 - span, top, span, kCapsuleHeight)
                       : QRectF(kBox - 2, top, span, kCapsuleHeight);
}

QRectF AssistantBall::historyRect() const
{
    if (m_docked || !m_expanded || !m_scroll->isVisible() || !m_scroll->widget()) return {};
    // One card for the quick actions and the conversation: as tall as the
    // conversation's content (up to the scroll area), growing away from the capsule.
    const QRect scroll = m_scroll->geometry().translated(m_content->pos());
    const QRect bar = m_actionBar->geometry().translated(m_content->pos());
    const int content = m_scroll->widget()->layout()->sizeHint().height();
    const int shown = qMin(scroll.height(), content);
    const qreal top = m_openUp ? scroll.bottom() + 1 - shown - 8 : bar.top() - 8;
    const qreal bottom = m_openUp ? bar.bottom() + 9 : scroll.top() + shown + 8;
    return QRectF(scroll.left() - 8, top, scroll.width() + 12, bottom - top);
}

bool AssistantBall::eventFilter(QObject* watched, QEvent* event)
{
    // Esc while renaming a conversation keeps the old name (and the capsule open).
    if (event->type() == QEvent::KeyPress && watched->objectName() == QStringLiteral("assistantRename")
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        auto* editor = static_cast<QWidget*>(watched);
        if (QWidget* card = editor->parentWidget())
            if (auto* title = card->findChild<QLabel*>(QStringLiteral("assistantBubbleTitle"))) title->show();
        editor->hide();
        editor->deleteLater();
        return true;
    }
    if (watched == m_input && event->type() == QEvent::KeyPress && m_slashList->isVisible()) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        const int rows = m_slashList->count();
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            const int step = key == Qt::Key_Down ? 1 : rows - 1;
            m_slashList->setCurrentRow((qMax(0, m_slashList->currentRow()) + step) % rows);
            return true;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Return || key == Qt::Key_Enter) {
            acceptSlash(key != Qt::Key_Tab);
            return true;
        }
        if (key == Qt::Key_Escape) {
            m_slashList->hide();
            return true;
        }
    }
    if (watched == m_scroll->widget() && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize))
        QTimer::singleShot(0, this, [this] { update(); });
    // The bar is placed by hand, so a change in what it holds (new chips, a new font) must move it.
    if (watched == m_actionBar && event->type() == QEvent::LayoutRequest)
        QTimer::singleShot(0, this, [this] {
            if (m_expanded) layoutContent();
            update();
        });
    return QWidget::eventFilter(watched, event);
}

void AssistantBall::placeAround(const QPoint& ballCentre)
{
    if (m_docked) {
        setGeometry(anchorArea());
        return;
    }
    if (!m_expanded) {
        setGeometry(QRect(ballCentre - QPoint(kBox / 2, kBox / 2), QSize(kBox, kBox)));
        return;
    }
    const int localY = m_openUp ? kHeight - kBox / 2 : kBox / 2;
    const QPoint local(m_dockRight ? kWidth - kBox / 2 : kBox / 2, localY);
    setGeometry(QRect(ballCentre - local, QSize(kWidth, kHeight)));
}

void AssistantBall::layoutContent()
{
    if (m_docked) {
        // A panel: header, the conversation, the quick actions, the input at the foot.
        m_content->setGeometry(rect());
        m_dockHeader->setGeometry(0, 0, width(), 48);
        const QRectF capsule = capsuleRect();
        const int send = 32;
        m_send->setGeometry(QRect(qRound(capsule.right()) - send - 7, qRound(capsule.center().y()) - send / 2, send, send));
        m_send->show();
        m_input->setGeometry(capsule.adjusted(18, 8, -(send + 14), -8).toRect());
        m_input->show();
        const int barHeight = m_actionBar->sizeHint().height();
        const int barTop = qRound(capsule.top()) - 10 - barHeight;
        m_actionBar->setGeometry(QRect(10, barTop, width() - 20, barHeight));
        m_actionBar->show();
        m_scroll->setGeometry(QRect(10, 52, width() - 20, qMax(0, barTop - 6 - 52)));
        if (m_slashList->isVisible()) placeSlashList();
        return;
    }
    // The content never covers the ball, so the ball keeps hover and drag.
    const QRect content = m_dockRight ? QRect(0, 0, qMax(0, width() - kBox + 6), height())
                                      : QRect(kBox - 6, 0, qMax(0, width() - kBox + 6), height());
    m_content->setGeometry(content);
    const QRectF capsule = capsuleRect().translated(-content.topLeft());
    const int send = 32;
    m_send->setGeometry(QRect(qRound(capsule.right()) - send - 7, qRound(capsule.center().y()) - send / 2, send, send));
    m_send->setVisible(capsule.width() > send + 24);
    m_input->setGeometry(capsule.adjusted(18, 8, -(send + 14), -8).toRect());
    m_input->setVisible(capsule.width() > 120);
    // Replies sit on the far side of the capsule from the window edge it is near;
    // the quick actions sit between them and the capsule.
    const int left = m_dockRight ? 10 : 0;
    const int width = content.width() - 10;
    const int barHeight = m_actionBar->sizeHint().height();
    const int barTop = m_openUp ? qRound(capsule.top()) - 12 - barHeight : qRound(capsule.bottom()) + 12;
    m_actionBar->setGeometry(QRect(left, barTop, width, barHeight));
    m_actionBar->setVisible(m_progress > 0.3);
    const int top = m_openUp ? 10 : barTop + barHeight + 4;
    const int bottom = m_openUp ? barTop - 4 : height() - 10;
    const int reveal = qRound(qMax(0, bottom - top) * qBound(0.0, m_progress, 1.0));
    m_scroll->setGeometry(QRect(left, m_openUp ? bottom - reveal : top, width, reveal));
    if (m_slashList->isVisible()) placeSlashList();
}

void AssistantBall::setDocked(bool docked)
{
    if (m_docked == docked) {
        if (docked) placeAround({});
        return;
    }
    m_docked = docked;
    m_dockHeader->setVisible(docked);
    m_dockButton->setVisible(!docked);
    m_expandAnimation->stop();
    m_snapAnimation->stop();
    if (docked) {
        m_expanded = true;
        m_progress = 1.0;
        m_openUp = true;
        setMessageFlow(true);
        m_content->show();
        placeAround({});
        layoutContent();
        if (isVisible()) {
            raise();
            emit opened();
        }
    } else {
        m_expanded = false;
        m_progress = 0;
        m_content->hide();
        placeAround(restingCentre());
    }
    fitContext();
    update();
}

void AssistantBall::setBallVisible(bool visible)
{
    if (m_docked) { // the panel stays open; it only shows and hides with the document page
        if (!visible) {
            hide();
            return;
        }
        placeAround({});
        layoutContent();
        show();
        raise();
        emit opened();
        return;
    }
    if (!visible) {
        if (m_expanded) {
            m_expandAnimation->stop();
            m_expanded = false;
            m_progress = 0;
            m_content->hide();
        }
        hide();
        return;
    }
    placeAround(restingCentre());
    show();
    raise();
}

void AssistantBall::followAnchor()
{
    if (m_docked) {
        if (isVisible()) placeAround({});
        return;
    }
    if (!isVisible() || m_dragging) return;
    m_snapAnimation->stop();
    placeAround(restingCentre());
}

void AssistantBall::expand()
{
    if (m_docked) {
        if (!isVisible()) setBallVisible(true);
        raise();
        activateWindow();
        m_input->setFocus();
        claimKeyboardFocus(m_input);
        return;
    }
    if (m_expanded) return;
    if (!isVisible()) setBallVisible(true);
    const QPoint centre = mapToGlobal(ballBox().center().toPoint());
    const QRect area = anchorArea();
    // Open toward the page: left of a ball on the right half, and downward
    // when there is no room for the replies above it.
    m_dockRight = centre.x() >= area.center().x();
    m_openUp = centre.y() - area.top() >= kHeight - kBox / 2 || area.height() < kHeight;
    setMessageFlow(m_openUp);
    m_expanded = true;
    placeAround(centre);
    m_content->show();
    m_expandAnimation->stop();
    if (motionDisabled()) {
        m_progress = 1.0;
        layoutContent();
    } else {
        m_expandAnimation->setStartValue(0.0);
        m_expandAnimation->setEndValue(1.0);
        m_expandAnimation->setDuration(260);
        m_expandAnimation->setEasingCurve(QEasingCurve::OutCubic);
        disconnect(m_expandFinished);
        m_progress = 0;
        layoutContent();
        m_expandAnimation->start();
    }
    raise();
    activateWindow();
    m_input->setFocus();
    claimKeyboardFocus(m_input);
    update();
    emit opened();
}

void AssistantBall::collapse()
{
    if (m_docked || !m_expanded) return; // the docked panel does not fold away
    const QPoint centre = mapToGlobal(ballBox().center().toPoint());
    const auto finish = [this, centre] {
        m_expanded = false;
        m_progress = 0;
        m_content->hide();
        placeAround(centre);
        update();
        // Give the keyboard back to the document window.
        if (m_anchor && isActiveWindow()) m_anchor->activateWindow();
    };
    m_expandAnimation->stop();
    if (motionDisabled()) {
        finish();
        return;
    }
    m_expandAnimation->setStartValue(qMin<qreal>(m_progress, 1.0));
    m_expandAnimation->setEndValue(0.0);
    m_expandAnimation->setDuration(220);
    QEasingCurve ease(QEasingCurve::BezierSpline);
    ease.addCubicBezierSegment({0.22, 1}, {0.36, 1}, {1, 1});
    m_expandAnimation->setEasingCurve(ease);
    disconnect(m_expandFinished);
    m_expandFinished = connect(m_expandAnimation, &QVariantAnimation::finished, this, finish);
    m_expandAnimation->start();
}

void AssistantBall::setDarkTheme(bool dark)
{
    m_dark = dark;
    applyStyle();
}

void AssistantBall::setWorking(bool working)
{
    m_working = working;
    if (motionDisabled()) {
        m_energy = working ? 1.0 : 0.0;
        m_ring = working ? 0.8 : 0.0;
    }
    updateSendState();
    update();
}

void AssistantBall::ensureTimer()
{
    if (motionDisabled() || !isVisible() || m_timer->isActive()) return;
    m_clock.restart();
    m_timer->start();
}

void AssistantBall::tick()
{
    const qreal dt = qMin<qreal>(0.1, m_clock.restart() / 1000.0);
    m_time += dt;
    const qreal target = m_working ? 1.0 : 0.0;
    m_energy += (target - m_energy) * qMin<qreal>(1.0, dt * 3.2);
    m_ring += (target - m_ring) * qMin<qreal>(1.0, dt * 4.0);
    // Only the ball animates continuously; repaint just its square.
    update(ballBox().toAlignedRect());
}

void AssistantBall::animateScale(qreal target)
{
    m_scaleAnimation->animateTo(motionDisabled() ? 1 : target, 0);
}

void AssistantBall::refreshMotion()
{
    if (motionDisabled()) {
        m_timer->stop();
        m_jelly->setImmediate(1, 1);
        m_scaleAnimation->setImmediate(1, 0);
        setWorking(m_working);
    } else ensureTimer();
    if (auto* dots = static_cast<ThinkingDots*>(m_thinking.data())) dots->refreshMotion();
}

void AssistantBall::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Colors colors = colorsFor(m_dark);
    if (m_docked) {
        QColor panel = colors.history;
        panel.setAlpha(255);
        painter.fillRect(rect(), panel);
        painter.setPen(QPen(colors.hairline, 1));
        painter.drawLine(QPointF(0.5, 0), QPointF(0.5, height()));
    }

    const QRectF history = historyRect();
    if (history.height() > 20 && event->region().intersects(history.adjusted(-40, -40, 40, 40).toAlignedRect())) {
        // Frosted card behind the conversation, fading in with the capsule.
        painter.save();
        painter.setOpacity(qBound<qreal>(0, m_progress * 1.5, 1));
        const QPainterPath card = art::continuousRoundedRect(history, 24);
        art::paintSoftShadow(painter, card, 18, QPointF(0, 8), QColor(0, 0, 0, m_dark ? 120 : 34));
        painter.setPen(QPen(colors.hairline, 1));
        painter.setBrush(colors.history);
        painter.drawPath(card);
        painter.restore();
    }

    const QRectF capsule = capsuleRect();
    if (capsule.width() > 1 && event->region().intersects(capsule.adjusted(-30, -30, 30, 30).toAlignedRect())) {
        const qreal radius = kCapsuleHeight / 2.0;
        const QPainterPath shape = art::continuousRoundedRect(capsule, radius);
        painter.save();
        painter.setOpacity(qBound<qreal>(0, m_progress, 1));
        art::paintSoftShadow(painter, shape, 14, QPointF(0, 6), QColor(0, 0, 0, m_dark ? 110 : 40));
        painter.restore();
        if (m_input->hasFocus()) { // focus double ring: soft halo, then the accent line
            painter.setPen(QPen(themeTokens(m_dark).focusOuter, 4.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(art::continuousRoundedRect(capsule.adjusted(-2, -2, 2, 2), radius + 2));
        }
        painter.setPen(m_input->hasFocus() ? QPen(themeTokens(m_dark).focusInner, 1.5) : QPen(colors.hairline, 1));
        painter.setBrush(colors.surface);
        painter.drawPath(shape);
    }

    const QRectF box = ballBox();
    const QPointF centre = box.center();
    // Docked, the ball is small in the header; it still breathes while the AI works.
    const qreal diameter = m_docked ? box.width() * 0.8 : kBall;
    painter.translate(centre);
    painter.rotate(m_dragAngle);
    painter.scale(m_scale * m_stretch, m_scale * m_squash);
    painter.rotate(-m_dragAngle);
    painter.translate(-centre);
    art::paintBallPresence(painter, centre, diameter / 2.0, m_energy, m_dark);
    art::paintActivityArc(painter, centre, diameter / 2.0 + (m_docked ? 3 : 6), m_time, m_ring, m_dark);
    art::paintBall(painter, QRectF(centre.x() - diameter / 2.0, centre.y() - diameter / 2.0, diameter, diameter), m_time, m_energy,
                   m_dark);
}

void AssistantBall::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_expanded) layoutContent();
}

void AssistantBall::mousePressEvent(QMouseEvent* event)
{
    if (m_docked) {
        QWidget::mousePressEvent(event);
        return;
    }
    const bool onBall = QLineF(event->position(), ballBox().center()).length() <= kBall / 2.0 + 8;
    if (event->button() != Qt::LeftButton || !onBall) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_pressed = true;
    m_dragging = false;
    m_pressGlobal = event->globalPosition().toPoint();
    m_dragSample = m_pressGlobal;
    m_dragClock.start();
    m_pressOffset = m_pressGlobal - mapToGlobal(ballBox().center().toPoint());
    m_snapAnimation->stop();
    animateScale(0.9);
}

void AssistantBall::mouseMoveEvent(QMouseEvent* event)
{
    if (m_docked) return;
    if (!m_pressed) {
        const bool onBall = QLineF(event->position(), ballBox().center()).length() <= kBall / 2.0 + 8;
        if (onBall != m_hover) {
            m_hover = onBall;
            setCursor(onBall ? Qt::PointingHandCursor : Qt::ArrowCursor);
            animateScale(onBall ? 1.07 : 1.0);
        }
        return;
    }
    const QPoint global = event->globalPosition().toPoint();
    if (!m_dragging && (global - m_pressGlobal).manhattanLength() > 5) {
        m_dragging = true;
        if (m_expanded) { // drag the ball alone
            m_expandAnimation->stop();
            m_expanded = false;
            m_progress = 0;
            m_content->hide();
        }
    }
    if (m_dragging) {
        placeAround(global - m_pressOffset);
        const QLineF movement(m_dragSample, global);
        const auto ms = qMax<qint64>(1, m_dragClock.restart());
        m_dragSample = global;
        if (!motionDisabled() && !movement.isNull()) {
            m_dragAngle = -movement.angle();
            const double strain = qMin(0.07, movement.length() / ms * 0.025);
            m_jelly->setImmediate(1 + strain, 1 - strain);
        }
    }
}

void AssistantBall::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_pressed || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_pressed = false;
    animateScale(m_hover ? 1.07 : 1.0);
    if (!m_dragging) {
        if (m_expanded) collapse();
        else expand();
        return;
    }
    m_dragging = false;
    m_jelly->animateTo(1, 1);
    // Free placement: the ball stays where it is dropped. Only a drop outside
    // the document page springs back to its edge. The spot is remembered as a
    // fraction of the page, so it holds when the window is resized.
    const QPoint centre = mapToGlobal(ballBox().center().toPoint());
    const QPoint settled = clampToArea(centre);
    const QRect area = anchorArea();
    if (area.width() > 0 && area.height() > 0)
        m_position = QPointF((settled.x() - area.left()) / qreal(area.width()),
                             (settled.y() - area.top()) / qreal(area.height()));
    if (settled == centre) return;
    const QPoint target = settled - QPoint(kBox / 2, kBox / 2);
    m_snapAnimation->setImmediate(x(), y());
    m_snapAnimation->animateTo(target.x(), target.y());
}

void AssistantBall::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    if (m_hover && !m_pressed) {
        m_hover = false;
        setCursor(Qt::ArrowCursor);
        animateScale(1.0);
    }
}

void AssistantBall::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        if (!m_draftId.isEmpty()) setDraftMode(QString(), QString(), QString()); // leave drafting first
        else if (!m_docked) collapse();
        return;
    }
    QWidget::keyPressEvent(event);
}

void AssistantBall::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (m_docked || event->type() != QEvent::ActivationChange || isActiveWindow()) return;
    // Clicking elsewhere tucks the capsule away, as Spotlight does; a running
    // command keeps it open so its result stays visible.
    QTimer::singleShot(160, this, [this] {
        if (m_expanded && !isActiveWindow() && !m_working && !m_pressed) collapse();
    });
}

void AssistantBall::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    ensureTimer();
}

void AssistantBall::hideEvent(QHideEvent* event)
{
    m_timer->stop();
    QWidget::hideEvent(event);
}

void AssistantBall::setStoppable(bool stoppable)
{
    m_stoppable = stoppable;
    updateSendState();
}

void AssistantBall::requestStop()
{
    if (m_stoppable) emit stopRequested();
}

void AssistantBall::updateWaitText()
{
    if (!m_replyBody || !m_replyText.isEmpty() || !m_replyClock.isValid()) {
        m_waitTimer->stop();
        return;
    }
    const qint64 seconds = m_replyClock.elapsed() / 1000;
    QString text = seconds < 3 ? QStringLiteral("正在思考…") : QStringLiteral("正在思考… %1 秒").arg(seconds);
    if (seconds >= 15 && !m_waitHint.isEmpty()) text += QLatin1Char('\n') + m_waitHint;
    m_replyBody->setTextFormat(Qt::PlainText);
    m_replyBody->setText(text);
    fitWidth(m_replyBody, kTextWidth);
    if (auto* dots = static_cast<ThinkingDots*>(m_thinking.data()))
        dots->setText(QStringLiteral("正在思考 · %1 秒").arg(m_replyClock.elapsed() / 1000.0, 0, 'f', 1));
    // A slow start shows the hint under the dots (the body carries it).
    if (m_thinking && seconds >= 15 && !m_waitHint.isEmpty()) {
        m_replyBody->setText(m_waitHint);
        m_replyBody->show();
    }
}

void AssistantBall::submit()
{
    if (m_stoppable && (m_working || m_input->text().trimmed().isEmpty())) { // the button is a stop button now
        emit stopRequested();
        return;
    }
    const QString text = m_input->text().trimmed();
    if (text.isEmpty() || m_working) return;
    m_input->clear();
    submitText(text);
}

void AssistantBall::submitText(const QString& text)
{
    if (m_working) return;
    if (!m_expanded) expand();
    m_slashList->hide();
    const bool slash = text.trimmed().startsWith(QLatin1Char('/')) || text.trimmed().startsWith(QChar(0xFF0F));
    const QString word = slash ? text.trimmed().mid(1).trimmed() : QString();
    if (slash && (word == QStringLiteral("新对话") || word.compare(QStringLiteral("newchat"), Qt::CaseInsensitive) == 0)) {
        emit newConversationRequested();
        return;
    }
    if (slash && (word == QStringLiteral("历史") || word == QStringLiteral("历史对话")
                  || word.compare(QStringLiteral("history"), Qt::CaseInsensitive) == 0)) {
        emit conversationListRequested();
        return;
    }
    m_welcome->hide();
    addUserMessage(text);
    if (!m_draftId.isEmpty() && !slash) {
        const QString id = m_draftId;
        setDraftMode(QString(), QString(), QString());
        emit draftSubmitted(id, text);
        return;
    }
    QString error;
    if (const auto command = parseSlashCommand(text, &error)) {
        emit commandSubmitted(*command);
        return;
    }
    if (!error.isEmpty()) {
        addAssistantMessage(QStringLiteral("无法识别的指令"), error, false);
        record(QStringLiteral("assistant"), QStringLiteral("无法识别的指令"), error, false);
        return;
    }
    emit freeTextSubmitted(text); // for the local AI; the window answers either way
}

QVBoxLayout* AssistantBall::lastBubbleLayout(QWidget** bubbleOut) const
{
    // The newest message is the last widget row (a stretch may follow it).
    for (int i = m_messages->count() - 1; i >= 0; --i) {
        QWidget* row = m_messages->itemAt(i)->widget();
        if (!row || row == m_welcome) continue;
        auto* bubble = row->findChild<QFrame*>();
        if (bubbleOut) *bubbleOut = bubble;
        return bubble ? qobject_cast<QVBoxLayout*>(bubble->layout()) : nullptr;
    }
    return nullptr;
}

void AssistantBall::showRichCard(const QString& title, const QString& html, const QList<CardAction>& actions, bool ok)
{
    m_richCard = true;
    showCard(title, html, actions, ok);
}

void AssistantBall::showSuccess(const QString& title, const QString& text)
{
    if (!m_expanded) expand();
    m_welcome->hide();
    addAssistantMessage(title, text, true, {}, false, true);
    emit cardShown(title, text, true);
}

void AssistantBall::showCard(const QString& title, const QString& text, const QList<CardAction>& actions, bool ok)
{
    if (!m_expanded) expand();
    m_welcome->hide();
    const bool rich = m_richCard;
    m_richCard = false;
    addAssistantMessage(title, text, ok, {}, rich);
    emit cardShown(title, text, ok);
    QList<ReplyAction> buttons;
    for (const auto& action : actions) buttons.append({action.first, action.second});
    if (!buttons.isEmpty()) addButtons(buttons);
}

void AssistantBall::showWritingProgress(int chars)
{
    if (!m_replyRow || !m_replyTitle) return;
    m_replyTitle->setText(QStringLiteral("正在写作，已生成约 %1 字…").arg(chars));
}

void AssistantBall::beginReply(const QString& title, bool markdown)
{
    if (m_replyRow) endReply(QString(), true);
    if (!m_expanded) expand();
    m_welcome->hide();
    addAssistantMessage(title, QStringLiteral("正在思考…"), true);
    QWidget* bubble = nullptr;
    lastBubbleLayout(&bubble);
    QWidget* row = bubble ? bubble->parentWidget() : nullptr;
    m_replyRow = row;
    m_replyBody = row ? row->findChild<QLabel*>(QStringLiteral("assistantBody")) : nullptr;
    m_replyTitle = row ? row->findChild<QLabel*>(QStringLiteral("assistantBubbleTitle")) : nullptr;
    m_replyHeading = title;
    m_replyText.clear();
    m_replyMarkdown = markdown;
    m_replyClock.start();
    if (m_replyBody && bubble)
        if (auto* inner = qobject_cast<QVBoxLayout*>(bubble->layout())) {
            auto* dots = new ThinkingDots(m_dark, bubble);
            const int at = inner->indexOf(m_replyBody);
            inner->insertWidget(at < 0 ? inner->count() : at, dots);
            m_replyBody->hide();
            m_thinking = dots;
        }
    m_waitTimer->setInterval(100);
    m_waitTimer->start();
    updateWaitText();
}

void AssistantBall::endThinking()
{
    if (m_thinking) {
        m_thinking->hide();
        m_thinking->deleteLater();
        m_thinking = nullptr;
    }
    if (m_replyBody) m_replyBody->show();
}

void AssistantBall::appendReply(const QString& text)
{
    if (!m_replyBody) beginReply(m_replyName);
    const qsizetype previousLength = m_replyText.size();
    m_replyText += text;
    m_waitTimer->stop(); // the answer has started
    endThinking();
    const QString shown = m_replyMarkdown ? markdownToHtml(m_replyText, MarkdownTarget::Bubble) : m_replyText;
    if (auto* body = dynamic_cast<StreamingReplyLabel*>(m_replyBody.data())) {
        body->appendVisual(shown, previousLength, m_replyMarkdown);
    } else {
        m_replyBody->setTextFormat(m_replyMarkdown ? Qt::RichText : Qt::PlainText);
        m_replyBody->setText(shown);
    }
    if (m_replyMarkdown) m_replyBody->setMinimumWidth(235);
    else fitWidth(m_replyBody, kTextWidth);
    m_lastMessageText = m_replyText;
    followBottom();
}

void AssistantBall::replaceReply(const QString& text)
{
    if (!m_replyBody) beginReply(m_replyName);
    m_replyText = text;
    m_waitTimer->stop();
    if (auto* body = dynamic_cast<StreamingReplyLabel*>(m_replyBody.data())) body->settle();
    endThinking();
    m_replyBody->setText(text);
    fitWidth(m_replyBody, kTextWidth);
    m_lastMessageText = text;
}

void AssistantBall::endReply(const QString& text, bool ok)
{
    m_waitTimer->stop();
    if (m_replyTitle) m_replyTitle->setText(m_replyHeading);
    endThinking();
    if (!m_replyRow) {
        if (!text.trimmed().isEmpty()) {
            addAssistantMessage(m_replyName, text, ok);
            record(QStringLiteral("assistant"), m_replyName, text, ok);
        }
        return;
    }
    const QString finalText = !text.trimmed().isEmpty() ? text : m_replyText;
    if (finalText.trimmed().isEmpty()) {
        // Nothing to say (for example the model went straight to a command).
        delete m_replyRow.data();
        --m_messageCount;
    } else {
        if (auto* visual = dynamic_cast<StreamingReplyLabel*>(m_replyBody.data())) {
            if (finalText != m_replyText || !ok) visual->settle();
            else visual->finish();
        }
        if (m_replyMarkdown && ok) {
            m_replyBody->setTextFormat(Qt::RichText);
            m_replyBody->setText(markdownToHtml(finalText, MarkdownTarget::Bubble));
            m_replyBody->setMinimumWidth(235);
        } else {
            m_replyBody->setTextFormat(Qt::PlainText);
            m_replyBody->setText(finalText);
            fitWidth(m_replyBody, kTextWidth);
        }
        const QString title = m_replyTitle ? m_replyTitle->text() : m_replyName;
        if (!ok) {
            if (auto* mark = dynamic_cast<StatusMark*>(m_replyRow->findChild<QWidget*>(QStringLiteral("assistantStatusMark"))))
                mark->fail(colorsFor(m_dark));
        }
        if (!ok && m_replyTitle) m_replyTitle->setText(m_replyTitle->text() + QStringLiteral(" · 没有完成"));
        m_lastMessageText = finalText;
        record(QStringLiteral("assistant"), title, finalText, ok, m_replyMarkdown && ok);
    }
    m_replyRow = nullptr;
    m_replyBody = nullptr;
    m_replyTitle = nullptr;
    m_replyText.clear();
    followBottom();
}

void AssistantBall::endReply(const QString& text, bool ok, const QList<ReplyAction>& actions)
{
    const QPointer<QWidget> row = m_replyRow;
    endReply(text, ok);
    // An empty reply removes its bubble; the buttons must not land on an older one.
    if (row && !actions.isEmpty()) addButtons(actions);
}

void AssistantBall::showRichReply(const QString& title, const QString& html, const QList<ReplyAction>& actions)
{
    showRichCard(title, html, {});
    if (!actions.isEmpty()) addButtons(actions);
}

void AssistantBall::addButtons(const QList<ReplyAction>& actions)
{
    QWidget* bubble = nullptr;
    auto* inner = lastBubbleLayout(&bubble);
    if (!inner || !bubble) return;
    auto* row = new CardButtons(bubble);
    for (int i = 0; i < actions.size(); ++i) row->add(actions[i], i);
    inner->addWidget(row);
    followBottom();
}

bool AssistantBall::clickCardAction(const QString& title)
{
    // 与 test.press 一样优先匹配最新的可用操作，包括收起的菜单项。
    const auto buttons = findChildren<QPushButton*>();
    for (auto it = buttons.crbegin(); it != buttons.crend(); ++it) {
        auto* button = *it;
        if (!button->isEnabled() || button->isHidden()) continue;
        if (button->objectName() == "assistantCardMore") {
            auto* menu = button->findChild<QMenu*>("assistantCardMenu");
            for (auto* action : menu->actions()) {
                if (action->text() != title || !action->isEnabled()) continue;
                menu->close();
                action->trigger();
                return true;
            }
        }
        if (button->text() == title) {
            button->click();
            return true;
        }
    }
    return false;
}

QStringList AssistantBall::overflowActionLabels() const
{
    QStringList labels;
    for (auto* menu : findChildren<QMenu*>("assistantCardMenu"))
        for (auto* action : menu->actions())
            if (action->isEnabled()) labels << action->text();
    return labels;
}

void AssistantBall::setWelcomeExamples(const QStringList& examples)
{
    auto buttons = m_welcome->findChildren<QPushButton*>("assistantExample");
    for (int i = 0; i < 3; ++i) {
        if (i >= buttons.size()) {
            auto* button = new QPushButton(m_welcome);
            button->setObjectName("assistantExample");
            button->setCursor(Qt::PointingHandCursor);
            button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            connect(button, &QPushButton::clicked, this, [this, button] {
                if (m_working) return;
                if (!m_draftId.isEmpty()) setDraftMode({}, {}, {});
                submitText(button->accessibleName());
            });
            m_welcome->layout()->addWidget(button);
            buttons << button;
        }
        auto* button = buttons[i];
        const QString example = examples.value(i);
        button->setAccessibleName(example);
        button->setText(example);
        button->setVisible(!example.isEmpty());
    }
}

void AssistantBall::setStatus(const QString& text, bool ready)
{
    m_caption->setText(ready ? "直接说出想法，或点下方示例试试" : "模型未就绪，仍可使用排版指令");
    m_caption->setToolTip(text);
    m_idlePlaceholder = ready ? QStringLiteral("问点什么，或输入 / 使用指令") : QStringLiteral("输入指令，如 /插入 你好");
    if (m_draftId.isEmpty()) m_input->setPlaceholderText(m_idlePlaceholder);
}

void AssistantBall::setQuickActions(const QString& context, const QList<QuickAction>& actions)
{
    m_quickContext = context;
    m_quickActions = actions.mid(0, 3);
    rebuildQuickActions();
}

QStringList AssistantBall::quickActionIds() const
{
    QStringList ids;
    for (const QuickAction& action : m_quickActions) ids.append(action.id);
    return ids;
}

QString AssistantBall::quickContext() const
{
    return m_actionContext->text().remove(QLatin1Char('\n')); // as read, over its lines
}

void AssistantBall::triggerQuickAction(const QString& id)
{
    if (m_working) return;
    emit quickActionTriggered(id);
}

void AssistantBall::rebuildQuickActions()
{
    while (QLayoutItem* item = m_actionRows->takeAt(0)) {
        if (QLayout* row = item->layout()) {
            while (QLayoutItem* chip = row->takeAt(0)) {
                if (QWidget* widget = chip->widget()) {
                    widget->hide(); // gone now, not when the deletion comes round
                    widget->deleteLater();
                }
                delete chip;
            }
        }
        delete item;
    }
    fitContext();
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    m_actionRows->addLayout(row);
    for (const QuickAction& action : m_quickActions) {
        auto* chip = new QPushButton(action.title, m_actionBar);
        chip->setObjectName(QStringLiteral("assistantChip"));
        chip->setProperty("actionId", action.id);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setEnabled(!m_working);
        const QString id = action.id;
        connect(chip, &QPushButton::clicked, this, [this, id] { triggerQuickAction(id); });
        chip->setMaximumHeight(28);
        row->addWidget(chip);
        // A new child of a shown bar stays hidden until a queued show, and layouts skip hidden widgets:
        // the bar would be measured without its chips and squash them once they appear.
        chip->show();
    }
    row->addStretch();
    // Lay the new chips out first, so the bar's height covers every row.
    m_actionBar->layout()->invalidate();
    m_actionBar->layout()->activate();
    m_actionBar->adjustSize();
    if (m_expanded) layoutContent();
    update();
}

void AssistantBall::setDraftMode(const QString& id, const QString& title, const QString& placeholder)
{
    m_draftId = id;
    m_draftTitle = title;
    m_input->setPlaceholderText(id.isEmpty() ? m_idlePlaceholder : placeholder);
    rebuildQuickActions();
    if (!id.isEmpty()) {
        if (!m_expanded) expand();
        m_input->setFocus();
        claimKeyboardFocus(m_input);
    }
}

void AssistantBall::addRequest(const QString& text)
{
    if (!m_expanded) expand();
    m_welcome->hide();
    addUserMessage(text);
}

void AssistantBall::setModelChoices(const QList<ModelChoice>& choices, const QString& currentLabel, const QString& where)
{
    m_modelChoices = choices;
    const QString label = currentLabel.isEmpty() ? QStringLiteral("选择模型") : currentLabel;
    // 窄面板保留专精版档位，完整名称仍显示在列表和提示中。
    const QString compact = label.startsWith(QStringLiteral("Open Office 专精 "))
        ? label.mid(QStringLiteral("Open Office ").size()) : label;
    m_modelButton->setText(m_modelButton->fontMetrics().elidedText(compact, Qt::ElideRight, 88) + QStringLiteral(" ▾"));
    m_modelButton->setToolTip(QStringLiteral("现在用：%1%2。点这里切换模型").arg(label, where.isEmpty() ? QString() : QStringLiteral("（%1）").arg(where)));
    fitContext(); // the button's width changed: the line beside it too
}

void AssistantBall::fitContext()
{
    const QString context = m_draftId.isEmpty() ? m_quickContext : QString("起草 · %1").arg(m_draftTitle);
    m_actionContext->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_actionContext->setText(m_actionContext->fontMetrics().elidedText(context.simplified(), Qt::ElideRight, 100));
    m_actionContext->setToolTip(context);
}

QString AssistantBall::modelButtonText() const
{
    return m_modelButton->text();
}

void AssistantBall::chooseModel(const QString& key)
{
    if (key == QStringLiteral("setup")) {
        emit setupRequested();
        return;
    }
    if (!key.isEmpty()) emit modelChosen(key);
}

QWidget* AssistantBall::showModelMenu()
{
    if (m_modelMenu) m_modelMenu->close();
    // A card like the ball's bubbles (frosted surface, hairline, round corners, soft shadow),
    // rows like its chips, the model in use in the accent colour: not the system menu.
    const Colors colors = colorsFor(m_dark);
    auto* popup = new QWidget(this, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    popup->setObjectName(QStringLiteral("assistantModelMenu"));
    popup->setAttribute(Qt::WA_TranslucentBackground);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    m_modelMenu = popup;
    auto* outer = new QVBoxLayout(popup);
    outer->setContentsMargins(12, 12, 12, 12); // room for the shadow
    auto* card = new QFrame(popup);
    card->setObjectName(QStringLiteral("modelCard"));
    auto* shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(0, 0, 0, m_dark ? 110 : 46));
    card->setGraphicsEffect(shadow);
    outer->addWidget(card);
    auto* rows = new QVBoxLayout(card);
    rows->setContentsMargins(8, 8, 8, 8);
    rows->setSpacing(2);
    const auto text = [card](const QString& value, const char* name) {
        auto* widget = new QLabel(value, card);
        widget->setObjectName(QString::fromLatin1(name));
        widget->setTextFormat(Qt::PlainText);
        widget->setAttribute(Qt::WA_TransparentForMouseEvents);
        return widget;
    };
    QString group;
    for (const ModelChoice& choice : m_modelChoices) {
        if (choice.group != group) {
            group = choice.group;
            rows->addWidget(text(group, "modelGroup"));
        }
        auto* row = new QPushButton(card);
        row->setObjectName(QStringLiteral("modelRow"));
        row->setCursor(Qt::PointingHandCursor);
        row->setProperty("current", choice.current);
        row->setProperty("modelKey", choice.key);
        row->setEnabled(choice.enabled && !choice.key.isEmpty());
        row->setMinimumHeight(36);
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(10, 6, 10, 6);
        line->setSpacing(8);
        QLabel* name = text(choice.label, "modelName");
        name->setProperty("current", choice.current);
        name->setProperty("off", !row->isEnabled());
        line->addWidget(name);
        // "2.5 GB · 推荐": the size as a note, the recommendation as a small accent pill.
        QString note = choice.note;
        const bool recommended = note.endsWith(QStringLiteral("推荐"));
        if (recommended) note = note.left(note.lastIndexOf(QStringLiteral("推荐"))).remove(QRegularExpression(QStringLiteral("[\\s·]+$")));
        if (recommended) line->addWidget(text(QStringLiteral("推荐"), "modelBadge"));
        line->addStretch(1);
        if (!note.isEmpty()) line->addWidget(text(note, "modelNote"));
        if (choice.current) line->addWidget(text(QStringLiteral("✓"), "modelCheck"));
        const QString key = choice.key;
        connect(row, &QPushButton::clicked, this, [this, popup, key] {
            popup->close();
            chooseModel(key);
        });
        rows->addWidget(row);
    }
    auto* rule = new QFrame(card);
    rule->setObjectName(QStringLiteral("modelRule"));
    rule->setFixedHeight(1);
    rows->addSpacing(4);
    rows->addWidget(rule);
    rows->addSpacing(2);
    auto* manage = new QPushButton(QStringLiteral("本地 AI 与模型管理…"), card);
    manage->setObjectName(QStringLiteral("modelManage"));
    manage->setCursor(Qt::PointingHandCursor);
    connect(manage, &QPushButton::clicked, this, [this, popup] {
        popup->close();
        chooseModel(QStringLiteral("setup"));
    });
    rows->addWidget(manage);
    const QColor tint(colors.accentA.red(), colors.accentA.green(), colors.accentA.blue(), m_dark ? 56 : 26);
    popup->setStyleSheet(QStringLiteral(R"(
        QFrame#modelCard { background: %1; border: 1px solid %2; border-radius: 16px; }
        QLabel#modelGroup { color: %4; font-size: 11px; font-weight: @semibold; padding: 8px 10px 3px 10px; }
        QPushButton#modelRow { background: transparent; border: none; border-radius: 10px; text-align: left; }
        QPushButton#modelRow:hover { background: %5; }
        QPushButton#modelRow[current="true"] { background: %7; }
        QLabel#modelName { color: %3; font-size: 13px; }
        QLabel#modelName[current="true"] { color: %6; font-weight: @semibold; }
        QLabel#modelName[off="true"] { color: %4; }
        QLabel#modelNote { color: %4; font-size: 11px; }
        QLabel#modelCheck { color: %6; font-size: 13px; font-weight: 700; }
        QLabel#modelBadge { color: %6; background: %7; border-radius: 8px; padding: 1px 7px; font-size: 10px; font-weight: @semibold; }
        QFrame#modelRule { background: %2; border: none; margin: 0 6px; }
        QPushButton#modelManage { color: %6; background: transparent; border: none; border-radius: 10px; text-align: left;
                                  padding: 8px 10px; font-size: 12px; }
        QPushButton#modelManage:hover { background: %5; }
    )").arg(rgba(colors.surface), rgba(colors.hairline), colors.text.name(), colors.secondary.name(),
             colors.chipHover.name(), colors.accentA.name(), rgba(tint)).replace(QStringLiteral("@semibold"), QString::number(themeTokens(m_dark).weightSemibold)));
    popup->setFixedWidth(300);
    popup->adjustSize();
    // Above the button when there is room (it sits above the input box), else below it.
    const QPoint anchor = m_modelButton->mapToGlobal(QPoint(-12, 0));
    QPoint place(anchor.x(), anchor.y() - popup->height() + 8);
    if (const QScreen* screen = m_modelButton->screen()) {
        const QRect bounds = screen->availableGeometry();
        if (place.y() < bounds.top()) place.setY(anchor.y() + m_modelButton->height() - 8);
        place.setX(qBound(bounds.left(), place.x(), qMax(bounds.left(), bounds.right() + 1 - popup->width())));
        place.setY(qBound(bounds.top(), place.y(), qMax(bounds.top(), bounds.bottom() + 1 - popup->height())));
    }
    popup->move(place);
    popup->show();
    return popup;
}

QStringList AssistantBall::modelMenuLines() const
{
    QStringList lines;
    if (!m_modelMenu) return lines;
    for (QWidget* widget : m_modelMenu->findChildren<QWidget*>()) {
        if (widget->objectName() == QStringLiteral("modelGroup")) {
            lines << static_cast<QLabel*>(widget)->text();
        } else if (widget->objectName() == QStringLiteral("modelRow")) {
            QStringList parts;
            for (QLabel* label : widget->findChildren<QLabel*>())
                if (label->objectName() != QStringLiteral("modelCheck")) parts << label->text();
            lines << parts.join(QStringLiteral(" · ")) + (widget->property("current").toBool() ? QStringLiteral(" ✓") : QString())
                     + (widget->isEnabled() ? QString() : QStringLiteral(" (不可用)"));
        } else if (widget->objectName() == QStringLiteral("modelManage")) {
            lines << static_cast<QPushButton*>(widget)->text();
        }
    }
    return lines;
}

void AssistantBall::showCorrections(const QString& title, const QList<CorrectionItem>& items, const QString& intro, bool slidePlan,
                                    std::function<void()> changeStyle)
{
    if (m_slideActions) m_slideActions->setEnabled(false);
    for (const QPointer<QPushButton>& button : m_correctionButtons)
        if (button) button->setEnabled(false); // only the newest list can still be applied
    if (m_correctionAll) m_correctionAll->setEnabled(false);
    m_correctionButtons.clear();
    m_slidePlan = slidePlan;
    m_runningAllCorrections = false;
    if (!m_expanded) expand();
    m_welcome->hide();
    addAssistantMessage(title, intro.isEmpty() ? QStringLiteral("找到 %1 处可能的问题。可以逐条改，也可以全部改正；改完都能撤销。").arg(items.size())
                                               : intro, true);
    QStringList found{intro.isEmpty() ? QStringLiteral("找到 %1 处可能的问题：").arg(items.size()) : intro};
    for (const CorrectionItem& item : items)
        found << item.original + (slidePlan ? QStringLiteral("  ") : QStringLiteral(" → ")) + item.corrected
                     + (item.reason.isEmpty() ? QString() : QStringLiteral("（%1）").arg(item.reason));
    record(QStringLiteral("assistant"), title, found.join(QLatin1Char('\n')), true);
    QWidget* bubble = nullptr;
    auto* inner = lastBubbleLayout(&bubble);
    if (!inner || !bubble) return;
    const Colors colors = colorsFor(m_dark);
    for (int i = 0; i < items.size(); ++i) {
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        auto* text = new QLabel(bubble);
        text->setObjectName(QStringLiteral("assistantBody"));
        text->setTextFormat(Qt::RichText);
        text->setWordWrap(true);
        const QString heading = slidePlan ? QStringLiteral("<span>%1</span> <b>%2</b>")
                                          : QStringLiteral("<span style=\"text-decoration:line-through\">%1</span> → <b>%2</b>");
        text->setText((heading + QStringLiteral("<br><span style=\"color:%3\">%4</span>"))
                          .arg(items[i].original.toHtmlEscaped(), items[i].corrected.toHtmlEscaped(),
                               colors.secondary.name(), items[i].reason.toHtmlEscaped()));
        text->setMinimumWidth(160);
        row->addWidget(text, 1);
        auto* fix = new QPushButton(slidePlan ? QStringLiteral("执行") : QStringLiteral("改"), bubble);
        if (slidePlan && i > 0) fix->setEnabled(false);
        fix->setObjectName(QStringLiteral("assistantSecondary"));
        fix->setCursor(Qt::PointingHandCursor);
        connect(fix, &QPushButton::clicked, this, [this, i, fix] {
            fix->setEnabled(false);
            if (m_slideActions) {
                for (auto* action : m_slideActions->findChildren<QAction*>()) action->setEnabled(false);
            }
            emit correctionRequested(i);
        });
        row->addWidget(fix, 0, Qt::AlignTop);
        inner->addLayout(row);
        m_correctionButtons.append(fix);
    }
    if (slidePlan && changeStyle) {
        auto* actions = new CardButtons(bubble);
        m_slideActions = actions;
        actions->add({"全部执行", [this] {
            m_runningAllCorrections = true;
            if (m_slideActions) m_slideActions->setEnabled(false);
            for (const auto& button : std::as_const(m_correctionButtons))
                if (button) button->setEnabled(false);
            emit allCorrectionsRequested();
        }}, 0);
        actions->add({"换个风格", changeStyle}, 1);
        actions->add({"不要", [this] {
            for (const auto& button : std::as_const(m_correctionButtons))
                if (button) button->setEnabled(false);
            showCard("已取消", "演示文稿未改动。", {});
        }}, 2);
        inner->addWidget(actions);
        m_correctionAll = nullptr;
        return;
    }
    auto* all = new QPushButton(slidePlan ? QStringLiteral("全部执行") : QStringLiteral("全部改正"), bubble);
    all->setObjectName(QStringLiteral("assistantPrimary"));
    all->setCursor(Qt::PointingHandCursor);
    connect(all, &QPushButton::clicked, this, [this, all] {
        m_runningAllCorrections = true;
        all->setEnabled(false);
        for (const QPointer<QPushButton>& button : m_correctionButtons)
            if (button) button->setEnabled(false);
        emit allCorrectionsRequested();
    });
    inner->addWidget(all, 0, Qt::AlignLeft);
    m_correctionAll = all;
}

void AssistantBall::markCorrection(int index, bool ok)
{
    if (index < 0 || index >= m_correctionButtons.size() || !m_correctionButtons[index]) return;
    if (m_slidePlan) {
        m_correctionButtons[index]->setText(ok ? QStringLiteral("已执行") : QStringLiteral("重试"));
        if (m_runningAllCorrections) {
            m_correctionButtons[index]->setEnabled(!ok);
            if (!ok) {
                m_runningAllCorrections = false;
                if (m_correctionAll) m_correctionAll->setEnabled(true);
            } else if (index + 1 >= m_correctionButtons.size()) {
                m_runningAllCorrections = false;
            }
            return;
        }
        m_correctionButtons[index]->setEnabled(!ok);
        if (ok && index + 1 < m_correctionButtons.size() && m_correctionButtons[index + 1])
            m_correctionButtons[index + 1]->setEnabled(true);
        if (m_correctionAll) m_correctionAll->setEnabled(!ok || index + 1 < m_correctionButtons.size());
        return;
    }
    m_correctionButtons[index]->setEnabled(false);
    m_correctionButtons[index]->setText(ok ? QStringLiteral("✓ 已改") : QStringLiteral("未完成"));
    if (m_runningAllCorrections) return;
    bool remaining = false;
    for (const QPointer<QPushButton>& button : m_correctionButtons)
        if (button && button->isEnabled()) remaining = true;
    if (!remaining && m_correctionAll) m_correctionAll->setEnabled(false);
}

void AssistantBall::finishAllCorrections()
{
    m_runningAllCorrections = false;
    for (const QPointer<QPushButton>& button : m_correctionButtons)
        if (button) button->setEnabled(false);
    if (m_correctionAll) m_correctionAll->setEnabled(false);
    if (m_slideActions) m_slideActions->setEnabled(false);
}

void AssistantBall::showOutcome(const AssistantCommand& command, const CommandOutcome& outcome)
{
    if (!m_expanded) expand(); // results are always shown next to the ball
    const CommandSpec* spec = findCommand(command.name);
    const bool targeted = command.name == QStringLiteral("selection.replace") && command.arguments.contains("paragraph");
    const QString title = targeted ? QStringLiteral("替换段落") : spec ? spec->title : command.name;
    QString text = targeted && outcome.ok ? QStringLiteral("已替换目标段落，可以撤销。") : outcome.message;
    QString quote;
    if (outcome.ok && command.name == QStringLiteral("assistant.listCommands")) {
        QStringList lines;
        for (const CommandSpec& entry : commandCatalog()) {
            const QString example = slashExample(entry.name);
            lines << entry.title + QStringLiteral("  ") + (example.isEmpty() ? QStringLiteral("（供 AI 使用）") : example);
        }
        for (const PanelCommand& entry : panelCommands()) lines.prepend(entry.description + QStringLiteral("  ") + entry.usage);
        text = outcome.message + QLatin1Char('\n') + lines.join(QLatin1Char('\n'));
    } else if (outcome.ok && command.name == QStringLiteral("selection.getText")) {
        quote = outcome.value.value(QStringLiteral("text")).toString();
    }
    addAssistantMessage(title, text, outcome.ok, quote, false, outcome.ok);
    if (outcome.ok && (command.name == QStringLiteral("text.insert") || command.name == QStringLiteral("selection.replace"))) {
        record(QStringLiteral("assistant"), title, text, true);
        return;
    }
    record(QStringLiteral("assistant"), title,
           quote.isEmpty() ? text : text + QStringLiteral("\n\n") + (quote.size() > 600 ? quote.left(600) + QStringLiteral("…") : quote),
           outcome.ok);
}

void AssistantBall::addUserMessage(const QString& text)
{
    // 可见按钮与折叠菜单都绑定同一个 QAction，保留历史消息的复制操作。
    static const QStringList writes{"替换原文", "插到后面", "插入文档", "替换全文"};
    for (auto* row : findChildren<QWidget*>("assistantActions"))
        for (auto* action : row->findChildren<QAction*>())
            if (writes.contains(action->text())) action->setEnabled(false);
    m_followBottom = true;
    auto* row = new QWidget;
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->addStretch(1);
    auto* bubble = new Bubble(true, &m_dark, row);
    auto* inner = new QVBoxLayout(bubble);
    inner->setContentsMargins(14, 9, 14, 9);
    auto* body = label(text, "assistantUserText", bubble);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fitWidth(body, kTextWidth);
    inner->addWidget(body);
    rowLayout->addWidget(bubble);
    m_lastMessageText = text;
    appendMessage(row);
    record(QStringLiteral("user"), QString(), text, true);
}

void AssistantBall::addAssistantMessage(const QString& title, const QString& text, bool ok, const QString& quote, bool rich, bool completed)
{
    const Colors colors = colorsFor(m_dark);
    auto* row = new QWidget;
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    auto* bubble = new Bubble(false, &m_dark, row);
    auto* inner = new QVBoxLayout(bubble);
    inner->setContentsMargins(14, 10, 14, 11);
    inner->setSpacing(6);
    auto* heading = new QHBoxLayout;
    heading->setSpacing(7);
    heading->addWidget(new StatusMark(ok, completed, colors, bubble));
    heading->addWidget(label(title, "assistantBubbleTitle", bubble), 1);
    inner->addLayout(heading);
    auto* body = new StreamingReplyLabel(text, bubble);
    if (rich) body->setTextFormat(Qt::RichText); // a preview: tables, headings, lists as they will look
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fitWidth(body, kTextWidth);
    inner->addWidget(body);
    if (!quote.isEmpty()) {
        const QString shown = quote.size() > 600 ? quote.left(600) + QStringLiteral("…") : quote;
        auto* quoteFrame = new QuoteFrame(&m_dark, bubble);
        auto* quoteLayout = new QVBoxLayout(quoteFrame);
        quoteLayout->setContentsMargins(10, 8, 10, 8);
        auto* quoteLabel = label(shown, "assistantQuote", quoteFrame);
        quoteLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        fitWidth(quoteLabel, kTextWidth - 26);
        quoteLayout->addWidget(quoteLabel);
        inner->addWidget(quoteFrame);
        auto* copy = new CopyFeedbackButton(QStringLiteral("拷贝"), bubble);
        copy->setObjectName(QStringLiteral("assistantCopy"));
        copy->setCursor(Qt::PointingHandCursor);
        connect(copy, &QPushButton::clicked, copy, [quote] {
            // Copy feedback: confirm in place, then return to the resting label.
            QGuiApplication::clipboard()->setText(quote);
        });
        inner->addWidget(copy, 0, Qt::AlignLeft);
    }
    rowLayout->addWidget(bubble);
    rowLayout->addStretch(1);
    m_lastMessageText = text;
    appendMessage(row);
}

void AssistantBall::setMessageFlow(bool upward)
{
    // Chronological order either way; only the free space moves: above the
    // replies when the capsule is below them, below them when it is above.
    for (int i = 0; i < m_messages->count(); ++i) {
        if (m_messages->itemAt(i)->spacerItem()) {
            delete m_messages->takeAt(i);
            break;
        }
    }
    if (upward) m_messages->insertStretch(0, 1);
    else m_messages->addStretch(1);
}

void AssistantBall::appendMessage(QWidget* row)
{
    hideConversationList();
    const bool trailingStretch = m_messages->count() > 0
        && m_messages->itemAt(m_messages->count() - 1)->spacerItem();
    m_messages->insertWidget(trailingStretch ? m_messages->count() - 1 : m_messages->count(), row);
    ++m_messageCount;
    // Keep the floating conversation short: the oldest bubbles leave first.
    int rows = 0;
    for (int i = 0; i < m_messages->count(); ++i) {
        QWidget* widget = m_messages->itemAt(i)->widget();
        if (widget && widget != m_welcome) ++rows;
    }
    for (int i = 0; rows > 40 && i < m_messages->count();) {
        QWidget* widget = m_messages->itemAt(i)->widget();
        if (!widget || widget == m_welcome) {
            ++i;
            continue;
        }
        delete m_messages->takeAt(i);
        widget->deleteLater();
        --rows;
    }
    if (!motionDisabled()) {
        // Flowing entrance: fade in while rising a few pixels.
        auto* effect = new QGraphicsOpacityEffect(row);
        effect->setOpacity(0);
        row->setGraphicsEffect(effect);
        auto* animation = new QVariantAnimation(row);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setDuration(340);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation, &QVariantAnimation::valueChanged, row, [row, effect](const QVariant& value) {
            effect->setOpacity(value.toReal());
            row->setContentsMargins(0, qRound((1.0 - value.toReal()) * 10), 0, 0);
        });
        connect(animation, &QVariantAnimation::finished, row, [row] {
            row->setGraphicsEffect(nullptr);
            row->setContentsMargins(0, 0, 0, 0);
        });
        animation->start(QAbstractAnimation::DeleteWhenStopped);
    }
    followBottom();
}

void AssistantBall::followBottom()
{
    if (!m_followBottom || m_messagesPage) return;
    auto* scroll = m_scroll->verticalScrollBar();
    if (scroll->isSliderDown()) return;
    const int end = scroll->maximum();
    if (m_scrollAnimation->state() == QAbstractAnimation::Running && m_scrollAnimation->endValue().toInt() == end) return;
    m_scrollAnimation->stop();
    if (motionDisabled() || end - scroll->value() < 6) {
        scroll->setValue(end);
        return;
    }
    m_scrollAnimation->setStartValue(scroll->value());
    m_scrollAnimation->setEndValue(end);
    m_scrollAnimation->start();
}

void AssistantBall::updateSendState()
{
    const bool stop = m_stoppable && (m_working || m_input->text().trimmed().isEmpty());
    m_send->setStopMode(stop);
    m_send->setEnabled(stop || (!m_working && !m_input->text().trimmed().isEmpty()));
    for (QPushButton* chip : m_actionBar->findChildren<QPushButton*>(QStringLiteral("assistantChip")))
        chip->setEnabled(!m_working);
    m_newConversation->setEnabled(!m_working);
}

void AssistantBall::applyStyle()
{
    const Colors c = colorsFor(m_dark);
    m_send->setColors(c);
    setStyleSheet(QStringLiteral(R"(
        QWidget#assistantContent QWidget { font-family: "Segoe UI Variable Text", "Microsoft YaHei UI"; }
        QLabel { background: transparent; }
        QLabel#assistantHeadline { font-size: 17px; font-weight: @semibold; color: %1; }
        QLabel#assistantCaption { font-size: 12px; color: %2; }
        QLabel#assistantContext { font-size: 12px; color: %2; padding-left: 2px; }
        QLabel#assistantBody, QLabel#assistantBubbleTitle { font-size: 13px; color: %1; }
        QLabel#assistantBubbleTitle { font-weight: @semibold; }
        QLabel#assistantUserText { font-size: 13px; color: #FFFFFF; }
        QLabel#assistantQuote { font-size: 12px; color: %1; background: transparent; }
        QPushButton#assistantChip:disabled { background: %3; color: %2; }
        QWidget#assistantWelcome { background: transparent; border: none; }
        QPushButton#assistantChip { background: %5; color: %1; border: none; border-radius: 13px; padding: 5px 10px; font-size: 12px; min-height: 16px; }
        QPushButton#assistantChip:hover { background: %6; }
        QPushButton#assistantChip:pressed { background: %4; }
        QPushButton#assistantChip:focus { border: 1px solid %7; padding: 4px 9px; }
        QPushButton#assistantExample { text-align: left; background: %5; color: %1; border: none; border-radius: 9px; padding: 9px 8px; font-size: 12px; }
        QPushButton#assistantCardMore { background: %5; color: %1; border: none; border-radius: 12px; padding: 5px 9px; font-size: 14px; min-height: 18px; }
        QPushButton#assistantExample:hover, QPushButton#assistantCardMore:hover { background: %6; }
        QMenu#assistantCardMenu { background: %5; color: %1; padding: 5px; border: none; border-radius: 9px; }
        QMenu#assistantCardMenu::item { padding: 7px 16px; border-radius: 6px; }
        QMenu#assistantCardMenu::item:selected { background: %6; }
        QMenu#assistantCardMenu::item:disabled { color: %2; }
        QPushButton#assistantCopy { background: transparent; color: %7; border: none; padding: 2px 2px; font-size: 12px; min-height: 0; }
        QPushButton#assistantPrimary { background: %7; color: #FFFFFF; border: none; border-radius: 14px; padding: 6px 14px; font-size: 12px; min-height: 16px; }
        QPushButton#assistantSecondary { background: %5; color: %1; border: none; border-radius: 14px; padding: 6px 14px; font-size: 12px; min-height: 16px; }
        QPushButton#assistantPrimary:disabled, QPushButton#assistantSecondary:disabled { background: %4; color: %2; }
        QPushButton#assistantPrimary:focus, QPushButton#assistantSecondary:focus { border: 2px solid %7; padding: 4px 12px; }
        QLineEdit#assistantInput { background: transparent; border: none; color: %1; font-size: 14px; selection-background-color: %7; }
        QScrollArea#assistantScroll, QWidget#assistantMessages, QWidget#assistantConversations { background: transparent; border: none; }
        QPushButton#assistantLink { background: transparent; color: %7; border: none; padding: 2px 5px; font-size: 12px; min-height: 0; }
        QPushButton#assistantLink:hover { color: %1; }
        QPushButton#assistantLink:disabled { color: %2; }
        QLabel#assistantListMeta { font-size: 12px; color: %2; }
        QLineEdit#assistantRename { background: %5; border: 1px solid %7; border-radius: 6px; padding: 2px 6px; color: %1; font-size: 13px; }
        QListWidget#assistantSlashList { background: %3; border: 1px solid %4; border-radius: 12px; padding: 4px; color: %1; font-size: 13px; outline: 0; }
        QListWidget#assistantSlashList::item { padding: 6px 8px; border-radius: 8px; }
        QListWidget#assistantSlashList::item:selected { background: %7; color: #FFFFFF; }
        QScrollArea#assistantScroll QScrollBar:vertical { width: 6px; background: transparent; margin: 2px; }
        QScrollArea#assistantScroll QScrollBar::handle:vertical { background: %4; border-radius: 3px; min-height: 30px; }
        QScrollArea#assistantScroll QScrollBar::add-line:vertical, QScrollArea#assistantScroll QScrollBar::sub-line:vertical { height: 0; }
        QScrollArea#assistantScroll QScrollBar::add-page:vertical, QScrollArea#assistantScroll QScrollBar::sub-page:vertical { background: none; }
    )").arg(c.text.name(), c.secondary.name(), c.quote.name(), rgba(c.hairline), c.chip.name(), c.chipHover.name(),
            c.accentA.name()).replace(QStringLiteral("@semibold"), QString::number(themeTokens(m_dark).weightSemibold)));
    update();
}

void AssistantBall::record(const QString& role, const QString& title, const QString& text, bool ok, bool markdown)
{
    if (m_restoring || text.trimmed().isEmpty()) return;
    emit messageRecorded(ConversationMessage{role, title, text, ok, markdown});
}

void AssistantBall::clearConversation()
{
    m_followBottom = true;
    m_scrollAnimation->stop();
    hideConversationList();
    if (m_replyRow) {
        m_waitTimer->stop();
        m_replyRow = nullptr;
        m_replyBody = nullptr;
        m_replyTitle = nullptr;
        m_replyText.clear();
    }
    for (int i = m_messages->count() - 1; i >= 0; --i) {
        QWidget* widget = m_messages->itemAt(i)->widget();
        if (!widget || widget == m_welcome) continue;
        delete m_messages->takeAt(i);
        widget->deleteLater();
    }
    m_correctionButtons.clear();
    m_correctionAll = nullptr;
    m_lastMessageText.clear();
    m_welcome->show();
    update();
}

void AssistantBall::restoreConversation(const QList<ConversationMessage>& messages)
{
    clearConversation();
    if (messages.isEmpty()) return;
    if (!m_expanded) expand();
    m_welcome->hide();
    m_restoring = true;
    for (const ConversationMessage& message : messages) {
        if (message.role == QStringLiteral("user")) {
            addUserMessage(message.text);
            continue;
        }
        addAssistantMessage(message.title.isEmpty() ? m_replyName : message.title, message.text, message.ok);
        if (message.markdown) {
            QWidget* bubble = nullptr;
            lastBubbleLayout(&bubble);
            if (auto* body = bubble ? bubble->findChild<QLabel*>(QStringLiteral("assistantBody")) : nullptr) {
                body->setTextFormat(Qt::RichText);
                body->setText(markdownToHtml(message.text, MarkdownTarget::Bubble));
                body->setMinimumWidth(235);
            }
        }
    }
    m_restoring = false;
}

void AssistantBall::showConversationList(const QList<ConversationEntry>& entries)
{
    if (!m_expanded) expand();
    m_slashList->hide();
    while (QLayoutItem* item = m_listRows->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    if (m_openUp) m_listRows->addStretch(1); // the list sits next to the capsule, as the bubbles do

    auto* header = new QWidget(m_listPage);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(6, 0, 2, 0);
    headerLayout->addWidget(label(QStringLiteral("历史对话"), "assistantHeadline", header), 1);
    auto* back = new QPushButton(QStringLiteral("返回"), header);
    back->setObjectName(QStringLiteral("assistantLink"));
    back->setCursor(Qt::PointingHandCursor);
    connect(back, &QPushButton::clicked, this, &AssistantBall::hideConversationList);
    headerLayout->addWidget(back);
    m_listRows->addWidget(header);

    if (entries.isEmpty())
        m_listRows->addWidget(label(QStringLiteral("还没有保存的对话。和 AI 说过话的对话会自动存在这里（只在这台电脑上）。"),
                                    "assistantListMeta", m_listPage));
    for (const ConversationEntry& entry : entries) {
        auto* card = new Bubble(false, &m_dark, m_listPage);
        card->setObjectName(QStringLiteral("assistantConversation"));
        card->setProperty("conversationId", entry.id);
        auto* inner = new QVBoxLayout(card);
        inner->setContentsMargins(14, 10, 14, 10);
        inner->setSpacing(4);
        auto* title = label(entry.title.isEmpty() ? QStringLiteral("（没有标题）") : entry.title, "assistantBubbleTitle", card);
        title->setWordWrap(false);
        title->setText(title->fontMetrics().elidedText(title->text(), Qt::ElideRight, kTextWidth));
        inner->addWidget(title);
        QStringList meta{QStringLiteral("工作文件：") + (entry.document.isEmpty() ? QStringLiteral("未保存的新文档") : entry.document),
                         entry.when, QStringLiteral("%1 条").arg(entry.messages)};
        if (entry.current) meta.prepend(QStringLiteral("当前对话"));
        inner->addWidget(label(meta.join(QStringLiteral(" · ")), "assistantListMeta", card));
        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(8);
        const QString id = entry.id;
        if (!entry.current) {
            auto* open = new QPushButton(QStringLiteral("打开"), card);
            open->setObjectName(QStringLiteral("assistantPrimary"));
            open->setCursor(Qt::PointingHandCursor);
            connect(open, &QPushButton::clicked, this, [this, id] { emit conversationOpenRequested(id); });
            buttons->addWidget(open);
        }
        auto* rename = new QPushButton(QStringLiteral("重命名"), card);
        rename->setObjectName(QStringLiteral("assistantSecondary"));
        rename->setCursor(Qt::PointingHandCursor);
        auto* remove = new QPushButton(QStringLiteral("删除"), card);
        remove->setObjectName(QStringLiteral("assistantSecondary"));
        remove->setCursor(Qt::PointingHandCursor);
        buttons->addWidget(rename);
        buttons->addWidget(remove);
        buttons->addStretch(1);
        inner->addLayout(buttons);
        // Renaming happens in place: Enter keeps the new name, Esc keeps the old one.
        connect(rename, &QPushButton::clicked, this, [this, card, title, inner, id, entry] {
            if (card->findChild<QLineEdit*>(QStringLiteral("assistantRename"))) return;
            auto* editor = new QLineEdit(entry.title, card);
            editor->setObjectName(QStringLiteral("assistantRename"));
            editor->setMaxLength(60);
            editor->selectAll();
            title->hide();
            inner->insertWidget(0, editor);
            editor->setFocus();
            connect(editor, &QLineEdit::returnPressed, this, [this, editor, id] {
                const QString name = editor->text().simplified();
                if (!name.isEmpty()) emit conversationRenameRequested(id, name);
            });
            editor->installEventFilter(this);
        });
        confirmTwice(remove, [this, id] { emit conversationDeleteRequested(id); });
        m_listRows->addWidget(card);
    }
    if (entries.size() > 1) {
        auto* others = new QPushButton(QStringLiteral("删除其他所有对话"), m_listPage);
        others->setObjectName(QStringLiteral("assistantLink"));
        others->setCursor(Qt::PointingHandCursor);
        confirmTwice(others, [this] { emit otherConversationsDeleteRequested(); });
        m_listRows->addWidget(others, 0, Qt::AlignLeft);
    }
    if (!m_openUp) m_listRows->addStretch(1);

    if (!m_listShown) {
        m_messagesPage = m_scroll->takeWidget(); // kept as it is, with its bubbles
        m_messagesPage->setParent(m_content);
        m_messagesPage->hide();
        m_scroll->setWidget(m_listPage);
        m_listShown = true;
        m_history->setText(QStringLiteral("返回"));
    }
    m_listPage->show();
    QTimer::singleShot(0, this, [this] {
        m_scroll->verticalScrollBar()->setValue(m_openUp ? m_scroll->verticalScrollBar()->maximum() : 0);
        update();
    });
}

void AssistantBall::hideConversationList()
{
    if (!m_listShown) return;
    m_listShown = false;
    m_listPage = m_scroll->takeWidget();
    m_listPage->setParent(m_content);
    m_listPage->hide();
    m_scroll->setWidget(m_messagesPage);
    m_messagesPage = nullptr;
    m_history->setText(QStringLiteral("历史"));
    QTimer::singleShot(0, this, [this] {
        m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
        update();
    });
}

QStringList AssistantBall::conversationListTexts() const
{
    QStringList rows;
    if (!m_listShown) return rows;
    for (QWidget* card : m_listPage->findChildren<QWidget*>(QStringLiteral("assistantConversation"))) {
        if (card->isHidden()) continue;
        QStringList parts;
        for (QLabel* text : card->findChildren<QLabel*>())
            if (!text->isHidden()) parts << text->text();
        rows << parts.join(QStringLiteral(" | "));
    }
    return rows;
}

QStringList AssistantBall::slashSuggestions() const
{
    QStringList words;
    if (!m_slashList->isVisible()) return words;
    for (int i = 0; i < m_slashList->count(); ++i) words << m_slashList->item(i)->data(Qt::UserRole).toString();
    return words;
}

void AssistantBall::updateSlashList()
{
    const QString text = m_input->text();
    const bool slash = text.startsWith(QLatin1Char('/')) || text.startsWith(QChar(0xFF0F));
    const QString typed = slash ? text.mid(1) : QString();
    if (!slash || typed.contains(QLatin1Char(' ')) || !m_draftId.isEmpty() || m_working) {
        m_slashList->hide();
        return;
    }
    m_slashList->clear();
    const auto offer = [this, &typed](const QString& word, const QString& usage, const QString& description, bool takesText) {
        if (!typed.isEmpty() && !word.startsWith(typed, Qt::CaseInsensitive)) return;
        auto* item = new QListWidgetItem(usage + QStringLiteral("    ") + description, m_slashList);
        item->setData(Qt::UserRole, word);
        item->setData(Qt::UserRole + 1, takesText);
        item->setToolTip(description);
    };
    for (const PanelCommand& command : panelCommands()) offer(command.word, command.usage, command.description, false);
    for (const SlashHint& hint : slashHints()) offer(hint.word, hint.usage, hint.description, hint.takesText);
    if (m_slashList->count() == 0) {
        m_slashList->hide();
        return;
    }
    m_slashList->setCurrentRow(0);
    placeSlashList();
    m_slashList->show();
    m_slashList->raise();
}

void AssistantBall::placeSlashList()
{
    const QRectF capsule = capsuleRect().translated(-m_content->pos());
    const int row = qMax(28, m_slashList->sizeHintForRow(0));
    const int height = qMin(m_slashList->count(), 7) * row + 12;
    const int left = qRound(capsule.left()) + 4;
    const int width = qMax(200, qRound(capsule.width()) - 8);
    const int top = m_openUp ? qRound(capsule.top()) - 6 - height : qRound(capsule.bottom()) + 6;
    m_slashList->setGeometry(left, qMax(0, top), width, height);
}

void AssistantBall::acceptSlash(bool run)
{
    QListWidgetItem* item = m_slashList->currentItem();
    if (!item) return;
    const QString word = item->data(Qt::UserRole).toString();
    const bool takesText = item->data(Qt::UserRole + 1).toBool();
    m_slashList->hide();
    if (takesText) { // the rest is typed by the person
        m_input->setText(QLatin1Char('/') + word + QLatin1Char(' '));
        m_input->setFocus();
        return;
    }
    m_input->setText(QLatin1Char('/') + word);
    if (run) submit();
}

} // namespace openoffice
