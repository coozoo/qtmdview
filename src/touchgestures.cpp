#include "touchgestures.h"

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLineF>
#include <QMouseEvent>
#include <QScreen>
#include <QStyleHints>
#include <QTouchEvent>
#include <QWindow>

#include <cmath>

namespace {

const int holdMs = 450;           // a press held this long without moving starts a selection
const int minFrameMs = 4;         // a frame at most this often, whatever the screen says
const int defaultFrameMs = 16;
const double glideFriction = 0.0025;  // of the speed lost each millisecond of gliding
const double minGlideVelocity = 0.05;  // pixels per millisecond: slower, the page stops
const int stillMs = 120;          // the finger held this long before it is lifted: no glide
const double velocitySmoothing = 0.6;  // the newest move's share of the speed
const int swipeFraction = 5;       // a swipe goes across at least a fifth of the area...
const int swipeMinDistances = 4;   // ...and at least this many drag distances
const double minPinchDistance = 1;  // pixels between the fingers, below which there is no factor

int dragDistance()
{
    return QGuiApplication::styleHints()->startDragDistance();
}

} // namespace

TouchGestures::TouchGestures(QAbstractScrollArea *area, ScrollBy scrollBy, ScrollSideways sideways)
    : QObject(area)
    , m_area(area)
    , m_scrollBy(std::move(scrollBy))
    , m_sideways(std::move(sideways))
{
    m_holdTimer.setSingleShot(true);
    m_holdTimer.setInterval(holdMs);
    connect(&m_holdTimer, &QTimer::timeout, this, [this] {
        if (m_state != State::Pressed)
            return;
        if (!m_holdSelects) {
            m_state = State::Held;
            return;
        }
        m_state = State::Passing;
        replayPress();
    });
    m_glideTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_glideTimer, &QTimer::timeout, this, &TouchGestures::glide);
    m_frameTimer.setSingleShot(true);
    m_frameTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_frameTimer, &QTimer::timeout, this, &TouchGestures::flushPan);
    area->viewport()->installEventFilter(this);
}

void TouchGestures::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    // touches as mouse events, made by Qt: the viewport taking them itself would get no gestures
    QWidget *viewport = m_area->viewport();
    if (enabled)
        m_acceptedTouch = viewport->testAttribute(Qt::WA_AcceptTouchEvents);
    viewport->setAttribute(Qt::WA_AcceptTouchEvents, enabled ? false : m_acceptedTouch);
    // the window's touches, for a pinch, before Qt makes mouse events of them
    if (enabled && m_pinch)
        qApp->installEventFilter(this);
    else
        qApp->removeEventFilter(this);
    if (!enabled)
        stop();
}

void TouchGestures::setPinch(Pinch pinch)
{
    m_pinch = std::move(pinch);
    if (m_enabled && m_pinch)
        qApp->installEventFilter(this);
}

void TouchGestures::stop()
{
    const bool moving = m_state == State::Panning || m_glideTimer.isActive();
    m_state = State::Idle;
    m_holdTimer.stop();
    m_glideTimer.stop();
    m_frameTimer.stop();
    m_pendingDy = 0;
    if (moving)
        emit settled();
    // a pinch cut short: the page as it was
    if (m_pinching && !m_pinchDone && m_pinch)
        m_pinch(1, m_pinchCenter, true);
    m_pinching = false;
}

int TouchGestures::frameMs() const
{
    const QScreen *screen = m_area->screen();
    const qreal rate = screen ? screen->refreshRate() : 0;
    return rate > 0 ? (std::max)(minFrameMs, int(std::lround(1000.0 / rate))) : defaultFrameMs;
}

void TouchGestures::flushPan()
{
    if (m_pendingDy != 0) {
        const int dy = m_pendingDy;
        m_pendingDy = 0;
        m_scrollBy(dy);
    }
}

bool TouchGestures::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_enabled || m_replaying)
        return false;
    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
        // this view's window's own touches, not a dialog's over it
        return watched == m_area->window()->windowHandle() && touch(static_cast<QTouchEvent *>(event));
    default:
        break;
    }
    if (watched != m_area->viewport())
        return false;
    if (m_swallowRelease && event->type() == QEvent::MouseButtonRelease) {
        m_swallowRelease = false;
        return true;
    }
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {  // a second tap is a tap too
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton)
            return false;
        press(mouse->position().toPoint(), mouse->globalPosition().toPoint());
        return true;
    }
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (m_state == State::Idle || m_state == State::Passing || !(mouse->buttons() & Qt::LeftButton))
            return false;
        move(mouse->position().toPoint());
        return true;
    }
    case QEvent::MouseButtonRelease: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton || m_state == State::Idle)
            return false;
        return !release(mouse->position().toPoint());
    }
    case QEvent::Hide:  // another view shown: this one no longer glides on behind it
        stop();
        return false;
    default:
        return false;
    }
}

