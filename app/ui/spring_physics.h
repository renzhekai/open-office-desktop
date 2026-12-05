#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <optional>

namespace openoffice {
struct SpringConfig {
    double stiffness, damping, mass = 1.0, precision = 0.004;
};
inline constexpr SpringConfig kSpringDrag{1200, 80, 1, 0.35};
inline constexpr SpringConfig kSpringPop{380, 18};
inline constexpr SpringConfig kSpringBounce{580, 23};
inline constexpr SpringConfig kSpringSlide{760, 32, 1, 0.35};
inline constexpr SpringConfig kSpringJelly{620, 24};

struct Spring2DState {
    SpringConfig config;
    double x = 0, y = 0, vx = 0, vy = 0, tx = 0, ty = 0;
    bool step(double dtSeconds);
};

bool motionDisabled();
class Spring2DAnimator final : public QObject {
    Q_OBJECT
public:
    explicit Spring2DAnimator(SpringConfig config, QObject* parent = nullptr);
    void setImmediate(double x, double y);
    void animateTo(double tx, double ty, std::optional<double> vx = {}, std::optional<double> vy = {});
    void stop() { m_timer.stop(); }
    bool isRunning() const { return m_timer.isActive(); }
signals:
    void onUpdate(double x, double y, double vx, double vy);
    void onRest();
private:
    Spring2DState m_state;
    QTimer m_timer;
    QElapsedTimer m_clock;
};
} // namespace openoffice
