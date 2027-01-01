#pragma once

#include <QColor>
#include <QString>

class QPalette;
class QWidget;

// The look chosen in Preferences: the widget style, light or dark colours, the language, how the
// document is drawn.
// As in the other programs (trackrideviz, qtjsondiff): the same settings, the same palettes.
namespace Appearance
{
enum class Colors { System, Light, Dark };

QString style();  // as QStyleFactory names it; empty for the platform's own
void setStyle(const QString &style);
Colors colors();
void setColors(Colors colors);
// the language the system has, rather than one chosen
inline const QString systemLanguage = QStringLiteral("system");
QString language();  // systemLanguage, "en_US", "uk_UA"
void setLanguage(const QString &language);
// the document and the source drawn by OpenGL (by the GPU) rather than into the window's image:
// smoother on a slow processor, some 100 MB more for the driver; read when the views are made.
// Always on Android, where the window's image is copied and uploaded each frame; off by default
// elsewhere. QTMDVIEW_OPENGL=1 or QTMDVIEW_RASTER=1 decides it anyway, to compare.
bool openGL();
// the setting itself, and whether an environment variable overrides it
bool openGLSetting();
bool openGLForced();
void setOpenGL(bool on);

// A selection's colour that its text, left in the text's own colour, reads well over: the
// highlight mixed into the background, as much of it as leaves the text 7:1 (WCAG's stricter
// level). A light highlight under a dark theme's light text (Android's) could not be read.
QColor readableHighlight(const QPalette &palette);
// A view whose selected text keeps its own colour (the source, the document) given that
// highlight, from the program's palette: again when the palette changes (its PaletteChange)
void useReadableSelection(QWidget *widget);

// The style and colours, to the running program; again after they change
void apply();
// The language, once at start, before any window
void loadTranslations();
}
