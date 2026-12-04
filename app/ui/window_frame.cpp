#include "ui/window_frame.h"

#include "ui/theme_tokens.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QToolBar>

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif

namespace openoffice {

WindowControlButton::WindowControlButton(Kind kind, QWidget* parent) : QAbstractButton(parent), m_kind(kind)
{
    setFocusPolicy(Qt::NoFocus);
    switch (kind) {
    case Kind::Minimize:
        setObjectName(QStringLiteral("windowMinButton"));
        setToolTip(QStringLiteral("最小化"));
        break;
    case Kind::Maximize:
        setObjectName(QStringLiteral("windowMaxButton"));
        setToolTip(QStringLiteral("最大化"));
        break;
    case Kind::Close:
        setObjectName(QStringLiteral("windowCloseButton"));
        setToolTip(QStringLiteral("关闭"));
        break;
    }
    setAccessibleName(toolTip());
}

QSize WindowControlButton::sizeHint() const
{
    return QSize(46, 34);
}

void WindowControlButton::setDark(bool dark)
{
    m_dark = dark;
    update();
}

void WindowControlButton::setMaximized(bool maximized)
{
    m_maximized = maximized;
    if (m_kind == Kind::Maximize) {
        setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
        setAccessibleName(toolTip());
    }
    update();
}

void WindowControlButton::setNativeHover(bool hover)
{
    if (m_nativeHover == hover) return;
    m_nativeHover = hover;
    update();
}

void WindowControlButton::setNativePressed(bool pressed)
{
    if (m_nativePressed == pressed) return;
    m_nativePressed = pressed;
    update();
}

void WindowControlButton::enterEvent(QEnterEvent* event)
{
    m_hover = true;
    update();
    QAbstractButton::enterEvent(event);
}

void WindowControlButton::leaveEvent(QEvent* event)
{
    m_hover = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void WindowControlButton::paintEvent(QPaintEvent*)
{
    const ThemeTokens& t = themeTokens(m_dark);
    QPainter painter(this);
    const bool hover = m_hover || m_nativeHover;
    const bool pressed = isDown() || m_nativePressed;
    QColor ink = t.inkPrimary;
    if (hover || pressed) {
        QColor fill = t.surface3;
        if (m_kind == Kind::Close) {
            fill = QColor(0xC4, 0x2B, 0x1C); // the system's close red
            if (pressed) fill = fill.lighter(115);
            ink = Qt::white;
        } else if (pressed) {
            fill = m_dark ? fill.lighter(125) : fill.darker(108);
        }
        painter.fillRect(rect(), fill);
    }
    // Thin glyphs in a 10-pixel box, as the system draws them.
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(ink, 1.0);
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    const QPointF c = QRectF(rect()).center();
    const qreal h = 5;
    switch (m_kind) {
    case Kind::Minimize:
        painter.drawLine(QPointF(c.x() - h, c.y() + 0.5), QPointF(c.x() + h, c.y() + 0.5));
        break;
    case Kind::Maximize:
        if (m_maximized) {
            const QRectF front(c.x() - h, c.y() - h + 2, 2 * h - 2, 2 * h - 2);
            painter.drawRoundedRect(front, 1.2, 1.2);
            QPainterPath back;
            back.moveTo(c.x() - h + 2, c.y() - h + 2);
            back.lineTo(c.x() - h + 2, c.y() - h + 1);
            back.quadTo(c.x() - h + 2, c.y() - h, c.x() - h + 3, c.y() - h);
            back.lineTo(c.x() + h - 1, c.y() - h);
            back.quadTo(c.x() + h, c.y() - h, c.x() + h, c.y() - h + 1);
            back.lineTo(c.x() + h, c.y() + h - 3);
            back.quadTo(c.x() + h, c.y() + h - 2, c.x() + h - 1, c.y() + h - 2);
            back.lineTo(c.x() + h - 2, c.y() + h - 2);
            painter.drawPath(back);
        } else {
            painter.drawRoundedRect(QRectF(c.x() - h, c.y() - h, 2 * h, 2 * h), 1.2, 1.2);
        }
        break;
    case Kind::Close:
        painter.drawLine(QPointF(c.x() - h, c.y() - h), QPointF(c.x() + h, c.y() + h));
        painter.drawLine(QPointF(c.x() + h, c.y() - h), QPointF(c.x() - h, c.y() + h));
        break;
    }
}

#ifdef Q_OS_WIN
namespace {
// The width of the system's resize border at this window's DPI.
int resizeBorder(HWND hwnd)
{
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}
} // namespace
#endif

FramelessFrame::FramelessFrame(QWidget* window, QToolBar* titleBar, WindowControlButton* maximize)
    : QObject(window), m_window(window), m_titleBar(titleBar), m_maximize(maximize)
{
    if (supported()) QCoreApplication::instance()->installNativeEventFilter(this);
}

FramelessFrame::~FramelessFrame()
{
    if (QCoreApplication::instance()) QCoreApplication::instance()->removeNativeEventFilter(this);
}

bool FramelessFrame::supported()
{
#ifdef Q_OS_WIN
    return QGuiApplication::platformName() == QLatin1String("windows");
#else
    return false;
#endif
}

void FramelessFrame::apply()
{
#ifdef Q_OS_WIN
    if (!supported() || !m_window) return;
    const HWND top = reinterpret_cast<HWND>(m_window->winId());
    // Windows asks for the frame again (WM_NCCALCSIZE), now without the title bar.
    SetWindowPos(top, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
#endif
}

bool FramelessFrame::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (eventType != "windows_generic_MSG" || !m_window || !m_titleBar) return false;
    MSG* msg = static_cast<MSG*>(message);
    const HWND top = reinterpret_cast<HWND>(m_window->internalWinId());
    if (!top) return false;

    if (msg->message == WM_NCCALCSIZE && msg->hwnd == top && msg->wParam) {
        // Let Windows lay out its frame, then give the title bar's height back to the window:
        // left, right and bottom stay the system's (resize, snap, shadow).
        auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
        const LONG originalTop = params->rgrc[0].top;
        const LRESULT standard = DefWindowProcW(top, WM_NCCALCSIZE, msg->wParam, msg->lParam);
        if (standard != 0) {
            *result = standard;
            return true;
        }
        // Maximized, the frame hangs off the screen's edge; keep the top bar on screen.
        params->rgrc[0].top = originalTop + (IsZoomed(top) ? resizeBorder(top) : 0);
        *result = 0;
        return true;
    }

    if (msg->message != WM_NCHITTEST || GetAncestor(msg->hwnd, GA_ROOT) != top) return false;
    const POINT screen{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
    if (msg->hwnd == top) {
        const LRESULT standard = DefWindowProcW(top, WM_NCHITTEST, msg->wParam, msg->lParam);
        if (standard != HTCLIENT) { // the side and bottom borders
            *result = standard;
            return true;
        }
    }

    POINT client = screen;
    ScreenToClient(top, &client);
    RECT area{};
    GetClientRect(top, &area);
    LRESULT hit = HTCLIENT;
    const int border = IsZoomed(top) ? 0 : resizeBorder(top);
    if (client.y >= 0 && client.y < border) { // the top edge resizes, as the system's would
        if (client.x < border) hit = HTTOPLEFT;
        else if (client.x >= area.right - border) hit = HTTOPRIGHT;
        else hit = HTTOP;
    } else {
        const qreal ratio = m_window->devicePixelRatioF();
        const QPoint local = (QPointF(client.x, client.y) / ratio).toPoint();
        if (m_titleBar->isVisible() && m_titleBar->geometry().contains(local)) {
            QWidget* child = m_window->childAt(local);
            if (m_maximize && m_maximize->isVisible() && (child == m_maximize || m_maximize->isAncestorOf(child))) {
                hit = HTMAXBUTTON; // so Windows 11 offers its snap layouts here
            } else {
                bool control = false;
                for (QWidget* w = child; w && w != m_titleBar && w != m_window; w = w->parentWidget())
                    if (qobject_cast<QAbstractButton*>(w)) control = true;
                hit = control ? HTCLIENT : HTCAPTION; // empty parts of the top bar move the window
            }
        }
    }
    if (msg->hwnd != top) {
        // A native child under the top bar (Qt makes siblings of native widgets native): let
        // the window itself answer for its title bar.
        if (hit == HTCLIENT) return false;
        *result = HTTRANSPARENT;
        return true;
    }
    *result = hit;
    return true;
#else
    Q_UNUSED(eventType)
    Q_UNUSED(message)
    Q_UNUSED(result)
    return false;
#endif
}

bool FramelessFrame::windowMessage(void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (!supported() || !m_maximize) return false;
    MSG* msg = static_cast<MSG*>(message);
    switch (msg->message) {
    case WM_NCMOUSEMOVE:
        m_maximize->setNativeHover(msg->wParam == HTMAXBUTTON);
        if (msg->wParam != HTMAXBUTTON) m_maximize->setNativePressed(false);
        if (!m_trackingLeave) {
            TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, msg->hwnd, 0};
            m_trackingLeave = TrackMouseEvent(&track);
        }
        return false;
    case WM_NCMOUSELEAVE:
        m_trackingLeave = false;
        m_maximize->setNativeHover(false);
        m_maximize->setNativePressed(false);
        return false;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam != HTMAXBUTTON) return false;
        m_maximize->setNativePressed(true); // the system must not draw its own button
        *result = 0;
        return true;
    case WM_NCLBUTTONUP:
        if (msg->wParam != HTMAXBUTTON) return false;
        m_maximize->setNativePressed(false);
        m_maximize->click();
        *result = 0;
        return true;
    default:
        return false;
    }
#else
    Q_UNUSED(message)
    Q_UNUSED(result)
    return false;
#endif
}

} // namespace openoffice
