#pragma once

#include <QAbstractButton>
#include <QAbstractNativeEventFilter>
#include <QPointer>

class QToolBar;

namespace openoffice {

// Minimize, maximize/restore and close, drawn in the top bar when the window has no system
// title bar. Hover and press can also be set from outside: over the maximize button Windows
// sends non-client mouse messages instead of ordinary ones (so that Windows 11 can offer its
// snap layouts there).
class WindowControlButton final : public QAbstractButton {
    Q_OBJECT
public:
    enum class Kind { Minimize, Maximize, Close };
    WindowControlButton(Kind kind, QWidget* parent = nullptr);

    Kind kind() const { return m_kind; }
    void setDark(bool dark);
    void setMaximized(bool maximized); // the maximize button shows "restore"
    void setNativeHover(bool hover);
    void setNativePressed(bool pressed);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Kind m_kind;
    bool m_dark = false;
    bool m_maximized = false;
    bool m_hover = false;
    bool m_nativeHover = false;
    bool m_nativePressed = false;
};

// Windows only: the main window loses the system title bar but keeps the system frame on the
// left, right and bottom, so resizing, snapping and the shadow stay the system's own. The top
// bar takes the title bar's place: its empty parts move the window (double click maximizes,
// right click opens the window menu), its top edge resizes, and the maximize button answers
// as the system's maximize button. Elsewhere (offscreen tests, other systems) nothing changes.
class FramelessFrame final : public QObject, public QAbstractNativeEventFilter {
public:
    FramelessFrame(QWidget* window, QToolBar* titleBar, WindowControlButton* maximize);
    ~FramelessFrame() override;

    // Whether this platform can do it (the Windows platform plugin).
    static bool supported();
    // Removes the system title bar (asks Windows to measure the frame again).
    void apply();
    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;
    // Non-client mouse messages reach the window itself (not the application filter); the main
    // window passes them here from its nativeEvent.
    bool windowMessage(void* message, qintptr* result);

private:
    QPointer<QWidget> m_window;
    QPointer<QToolBar> m_titleBar;
    QPointer<WindowControlButton> m_maximize;
    bool m_trackingLeave = false;
};

} // namespace openoffice
