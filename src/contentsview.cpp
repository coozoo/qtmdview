#include "contentsview.h"

#include <QApplication>
#include <QHeaderView>

#include <algorithm>
#include <cmath>

ContentsView::ContentsView(QWidget *parent)
    : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setColumnCount(1);
    setUniformRowHeights(true);
    setExpandsOnDoubleClick(false);
    header()->setStretchLastSection(true);
    setTextElideMode(Qt::ElideRight);
    connect(this, &QTreeWidget::itemClicked, this, &ContentsView::activate);
    connect(this, &QTreeWidget::itemActivated, this, &ContentsView::activate);  // Enter too
}

void ContentsView::zoomBy(double factor)
{
    TextZoom::zoomBy(this, factor);
}

void ContentsView::resetZoom()
{
    QFont font = this->font();
    font.setPointSizeF(QApplication::font(this).pointSizeF());
    setFont(font);
}

void ContentsView::wheelEvent(QWheelEvent *event)
{
    // Ctrl with the wheel: larger or smaller, as the document
    if (event->modifiers() & Qt::ControlModifier) {
        if (const int steps = m_wheelSteps.add(event))
            zoomBy(std::pow(TextZoom::step, steps));
        event->accept();
        return;
    }
    QTreeWidget::wheelEvent(event);
}

void ContentsView::activate(QTreeWidgetItem *item)
{
    if (item == m_lastActivated && m_sinceActivated.isValid()
        && m_sinceActivated.elapsed() < QApplication::doubleClickInterval())
        return;
    m_lastActivated = item;
    m_sinceActivated.start();
    const qsizetype index = m_items.indexOf(item);
    if (index < 0)
        return;
    emit headingActivated(m_headings.at(index).id, m_headings.at(index).line);
    // the heading clicked stays marked, though near the end the view cannot bring it to its top
    // and the scrolling marked the one above it (if the tree is still the same one)
    if (index < m_items.size() && m_items.at(index) == item) {
        const QSignalBlocker blocker(this);
        setCurrentItem(item);
    }
}

void ContentsView::setHeadings(const QList<MarkdownRenderer::Heading> &headings)
{
    // the same headings, only moved by typing: the tree stays as it is, folded or not
    bool same = headings.size() == m_headings.size();
    for (qsizetype i = 0; same && i < headings.size(); ++i)
        same = headings.at(i).level == m_headings.at(i).level && headings.at(i).text == m_headings.at(i).text;
    m_headings = headings;
    if (same)
        return;

    clear();
    m_items.clear();
    m_lastActivated = nullptr;
    // each under the nearest heading before it of a higher level
    QList<std::pair<int, QTreeWidgetItem *>> parents;
    for (const MarkdownRenderer::Heading &heading : headings) {
        while (!parents.isEmpty() && parents.last().first >= heading.level)
            parents.removeLast();
        auto *item = parents.isEmpty() ? new QTreeWidgetItem(this) : new QTreeWidgetItem(parents.last().second);
        item->setText(0, heading.text.isEmpty() ? tr("(untitled)") : heading.text);
        item->setToolTip(0, heading.text);
        parents.append({heading.level, item});
        m_items.append(item);
    }
    expandAll();
}

void ContentsView::setCurrentLine(double line)
{
    // the last heading at or above the top of what is read (they are in the order of their lines)
    const auto after = std::upper_bound(m_headings.cbegin(), m_headings.cend(), line + 0.5,
                                        [](double l, const MarkdownRenderer::Heading &h) { return l < h.line; });
    const qsizetype current = (after - m_headings.cbegin()) - 1;
    QTreeWidgetItem *item = current >= 0 ? m_items.at(current) : nullptr;
    // inside a part folded by the user: the part is marked, and stays folded (scrolling to the
    // heading itself would open it)
    for (QTreeWidgetItem *parent = item ? item->parent() : nullptr; parent; parent = parent->parent()) {
        if (!parent->isExpanded())
            item = parent;
    }
    if (item == currentItem())
        return;
    const QSignalBlocker blocker(this);
    setCurrentItem(item);
    if (item)
        scrollToItem(item);
}
