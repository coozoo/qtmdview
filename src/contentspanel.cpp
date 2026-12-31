#include "contentspanel.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>

#include <algorithm>

namespace {

const int slideMs = 180;
const double sheetShare = 0.7;  // of the area's height
const int dimAlpha = 110;

} // namespace

ContentsPanel::ContentsPanel(QWidget *sheet, QWidget *area)
    : QWidget(area)
    , m_sheet(sheet)
{
    sheet->setParent(this);
    sheet->show();  // a widget given another parent is hidden
    sheet->setAutoFillBackground(true);
    m_animation = new QPropertyAnimation(sheet, "geometry", this);
    m_animation->setDuration(slideMs);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QPropertyAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(m_animation, &QPropertyAnimation::finished, this, [this] {
        if (m_open)
            layoutSheet();  // the window may have been turned while it came down
        else
            hide();
    });
    area->installEventFilter(this);
    setGeometry(area->rect());
    hide();
}

void ContentsPanel::open()
{
    if (m_open)
        return;
    m_open = true;
    setGeometry(parentWidget()->rect());
    raise();
    show();
    m_animation->stop();
    m_animation->setStartValue(sheetRect(false));
    m_animation->setEndValue(sheetRect(true));
    m_animation->start();
    m_sheet->setFocus();
    emit openChanged(true);
}

void ContentsPanel::close()
{
    if (!m_open)
        return;
    m_open = false;
    m_animation->stop();
    m_animation->setStartValue(m_sheet->geometry());
    m_animation->setEndValue(sheetRect(false));
    m_animation->start();
    emit openChanged(false);
}

QRect ContentsPanel::sheetRect(bool open) const
{
    const int sheet = int(height() * sheetShare);
    return QRect(0, open ? 0 : -sheet, width(), sheet);
}

void ContentsPanel::layoutSheet()
{
    if (m_animation->state() != QAbstractAnimation::Running)
        m_sheet->setGeometry(sheetRect(m_open));
}

bool ContentsPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
        layoutSheet();
    }
    return QWidget::eventFilter(watched, event);
}

void ContentsPanel::paintEvent(QPaintEvent *)
{
    // the page below, dimmed as far as the sheet is down
    const QRect sheet = m_sheet->geometry();
    const double shown = sheet.height() > 0 ? double(sheet.bottom() + 1) / sheet.height() : 0;
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0, 0, 0, int(dimAlpha * (std::max)(0.0, shown))));
}

void ContentsPanel::mousePressEvent(QMouseEvent *event)
{
    // below the sheet: put away
    event->accept();
    close();
}
