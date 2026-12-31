#include "touchgestures.h"

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QStyleHints>

#include <cmath>

namespace {

const int holdMs = 450;           // a press held this long without moving starts a selection
const int glideStepMs = 16;
const double glideFriction = 0.0025;  // of the speed lost each millisecond of gliding
const double minGlideVelocity = 0.05;  // pixels per millisecond: slower, the page stops
const int stillMs = 120;          // the finger held this long before it is lifted: no glide
const double velocitySmoothing = 0.6;  // the newest move's share of the speed
const int swipeFraction = 5;       // a swipe goes across at least a fifth of the area...
const int swipeMinDistances = 4;   // ...and at least this many drag distances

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
        m_state = State::Passing;
        replayPress();
    });
    m_glideTimer.setInterval(glideStepMs);
    connect(&m_glideTimer, &QTimer::timeout, this, &TouchGestures::glide);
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
    if (!enabled)
        stop();
}

void TouchGestures::stop()
{
    m_state = State::Idle;
    m_holdTimer.stop();
    m_glideTimer.stop();
}

bool TouchGestures::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_enabled || m_replaying || watched != m_area->viewport())
        return false;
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

void TouchGestures::press(const QPoint &pos, const QPoint &globalPos)
{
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
            m_scrollBy(-moved.y());
            m_sinceMove.start();
        }
        break;
    }
    case State::Panning: {
        m_scrollBy(-delta.y());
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
        if (m_stoppedGlide)
            return false;
        replayPress();
        return true;
    case State::Passing:  // a selection ends in the widget, which has had its press
        return true;
    case State::Panning:
        // a finger held still before it is lifted stops the page
        if (m_sinceMove.elapsed() < stillMs && std::abs(m_velocity) >= minGlideVelocity) {
            m_sinceGlideStep.start();
            m_glideTimer.start();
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
    if ((step != 0 && !m_scrollBy(step)) || std::abs(m_velocity) < minGlideVelocity)
        m_glideTimer.stop();
}
