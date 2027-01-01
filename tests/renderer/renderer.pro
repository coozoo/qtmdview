QT += testlib network
QT -= gui
CONFIG += c++20 console testcase

# Qt's own headers trip this warning of GCC 16; nothing of ours to fix
*-g++*: QMAKE_CXXFLAGS_WARN_ON += -Wno-sfinae-incomplete
CONFIG -= app_bundle
TARGET = tst_renderer

INCLUDEPATH += $$PWD/../../src
include(../../3rdparty/md4c.pri)

SOURCES += tst_renderer.cpp \
    ../../src/markdownrenderer.cpp \
    ../../src/releasecheck.cpp \
    ../../src/textfile.cpp
HEADERS += ../../src/markdownrenderer.h \
    ../../src/releasecheck.h \
    ../../src/textfile.h
