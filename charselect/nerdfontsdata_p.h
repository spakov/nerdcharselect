/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef NERDFONTSDATA_P_H
#define NERDFONTSDATA_P_H

#include <QList>
#include <QSet>
#include <QString>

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

    // Code points with a name token or set name token starting with prefix
    // (case-insensitive), e.g. "git" matches nf-md-github and nf-dev-git
    static QSet<uint> findPrefix(const QString &prefix);
};

} // namespace NerdCharSelect

#endif // NERDFONTSDATA_P_H
