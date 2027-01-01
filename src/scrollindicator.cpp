#include "scrollindicator.h"

#include <QAbstractScrollArea>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>

namespace {

const int holdMs = 700;  // shown after the page stops
const int fadeMs = 300;  // and then fading out
const int fadeFrameMs = 16;
const int barWidth = 4;
const int barMargin = 2;  // from the page's edge
const int minLength = 24;
const double alpha = 0.45;  // of the text's colour

} // namespace

ScrollIndicator::ScrollIndicator(QAbstractScrollArea *area, const bool *quiet)
    : QObject(area)
    , m_area(area)
    , m_quiet(quiet)
{
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_fadeTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_fadeTimer, &QTimer::timeout, this, [this] {
        const qint64 elapsed = m_lastScroll.elapsed();
        if (elapsed < holdMs) {
            m_fadeTimer.start(int(holdMs - elapsed));
            return;
        }
        if (elapsed > holdMs + fadeMs)
            m_fadeTimer.stop();
        else
            m_fadeTimer.setInterval(fadeFrameMs);
        m_area->viewport()->update();
    });
    connect(area->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (m_quiet && *m_quiet)
            return;
        m_lastScroll.start();
        if (!m_fadeTimer.isActive())
            m_fadeTimer.start(holdMs);
    });
}

double ScrollIndicator::opacity() const
{
    if (!m_lastScroll.isValid())
        return 0;
    const qint64 elapsed = m_lastScroll.elapsed();
    if (elapsed <= holdMs)
        return 1;
    return (std::max)(0.0, 1.0 - double(elapsed - holdMs) / fadeMs);
}

void ScrollIndicator::draw(QPainter *painter) const
{
    const QScrollBar *bar = m_area->verticalScrollBar();
    const double shown = opacity();
    if (shown <= 0 || bar->maximum() <= bar->minimum())
        return;
    const QRect page = m_area->viewport()->rect();
    const double whole = double(bar->maximum() - bar->minimum() + bar->pageStep());
    const int length = (std::max)(minLength, int(page.height() * bar->pageStep() / whole));
    const int top = int(double(page.height() - length) * (bar->value() - bar->minimum())
                        / (bar->maximum() - bar->minimum()));
    QColor color = m_area->palette().color(QPalette::Text);
    color.setAlphaF(alpha * shown);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    const QRectF thumb(page.right() + 1 - barMargin - barWidth, top, barWidth, length);
    painter->drawRoundedRect(thumb, barWidth / 2.0, barWidth / 2.0);
    painter->restore();
}
