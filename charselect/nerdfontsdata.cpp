/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "nerdfontsdata_p.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextDocumentFragment>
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
struct Release {
    const char *version;
    const char *date;
};
struct PrefixSet {
    const char *prefix;
    const char *set;
};
struct HistoryEntry {
    char32_t codePoint;
    quint32 nameOffset;
    quint8 first;
    quint8 last;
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
constexpr int kReleaseCount = int(std::size(kReleases));
constexpr int kLatestRelease = kReleaseCount - 1;

QString className(quint32 nameOffset)
{
    return QLatin1String("nf-") + QLatin1String(kNames + nameOffset);
}

NerdFontsData::HistoryEntry toHistoryEntry(const NerdFontsGenerated::HistoryEntry &entry)
{
    return {className(entry.nameOffset), uint(entry.codePoint), entry.first, entry.last};
}

// Range of kHistory entries for a code point (kHistory is sorted by code point)
std::pair<const NerdFontsGenerated::HistoryEntry *, const NerdFontsGenerated::HistoryEntry *> historyFor(uint c)
{
    return std::equal_range(std::begin(kHistory), std::end(kHistory), c, [](const auto &a, const auto &b) {
        if constexpr (std::is_same_v<std::decay_t<decltype(a)>, NerdFontsGenerated::HistoryEntry>) {
            return a.codePoint < b;
        } else {
            return a < b.codePoint;
        }
    });
}

// Name (without "nf-") -> indexes into kHistory
const QHash<QByteArray, QList<int>> &historyByName()
{
    static const QHash<QByteArray, QList<int>> index = [] {
        QHash<QByteArray, QList<int>> index;
        for (int i = 0; i < int(std::size(kHistory)); ++i) {
            index[QByteArray(kNames + kHistory[i].nameOffset)].append(i);
        }
        return index;
    }();
    return index;
}

QByteArray stripPrefix(const QString &className)
{
    QString name = className;
    if (name.startsWith(QLatin1String("nf-"))) {
        name.remove(0, 3);
    }
    return name.toLatin1();
}

QList<int> parseVersion(const QString &version)
{
    QString v = version.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V'))) {
        v.remove(0, 1);
    }
    QList<int> parts;
    const QStringList fields = v.split(QLatin1Char('.'));
    for (const QString &field : fields) {
        bool ok = false;
        const int n = field.toInt(&ok);
        if (!ok || n < 0) {
            return {};
        }
        parts.append(n);
    }
    while (parts.size() < 3) {
        parts.append(0);
    }
    return parts;
}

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

int NerdFontsData::releaseCount()
{
    return kReleaseCount;
}

QString NerdFontsData::releaseVersion(int release)
{
    if (release < 0 || release >= kReleaseCount) {
        return QString();
    }
    return QString::fromLatin1(kReleases[release].version);
}

QDate NerdFontsData::releaseDate(int release)
{
    if (release < 0 || release >= kReleaseCount) {
        return QDate();
    }
    return QDate::fromString(QString::fromLatin1(kReleases[release].date), Qt::ISODate);
}

int NerdFontsData::releaseIndex(const QString &version)
{
    const QList<int> wanted = parseVersion(version);
    for (int i = 0; i < kReleaseCount; ++i) {
        if (!wanted.isEmpty() && parseVersion(QString::fromLatin1(kReleases[i].version)) == wanted) {
            return i;
        }
    }
    return -1;
}

int NerdFontsData::releaseAtOrBefore(const QString &version)
{
    const QList<int> wanted = parseVersion(version);
    if (wanted.isEmpty()) {
        return -1;
    }
    int result = -1;
    for (int i = 0; i < kReleaseCount; ++i) {
        if (parseVersion(QString::fromLatin1(kReleases[i].version)) <= wanted) {
            result = i;
        }
    }
    return result;
}

