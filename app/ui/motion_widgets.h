#pragma once

#include <QCheckBox>
#include <QColor>
#include <QPointer>
#include <QWidget>

class QListWidget;

namespace openoffice {

class SpringAnimator;

// Streaming answers: the newest characters fade in. Wraps the last
// alphas.size() visible, non-space characters of html (tags skipped, an
// entity counts as one character) in spans of ink at those opacities, oldest
// first. Returns html unchanged when alphas is empty.
QString fadeHtmlTail(const QString& html, const QList<qreal>& alphas, const QColor& ink);

// The "selected" background of a row of buttons, drawn once and slid on a
// spring to whichever button is current, instead of each button painting its
// own. It is a child of the buttons' container kept below them, so it shows
// through their transparent backgrounds and never takes a click.
class SlidingHighlight final : public QWidget {
    Q_OBJECT
public:
    explicit SlidingHighlight(QWidget* host);

    void setColor(const QColor& color);
    void setRadius(qreal radius);
    // Slides to target (a descendant of the host); nullptr or a hidden target
    // hides it. The first placement, and any with animate false, jumps.
    void track(QWidget* target, bool animate = true);
    QWidget* trackedWidget() const { return m_target; }
    QRectF highlightRect() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void follow(bool animate);

    QPointer<QWidget> m_target;
    SpringAnimator* m_position = nullptr;
    SpringAnimator* m_size = nullptr;
    QColor m_color;
    qreal m_radius = 8;
    bool m_placed = false;
};

// The same sliding highlight for a list's current row (the settings pages).
// Painted on the list's viewport just before the list draws its rows.
class ListHighlight final : public QObject {
    Q_OBJECT
public:
    explicit ListHighlight(QListWidget* list);

    void setColor(const QColor& color);
    void setRadius(qreal radius) { m_radius = radius; }
    QRectF highlightRect() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QRectF rowRect() const;
    void follow(bool animate);

    QListWidget* m_list;
    SpringAnimator* m_position = nullptr;
    SpringAnimator* m_size = nullptr;
    QColor m_color;
    qreal m_radius = 8;
    bool m_placed = false;
};

// An on/off switch whose knob slides on a spring and stretches a little while
// it moves. Click it, or drag the knob across. Still a QCheckBox, so checked,
// toggled and clicks behave as before.
class LiquidSwitch final : public QCheckBox {
    Q_OBJECT
public:
    explicit LiquidSwitch(const QString& text, QWidget* parent = nullptr);

    void setDark(bool dark);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    qreal knobPosition() const { return m_knob; }

protected:
    bool hitButton(const QPoint& position) const override;
    void checkStateSet() override;
    void nextCheckState() override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QRectF trackRect() const;
    void followState();

    SpringAnimator* m_spring = nullptr;
    qreal m_knob = 0;       // 0 off .. 1 on (a spring may pass the ends a little)
    qreal m_stretch = 0;    // 0 .. 1 while moving fast
    bool m_dark = false;
    bool m_pressed = false;
    bool m_dragging = false;
    qreal m_pressX = 0;
    qreal m_pressKnob = 0;
};

} // namespace openoffice
