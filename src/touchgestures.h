#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QTimer>

#include <functional>

class QAbstractScrollArea;
class QTouchEvent;

// What a finger does over a scroll area, for the phone layout. A drag up or down scrolls the page,
// which glides on after a flick; a drag sideways is a swipe, or scrolls what is under the finger
// that scrolls sideways itself (a code block); a press held still starts a selection, which the
// drag then makes; a tap is a click (a link, the cursor). Qt makes mouse events of the touches
// that no widget takes, so the same works, and is tried, with a mouse. Two fingers moving apart
// or together are a pinch, seen in the window's own touches (Qt makes no mouse events of a second
// finger).
class TouchGestures : public QObject
{
    Q_OBJECT
public:
    // the page moved by dy pixels (up for a positive dy); false if it is at its end that way
    using ScrollBy = std::function<bool(int dy)>;
    // what is at a place in the viewport scrolled sideways by dx pixels; false if nothing did
    using ScrollSideways = std::function<bool(const QPoint &pos, int dx)>;

    // a pinch: larger by `factor` from where it began, about `center` (in the viewport); `done`
    // once the fingers are lifted
    using Pinch = std::function<void(double factor, const QPoint &center, bool done)>;

    TouchGestures(QAbstractScrollArea *area, ScrollBy scrollBy, ScrollSideways sideways = {});

    void setEnabled(bool enabled);
    void setPinch(Pinch pinch);
    // a press held still starts the widget's selection (on); off, it is left to the system's own
    // (Android's handles and menu, over a text editor), the finger then doing nothing until lifted
    void setHoldSelects(bool selects) { m_holdSelects = selects; }

signals:
    // a swipe: the finger went to the left, or to the right
    void swiped(bool towardsLeft);
    // the page has stopped: lifted without a glide, or the glide over
    void settled();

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
        Held,      // a long press left to the system's selection
    };

    // a window's touches: true when taken for a pinch
    bool touch(QTouchEvent *event);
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
    bool m_holdSelects = true;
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
    Pinch m_pinch;
    bool m_pinching = false;  // until the last finger is lifted
    bool m_pinchDone = false;  // a finger lifted: what is left of the touch is not a drag
    double m_pinchStartDistance = 0;
    double m_pinchFactor = 1;
    QPoint m_pinchCenter;
    // the release Qt makes for the first finger after a pinch: no tap
    bool m_swallowRelease = false;
};
