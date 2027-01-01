#pragma once

#include <QIcon>
#include <QString>

// Icons of menus and buttons: the desktop theme's own where it has one, so the program looks
// like the rest of the desktop, otherwise the Tango one that comes with it (Windows, macOS and
// Android have no theme). `name` is a freedesktop icon name, and the shipped picture's too.
namespace Icons
{
inline QIcon named(const QString &name)
{
    return QIcon::fromTheme(name, QIcon(QStringLiteral(":/images/icons/%1.svg").arg(name)));
}
}
