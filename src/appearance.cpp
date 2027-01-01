#include "appearance.h"

#include <QApplication>
#include <QWidget>
#include <QLibraryInfo>
#include <QLocale>
#include <QPalette>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QStyleFactory>
#include <QTranslator>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

const char styleKey[] = "appearance/style";
const char colorsKey[] = "appearance/colorScheme";
const char languageKey[] = "appearance/language";
const char openGLKey[] = "appearance/openGL";
// as Colors has them, in its order
const char *const colorWords[] = {"system", "light", "dark"};
static_assert(std::size(colorWords) == int(Appearance::Colors::Dark) + 1);

// Both schemes are spelled out in full. Asking the style for its "standard" palette is not
// enough: current styles derive part of it from the desktop's own colour scheme, which gives
// light text on a light window when the two disagree.
QPalette makePalette(const QColor &window, const QColor &base, const QColor &text, const QColor &disabled,
                     const QColor &highlight, bool dark)
{
    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, dark ? window : window.lighter(103));
    palette.setColor(QPalette::ToolTipBase, dark ? window : QColor(255, 255, 220));
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::PlaceholderText, disabled);
    palette.setColor(QPalette::Button, window);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::Link, dark ? highlight.lighter(130) : QColor(0, 0, 255));
    palette.setColor(QPalette::LinkVisited, dark ? highlight.lighter(110) : QColor(128, 0, 128));
    palette.setColor(QPalette::Highlight, highlight);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Light, dark ? window.lighter(150) : QColor(255, 255, 255));
    palette.setColor(QPalette::Midlight, dark ? window.lighter(125) : window.lighter(105));
    palette.setColor(QPalette::Mid, window.darker(130));
    palette.setColor(QPalette::Dark, dark ? window.darker(160) : window.darker(150));
    palette.setColor(QPalette::Shadow, dark ? QColor(0, 0, 0) : QColor(118, 118, 118));
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, disabled);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, dark ? QColor(80, 80, 80) : QColor(145, 145, 145));
    return palette;
}

QPalette darkPalette()
{
    return makePalette(QColor(45, 45, 48), QColor(30, 30, 32), QColor(220, 220, 220), QColor(128, 128, 128),
                       QColor(42, 130, 218), true);
}

QPalette lightPalette()
{
    return makePalette(QColor(239, 239, 239), QColor(255, 255, 255), QColor(0, 0, 0), QColor(150, 150, 150),
                       QColor(48, 140, 198), false);
}

} // namespace

QString Appearance::style()
{
    return QSettings().value(styleKey).toString();
}

void Appearance::setStyle(const QString &style)
{
    QSettings().setValue(styleKey, style);
}

Appearance::Colors Appearance::colors()
{
    const QString word = QSettings().value(colorsKey).toString();
    for (int i = 0; i < int(std::size(colorWords)); ++i) {
        if (word == QLatin1String(colorWords[i]))
            return Colors(i);
    }
    return Colors::System;
}

void Appearance::setColors(Colors colors)
{
    QSettings().setValue(colorsKey, QString::fromLatin1(colorWords[int(colors)]));
}

QString Appearance::language()
{
    const QString language = QSettings().value(languageKey).toString();
    return language.isEmpty() ? systemLanguage : language;
}

void Appearance::setLanguage(const QString &language)
{
    QSettings().setValue(languageKey, language);
}

bool Appearance::openGL()
{
    if (qEnvironmentVariableIsSet("QTMDVIEW_RASTER"))
        return false;
    if (qEnvironmentVariableIsSet("QTMDVIEW_OPENGL"))
        return true;
#ifdef Q_OS_ANDROID
    return true;
#else
    return openGLSetting();
#endif
}

bool Appearance::openGLSetting()
{
    return QSettings().value(openGLKey, false).toBool();
}

bool Appearance::openGLForced()
{
    return qEnvironmentVariableIsSet("QTMDVIEW_RASTER") || qEnvironmentVariableIsSet("QTMDVIEW_OPENGL");
}

void Appearance::setOpenGL(bool on)
{
    QSettings().setValue(openGLKey, on);
}

