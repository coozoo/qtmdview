#pragma once

#include <QByteArray>
#include <QString>
#include <QStringConverter>

// A text file's bytes and its text, both ways, keeping what kind of file it is: saved, it comes
// back as it was read (UTF-8 or UTF-16/32 with its byte order mark, CR LF line ends or LF).
// QtCore alone: the tests use it without a display.
namespace TextFile
{
struct Format
{
    QStringConverter::Encoding encoding = QStringConverter::Utf8;
    bool bom = false;   // the file starts with a byte order mark
    bool crlf = false;  // its lines end in CR LF
};

struct Decoded
{
    QString text;  // lines end in '\n' alone, whatever the file has
    Format format;
    // false: not UTF-8, and no byte order mark says what else; the text has U+FFFD for what could
    // not be read, and saving it would put those in the file for good
    bool valid = true;
};

Decoded decode(const QByteArray &data);
QByteArray encode(const QString &text, const Format &format);

// The bytes of a regular file of at most maxSize: a device, a pipe or a file of gigabytes would
// hold the program up, or fill its memory. false, and why, otherwise.
const qint64 maxSize = 256 * 1024 * 1024;
// An Android document (content://): what Android's file picker and "Open with" give. Qt reads
// and writes it through its provider; it has no folder, no canonical path, and nothing beside it.
bool isDocumentUri(const QString &path);
bool read(const QString &path, QByteArray *data, QString *error);
// Written whole or not at all (QSaveFile): a full disk or a crash leaves the old file as it was.
// An Android document is written in place: its provider gives no file beside it to write first.
bool write(const QString &path, const QByteArray &data, QString *error);
}
