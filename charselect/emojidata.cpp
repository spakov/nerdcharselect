/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "emojidata_p.h"

#include <QHash>
#include <QMap>
#include <QRegularExpression>

#include <algorithm>
#include <iterator>

namespace NerdCharSelect
{

namespace UnicodeGenerated
{
struct AgeRange {
    char32_t first;
    char32_t last;
    quint8 age;
};
struct Subgroup {
    const char *name;
    quint8 group;
};
struct EmojiEntry {
    quint16 firstCodePoint; // index into kCodePoints
    quint8 codePointCount;
    quint8 subgroup;
    quint8 version;
    quint32 nameOffset; // into kStrings
    quint32 keywordsOffset; // into kStrings, " | "-separated
};
}

} // namespace NerdCharSelect

#include "unicodedata_generated.inc"

namespace NerdCharSelect
{

using namespace UnicodeGenerated;

namespace
{
constexpr int kEmojiCount = int(std::size(kEmoji));
constexpr char32_t VariationSelector16 = 0xFE0F;

QString utf8(quint32 offset)
{
    return QString::fromUtf8(kStrings + offset);
}

QString withoutVariationSelectors(const QString &s)
{
    QString result = s;
    result.remove(QChar(0xFE0E));
    result.remove(QChar(VariationSelector16));
    return result;
}

struct Lookup {
    QHash<uint, int> byId;
    QHash<QString, int> byText;
    QHash<QString, int> byTextWithoutSelectors;
};

const Lookup &lookup()
{
    static const Lookup lookup = [] {
        Lookup l;
        for (int i = 0; i < kEmojiCount; ++i) {
            l.byId.insert(EmojiData::id(i), i);
            const QString text = EmojiData::text(i);
            l.byText.insert(text, i);
            // Fully-qualified forms come first in emoji-test.txt, so keep the first
            const QString bare = withoutVariationSelectors(text);
            if (!l.byTextWithoutSelectors.contains(bare)) {
                l.byTextWithoutSelectors.insert(bare, i);
            }
        }
        return l;
    }();
    return lookup;
}

QStringList tokens(const QString &s)
{
    static const QRegularExpression separators(QStringLiteral("[^\\w]|_"), QRegularExpression::UseUnicodePropertiesOption);
    return s.toLower().split(separators, Qt::SkipEmptyParts);
}

const QMap<QString, QSet<uint>> &searchIndex()
{
    static const QMap<QString, QSet<uint>> index = [] {
        QMap<QString, QSet<uint>> index;
        for (int i = 0; i < kEmojiCount; ++i) {
            QStringList words = tokens(EmojiData::name(i));
            const QStringList keywords = EmojiData::keywords(i);
            for (const QString &keyword : keywords) {
                words += tokens(keyword);
            }
            words += tokens(EmojiData::subgroupName(EmojiData::subgroup(i)));
            words += tokens(EmojiData::groupName(EmojiData::group(i)));
            words.append(QStringLiteral("emoji"));
            const uint id = EmojiData::id(i);
            for (const QString &word : std::as_const(words)) {
                index[word].insert(id);
            }
        }
        return index;
    }();
    return index;
}
} // namespace

/******************************************************************/
/* UnicodeVersions                                                */
/******************************************************************/

QString UnicodeVersions::version()
{
    return QString::fromLatin1(kUnicodeVersion);
}

int UnicodeVersions::count()
{
    return int(std::size(kAgeNames));
}

QString UnicodeVersions::name(int version)
{
    if (version < 0 || version >= count()) {
        return QString();
    }
    return QString::fromLatin1(kAgeNames[version]);
}

int UnicodeVersions::age(uint c)
{
    const auto it = std::upper_bound(std::begin(kAges), std::end(kAges), c, [](uint c, const AgeRange &range) {
        return c < range.first;
    });
    if (it == std::begin(kAges)) {
        return -1;
    }
    const AgeRange &range = *std::prev(it);
    return c <= range.last ? range.age : -1;
}

QList<uint> UnicodeVersions::addedIn(int version)
{
    QList<uint> result;
    for (const AgeRange &range : kAges) {
        if (range.age == version) {
            for (char32_t c = range.first; c <= range.last; ++c) {
                result.append(c);
            }
        }
    }
    return result;
}

/******************************************************************/
/* EmojiData                                                      */
/******************************************************************/

QString EmojiData::version()
{
    return QString::fromLatin1(kEmojiVersion);
}

QString EmojiData::cldrVersion()
{
    return QString::fromLatin1(kCldrVersion);
}

int EmojiData::count()
{
    return kEmojiCount;
}

int EmojiData::groupCount()
{
    return int(std::size(kGroups));
}

QString EmojiData::groupName(int group)
{
    if (group < 0 || group >= groupCount()) {
        return QString();
    }
    return QString::fromUtf8(kGroups[group]);
}

int EmojiData::subgroupCount()
{
    return int(std::size(kSubgroups));
}

QString EmojiData::subgroupName(int subgroup)
{
    if (subgroup < 0 || subgroup >= subgroupCount()) {
        return QString();
    }
    return QString::fromUtf8(kSubgroups[subgroup].name);
}

int EmojiData::subgroupGroup(int subgroup)
{
    if (subgroup < 0 || subgroup >= subgroupCount()) {
        return -1;
    }
    return kSubgroups[subgroup].group;
}

int EmojiData::versionCount()
{
    return int(std::size(kEmojiVersionNames));
}

QString EmojiData::versionName(int version)
{
    if (version < 0 || version >= versionCount()) {
        return QString();
    }
    return QString::fromLatin1(kEmojiVersionNames[version]);
}

int EmojiData::indexOf(uint id)
{
    return lookup().byId.value(id, -1);
}

int EmojiData::indexOfText(const QString &s)
{
    const int index = lookup().byText.value(s, -1);
    if (index != -1) {
        return index;
    }
    return lookup().byTextWithoutSelectors.value(withoutVariationSelectors(s), -1);
}

int EmojiData::indexForCodePoint(uint c)
{
    const int index = indexOf(c);
    if (index != -1) {
        return index;
    }
    const char32_t withSelector[] = {char32_t(c), VariationSelector16};
    return lookup().byText.value(QString::fromUcs4(withSelector, 2), -1);
}

uint EmojiData::id(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return 0;
    }
    const EmojiEntry &e = kEmoji[index];
    return e.codePointCount == 1 ? uint(kCodePoints[e.firstCodePoint]) : FirstSequenceId + uint(index);
}

