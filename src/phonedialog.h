#pragma once

#include <QDialog>
#include <QWindow>

// A dialog on a phone: the whole of the program's window, following it when the phone turns. Laid
// out wider than the screen and squeezed to it, its text was cut off and its buttons went past
// the edge. (Android's Back closes any dialog: MainWindow, in the phone's layout.)
inline void fitPhoneWindow(QDialog *dialog, QWidget *window)
{
    dialog->resize(window->size());
    dialog->setWindowState(dialog->windowState() | Qt::WindowMaximized);
    if (QWindow *handle = window->windowHandle()) {
        const auto follow = [dialog, window] { dialog->resize(window->size()); };
        QObject::connect(handle, &QWindow::widthChanged, dialog, follow);
        QObject::connect(handle, &QWindow::heightChanged, dialog, follow);
    }
}