bool TouchGestures::touch(QTouchEvent *event)
{
    if (!m_pinch)
        return false;
    QList<QPointF> down;
    for (const QEventPoint &point : event->points()) {
        if (point.state() != QEventPoint::Released)
            down.append(point.globalPosition());
    }
    const bool ended = event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel;
    QWidget *viewport = m_area->viewport();
    const auto center = [&] { return viewport->mapFromGlobal(((down.at(0) + down.at(1)) / 2).toPoint()); };
    const auto distance = [&] { return QLineF(down.at(0), down.at(1)).length(); };
    if (!m_pinching) {
        if (ended || down.size() < 2 || !viewport->isVisible() || !viewport->rect().contains(center()))
            return false;
        stop();  // the first finger's drag (or press) forgotten
        m_pinching = true;
        m_pinchDone = false;
        m_pinchStartDistance = (std::max)(minPinchDistance, distance());
        m_pinchFactor = 1;
        m_pinchCenter = center();
        return true;
    }
    if (!m_pinchDone && down.size() >= 2 && event->type() != QEvent::TouchCancel) {
        m_pinchFactor = distance() / m_pinchStartDistance;
        m_pinchCenter = center();
        m_pinch(m_pinchFactor, m_pinchCenter, false);
    } else if (!m_pinchDone) {
        m_pinchDone = true;
        // cancelled (the system took the touch): the page as it was
        m_pinch(event->type() == QEvent::TouchCancel ? 1 : m_pinchFactor, m_pinchCenter, true);
    }
    if (!ended)
        return true;  // the finger left: nothing until it is lifted too
    // Qt makes a release of the touch's end, for the press it made of its beginning
    m_pinching = false;
    m_swallowRelease = true;
    return false;
}

void TouchGestures::press(const QPoint &pos, const QPoint &globalPos)
{
    m_swallowRelease = false;
    m_stoppedGlide = m_glideTimer.isActive();
    m_glideTimer.stop();  // a finger on a gliding page holds it
    m_state = State::Pressed;
    m_pressPos = pos;
    m_pressGlobalPos = globalPos;
    m_lastPos = pos;
    m_velocity = 0;
    m_holdTimer.start();
}

void TouchGestures::move(const QPoint &pos)
{
    const QPoint delta = pos - m_lastPos;
    switch (m_state) {
    case State::Pressed: {
        const QPoint moved = pos - m_pressPos;
        if (moved.manhattanLength() < dragDistance())
            return;
        m_holdTimer.stop();
        if (std::abs(moved.x()) > std::abs(moved.y())) {
            // sideways: a code block under the finger scrolls, if it can that way
            m_state = m_sideways && m_sideways(m_pressPos, -moved.x()) ? State::Sideways : State::Swiping;
        } else {
            m_state = State::Panning;
            m_pendingDy -= moved.y();
            m_frameTimer.start(frameMs());
            m_sinceMove.start();
        }
        break;
    }
    case State::Panning: {
        m_pendingDy -= delta.y();
        if (!m_frameTimer.isActive())
            m_frameTimer.start(frameMs());
        const qint64 ms = (std::max)(qint64(1), m_sinceMove.restart());
        m_velocity = velocitySmoothing * (-delta.y() / double(ms)) + (1 - velocitySmoothing) * m_velocity;
        break;
    }
    case State::Sideways:
        m_sideways(m_pressPos, -delta.x());
        break;
    default:
        break;
    }
    m_lastPos = pos;
}

bool TouchGestures::release(const QPoint &pos)
{
    m_holdTimer.stop();
    const State state = m_state;
    m_state = State::Idle;
    switch (state) {
    case State::Pressed:
        // a tap: the press it began with, then the release as it comes; a tap that stopped a
        // gliding page only stopped it
        if (m_stoppedGlide) {
            emit settled();
            return false;
        }
        replayPress();
        return true;
    case State::Passing:  // a selection ends in the widget, which has had its press
        return true;
    case State::Panning:
        m_frameTimer.stop();
        flushPan();  // to where the finger was lifted
        // a finger held still before it is lifted stops the page
        if (m_sinceMove.elapsed() < stillMs && std::abs(m_velocity) >= minGlideVelocity) {
            m_sinceGlideStep.start();
            m_glideTimer.start(frameMs());
        } else {
            emit settled();
        }
        break;
    case State::Swiping: {
        const int dx = pos.x() - m_pressPos.x();
        const int needed = (std::max)(m_area->viewport()->width() / swipeFraction, swipeMinDistances * dragDistance());
        if (std::abs(dx) >= needed)
            emit swiped(dx < 0);
        break;
    }
    default:
        break;
    }
    return false;
}

void TouchGestures::replayPress()
{
    QMouseEvent press(QEvent::MouseButtonPress, m_pressPos, m_pressGlobalPos, Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    m_replaying = true;
    QCoreApplication::sendEvent(m_area->viewport(), &press);
    m_replaying = false;
}

void TouchGestures::glide()
{
    const qint64 ms = (std::max)(qint64(1), m_sinceGlideStep.restart());
    const int step = int(std::lround(m_velocity * double(ms)));
    m_velocity *= std::pow(1 - glideFriction, double(ms));
    if ((step != 0 && !m_scrollBy(step)) || std::abs(m_velocity) < minGlideVelocity) {
        m_glideTimer.stop();
        emit settled();
    }
}
