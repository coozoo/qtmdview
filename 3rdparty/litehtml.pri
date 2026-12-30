# litehtml: the HTML/CSS layout engine (BSD-3-Clause, see litehtml/LICENSE), with the gumbo HTML
# parser it carries (Apache-2.0, see litehtml/src/gumbo/LICENSE). Compiled into the program,
# the file lists taken from the folders: an updated copy (tools/update-3rdparty.sh) adds and
# drops files without anything to edit here.
LH = $$PWD/litehtml
GB = $$LH/src/gumbo

INCLUDEPATH *= $$LH/include $$LH/include/litehtml $$GB/include $$GB/include/gumbo
win32: INCLUDEPATH *= $$GB/visualc/include

SOURCES += $$files($$GB/*.c) $$files($$LH/src/*.cpp)
HEADERS += $$files($$LH/include/litehtml/*.h) $$files($$GB/include/gumbo/*.h)

# their own code: their warnings are not ours to fix
QMAKE_CFLAGS += -w
# a layout engine built without optimization is too slow to scroll, even in debug builds
QMAKE_CFLAGS_DEBUG += -O2
QMAKE_CXXFLAGS_DEBUG += -O2
