#pragma once

#include <QString>

// The look chosen in Preferences: the widget style, light or dark colours, the language.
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

// The style and colours, to the running program; again after they change
void apply();
// The language, once at start, before any window
void loadTranslations();
}