bool EmojiData::isSequenceId(uint id)
{
    return id >= FirstSequenceId && id < FirstSequenceId + uint(kEmojiCount);
}

QString EmojiData::text(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return QString();
    }
    const EmojiEntry &e = kEmoji[index];
    return QString::fromUcs4(kCodePoints + e.firstCodePoint, e.codePointCount);
}

QList<uint> EmojiData::codePoints(int index)
{
    QList<uint> result;
    if (index < 0 || index >= kEmojiCount) {
        return result;
    }
    const EmojiEntry &e = kEmoji[index];
    for (int i = 0; i < e.codePointCount; ++i) {
        result.append(kCodePoints[e.firstCodePoint + i]);
    }
    return result;
}

QString EmojiData::name(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return QString();
    }
    return utf8(kEmoji[index].nameOffset);
}

QStringList EmojiData::keywords(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return QStringList();
    }
    return utf8(kEmoji[index].keywordsOffset).split(QStringLiteral(" | "), Qt::SkipEmptyParts);
}

int EmojiData::subgroup(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return -1;
    }
    return kEmoji[index].subgroup;
}

int EmojiData::group(int index)
{
    return subgroupGroup(subgroup(index));
}

int EmojiData::emojiVersion(int index)
{
    if (index < 0 || index >= kEmojiCount) {
        return -1;
    }
    return kEmoji[index].version;
}

QList<uint> EmojiData::idsInGroup(int group)
{
    QList<uint> result;
    for (int i = 0; i < kEmojiCount; ++i) {
        if (EmojiData::group(i) == group) {
            result.append(id(i));
        }
    }
    return result;
}

QList<uint> EmojiData::idsInVersion(int version)
{
    QList<uint> result;
    for (int i = 0; i < kEmojiCount; ++i) {
        if (kEmoji[i].version == version) {
            result.append(id(i));
        }
    }
    return result;
}

QSet<uint> EmojiData::findPrefix(const QString &prefix)
{
    QSet<uint> result;
    const QString needle = prefix.toLower();
    if (needle.isEmpty()) {
        return result;
    }
    const auto &index = searchIndex();
    for (auto it = index.lowerBound(needle); it != index.constEnd() && it.key().startsWith(needle); ++it) {
        result.unite(it.value());
    }
    return result;
}

QString EmojiData::preferredFontFamily(const QStringList &families)
{
    static const char *const known[] = {
        "Noto Color Emoji",
        "Twemoji",
        "Twitter Color Emoji",
        "Apple Color Emoji",
        "Segoe UI Emoji",
        "JoyPixels",
        "OpenMoji Color",
        "Blobmoji",
        "Emoji One",
        "EmojiOne Color",
    };
    for (const char *family : known) {
        for (const QString &installed : families) {
            if (installed.compare(QLatin1String(family), Qt::CaseInsensitive) == 0) {
                return installed;
            }
        }
    }
    for (const QString &family : families) {
        if (family.contains(QLatin1String("Color Emoji"), Qt::CaseInsensitive)) {
            return family;
        }
    }
    return QString();
}

QString glyphText(uint id)
{
    if (EmojiData::isSequenceId(id)) {
        return EmojiData::text(EmojiData::indexOf(id));
    }
    if (id > QChar::LastValidCodePoint) {
        return QString();
    }
    const char32_t c = id;
    return QString::fromUcs4(&c, 1);
}

} // namespace NerdCharSelect
