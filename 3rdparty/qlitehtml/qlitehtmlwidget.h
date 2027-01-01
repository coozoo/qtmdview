// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only WITH Qt-GPL-exception-1.0

#pragma once

#include "qlitehtml_global.h"
#include "container_qpainter.h"

#include <QAbstractScrollArea>
#include <QTextDocument>

QT_FORWARD_DECLARE_CLASS(QPrinter)

#include <functional>

QT_BEGIN_NAMESPACE

class QLiteHtmlWidgetPrivate;

class QLITEHTML_EXPORT QLiteHtmlWidget : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit QLiteHtmlWidget(QWidget *parent = nullptr);
    ~QLiteHtmlWidget() override;

    void setMasterStyleSheet(const QString &css);

    // declaring the getters Q_INVOKABLE to make them Squish-testable
    void setUrl(const QUrl &url);
    Q_INVOKABLE QUrl url() const;
    void setHtml(const QString &content);
    Q_INVOKABLE QString html() const;
    Q_INVOKABLE QString title() const;

    void setZoomFactor(qreal scale);
    qreal zoomFactor() const;

    bool findText(const QString &text,
                  QTextDocument::FindFlags flags,
                  bool incremental,
                  bool *wrapped = nullptr);

    void setDefaultFont(const QFont &font);
    QFont defaultFont() const;
    void setAntialias(bool on);

    void scrollToAnchor(const QString &name);
    // qtmdview: where the elements with these ids start, in document coordinates (as the
    // vertical scroll bar's value), found in one walk through the document; an id not found is
    // left out
    QHash<QString, int> anchorYs(const QStringList &ids) const;
    // qtmdview: the scrolling box (a code block) at a place in the viewport scrolled sideways by
    // dx; false if there is none there, or it is at its end that way
    bool scrollBoxAt(const QPoint &pos, int dx);
    // qtmdview: the scrollbar of a scrolling box at a place in the viewport (an index, or -1), and
    // dragging its thumb by dx pixels of the viewport
    int scrollbarAt(const QPoint &pos) const;
    // qtmdview: how many times the document has been laid out (a new text, width, zoom...)
    int layoutGeneration() const;
    // qtmdview: see DocumentContainer::selectionAnchor()
    DocumentContainer::SelectionAnchor selectionAnchor(const QString &attribute, bool atEnd) const;
    bool dragScrollbar(int index, int dx);

    using ResourceHandler = std::function<QByteArray(QUrl)>;
    void setResourceHandler(const ResourceHandler &handler);

    // declaring this Q_INVOKABLE to make it Squish-testable
    Q_INVOKABLE QString selectedText() const;

    void print(QPrinter *printer);

signals:
    void linkClicked(const QUrl &url);
    void linkHighlighted(const QUrl &url);
    void copyAvailable(bool available);
    void contextMenuRequested(const QPoint &pos, const QUrl &url, const QUrl &imageUrl);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    // qtmdview: the pixels already drawn moved, only what comes into sight drawn
    void scrollContentsBy(int dx, int dy) override;
    // qtmdview: a part of the page changed, in the viewport's pixels (the whole page when null):
    // every change goes through here, for a view that keeps what it drew
    virtual void updateViewport(const QRect &rect = QRect());
    // qtmdview: the page drawn at the painter's origin, from `top` down for `height` (in the
    // viewport's pixels, from the top of the document), at the zoom and the sideways scroll there
    // are
    void drawPage(QPainter *painter, int top, int height);

private:
    void updateHightlightedLink();
    void setHightlightedLink(const QUrl &url);
    void withFixedTextPosition(const std::function<void()> &action);
    void render();
    QPoint scrollPosition() const;
    void htmlPos(const QPoint &pos, QPoint *viewportPos, QPoint *htmlPos) const;
    QPoint toVirtual(const QPoint &p) const;
    QSize toVirtual(const QSize &s) const;
    QRect toVirtual(const QRect &r) const;
    QRect fromVirtual(const QRect &r) const;

    QLiteHtmlWidgetPrivate *d;
};

QT_END_NAMESPACE