QList<NerdFontsData::HistoryEntry> NerdFontsData::historyAt(uint c)
{
    QList<HistoryEntry> result;
    const auto [begin, end] = historyFor(c);
    for (auto it = begin; it != end; ++it) {
        result.append(toHistoryEntry(*it));
    }
    return result;
}

QList<NerdFontsData::HistoryEntry> NerdFontsData::historyOf(const QString &className)
{
    QList<HistoryEntry> result;
    const QList<int> rows = historyByName().value(stripPrefix(className));
    for (int row : rows) {
        result.append(toHistoryEntry(kHistory[row]));
    }
    std::sort(result.begin(), result.end(), [](const HistoryEntry &a, const HistoryEntry &b) {
        return a.first < b.first;
    });
    return result;
}

int NerdFontsData::firstRelease(const QString &className)
{
    const QList<int> rows = historyByName().value(stripPrefix(className));
    int first = -1;
    for (int row : rows) {
        if (first == -1 || kHistory[row].first < first) {
            first = kHistory[row].first;
        }
    }
    return first;
}

QStringList NerdFontsData::classNamesIn(uint c, int release)
{
    QStringList result;
    const auto [begin, end] = historyFor(c);
    for (auto it = begin; it != end; ++it) {
        if (it->first <= release && release <= it->last) {
            result.append(className(it->nameOffset));
        }
    }
    result.sort();
    return result;
}

QList<uint> NerdFontsData::arrivedIn(int release)
{
    QList<uint> result;
    for (const auto &entry : kHistory) {
        // The stretch that reaches the newest release is the glyph's current place
        if (entry.last == kLatestRelease && entry.first == release && (result.isEmpty() || result.last() != entry.codePoint)) {
            result.append(entry.codePoint);
        }
    }
    return result;
}

QList<uint> NerdFontsData::vacated()
{
    QList<uint> result;
    for (const auto &entry : kHistory) {
        if (!contains(entry.codePoint) && (result.isEmpty() || result.last() != entry.codePoint)) {
            result.append(entry.codePoint);
        }
    }
    return result;
}

QString NerdFontsData::setNameForClass(const QString &className)
{
    const QByteArray name = stripPrefix(className);
    const QByteArray prefix = name.left(name.indexOf('-'));
    for (const PrefixSet &entry : kPrefixSets) {
        if (prefix == entry.prefix) {
            return QString::fromLatin1(entry.set);
        }
    }
    return QString();
}

QString NerdFontsData::versionFromNameTable(const QByteArray &table)
{
    // OpenType 'name' table: format, count, string offset, then 12-byte records
    // {platform, encoding, language, name ID, length, offset}. Name ID 5 is the version.
    auto u16 = [&table](int pos) -> int {
        if (pos < 0 || pos + 2 > table.size()) {
            return -1;
        }
        return (uchar(table.at(pos)) << 8) | uchar(table.at(pos + 1));
    };
    static const QRegularExpression nerdFonts(QStringLiteral("Nerd Fonts v?(\\d+\\.\\d+(?:\\.\\d+)?)"));
    const int count = u16(2);
    const int storage = u16(4);
    for (int i = 0; i < count; ++i) {
        const int record = 6 + 12 * i;
        const int platform = u16(record);
        const int nameId = u16(record + 6);
        const int length = u16(record + 8);
        const int offset = u16(record + 10);
        if (platform < 0 || nameId != 5 || length < 0 || offset < 0 || storage + offset + length > table.size()) {
            continue;
        }
        const QByteArray raw = table.mid(storage + offset, length);
        QString text;
        if (platform == 1) { // Macintosh, Roman
            text = QString::fromLatin1(raw);
        } else { // Unicode and Windows: UTF-16BE
            for (int j = 0; j + 1 < raw.size(); j += 2) {
                text.append(QChar((uchar(raw.at(j)) << 8) | uchar(raw.at(j + 1))));
            }
        }
        const QRegularExpressionMatch match = nerdFonts.match(text);
        if (match.hasMatch()) {
            return match.captured(1);
        }
    }
    return QString();
}

