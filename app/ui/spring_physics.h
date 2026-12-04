#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>

class QTimer;

namespace openoffice {

// Real second-order springs for interface motion (mass, stiffness, damping),
// ported from the frontend-v2 prototype (physics.js). A spring is stepped with
// semi-implicit Euler in sub-steps of at most 2 ms, so stiff springs stay
// stable at any frame rate, and it rests once both offset and speed fall under
// the precision threshold.
struct SpringConfig {
    double stiffness = 380;
    double damping = 18;
    double mass = 1;
};

namespace springs {
// Release of a dragged object: overdamped, never overshoots.
inline constexpr SpringConfig drag{1200, 80, 1};
// Check marks, send/stop morph: underdamped, a small bounce.
inline constexpr SpringConfig pop{380, 18, 1};
// Press and release of buttons and cards.
inline constexpr SpringConfig bounce{580, 23, 1};
// Sliding selection highlights.
inline constexpr SpringConfig slide{760, 32, 1};
// Squash-and-stretch.
inline constexpr SpringConfig jelly{620, 24, 1};
} // namespace springs

struct SpringState {
    QPointF value;
    QPointF velocity;
    QPointF target;
};

// Advances the spring by seconds (capped at 50 ms per call, as a dropped frame
// must not fling it). Returns true when it has come to rest; it is then placed
// exactly on its target with zero speed.
bool stepSpring(SpringState& state, const SpringConfig& config, double seconds, double precision);

// Drives one spring on a timer and reports each value. Scalars use x only.
class SpringAnimator final : public QObject {
    Q_OBJECT
public:
    explicit SpringAnimator(const SpringConfig& config, double precision = 0.004, QObject* parent = nullptr);

    void setConfig(const SpringConfig& config) { m_config = config; }
    // Jumps to value without motion (reduced motion, or a reset).
    void setValue(const QPointF& value);
    void setValue(double value) { setValue(QPointF(value, 0)); }
    // Moves towards target, keeping the current speed unless one is given.
    // With reduced motion it jumps straight to the target.
    void animateTo(const QPointF& target);
    void animateTo(double target) { animateTo(QPointF(target, 0)); }
    void animateTo(const QPointF& target, const QPointF& velocity);
    void stop();

    QPointF value() const { return m_state.value; }
    double scalar() const { return m_state.value.x(); }
    QPointF target() const { return m_state.target; }
    bool isActive() const;

signals:
    void valueChanged(const QPointF& value);
    void settled();

private:
    void tick();

    SpringConfig m_config;
    double m_precision;
    SpringState m_state;
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
};

} // namespace openoffice
