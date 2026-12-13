/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "fontcatalog_p.h"

#include <QFontDatabase>
#include <QHash>

#include <algorithm>

#if HAVE_FONTCONFIG
#include <fontconfig/fontconfig.h>
#endif

namespace NerdCharSelect
{

namespace
{
#if HAVE_FONTCONFIG
QString fcString(FcPattern *pattern, const char *object)
{
    FcChar8 *value = nullptr;
    if (FcPatternGetString(pattern, object, 0, &value) == FcResultMatch && value) {
        return QString::fromUtf8(reinterpret_cast<const char *>(value));
    }
    return QString();
}

bool fcBool(FcPattern *pattern, const char *object, bool fallback = false)
{
    FcBool value = FcFalse;
    if (FcPatternGetBool(pattern, object, 0, &value) == FcResultMatch) {
        return value;
    }
    return fallback;
}

int fcInt(FcPattern *pattern, const char *object, int fallback)
{
    int value = 0;
    if (FcPatternGetInteger(pattern, object, 0, &value) == FcResultMatch) {
        return value;
    }
    double d = 0;
    if (FcPatternGetDouble(pattern, object, 0, &d) == FcResultMatch) {
        return int(d);
    }
    return fallback;
}

QList<FontCatalog::Face> readFaces()
{
    QList<FontCatalog::Face> faces;
    FcPattern *pattern = FcPatternCreate();
    FcObjectSet *objects = FcObjectSetBuild(FC_FAMILY,
                                            FC_STYLE,
                                            FC_FILE,
                                            FC_FONTFORMAT,
                                            FC_FOUNDRY,
                                            FC_SPACING,
                                            FC_WEIGHT,
                                            FC_SLANT,
                                            FC_WIDTH,
                                            FC_SCALABLE,
#ifdef FC_COLOR
                                            FC_COLOR,
#endif
#ifdef FC_VARIABLE
                                            FC_VARIABLE,
#endif
#ifdef FC_FONT_WRAPPER
                                            FC_FONT_WRAPPER,
#endif
                                            static_cast<char *>(nullptr));
    FcFontSet *set = FcFontList(nullptr, pattern, objects);
    FcObjectSetDestroy(objects);
    FcPatternDestroy(pattern);
    if (!set) {
        return faces;
    }
    for (int i = 0; i < set->nfont; ++i) {
        FcPattern *font = set->fonts[i];
        FontCatalog::Face face;
        face.family = fcString(font, FC_FAMILY);
        if (face.family.isEmpty()) {
            continue;
        }
        face.style = fcString(font, FC_STYLE);
        face.file = fcString(font, FC_FILE);
        face.format = fcString(font, FC_FONTFORMAT);
#ifdef FC_FONT_WRAPPER
        face.wrapper = fcString(font, FC_FONT_WRAPPER);
#endif
        face.foundry = fcString(font, FC_FOUNDRY);
        switch (fcInt(font, FC_SPACING, FC_PROPORTIONAL)) {
        case FC_MONO:
            face.spacing = FontCatalog::Spacing::Mono;
            break;
        case FC_DUAL:
            face.spacing = FontCatalog::Spacing::Dual;
            break;
        case FC_CHARCELL:
            face.spacing = FontCatalog::Spacing::CharCell;
            break;
        default:
            break;
        }
        face.weight = fcInt(font, FC_WEIGHT, FC_WEIGHT_REGULAR);
        face.slant = fcInt(font, FC_SLANT, FC_SLANT_ROMAN);
        face.width = fcInt(font, FC_WIDTH, FC_WIDTH_NORMAL);
        face.scalable = fcBool(font, FC_SCALABLE, true);
#ifdef FC_COLOR
        face.color = fcBool(font, FC_COLOR);
#endif
#ifdef FC_VARIABLE
        face.variable = fcBool(font, FC_VARIABLE);
#endif
        faces.append(face);
    }
    FcFontSetDestroy(set);
    return faces;
}
#else
QList<FontCatalog::Face> readFaces()
{
    // Without fontconfig, Qt knows families, styles, fixed pitch and bitmap fonts
    QList<FontCatalog::Face> faces;
    const QStringList families = QFontDatabase::families();
    for (const QString &family : families) {
        if (QFontDatabase::isPrivateFamily(family)) {
            continue;
        }
        const QStringList styles = QFontDatabase::styles(family);
        for (const QString &style : styles) {
            FontCatalog::Face face;
            face.family = family;
            face.style = style;
            face.spacing = QFontDatabase::isFixedPitch(family, style) ? FontCatalog::Spacing::Mono : FontCatalog::Spacing::Proportional;
            face.scalable = QFontDatabase::isScalable(family, style);
            face.weight = QFontDatabase::weight(family, style) >= QFont::Bold ? 200 : 80;
            face.slant = QFontDatabase::italic(family, style) ? 100 : 0;
            faces.append(face);
        }
    }
    return faces;
}
#endif

QString formatLabel(const FontCatalog::Face &face)
{
    if (face.wrapper == QLatin1String("WOFF") || face.wrapper == QLatin1String("WOFF2")) {
        return face.wrapper;
    }
    if (!face.scalable) {
        return face.format.isEmpty() ? QStringLiteral("Bitmap") : QStringLiteral("Bitmap (%1)").arg(face.format);
    }
    return face.format;
}
} // namespace

bool FontCatalog::hasFontconfig()
{
#if HAVE_FONTCONFIG
    return true;
#else
    return false;
#endif
}

const QList<FontCatalog::Family> &FontCatalog::families()
{
    static const QList<Family> families = [] {
        QHash<QString, Family> byName;
        const QList<Face> faces = readFaces();
        for (const Face &face : faces) {
            Family &family = byName[face.family];
            family.name = face.family;
            family.faces.append(face);
        }
        QList<Family> result;
        for (Family &family : byName) {
            // One face per style: named instances of a variable font come before the font itself
            std::stable_sort(family.faces.begin(), family.faces.end(), [](const Face &a, const Face &b) {
                return int(a.variable) < int(b.variable);
            });
            QList<Face> unique;
            QSet<QString> styles;
            family.monospace = true;
            for (const Face &face : std::as_const(family.faces)) {
                family.color = family.color || face.color;
                family.variable = family.variable || face.variable;
                family.bitmap = family.bitmap || !face.scalable;
                family.monospace = family.monospace && (face.spacing == Spacing::Mono || face.spacing == Spacing::CharCell);
                const QString format = formatLabel(face);
                if (!format.isEmpty() && !family.formats.contains(format)) {
                    family.formats.append(format);
                }
                if (!styles.contains(face.style)) {
                    styles.insert(face.style);
                    unique.append(face);
                }
            }
            std::sort(unique.begin(), unique.end(), [](const Face &a, const Face &b) {
                return std::tie(a.width, a.weight, a.slant, a.style) < std::tie(b.width, b.weight, b.slant, b.style);
            });
            family.faces = unique;
            family.nerdFont = family.name.contains(QLatin1String("Nerd Font"));
            result.append(family);
        }
        std::sort(result.begin(), result.end(), [](const Family &a, const Family &b) {
            return QString::localeAwareCompare(a.name, b.name) < 0;
        });
        return result;
    }();
    return families;
}

const FontCatalog::Family *FontCatalog::family(const QString &name)
{
    const QList<Family> &all = families();
    for (const Family &family : all) {
        if (family.name == name) {
            return &family;
        }
    }
    return nullptr;
}

QString FontCatalog::parentFamily(const QString &name, const QStringList &allNames)
{
    QString best;
    for (const QString &candidate : allNames) {
        if (candidate.size() > best.size() && name.size() > candidate.size() + 1 && name.startsWith(candidate)
            && name.at(candidate.size()) == QLatin1Char(' ')) {
            best = candidate;
        }
    }
    return best;
}

QSet<QString> FontCatalog::familiesWith(const QString &text)
{
    QSet<QString> result;
#if HAVE_FONTCONFIG
    FcCharSet *charset = FcCharSetCreate();
    bool any = false;
    const QList<uint> codePoints = text.toUcs4();
    for (uint c : codePoints) {
        // Variation selectors and joiners are handled by shaping, not by a glyph each
        if ((c >= 0xFE00 && c <= 0xFE0F) || c == 0x200D) {
            continue;
        }
        FcCharSetAddChar(charset, c);
        any = true;
    }
    if (any) {
        FcPattern *pattern = FcPatternCreate();
        FcPatternAddCharSet(pattern, FC_CHARSET, charset);
        FcObjectSet *objects = FcObjectSetBuild(FC_FAMILY, static_cast<char *>(nullptr));
        FcFontSet *set = FcFontList(nullptr, pattern, objects);
        if (set) {
            for (int i = 0; i < set->nfont; ++i) {
                const QString family = fcString(set->fonts[i], FC_FAMILY);
                if (!family.isEmpty()) {
                    result.insert(family);
                }
            }
            FcFontSetDestroy(set);
        }
        FcObjectSetDestroy(objects);
        FcPatternDestroy(pattern);
    }
    FcCharSetDestroy(charset);
#else
    Q_UNUSED(text)
#endif
    return result;
}

QString FontCatalog::systemEmojiFamily()
{
#if HAVE_FONTCONFIG && defined(FC_COLOR)
    static const QString family = [] {
        QString result;
        FcPattern *pattern = FcNameParse(reinterpret_cast<const FcChar8 *>("emoji"));
        FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
        FcDefaultSubstitute(pattern);
        FcResult status = FcResultNoMatch;
        FcPattern *match = FcFontMatch(nullptr, pattern, &status);
        if (match) {
            if (fcBool(match, FC_COLOR)) {
                result = fcString(match, FC_FAMILY);
            }
            FcPatternDestroy(match);
        }
        FcPatternDestroy(pattern);
        return result;
    }();
    return family;
#else
    return QString();
#endif
}

QStringList FontCatalog::badges(const Family &family)
{
    QStringList result;
    if (family.color) {
        result.append(QStringLiteral("Color"));
    }
    if (family.variable) {
        result.append(QStringLiteral("Variable"));
    }
    if (family.monospace) {
        result.append(QStringLiteral("Mono"));
    }
    result += family.formats;
    return result;
}

} // namespace NerdCharSelect