namespace {

// WCAG's relative luminance of a colour, and the contrast of two
double relativeLuminance(const QColor &color)
{
    const auto linear = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

double contrast(double a, double b)
{
    return ((std::max)(a, b) + 0.05) / ((std::min)(a, b) + 0.05);
}

// Text on a highlight (a menu's item, a list's): the palette's own colour where it reads there,
// else black or white, whichever reads better. Android's colours from the wallpaper (Material You)
// came as a light highlight with white text on it.
void readableHighlightedText()
{
    const double minContrast = 4.5;  // WCAG's level for ordinary text
    const QPalette now = QApplication::palette();
    const double highlight = relativeLuminance(now.color(QPalette::Highlight));
    const QColor text = now.color(QPalette::HighlightedText);
    if (contrast(highlight, relativeLuminance(text)) >= minContrast)
        return;
    const QColor better = contrast(highlight, 0) >= contrast(highlight, 1) ? QColor(Qt::black) : QColor(Qt::white);
    // only this colour: the others stay the platform's, and follow it when it changes
    QPalette readable;
    readable.setColor(QPalette::HighlightedText, better);
    QApplication::setPalette(readable);
}

// The system's colours. On Android ours instead, light or dark as the system is: its own come from
// the wallpaper (Material You), a light highlight that even its text could not be read on.
// Elsewhere the platform's, with text on the highlight made readable where it is not.
void applySystemColors(bool first)
{
#if defined(Q_OS_ANDROID) && QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    Q_UNUSED(first)
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    QApplication::setPalette(dark ? darkPalette() : lightPalette());
#else
    // a default-constructed palette hands the colours back to the platform; at start there is
    // nothing to hand back
    if (!first)
        QApplication::setPalette(QPalette());
    readableHighlightedText();
#endif
}

} // namespace

QColor Appearance::readableHighlight(const QPalette &palette)
{
    // the highlight's share in it, lowered in steps of 0.05 from 0.4 to 0.1 until the text reads
    const int maxSteps = 8;
    const int minSteps = 2;
    const double step = 0.05;
    const double wanted = 7;
    const QColor base = palette.color(QPalette::Base);
    const QColor highlight = palette.color(QPalette::Highlight);
    const double text = relativeLuminance(palette.color(QPalette::Text));
    QColor fill;
    for (int steps = maxSteps; steps >= minSteps; --steps) {
        const double share = steps * step;
        fill = QColor::fromRgbF(base.redF() + (highlight.redF() - base.redF()) * share,
                                base.greenF() + (highlight.greenF() - base.greenF()) * share,
                                base.blueF() + (highlight.blueF() - base.blueF()) * share);
        if (contrast(text, relativeLuminance(fill)) >= wanted)
            break;
    }
    return fill;
}

void Appearance::useReadableSelection(QWidget *widget)
{
    // from the program's palette: the widget's highlight is the mixed one already
    const QPalette colors = QApplication::palette(widget);
    const QColor fill = readableHighlight(colors);
    const QColor text = colors.color(QPalette::Text);
    QPalette own = widget->palette();
    if (own.color(QPalette::Highlight) == fill && own.color(QPalette::HighlightedText) == text)
        return;  // (and no palette change of its own again)
    own.setColor(QPalette::Highlight, fill);
    own.setColor(QPalette::HighlightedText, text);
    widget->setPalette(own);
}

void Appearance::apply()
{
    // what the platform gave, before anything was changed
    static const QString platformStyle = QApplication::style()->objectName();

    const QString wanted = style();
    const Colors scheme = colors();
    QString chosen = QStyleFactory::keys().contains(wanted, Qt::CaseInsensitive) ? wanted : platformStyle;
    // Our light or dark colours need a style that draws with them. Windows' and macOS's own draw
    // their buttons and menus as the system does, whatever the palette: our dark theme's light
    // text on their light grey, or windows11's dark menus under our dark text. KDE's Breeze paints
    // the menu bar and the tool bars in the KDE scheme's header colours. They are Fusion then,
    // also when chosen (the preferences say so).
    static const QStringList nativeStyles = {QStringLiteral("windowsvista"), QStringLiteral("windows11"),
                                             QStringLiteral("macos"), QStringLiteral("breeze")};
    if (scheme != Colors::System && nativeStyles.contains(chosen, Qt::CaseInsensitive))
        chosen = QStringLiteral("Fusion");

    // Only a change is applied: setting the same palette again turns Qt 6.2's widgets light
    static bool applied = false;
    static QString appliedStyle;
    static Colors appliedColors = Colors::System;
    if (applied && chosen == appliedStyle && scheme == appliedColors)
        return;
    const bool first = !applied;
    applied = true;
    appliedStyle = chosen;
    appliedColors = scheme;

    if (QApplication::style()->objectName().compare(chosen, Qt::CaseInsensitive) != 0)
        QApplication::setStyle(chosen);

    // A platform theme may have installed an application style sheet (qt5ct and qt6ct do).
    // Widgets it styles keep a private copy of the palette and would stay in the old colours, so
    // the sheet is taken off while the palette changes and put back afterwards.
    const QString styleSheet = qApp->styleSheet();
    if (!styleSheet.isEmpty())
        qApp->setStyleSheet(QString());
    switch (scheme) {
    case Colors::Dark: QApplication::setPalette(darkPalette()); break;
    case Colors::Light: QApplication::setPalette(lightPalette()); break;
    case Colors::System:
        applySystemColors(first);
        break;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // the system turned light or dark
    if (first) {
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [] {
            if (colors() == Colors::System)
                applySystemColors(false);
        });
    }
#endif
    if (!styleSheet.isEmpty())
        qApp->setStyleSheet(styleSheet);
}

void Appearance::loadTranslations()
{
    const QString chosen = language();
    if (chosen != systemLanguage)
        QLocale::setDefault(QLocale(chosen));  // numbers too

    // ours are built in (CONFIG += embed_translations, under :/i18n); Qt's own, for its
    // dialogs' buttons, come with Qt where it is installed
    auto *ours = new QTranslator(qApp);
    if (ours->load(QLocale(), QStringLiteral("qtmdview"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        QApplication::installTranslator(ours);
    else
        delete ours;
    auto *qt = new QTranslator(qApp);
    if (qt->load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"),
                 QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QApplication::installTranslator(qt);
    else
        delete qt;
}
