/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef FONTCATALOG_P_H
#define FONTCATALOG_P_H

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace NerdCharSelect
{

// Installed fonts, as fontconfig describes them (with only what Qt knows where
// there's no fontconfig)
class FontCatalog
{
public:
    enum class Spacing {
        Proportional,
        Dual, // CJK fonts with half- and full-width glyphs
        Mono,
        CharCell,
    };

    struct Face {
        QString family; // the typographic family, e.g. "Noto Sans" for Noto Sans Black
        QString style; // e.g. "Black"
        QString file;
        QString format; // "TrueType", "CFF", "Type 1", "PCF", "BDF", …
        QString wrapper; // "SFNT", "WOFF", "WOFF2", or empty
        QString foundry;
        Spacing spacing = Spacing::Proportional;
        int weight = 80; // fontconfig weight: 80 regular, 200 bold
        int slant = 0; // 0 roman, 100 italic, 110 oblique
        int width = 100;
        bool scalable = true; // false for bitmap fonts
        bool color = false;
        bool variable = false; // a variable font itself, not one of its named instances
    };

    struct Family {
        QString name;
        QList<Face> faces; // sorted by weight, slant, width; one per style
        bool color = false;
        bool variable = false;
        bool monospace = false; // every face is monospaced or character-cell
        bool bitmap = false; // some face is a bitmap font
        bool nerdFont = false; // patched by Nerd Fonts, going by the name
        QStringList formats; // e.g. "TrueType", "CFF", "WOFF2", "Bitmap (PCF)"
    };

    // Installed families, sorted by name; read once
    static const QList<Family> &families();
    static const Family *family(const QString &name);

    // The family this one is grouped under: the longest other family whose name
    // it starts with, followed by a space ("Noto Sans Arabic UI" -> "Noto Sans
    // Arabic", "Monofur Nerd Font Mono" -> "Monofur Nerd Font"). Empty if none.
    static QString parentFamily(const QString &name, const QStringList &allNames);

    // Families with a face that has every code point of text (variation
    // selectors and joiners aside). Empty without fontconfig.
    static QSet<QString> familiesWith(const QString &text);

    // The system's color emoji font: what fontconfig's "emoji" alias resolves
    // to, if that is a color font; empty if there is none or no fontconfig
    static QString systemEmojiFamily();

    // Short labels for a family's features, e.g. {"Color", "Variable", "TrueType"}
    static QStringList badges(const Family &family);

    // Whether fonts come from fontconfig (with formats, color and coverage)
    static bool hasFontconfig();
};

} // namespace NerdCharSelect

#endif // FONTCATALOG_P_H
