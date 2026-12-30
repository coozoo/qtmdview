QT += testlib
QT -= gui
CONFIG += c++17 console testcase
CONFIG -= app_bundle
TARGET = tst_renderer

INCLUDEPATH += $$PWD/../../src
include(../../3rdparty/md4c.pri)

SOURCES += tst_renderer.cpp \
    ../../src/markdownrenderer.cpp \
    ../../src/textfile.cpp
HEADERS += ../../src/markdownrenderer.h \
    ../../src/textfile.h
