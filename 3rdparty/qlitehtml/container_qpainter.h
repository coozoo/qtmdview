// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only WITH Qt-GPL-exception-1.0

#pragma once

#include "qlitehtml_global.h"

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QPaintDevice>
#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QTextDocument>
#include <QUrl>
#include <QVector>

#include <functional>
#include <memory>

QT_BEGIN_NAMESPACE

class DocumentContainerPrivate;
class DocumentContainerContextPrivate;

class QLITEHTML_EXPORT DocumentContainerContext
{
public:
    DocumentContainerContext();
    ~DocumentContainerContext();

    void setMasterStyleSheet(const QString &css);

private:
    std::unique_ptr<DocumentContainerContextPrivate> d;

    friend class DocumentContainer;
    friend class DocumentContainerPrivate;
};

class QLITEHTML_EXPORT DocumentContainer
{
public:
    DocumentContainer();
    virtual ~DocumentContainer();

public: // outside API
    void setPaintDevice(QPaintDevice *paintDevice);
    void setDocument(const QByteArray &data, DocumentContainerContext *context);
    bool hasDocument() const;
    void setBaseUrl(const QString &url);
    QString baseUrl() const;
    void setScrollPosition(const QPoint &pos);
    void render(int width, int height);
    void draw(QPainter *painter, const QRect &clip);
    int documentWidth() const;
    int documentHeight() const;
    int anchorY(const QString &anchorName) const;
    // qtmdview: where the elements with these ids start (the top of their border box), found in
    // one walk through the document instead of one for each; an id not found is left out
    QHash<QString, int> anchorYs(const QStringList &ids) const;
    // qtmdview: the scrolling box (overflow: auto) at a place scrolled sideways by dx; false if
    // there is none there, or it is at its end that way
    bool scrollBoxAt(const QPoint &documentPos, const QPoint &viewportPos, int dx);
    // qtmdview: the scrollbar of a scrolling box at a place (its index, or -1), and dragging its
    // thumb by dx
    int scrollbarAt(const QPoint &documentPos) const;
    // qtmdview: how many layouts there have been; places measured before the last are stale
    int layoutGeneration() const;
    // qtmdview: where the selection starts (or ends, atEnd), as the value of an attribute of the
    // nearest element around it that has one, and the number of characters from that element's
    // start to there; offset -1 without a selection or such an element
    struct SelectionAnchor
    {
        QString value;
        int offset = -1;
    };
    SelectionAnchor selectionAnchor(const QString &attribute, bool atEnd) const;
    bool dragScrollbar(int index, qreal dx);

    enum class MediaType
    {
        None,
        All,
        Screen,
        Print,
        Braille,
        Embossed,
        Handheld,
        Projection,
        Speech,
        TTY,
        TV
    };

    void setMediaType(MediaType t);

    // these return areas to redraw in document space
    QVector<QRect> mousePressEvent(const QPoint &documentPos,
                                   const QPoint &viewportPos,
                                   Qt::MouseButton button);
    QVector<QRect> mouseMoveEvent(const QPoint &documentPos, const QPoint &viewportPos);
    QVector<QRect> mouseReleaseEvent(const QPoint &documentPos,
                                     const QPoint &viewportPos,
                                     Qt::MouseButton button);
    bool isAnimationAt(const QPoint &documentPos) const;

    QVector<QRect> mouseDoubleClickEvent(const QPoint &documentPos,
                                         const QPoint &viewportPos,
                                         Qt::MouseButton button);
    QVector<QRect> leaveEvent();

    QUrl linkAt(const QPoint &documentPos, const QPoint &viewportPos);
    QUrl imageAt(const QPoint &documentPos, const QPoint &viewportPos);

    QString caption() const;
    QString selectedText() const;

    void findText(const QString &text,
                  QTextDocument::FindFlags flags,
                  bool incremental,
                  bool *wrapped,
                  bool *success,
                  QVector<QRect> *oldSelection,
                  QVector<QRect> *newSelection);

    void setDefaultFont(const QFont &font);
    QFont defaultFont() const;
    void setAntialias(bool on);
    bool antialias() const;

    using DataCallback = std::function<QByteArray(QUrl)>;
    void setDataCallback(const DataCallback &callback);
    DataCallback dataCallback() const;

    using CursorCallback = std::function<void(QCursor)>;
    void setCursorCallback(const CursorCallback &callback);

    using LinkCallback = std::function<void(QUrl)>;
    void setLinkCallback(const LinkCallback &callback);

    using PaletteCallback = std::function<QPalette()>;
    void setPaletteCallback(const PaletteCallback &callback);
    PaletteCallback paletteCallback() const;

    using ClipboardCallback = std::function<void(bool)>;
    void setClipboardCallback(const ClipboardCallback &callback);

    // called with an area in document space that needs to be redrawn,
    // e.g. because an animated image advanced to the next frame
    using RepaintCallback = std::function<void(QRect)>;
    void setRepaintCallback(const RepaintCallback &callback);

    int withFixedElementPosition(int y, const std::function<void()> &action);

private:
    std::unique_ptr<DocumentContainerPrivate> d;
};

QT_END_NAMESPACE