QString NerdFontsData::preferredFontFamily(const QStringList &families)
{
    for (const QString &preferred : {QStringLiteral("Symbols Nerd Font"), QStringLiteral("Symbols Nerd Font Mono")}) {
        if (families.contains(preferred)) {
            return preferred;
        }
    }
    const QString nerdFont = QStringLiteral("Nerd Font");
    const QString mono = QStringLiteral(" Nerd Font Mono");
    for (const QString &family : families) {
        if (family.endsWith(QLatin1Char(' ') + nerdFont)) {
            return family;
        }
    }
    for (const QString &family : families) {
        if (family.contains(nerdFont) && !family.endsWith(mono)) {
            return family;
        }
    }
    for (const QString &family : families) {
        if (family.contains(nerdFont)) {
            return family;
        }
    }
    return QString();
}

NerdFontsData::Variant NerdFontsData::variant(const QString &family)
{
    if (family.endsWith(QLatin1String(" Nerd Font"))) {
        return Variant::Default;
    }
    if (family.endsWith(QLatin1String(" Nerd Font Mono"))) {
        return Variant::Mono;
    }
    if (family.endsWith(QLatin1String(" Nerd Font Propo"))) {
        return Variant::Propo;
    }
    return Variant::None;
}

QList<NerdFontsData::FontInfo> NerdFontsData::parseFontInfo(const QByteArray &json)
{
    QList<FontInfo> infos;
    const QJsonArray fonts = QJsonDocument::fromJson(json).object().value(QLatin1String("fonts")).toArray();
    for (const QJsonValue &value : fonts) {
        const QJsonObject font = value.toObject();
        FontInfo info;
        info.patchedName = font.value(QLatin1String("patchedName")).toString();
        info.unpatchedName = font.value(QLatin1String("unpatchedName")).toString();
        info.version = font.value(QLatin1String("version")).toString();
        // Descriptions are written for the web, with entities like "&amp;"
        info.description = QTextDocumentFragment::fromHtml(font.value(QLatin1String("description")).toString()).toPlainText();
        info.licenseId = font.value(QLatin1String("licenseId")).toString();
        if (!info.patchedName.isEmpty()) {
            infos.append(info);
        }
    }
    return infos;
}

std::optional<NerdFontsData::FontInfo> NerdFontsData::findFontInfo(const QString &family, const QList<FontInfo> &infos)
{
    const int suffix = family.indexOf(QLatin1String(" Nerd Font"));
    if (suffix <= 0 || variant(family) == Variant::None) {
        return std::nullopt;
    }
    const QString name = family.left(suffix);
    const FontInfo *best = nullptr;
    for (const FontInfo &info : infos) {
        if (info.patchedName == name) {
            return info;
        }
        if (name.startsWith(info.patchedName) && (!best || info.patchedName.size() > best->patchedName.size())) {
            best = &info;
        }
    }
    return best ? std::optional<FontInfo>(*best) : std::nullopt;
}

std::optional<NerdFontsData::FontInfo> NerdFontsData::fontInfo(const QString &family)
{
    static const QList<FontInfo> infos = [] {
        QFile file(QStringLiteral(":/nerdcharselect/fonts.json"));
        return file.open(QIODevice::ReadOnly) ? parseFontInfo(file.readAll()) : QList<FontInfo>();
    }();
    return findFontInfo(family, infos);
}

QString NerdFontsData::upstreamVersion(const QString &versionString)
{
    const int nerdFonts = versionString.indexOf(QLatin1String(";Nerd Fonts"));
    return nerdFonts > 0 ? versionString.left(nerdFonts).trimmed() : QString();
}

QString NerdFontsData::drawingFamily(const QString &family, const QStringList &families)
{
    if (!family.endsWith(QLatin1String(" Nerd Font"))) {
        return family;
    }
    const QString propo = family + QLatin1String(" Propo");
    return families.contains(propo) ? propo : family;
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
