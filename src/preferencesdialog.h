#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QScrollArea;

// Edit > Preferences: how the program looks, its language, what goes into a PDF
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreferencesDialog(QWidget *parent = nullptr);

    void accept() override;

    // On a phone: the whole of `window`, following it when it turns; the settings scroll then
    void fitWindow(QWidget *window);

private:
    QScrollArea *m_scroll = nullptr;
    QComboBox *m_style = nullptr;
    QComboBox *m_colors = nullptr;
    QComboBox *m_language = nullptr;
    QCheckBox *m_openGL = nullptr;  // not on Android, where it is always on
    QCheckBox *m_pageNumbers = nullptr;
    QComboBox *m_pageSize = nullptr;
};
