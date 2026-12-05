#include "spring_physics.h"
#include "assistant_art.h"

#include <QGuiApplication>
#include <algorithm>
#include <cmath>

namespace openoffice {
bool Spring2DState::step(double dtSeconds)
{
    const double total = std::clamp(dtSeconds, 0.0, 0.05);
    const int steps = std::max(1, int(std::ceil(total / 0.002)));
    const double dt = total / steps;
    for (int i = 0; i < steps; ++i) {
        vx += (config.stiffness * (tx - x) - config.damping * vx) * dt / config.mass;
        vy += (config.stiffness * (ty - y) - config.damping * vy) * dt / config.mass;
        x += vx * dt;
        y += vy * dt;
    }
    const double p = config.precision;
    if (std::abs(x - tx) >= p || std::abs(y - ty) >= p || std::abs(vx) >= p * 16 || std::abs(vy) >= p * 16)
        return false;
    x = tx; y = ty; vx = vy = 0;
    return true;
}

bool motionDisabled()
{
    return QGuiApplication::platformName() == QStringLiteral("offscreen") || art::prefersReducedMotion();
}

Spring2DAnimator::Spring2DAnimator(SpringConfig config, QObject* parent) : QObject(parent), m_state{config}
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        const double dt = m_clock.nsecsElapsed() * 1e-9;
        m_clock.restart();
        const bool settled = m_state.step(dt);
        if (settled) stop();
        emit onUpdate(m_state.x, m_state.y, m_state.vx, m_state.vy);
        if (settled) emit onRest();
    });
}

void Spring2DAnimator::setImmediate(double x, double y)
{
    stop();
    m_state = {m_state.config, x, y, 0, 0, x, y};
    emit onUpdate(x, y, 0, 0);
}

void Spring2DAnimator::animateTo(double tx, double ty, std::optional<double> vx, std::optional<double> vy)
{
    if (motionDisabled()) {
        setImmediate(tx, ty);
        emit onRest();
        return;
    }
    m_state.tx = tx; m_state.ty = ty;
    if (vx) m_state.vx = *vx;
    if (vy) m_state.vy = *vy;
    if (!isRunning()) { m_clock.start(); m_timer.start(); }
}
} // namespace openoffice
