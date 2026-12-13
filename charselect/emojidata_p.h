/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef EMOJIDATA_P_H
#define EMOJIDATA_P_H

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace NerdCharSelect
{

// The Unicode version each code point was added in, from DerivedAge.txt
class UnicodeVersions
{
public:
    // Unicode version the data comes from, e.g. "18.0"
    static QString version();

    // Versions, oldest first: "1.1", "2.0", ... "18.0"
    static int count();
    static QString name(int version);
    // Index of the version c was added in, or -1 if c is unassigned
    static int age(uint c);
    // Code points added in a version, ascending
    static QList<uint> addedIn(int version);
};

// Emoji from emoji-test.txt, with keywords from CLDR.
//
// The widget identifies everything it shows by a uint. An emoji that is a
// single code point (😀 U+1F600) is identified by that code point. A sequence
// (👋🏻, ❤️, 🇨🇦, family ZWJ sequences, keycaps) gets an ID above the Unicode
// range: sequenceId(index). Use glyphText() to get the text for any ID.
class EmojiData
{
public:
    static constexpr uint FirstSequenceId = 0x110000;

    static QString version(); // emoji version, e.g. "18.0"
    static QString cldrVersion(); // CLDR release the keywords come from, e.g. "49"

    // Emoji, in emoji-test.txt order: fully-qualified emoji plus the components
    // (skin tones and hair styles)
    static int count();
    static int groupCount();
    static QString groupName(int group); // "Smileys & Emotion"
    static int subgroupCount();
    static QString subgroupName(int subgroup); // "face-smiling"
    static int subgroupGroup(int subgroup);
    // Emoji versions, oldest first: "0.6", "0.7", "1.0", ... "18.0"
    static int versionCount();
    static QString versionName(int version);

    // Index of the emoji with this ID, or -1
    static int indexOf(uint id);
    // Index of the emoji whose text is exactly s, or -1. Variation selectors
    // may be left out, so "❤" finds "❤️".
    static int indexOfText(const QString &s);
    // Index of the emoji whose fully-qualified form is c, or c followed by
    // U+FE0F (so U+2764 finds ❤️), or -1
    static int indexForCodePoint(uint c);

    static uint id(int index);
    static bool isSequenceId(uint id);
    static QString text(int index);
    static QList<uint> codePoints(int index);
    static QString name(int index); // CLDR short name, e.g. "waving hand: light skin tone"
    static QStringList keywords(int index); // CLDR keywords, without the name
    static int subgroup(int index);
    static int group(int index);
    static int emojiVersion(int index); // index for versionName()

    // IDs of the emoji in a group or added in a version, in emoji-test.txt order
    static QList<uint> idsInGroup(int group);
    static QList<uint> idsInVersion(int version);

    // IDs with a name, keyword, subgroup or group word starting with prefix
    // (case-insensitive), e.g. "wav" matches 👋 and 🌊
    static QSet<uint> findPrefix(const QString &prefix);

    // Pick a color emoji font from installed font families: the first of the
    // common ones (Noto Color Emoji, Twemoji, Apple Color Emoji, Segoe UI Emoji,
    // ...), or any family with "Color Emoji" in its name. Empty if none.
    static QString preferredFontFamily(const QStringList &families);
};

// The text of a glyph ID as the widget uses it: an emoji sequence, or one code point
QString glyphText(uint id);

} // namespace NerdCharSelect

#endif // EMOJIDATA_P_H
