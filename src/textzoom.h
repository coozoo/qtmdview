#pragma once

#include <QFont>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>

// Text made larger or smaller where it is not a page (the source, the contents): Ctrl with the
// wheel, a pinch, View > Zoom In and Out
namespace TextZoom {

constexpr double step = 1.1;  // larger by this for each step
constexpr double minPointSize = 6;
constexpr double maxPointSize = 48;

// the widget's font larger by `factor`, within a readable range
inline void zoomBy(QWidget *widget, double factor)
{
    QFont font = widget->font();
    const double size = font.pointSizeF();
    if (size <= 0)
        return;  // set in pixels: left as it is
    font.setPointSizeF(std::clamp(size * factor, minPointSize, maxPointSize));
    widget->setFont(font);
}

// The wheel turned with Ctrl, as whole steps of a notch each: a touchpad sends small ones, which
// are gathered here until they make a step
class WheelSteps
{
public:
    static constexpr int notch = 120;  // QWheelEvent's angle for one notch

    // the steps this turn completes (up positive), the rest kept for the next
    int add(const QWheelEvent *event)
    {
        m_delta += event->angleDelta().y();
        const int steps = m_delta / notch;
        m_delta -= steps * notch;
        return steps;
    }

private:
    int m_delta = 0;
};

} // namespace TextZoom
