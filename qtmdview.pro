#-------------------------------------------------
#
# Qt Markdown View: a Markdown viewer that is an editor when asked
#
#-------------------------------------------------

# svg: the icons that come with the program (images/icons) are drawn by its plugin, which the
# deploy tools bring along only for a program linked to it
QT       += core gui widgets network openglwidgets svg

TARGET = qtmdview
TEMPLATE = app
TRANSLATIONS = ./translations/$${TARGET}_en_US.ts ./translations/$${TARGET}_uk_UA.ts

CONFIG += c++20

# Qt's own headers trip this warning of GCC 16; nothing of ours to fix
*-g++*: QMAKE_CXXFLAGS_WARN_ON += -Wno-sfinae-incomplete
# the translations are built and go into the program (as :/i18n), so no file is to be found
CONFIG += lrelease embed_translations
# No QT_NO_DEBUG_OUTPUT, as the other programs have: with it qlitehtml's qDebug(log) does not
# compile (log is then also ::log of <cmath>). Its category shows critical messages only anyway.

INCLUDEPATH += $$PWD/src

# the release this is, built in by build_all.yml: such a copy looks for newer ones (ReleaseCheck)
RELEASE_TAG = $$(QTMDVIEW_RELEASE_TAG)
!isEmpty(RELEASE_TAG): DEFINES += QTMDVIEW_RELEASE_TAG=\\\"$$RELEASE_TAG\\\"

# Everything it needs besides Qt is in 3rdparty/ and built in: no library to find on any system,
# and the same rendering everywhere (see 3rdparty/README.md)
include(3rdparty/md4c.pri)
include(3rdparty/qlitehtml.pri)

SOURCES += main.cpp \
    src/appearance.cpp \
    src/contentspanel.cpp \
    src/contentsview.cpp \
    src/documentview.cpp \
    src/mainwindow.cpp \
    src/markdownhighlighter.cpp \
    src/markdownrenderer.cpp \
    src/pdfexport.cpp \
    src/preferencesdialog.cpp \
    src/releasecheck.cpp \
    src/scrollindicator.cpp \
    src/sourceeditor.cpp \
    src/textfile.cpp \
    src/touchgestures.cpp \
    src/updater.cpp

HEADERS += \
    src/appearance.h \
    src/contentspanel.h \
    src/contentsview.h \
    src/documentview.h \
    src/glsurface.h \
    src/icons.h \
    src/mainwindow.h \
    src/markdownhighlighter.h \
    src/markdownrenderer.h \
    src/pdfexport.h \
    src/phonedialog.h \
    src/preferencesdialog.h \
    src/releasecheck.h \
    src/scrollindicator.h \
    src/sourceeditor.h \
    src/textfile.h \
    src/textzoom.h \
    src/touchgestures.h \
    src/updater.h

RESOURCES += resources/qtmdview.qrc

win32:RC_FILE = qtmdview.rc
macx:ICON = qtmdview.icns

binary.files += $$TARGET
binary.path = /usr/bin
icon.files += images/qtmdview.png
icon.path += /usr/share/icons/hicolor/256x256/apps
desktop.files += $${TARGET}.desktop
desktop.path += /usr/share/applications/
metainfo.files += io.github.coozoo.qtmdview.metainfo.xml
metainfo.path = /usr/share/metainfo
!android: INSTALLS += binary icon desktop metainfo

# Android: the phone's layout (MainWindow::phoneLayout), built by build_all.yml for 64-bit ARM
android {
    ANDROID_ABIS = arm64-v8a
    ANDROID_MIN_SDK_VERSION = 28
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
    ANDROID_VERSION_NAME = $$(QTMDVIEW_ANDROID_VERSION)
    isEmpty(ANDROID_VERSION_NAME): ANDROID_VERSION_NAME = 0
    ANDROID_VERSION_CODE = $$(QTMDVIEW_ANDROID_VERSION_CODE)
    isEmpty(ANDROID_VERSION_CODE): ANDROID_VERSION_CODE = 1
    # OpenSSL, built by CI: Qt for Android has no HTTPS without it (the check for newer releases)
    OPENSSL_LIBS = $$(QTMDVIEW_ANDROID_OPENSSL)
    !isEmpty(OPENSSL_LIBS): ANDROID_EXTRA_LIBS += $$OPENSSL_LIBS/libcrypto_3.so $$OPENSSL_LIBS/libssl_3.so
    DISTFILES += android/AndroidManifest.xml android/src/io/github/coozoo/qtmdview/MdViewActivity.java
}

# Tests are opt-in: pass `CONFIG+=tests` to qmake to add the `check`
# target. Release builds (build_all.yml) never set it.
#
# Tests build into a shadow subdir under the current Makefile dir
# ($$OUT_PWD). Source path comes from $$PWD.
tests {
    check.commands = \
        mkdir -p $$OUT_PWD/tests-shadow && \
        cd $$OUT_PWD/tests-shadow && \
        $(QMAKE) $$PWD/tests/tests.pro && \
        $(MAKE) && \
        QT_QPA_PLATFORM=offscreen ./renderer/tst_renderer

    QMAKE_EXTRA_TARGETS += check
}
