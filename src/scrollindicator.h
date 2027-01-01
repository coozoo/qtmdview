#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class QAbstractScrollArea;
class QPainter;

// A thin bar drawn on a scroll area's page while it scrolls, fading after, in place of its scroll
// bar (turned off): for a finger, which scrolls the page itself. For a page drawn by OpenGL
// (GlSurface): a scroll bar beside it, repainted with each step, has the whole window's image
// copied every time. The page draws it last (draw()); this has it drawn again as it fades.
class ScrollIndicator : public QObject
{
public:
    // while *quiet is true the area's scrolls are not shown: the program's own, the page drawn
    // again in the same place
    explicit ScrollIndicator(QAbstractScrollArea *area, const bool *quiet = nullptr);

    void draw(QPainter *painter) const;

private:
    // how much of it shows: 1 while scrolling, down to 0 as it fades
    double opacity() const;

    QAbstractScrollArea *m_area;
    const bool *m_quiet;
    QElapsedTimer m_lastScroll;  // since the page last moved
    QTimer m_fadeTimer;  // held while it moves, then a drawing for each frame of the fading
};
