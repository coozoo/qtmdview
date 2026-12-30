# md4c: the Markdown parser (MIT, see md4c/LICENSE.md). Only the parser: the HTML is made by
# src/markdownrenderer.cpp, which decides what raw HTML in a document may pass.
INCLUDEPATH *= $$PWD/md4c
HEADERS += $$PWD/md4c/md4c.h
SOURCES += $$PWD/md4c/md4c.c
