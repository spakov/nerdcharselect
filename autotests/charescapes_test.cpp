/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "charescapes.h"

#include <QTest>

using namespace NerdCharSelect;
using CharEscapes::Format;

class CharEscapesTest : public QObject
{
    Q_OBJECT

    static QString escape(const QString &text, Format format)
    {
        return CharEscapes::escape(text, format);
    }

private Q_SLOTS:
    void bmpAndSupplementary_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<QString>("bmp"); // U+F09B nf-fa-github
        QTest::addColumn<QString>("supplementary"); // U+F02A4 nf-md-github

        QTest::newRow("python") << int(Format::PythonC) << QStringLiteral("\\uf09b") << QStringLiteral("\\U000f02a4");
        QTest::newRow("json") << int(Format::Json) << QStringLiteral("\\uf09b") << QStringLiteral("\\udb80\\udea4");
        QTest::newRow("braces") << int(Format::Braces) << QStringLiteral("\\u{f09b}") << QStringLiteral("\\u{f02a4}");
        QTest::newRow("utf8") << int(Format::Utf8Bytes) << QStringLiteral("\\xef\\x82\\x9b") << QStringLiteral("\\xf3\\xb0\\x8a\\xa4");
        QTest::newRow("css") << int(Format::Css) << QStringLiteral("\\f09b") << QStringLiteral("\\f02a4");
    }

    void bmpAndSupplementary()
    {
        QFETCH(int, format);
        QFETCH(QString, bmp);
        QFETCH(QString, supplementary);
        const char32_t mdGithub = 0xF02A4;
        QCOMPARE(escape(QString(QChar(0xF09B)), Format(format)), bmp);
        QCOMPARE(escape(QString::fromUcs4(&mdGithub, 1), Format(format)), supplementary);
    }

    void asciiKept()
    {
        QCOMPARE(escape(QStringLiteral("aéb"), Format::PythonC), QStringLiteral("a\\u00e9b"));
        QCOMPARE(escape(QStringLiteral("tab\there"), Format::PythonC), QStringLiteral("tab\\u0009here"));
        QCOMPARE(escape(QString(), Format::Json), QString());
    }

    void cssTerminator()
    {
        const QString github(QChar(0xF09B));
        QCOMPARE(escape(github + QStringLiteral("a"), Format::Css), QStringLiteral("\\f09b a"));
        QCOMPARE(escape(github + QStringLiteral(" x"), Format::Css), QStringLiteral("\\f09b  x"));
        QCOMPARE(escape(github + QStringLiteral("z"), Format::Css), QStringLiteral("\\f09bz"));
        QCOMPARE(escape(github + github, Format::Css), QStringLiteral("\\f09b\\f09b"));
    }

    void labels()
    {
        for (const Format format : CharEscapes::formats()) {
            QVERIFY(!CharEscapes::label(format).isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(CharEscapesTest)

#include "charescapes_test.moc"
