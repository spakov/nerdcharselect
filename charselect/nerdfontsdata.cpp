/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "nerdfontsdata_p.h"

#include <QMap>
#include <QRegularExpression>

#include <algorithm>
#include <iterator>
#include <type_traits>

namespace NerdCharSelect
{

namespace NerdFontsGenerated
{
struct GlyphEntry {
    char32_t codePoint;
    quint16 set;
    quint32 nameOffset;
};
struct LegacyEntry {
    char32_t oldCodePoint;
    quint32 nameOffset;
    char32_t replacement;
};
}

} // namespace NerdCharSelect

#include "nerdfontsdata_generated.inc"

namespace NerdCharSelect
{

using namespace NerdFontsGenerated;

namespace
{
constexpr int kSetCount = int(std::size(kSets));

// Range of kGlyphs entries for a code point (kGlyphs is sorted by code point)
std::pair<const GlyphEntry *, const GlyphEntry *> entriesFor(uint c)
{
    return std::equal_range(std::begin(kGlyphs), std::end(kGlyphs), c, [](const auto &a, const auto &b) {
        if constexpr (std::is_same_v<std::decay_t<decltype(a)>, GlyphEntry>) {
            return a.codePoint < b;
        } else {
            return a < b.codePoint;
        }
    });
}

NerdFontsData::LegacyGlyph toLegacyGlyph(const LegacyEntry &entry)
{
    return {QLatin1String("nf-") + QLatin1String(kNames + entry.nameOffset), uint(entry.oldCodePoint), uint(entry.replacement)};
}

QStringList tokens(const QString &s)
{
    static const QRegularExpression separators(QStringLiteral("[^\\w]|_"), QRegularExpression::UseUnicodePropertiesOption);
    return s.toLower().split(separators, Qt::SkipEmptyParts);
}

// token -> code points; built on first search
const QMap<QString, QSet<uint>> &searchIndex()
{
    static const QMap<QString, QSet<uint>> index = [] {
        QMap<QString, QSet<uint>> index;
        QList<QStringList> setTokens;
        for (const char *name : kSets) {
            setTokens.append(tokens(QString::fromLatin1(name)));
        }
        for (const GlyphEntry &entry : kGlyphs) {
            // "md-github" -> nf, md, github; set "Material Design Icons" -> material, design, icons
            QStringList words = tokens(QString::fromLatin1(kNames + entry.nameOffset));
            words.append(QStringLiteral("nf"));
            words.append(setTokens.at(entry.set));
            for (const QString &word : std::as_const(words)) {
                index[word].insert(entry.codePoint);
            }
        }
        // Legacy names find their replacements; "mdi" finds all of them
        for (const LegacyEntry &entry : kLegacy) {
            if (entry.replacement == 0) {
                continue;
            }
            QStringList words = tokens(QString::fromLatin1(kNames + entry.nameOffset));
            words.append(QStringLiteral("nf"));
            for (const QString &word : std::as_const(words)) {
                index[word].insert(entry.replacement);
            }
        }
        return index;
    }();
    return index;
}
} // namespace

QString NerdFontsData::version()
{
    return QString::fromLatin1(kVersion);
}

int NerdFontsData::setCount()
{
    return kSetCount;
}

QString NerdFontsData::setName(int set)
{
    if (set < 0 || set >= kSetCount) {
        return QString();
    }
    return QString::fromLatin1(kSets[set]);
}

QList<uint> NerdFontsData::setContents(int set)
{
    QList<uint> result;
    for (const GlyphEntry &entry : kGlyphs) {
        // kGlyphs is sorted by code point, so duplicates (aliases) are adjacent
        if (entry.set == set && (result.isEmpty() || result.last() != entry.codePoint)) {
            result.append(entry.codePoint);
        }
    }
    return result;
}

bool NerdFontsData::contains(uint c)
{
    const auto [begin, end] = entriesFor(c);
    return begin != end;
}

QList<NerdFontsData::Glyph> NerdFontsData::glyphs(uint c)
{
    QList<Glyph> result;
    const auto [begin, end] = entriesFor(c);
    for (auto it = begin; it != end; ++it) {
        result.append({QLatin1String("nf-") + QLatin1String(kNames + it->nameOffset), it->set});
    }
    return result;
}

int NerdFontsData::primarySet(uint c)
{
    const auto [begin, end] = entriesFor(c);
    if (begin == end) {
        return -1;
    }
    // Prefer an upstream icon set over Nerd Fonts' own "custom" aliases of the same glyph
    for (auto it = begin; it != end; ++it) {
        if (qstrncmp(kNames + it->nameOffset, "custom-", 7) != 0) {
            return it->set;
        }
    }
    return begin->set;
}

QString NerdFontsData::primaryClassName(uint c)
{
    const int set = primarySet(c);
    const QList<Glyph> all = glyphs(c);
    for (const Glyph &glyph : all) {
        if (glyph.set == set) {
            return glyph.className;
        }
    }
    return QString();
}

QList<NerdFontsData::LegacyGlyph> NerdFontsData::legacyAt(uint c)
{
    QList<LegacyGlyph> result;
    const auto range = std::equal_range(std::begin(kLegacy), std::end(kLegacy), c, [](const auto &a, const auto &b) {
        if constexpr (std::is_same_v<std::decay_t<decltype(a)>, LegacyEntry>) {
            return a.oldCodePoint < b;
        } else {
            return a < b.oldCodePoint;
        }
    });
    for (auto it = range.first; it != range.second; ++it) {
        result.append(toLegacyGlyph(*it));
    }
    return result;
}

QList<NerdFontsData::LegacyGlyph> NerdFontsData::legacyReplacedBy(uint c)
{
    QList<LegacyGlyph> result;
    if (c == 0) {
        return result;
    }
    for (const LegacyEntry &entry : kLegacy) {
        if (entry.replacement == c) {
            result.append(toLegacyGlyph(entry));
        }
    }
    return result;
}

QString NerdFontsData::preferredFontFamily(const QStringList &families)
{
    for (const QString &preferred : {QStringLiteral("Symbols Nerd Font Mono"), QStringLiteral("Symbols Nerd Font")}) {
        if (families.contains(preferred)) {
            return preferred;
        }
    }
    for (const QString &needle : {QStringLiteral("Nerd Font Mono"), QStringLiteral("Nerd Font")}) {
        for (const QString &family : families) {
            if (family.contains(needle)) {
                return family;
            }
        }
    }
    return QString();
}

QSet<uint> NerdFontsData::findPrefix(const QString &prefix)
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

} // namespace NerdCharSelect
