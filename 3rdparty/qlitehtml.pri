# qlitehtml: litehtml drawn with QPainter in a scrolling widget (GPL-3.0 with the Qt exception,
# see qlitehtml/LICENSES). From Qt Creator, where it shows the help.
include($$PWD/litehtml.pri)

INCLUDEPATH *= $$PWD/qlitehtml
HEADERS += \
    $$PWD/qlitehtml/container_qpainter.h \
    $$PWD/qlitehtml/container_qpainter_p.h \
    $$PWD/qlitehtml/qlitehtml_global.h \
    $$PWD/qlitehtml/qlitehtmlwidget.h
SOURCES += \
    $$PWD/qlitehtml/container_qpainter.cpp \
    $$PWD/qlitehtml/qlitehtmlwidget.cpp

DEFINES *= QLITEHTML_STATIC_LIBRARY
# QLiteHtmlWidget::print() is not used: src/pdfexport.cpp draws the pages with QPdfWriter, which
# is in QtGui, and Qt PrintSupport is not needed
DEFINES *= QLITEHTML_HAS_QPRINTER=0
