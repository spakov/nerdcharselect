/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef NERDFONTSDATA_P_H
#define NERDFONTSDATA_P_H

#include <QByteArray>
#include <QDate>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace NerdCharSelect
{

// Read-only access to the Nerd Fonts glyph names compiled in from glyphnames.json.
// Code points are full 32-bit values: Material Design Icons live in plane 15,
// which KCharSelectData's 16-bit database cannot represent.
class NerdFontsData
{
public:
    struct Glyph {
        QString className; // e.g. "nf-md-github"
        int set; // index for setName()
    };

    // A legacy Material Design name (nf-mdi-*) removed in Nerd Fonts 3.0
    struct LegacyGlyph {
        QString className; // e.g. "nf-mdi-account"
        uint oldCodePoint; // where the glyph used to be
        uint replacement; // nf-md-* glyph with the same name, or 0 if there is none
    };

    // Where a name was in some releases (see nerdfonts/history.tsv)
    struct HistoryEntry {
        QString className; // e.g. "nf-dev-github"
        uint codePoint;
        int first; // release indexes, inclusive
        int last;
    };

    // Nerd Fonts release the data was generated from, e.g. "3.5.1"
    static QString version();

    // Releases with known glyph lists, oldest first. The oldest (1.1.0) is the
    // first that published one, so "added in 1.1.0" means "in 1.1.0 or earlier".
    static int releaseCount();
    static QString releaseVersion(int release); // e.g. "3.3.0"
    static QDate releaseDate(int release);
    // Index of a version such as "3.2.1" or "v3.2.1", or -1
    static int releaseIndex(const QString &version);
    // Newest release that is not newer than version, e.g. "3.2.2" -> 3.2.1; -1 if older than all
    static int releaseAtOrBefore(const QString &version);

    // Every name that has ever been at c, ordered by first release
    static QList<HistoryEntry> historyAt(uint c);
    // Every code point a name has been at, ordered by first release
    static QList<HistoryEntry> historyOf(const QString &className);
    // First release with this name (at any code point), or -1
    static int firstRelease(const QString &className);
    // Names at c in a release
    static QStringList classNamesIn(uint c, int release);

    // Code points whose current name arrived there in a release (a new glyph, or one
    // that moved there), ascending
    static QList<uint> arrivedIn(int release);
    // Code points that had a glyph in some release but have none now, ascending
    static QList<uint> vacated();
    // Display name of the icon set a class name belongs to, also for removed sets
    static QString setNameForClass(const QString &className);

    // The Nerd Fonts version a patched font was made with, from its 'name' table
    // (the version string ends in "Nerd Fonts 3.5.1"), or an empty string
    static QString versionFromNameTable(const QByteArray &nameTable);

    static int setCount();
    static QString setName(int set);
    // Code points in the set, ascending and without duplicates
    static QList<uint> setContents(int set);

    static bool contains(uint c);
    // All names for a code point; empty if it isn't a Nerd Fonts glyph
    static QList<Glyph> glyphs(uint c);
    // Set used to show a code point in the UI, or -1 if it isn't a Nerd Fonts glyph
    static int primarySet(uint c);
    // Class name in primarySet(), or an empty string
    static QString primaryClassName(uint c);

    // Legacy glyphs that used to be at code point c
    static QList<LegacyGlyph> legacyAt(uint c);
    // Legacy glyphs that c replaces
    static QList<LegacyGlyph> legacyReplacedBy(uint c);

    // Pick a Nerd Font from installed font families, preferring the icon-only
    // "Symbols Nerd Font", then a Nerd Font without a variant suffix, then any
    // Nerd Font. Mono comes last: it shrinks every icon to one cell. Empty if none.
    static QString preferredFontFamily(const QStringList &families);

    // Which Nerd Fonts variant a family is, going by its name
    enum class Variant {
        None, // not a Nerd Font
        Default, // "… Nerd Font": icons have a one-cell advance and spill into the next cell
        Mono, // "… Nerd Font Mono": icons shrunk to one cell
        Propo, // "… Nerd Font Propo": icons as wide as they are drawn
    };
    static Variant variant(const QString &family);

    // What Nerd Fonts says about a font it patches (bin/scripts/lib/fonts.json)
    struct FontInfo {
        QString patchedName; // e.g. "Monofur"
        QString unpatchedName; // the original font, e.g. "Monofur"
        QString version; // the original font's version Nerd Fonts patched
        QString description; // plain text, e.g. "Dotted zeros, slightly exaggerated curvy characters, compact characters"
        QString licenseId; // SPDX-style, e.g. "OFL-1.1-RFN"
    };
    // The entry for a patched family ("Monofur Nerd Font Propo" -> Monofur's), if any
    static std::optional<FontInfo> fontInfo(const QString &family);
    // Parses fonts.json; exposed for tests
    static QList<FontInfo> parseFontInfo(const QByteArray &json);
    // The entry in infos for a patched family: the patched name before " Nerd Font",
    // matched exactly, or else the longest patched name it starts with
    // ("JetBrainsMonoNL Nerd Font" -> JetBrainsMono)
    static std::optional<FontInfo> findFontInfo(const QString &family, const QList<FontInfo> &infos);

    // The original font's version from a patched font's version string
    // ("Version 1.0 2000-03-28;Nerd Fonts 3.5.1" -> "Version 1.0 2000-03-28"); empty if none
    static QString upstreamVersion(const QString &versionString);

    // The family to draw family's glyphs with. A Nerd Font without a variant
    // suffix gives each icon a one-cell advance and lets it spill into the next
    // cell, which suits terminals but makes icons overlap text and sit off center.
    // Its Propo sibling has the same outlines with advances that fit them, so
    // that is used when installed ("Hack Nerd Font" -> "Hack Nerd Font Propo").
    // Any other family is returned as is, so an explicit Mono or Propo stays.
    static QString drawingFamily(const QString &family, const QStringList &families);

    // Code points with a name token or set name token starting with prefix
    // (case-insensitive), e.g. "git" matches nf-md-github and nf-dev-git.
    // Legacy nf-mdi-* names match their replacement glyphs.
    static QSet<uint> findPrefix(const QString &prefix);
};

} // namespace NerdCharSelect

#endif // NERDFONTSDATA_P_H
