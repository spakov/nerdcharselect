/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "charescapes.h"

#include <QCoreApplication>

#include <cctype>

namespace NerdCharSelect::CharEscapes
{

namespace
{
QString hex(uint value, int width)
{
    return QStringLiteral("%1").arg(value, width, 16, QLatin1Char('0'));
}

QString escapeCodePoint(char32_t c, Format format)
{
    switch (format) {
    case Format::PythonC:
        return c <= 0xFFFF ? QLatin1String("\\u") + hex(c, 4) : QLatin1String("\\U") + hex(c, 8);
    case Format::Json: {
        if (c <= 0xFFFF) {
            return QLatin1String("\\u") + hex(c, 4);
        }
        return QLatin1String("\\u") + hex(QChar::highSurrogate(c), 4) + QLatin1String("\\u") + hex(QChar::lowSurrogate(c), 4);
    }
    case Format::Braces:
        return QLatin1String("\\u{") + hex(c, 1) + QLatin1Char('}');
    case Format::Utf8Bytes: {
        QString result;
        const QByteArray utf8 = QString::fromUcs4(&c, 1).toUtf8();
        for (const char byte : utf8) {
            result += QLatin1String("\\x") + hex(uchar(byte), 2);
        }
        return result;
    }
    case Format::Css:
        return QLatin1Char('\\') + hex(c, 1);
    }
    return QString();
}
} // namespace

QList<Format> formats()
{
    return {Format::PythonC, Format::Json, Format::Braces, Format::Utf8Bytes, Format::Css};
}

QString label(Format format)
{
    switch (format) {
    case Format::PythonC:
        return QCoreApplication::translate("CharEscapes", "Python, C, Bash ($'…'): \\uf09b, \\U000f02a4");
    case Format::Json:
        return QCoreApplication::translate("CharEscapes", "JSON, JavaScript, Java: \\uf09b, \\udb80\\udea4");
    case Format::Braces:
        return QCoreApplication::translate("CharEscapes", "Rust, Swift, Lua, Ruby: \\u{f09b}");
    case Format::Utf8Bytes:
        return QCoreApplication::translate("CharEscapes", "UTF-8 bytes (printf, echo -e): \\xef\\x82\\x9b");
    case Format::Css:
        return QCoreApplication::translate("CharEscapes", "CSS: \\f09b");
    }
    return QString();
}

QString escape(const QString &text, Format format)
{
    QString result;
    const QList<uint> codePoints = text.toUcs4();
    for (qsizetype i = 0; i < codePoints.size(); ++i) {
        const uint c = codePoints[i];
        if (c >= 0x20 && c <= 0x7E) {
            result += QChar(c);
            continue;
        }
        result += escapeCodePoint(c, format);
        // A CSS escape swallows following hex digits and one space, so end it with a space
        if (format == Format::Css && i + 1 < codePoints.size()) {
            const uint next = codePoints[i + 1];
            if (next == ' ' || (next < 0x80 && isxdigit(int(next)))) {
                result += QLatin1Char(' ');
            }
        }
    }
    return result;
}

} // namespace NerdCharSelect::CharEscapes
