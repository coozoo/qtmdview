#pragma once

#include <QPointer>
#include <QWidget>

class QPropertyAnimation;

// The contents on a phone: a sheet that comes down from the top over the document, with the page
// dimmed below it. A tap below it puts it away, as Back does and as choosing a heading should.
class ContentsPanel : public QWidget
{
    Q_OBJECT
public:
    // over `area`, whose size it follows; `sheet` is what it shows (the contents)
    ContentsPanel(QWidget *sheet, QWidget *area);

    bool isOpen() const { return m_open; }
    void open();
    void close();
    void toggle() { m_open ? close() : open(); }

signals:
    void openChanged(bool open);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    QRect sheetRect(bool open) const;
    void layoutSheet();

    QPointer<QWidget> m_sheet;
    QPropertyAnimation *m_animation = nullptr;
    bool m_open = false;
};
