#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QTimer>

#include <functional>

class QAbstractScrollArea;

// What a finger does over a scroll area, for the phone layout. A drag up or down scrolls the page,
// which glides on after a flick; a drag sideways is a swipe, or scrolls what is under the finger
// that scrolls sideways itself (a code block); a press held still starts a selection, which the
// drag then makes; a tap is a click (a link, the cursor). Qt makes mouse events of the touches
// that no widget takes, so the same works, and is tried, with a mouse.
class TouchGestures : public QObject
{
    Q_OBJECT
public:
    // the page moved by dy pixels (up for a positive dy); false if it is at its end that way
    using ScrollBy = std::function<bool(int dy)>;
    // what is at a place in the viewport scrolled sideways by dx pixels; false if nothing did
    using ScrollSideways = std::function<bool(const QPoint &pos, int dx)>;

    TouchGestures(QAbstractScrollArea *area, ScrollBy scrollBy, ScrollSideways sideways = {});

    void setEnabled(bool enabled);

signals:
    // a swipe: the finger went to the left, or to the right
    void swiped(bool towardsLeft);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class State
    {
        Idle,
        Pressed,   // not yet known what it is
        Panning,   // up or down: the page
        Sideways,  // a code block
        Swiping,
        Passing,   // the widget's own: a selection after a long press
    };

    void press(const QPoint &pos, const QPoint &globalPos);
    void move(const QPoint &pos);
    // true when the widget is to have the release too (a tap, a selection)
    bool release(const QPoint &pos);
    void stop();
    // the press held back, sent now as it was: the widget's click or selection starts with it
    void replayPress();
    void glide();
    // the movement gathered since the last frame, scrolled at once
    void flushPan();
    // one screen refresh, in milliseconds
    int frameMs() const;

    QAbstractScrollArea *m_area;
    ScrollBy m_scrollBy;
    ScrollSideways m_sideways;
    bool m_enabled = false;
    bool m_acceptedTouch = false;  // the viewport's own, before it was enabled
    bool m_replaying = false;
    State m_state = State::Idle;
    QPoint m_pressPos;
    QPoint m_pressGlobalPos;
    QPoint m_lastPos;
    bool m_stoppedGlide = false;  // the press held a gliding page: it is no tap
    QTimer m_holdTimer;
    // the finger's speed while panning (pixels per millisecond, up positive), and the glide after
    QElapsedTimer m_sinceMove;
    double m_velocity = 0;
    QTimer m_glideTimer;
    QElapsedTimer m_sinceGlideStep;
    // A finger moves the page once a frame, however many moves the touch screen reports in it:
    // each scroll moves the drawn window in memory, and a phone reports moves faster than it shows
    // frames
    int m_pendingDy = 0;
    QTimer m_frameTimer;
};
