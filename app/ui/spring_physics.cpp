#include "ui/spring_physics.h"

#include "ui/assistant_art.h"

#include <QTimer>

#include <algorithm>
#include <cmath>

namespace openoffice {

bool stepSpring(SpringState& state, const SpringConfig& config, double seconds, double precision)
{
    const double total = std::clamp(seconds, 0.0, 0.05);
    const int steps = std::max(1, int(std::ceil(total / 0.002)));
    const double dt = total / steps;
    const double mass = config.mass > 0 ? config.mass : 1.0;
    for (int i = 0; i < steps; ++i) {
        const QPointF offset = state.value - state.target;
        const QPointF acceleration = (-config.stiffness * offset - config.damping * state.velocity) / mass;
        state.velocity += acceleration * dt;
        state.value += state.velocity * dt;
    }
    const double speedTolerance = precision * 16;
    const QPointF offset = state.value - state.target;
    const bool rest = std::abs(offset.x()) < precision && std::abs(offset.y()) < precision
        && std::abs(state.velocity.x()) < speedTolerance && std::abs(state.velocity.y()) < speedTolerance;
    if (rest) {
        state.value = state.target;
        state.velocity = QPointF();
    }
    return rest;
}

SpringAnimator::SpringAnimator(const SpringConfig& config, double precision, QObject* parent)
    : QObject(parent), m_config(config), m_precision(precision)
{
    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);
    m_timer->setInterval(8); // stepped by real elapsed time, so the rate only sets smoothness
    connect(m_timer, &QTimer::timeout, this, &SpringAnimator::tick);
}

bool SpringAnimator::isActive() const
{
    return m_timer->isActive();
}

void SpringAnimator::setValue(const QPointF& value)
{
    m_timer->stop();
    m_state.value = m_state.target = value;
    m_state.velocity = QPointF();
    emit valueChanged(value);
}

void SpringAnimator::animateTo(const QPointF& target)
{
    animateTo(target, m_state.velocity);
}

void SpringAnimator::animateTo(const QPointF& target, const QPointF& velocity)
{
    m_state.target = target;
    m_state.velocity = velocity;
    if (art::prefersReducedMotion()) {
        setValue(target);
        emit settled();
        return;
    }
    if (!m_timer->isActive()) {
        m_clock.start();
        m_timer->start();
    }
}

void SpringAnimator::stop()
{
    m_timer->stop();
    m_state.velocity = QPointF();
}

void SpringAnimator::tick()
{
    const double seconds = m_clock.nsecsElapsed() / 1e9;
    m_clock.start();
    const bool rest = stepSpring(m_state, m_config, seconds, m_precision);
    emit valueChanged(m_state.value);
    if (rest) {
        m_timer->stop();
        emit settled();
    }
}

} // namespace openoffice
