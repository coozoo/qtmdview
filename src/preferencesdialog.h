#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;

// Edit > Preferences: how the program looks, its language, what goes into a PDF
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreferencesDialog(QWidget *parent = nullptr);

    void accept() override;

private:
    QComboBox *m_style = nullptr;
    QComboBox *m_colors = nullptr;
    QComboBox *m_language = nullptr;
    QCheckBox *m_openGL = nullptr;  // not on Android, where it is always on
    QCheckBox *m_pageNumbers = nullptr;
    QComboBox *m_pageSize = nullptr;
};
