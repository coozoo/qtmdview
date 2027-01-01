#pragma once

#include <QDialog>
#include <QKeyEvent>
#include <QWindow>

// A dialog on a phone: the whole of the program's window, following it when the phone turns. Laid
// out wider than the screen and squeezed to it, its text was cut off and its buttons went past
// the edge. (Android's Back closes any dialog: BackClosesDialogs, in the phone's layout.)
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

// Android's Back closing a dialog, as Escape does (which is all a dialog knows): for the whole
// program, as the filter of its application
class BackClosesDialogs : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress || static_cast<QKeyEvent *>(event)->key() != Qt::Key_Back)
            return false;
        auto *widget = qobject_cast<QWidget *>(watched);
        auto *dialog = widget ? qobject_cast<QDialog *>(widget->window()) : nullptr;
        if (!dialog || !dialog->isVisible())
            return false;
        dialog->reject();
        return true;
    }
};
