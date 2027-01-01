#include "preferencesdialog.h"

#include "appearance.h"
#include "pdfexport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QScrollArea>
#include <QScroller>
#include <QStyleFactory>
#include <QVBoxLayout>
#include <QWindow>

namespace {

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

void select(QComboBox *combo, const QVariant &value)
{
    const int index = combo->findData(value);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

} // namespace

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));

    auto *look = new QGroupBox(tr("Appearance"), this);
    m_style = new QComboBox(look);
    m_style->addItem(tr("System default"), QString());
    for (const QString &style : QStyleFactory::keys())
        m_style->addItem(style, style);
    m_colors = new QComboBox(look);
    m_colors->addItem(tr("System default"), int(Appearance::Colors::System));
    m_colors->addItem(tr("Light"), int(Appearance::Colors::Light));
    m_colors->addItem(tr("Dark"), int(Appearance::Colors::Dark));
    // languages are named in themselves, so the list is readable in any of them
    m_language = new QComboBox(look);
    m_language->addItem(tr("System default"), Appearance::systemLanguage);
    m_language->addItem(QStringLiteral("English"), QStringLiteral("en_US"));
    m_language->addItem(QString::fromUtf8("Українська"), QStringLiteral("uk_UA"));

    auto *lookForm = new QFormLayout(look);
    // a label over its field where the two do not fit side by side (a phone)
    lookForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    lookForm->addRow(tr("Style:"), m_style);
    lookForm->addRow(tr("Colors:"), m_colors);
    lookForm->addRow(QString(), note(tr("Light and dark colors suit the Fusion style best."), look));
    lookForm->addRow(tr("Language:"), m_language);
    lookForm->addRow(QString(), note(tr("The language changes after a restart."), look));
#ifndef Q_OS_ANDROID
    m_openGL = new QCheckBox(tr("Draw with OpenGL"), look);
    lookForm->addRow(m_openGL);
    lookForm->addRow(QString(), note(tr("The document and the source drawn by the graphics card: smoother "
                                        "scrolling on a slow processor, but its driver takes about 100 MB "
                                        "more memory. Changes after a restart."), look));
#endif

    auto *pdf = new QGroupBox(tr("PDF export"), this);
    m_pageNumbers = new QCheckBox(tr("Page numbers"), pdf);
    m_pageSize = new QComboBox(pdf);
    m_pageSize->addItem(QStringLiteral("A4"), int(QPageSize::A4));
    m_pageSize->addItem(QStringLiteral("Letter"), int(QPageSize::Letter));
    m_pageSize->addItem(QStringLiteral("A5"), int(QPageSize::A5));
    m_pageSize->addItem(QStringLiteral("Legal"), int(QPageSize::Legal));
    auto *pdfForm = new QFormLayout(pdf);
    pdfForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    pdfForm->addRow(note(tr("The headings become the PDF's bookmarks."), pdf));
    pdfForm->addRow(m_pageNumbers);
    pdfForm->addRow(tr("Paper:"), m_pageSize);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // the settings in a scroll area, which on a desktop is as large as they are; on a phone turned
    // sideways they are taller than the screen
    auto *settings = new QWidget(this);
    auto *settingsLayout = new QVBoxLayout(settings);
    settingsLayout->setContentsMargins(QMargins());
    settingsLayout->addWidget(look);
    settingsLayout->addWidget(pdf);
    settingsLayout->addStretch();
    look->setParent(settings);
    pdf->setParent(settings);
    m_scroll = new QScrollArea(this);
    m_scroll->setWidget(settings);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMinimumSize(settings->sizeHint());

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_scroll);
    layout->addWidget(buttons);

    select(m_style, Appearance::style());
    select(m_colors, int(Appearance::colors()));
    select(m_language, Appearance::language());
    if (m_openGL) {
        m_openGL->setChecked(Appearance::openGLSetting());
        // QTMDVIEW_OPENGL or QTMDVIEW_RASTER decides it while set
        m_openGL->setEnabled(!Appearance::openGLForced());
    }
    const PdfExport::Options options = PdfExport::Options::load();
    m_pageNumbers->setChecked(options.pageNumbers);
    select(m_pageSize, int(options.pageSize));
}

void PreferencesDialog::fitWindow(QWidget *window)
{
    // laid out at the screen's width: wider and then squeezed to it, the notes were cut off
    m_scroll->setMinimumSize(QSize());
    QScroller::grabGesture(m_scroll->viewport(), QScroller::LeftMouseButtonGesture);
    resize(window->size());
    setWindowState(windowState() | Qt::WindowMaximized);
    if (QWindow *handle = window->windowHandle()) {
        const auto follow = [this, window] { resize(window->size()); };
        connect(handle, &QWindow::widthChanged, this, follow);
        connect(handle, &QWindow::heightChanged, this, follow);
    }
}

void PreferencesDialog::accept()
{
    const QString language = m_language->currentData().toString();
    const bool languageChanged = language != Appearance::language();
    const bool openGLChanged = m_openGL && m_openGL->isChecked() != Appearance::openGLSetting();
    if (openGLChanged)
        Appearance::setOpenGL(m_openGL->isChecked());
    Appearance::setStyle(m_style->currentData().toString());
    Appearance::setColors(Appearance::Colors(m_colors->currentData().toInt()));
    Appearance::setLanguage(language);
    Appearance::apply();

    PdfExport::Options options;
    options.pageNumbers = m_pageNumbers->isChecked();
    options.pageSize = QPageSize::PageSizeId(m_pageSize->currentData().toInt());
    options.save();

    QDialog::accept();
    if (languageChanged)
        QMessageBox::information(parentWidget(), tr("Language"),
                                 tr("The language changes the next time the program starts."));
    if (openGLChanged)
        QMessageBox::information(parentWidget(), tr("Drawing"),
                                 tr("The document is drawn the new way the next time the program starts."));
}
