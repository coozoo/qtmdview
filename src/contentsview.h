#pragma once

#include "markdownrenderer.h"
#include "textzoom.h"

#include <QElapsedTimer>
#include <QTreeWidget>

// The document's headings as a tree, beside it. A click goes to the heading in the view and in
// the source alike (Markdown Tools scrolled one of them only); while reading, the heading of the
// part on screen is marked.
class ContentsView : public QTreeWidget
{
    Q_OBJECT
public:
    explicit ContentsView(QWidget *parent = nullptr);

    void setHeadings(const QList<MarkdownRenderer::Heading> &headings);
    const QList<MarkdownRenderer::Heading> &headings() const { return m_headings; }
    // the line at the top of what is read: its heading is marked
    void setCurrentLine(double line);

    // its text larger by `factor`, within a readable range; back to the program's size
    void zoomBy(double factor);
    void resetZoom();

signals:
    void headingActivated(const QString &id, int line);

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    void activate(QTreeWidgetItem *item);

    QList<MarkdownRenderer::Heading> m_headings;
    QList<QTreeWidgetItem *> m_items;  // one for each heading, in order
    // a click and the activation it brings (a double click, or a desktop that opens on one
    // click) go to the heading once
    QTreeWidgetItem *m_lastActivated = nullptr;
    QElapsedTimer m_sinceActivated;
    TextZoom::WheelSteps m_wheelSteps;
};
