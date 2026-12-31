#include "textfile.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

TextFile::Decoded TextFile::decode(const QByteArray &data)
{
    Decoded decoded;
    // a byte order mark says what the file is; without one it is taken for UTF-8
    decoded.format.encoding = QStringConverter::encodingForData(data).value_or(QStringConverter::Utf8);
    // the mark kept as a character (U+FEFF), to be seen and taken off here
    QStringDecoder decoder(decoded.format.encoding,
                           QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    decoded.text = decoder.decode(data);
    // a NUL is no character of text: UTF-16 without a byte order mark, read as UTF-8, is full
    // of them and would otherwise pass for valid
    decoded.valid = !decoder.hasError() && !decoded.text.contains(QChar(0));
    if (decoded.text.startsWith(QChar(0xFEFF))) {
        decoded.format.bom = true;
        decoded.text.remove(0, 1);
    }

    // One kind of line end inside, as the source editor has it, so that a line there is a line
    // for md4c too. CR LF is remembered and written back; a lone CR (old Mac files) becomes LF.
    decoded.format.crlf = decoded.text.contains(QStringLiteral("\r\n"));
    decoded.text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    decoded.text.replace(u'\r', u'\n');
    return decoded;
}

QByteArray TextFile::encode(const QString &text, const Format &format)
{
    QStringEncoder encoder(format.encoding, format.bom ? QStringConverter::Flag::WriteBom
                                                       : QStringConverter::Flag::Default);
    return encoder.encode(format.crlf ? QString(text).replace(u'\n', QStringLiteral("\r\n")) : text);
}

bool TextFile::isDocumentUri(const QString &path)
{
    return path.startsWith(QStringLiteral("content:"));
}

bool TextFile::read(const QString &path, QByteArray *data, QString *error)
{
    const QFileInfo info(path);
    const auto tooLarge = [] { return QCoreApplication::translate("TextFile", "Larger than %1 MB.").arg(maxSize / (1024 * 1024)); };
    QString why;
    if (!isDocumentUri(path) && info.exists() && !info.isFile())
        why = QCoreApplication::translate("TextFile", "Not a file.");
    else if (info.size() > maxSize)
        why = tooLarge();
    if (why.isEmpty()) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            // a byte more than allowed: an Android document whose size its provider does not
            // tell is not cut short without a word
            *data = file.read(maxSize + 1);
            if (data->size() <= maxSize)
                return true;
            data->clear();
            why = tooLarge();
        } else {
            why = file.errorString();
        }
    }
    if (error)
        *error = why;
    return false;
}

bool TextFile::write(const QString &path, const QByteArray &data, QString *error)
{
    if (isDocumentUri(path)) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size()) {
            file.close();
            if (file.error() == QFileDevice::NoError)
                return true;
        }
        if (error)
            *error = file.errorString();
        return false;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        return true;
    if (error)
        *error = file.errorString();
    return false;
}
