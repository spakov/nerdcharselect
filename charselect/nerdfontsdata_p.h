/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef NERDFONTSDATA_P_H
#define NERDFONTSDATA_P_H

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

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

    // Nerd Fonts release the data was generated from, e.g. "3.5.1"
    static QString version();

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
    // "Symbols Nerd Font Mono", then any monospaced Nerd Font. Empty if none.
    static QString preferredFontFamily(const QStringList &families);

    // Code points with a name token or set name token starting with prefix
    // (case-insensitive), e.g. "git" matches nf-md-github and nf-dev-git.
    // Legacy nf-mdi-* names match their replacement glyphs.
    static QSet<uint> findPrefix(const QString &prefix);
};

} // namespace NerdCharSelect

#endif // NERDFONTSDATA_P_H
