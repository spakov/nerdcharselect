/*
    This file is part of the KDE libraries
    SPDX-FileCopyrightText: 2007 Daniel Laidig <d.laidig@gmx.de>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#ifndef KCHARSELECTDATA_H
#define KCHARSELECTDATA_H

#include <QChar>
#include <QFont>
#include <QFuture>
#include <QList>
#include <QString>
#include <QStringList>

// NerdCharSelect: namespaced to avoid clashing with the KF6::WidgetsAddons copy
namespace NerdCharSelect
{

// Internal class used by KCharSelect

typedef QMap<QString, QList<quint16>> Index;

// NerdCharSelect: what a block shows, with optional labeled groups
struct BlockLayout {
    struct Group {
        int start; // index into chars
        QString label;
    };
    QList<uint> chars; // glyph IDs, see EmojiData
    QList<Group> groups; // ascending by start; may be empty
    bool emoji = false; // draw with the color emoji font
};

class KCharSelectData
{
public:
    QString formatCode(uint code, int length = 4, const QString &prefix = QStringLiteral("U+"), int base = 16);

    QList<uint> blockContents(int block);
    // NerdCharSelect: blockContents() with group labels, e.g. emoji subgroups
    BlockLayout blockLayout(int block);
    QList<int> sectionContents(int section);

    QStringList sectionList();

    QString block(uint c);
    QString section(uint c);
    QString name(uint c);

    int blockIndex(uint c);
    // NerdCharSelect: block to show c in, preferring its Nerd Fonts icon set or emoji group
    int preferredBlockIndex(uint c);
    // NerdCharSelect: the sections after the Unicode ones
    enum class ExtraSection {
        NerdFonts,
        Emoji,
        UnicodeVersions,
        EmojiVersions,
        NerdFontsReleases,
    };
    int sectionIndex(ExtraSection section); // index in sectionList()
    int nerdFontsReleaseBlock(int release); // block listing what arrived in a release, or -1
    int unicodeVersionBlock(int version); // or -1
    int emojiVersionBlock(int version); // or -1
    int emojiGroupBlock(int group); // or -1
    bool isCovered(uint c); // whether the database has c
    static QString subgroupLabel(int subgroup); // "face-smiling" -> "Face smiling"
    int sectionIndex(int block);

    QString blockName(int index);
    QString sectionName(int index);

    QStringList aliases(uint c);
    QStringList notes(uint c);
    QList<uint> seeAlso(uint c);
    QStringList equivalents(uint c);
    QStringList approximateEquivalents(uint c);
    QList<uint> decomposition(uint c);

    QStringList unihanInfo(uint c);

    QChar::Category category(uint c);
    bool isPrint(uint c);
    bool isDisplayable(uint c);
    bool isIgnorable(uint c);
    bool isCombining(uint c);
    QString display(uint c, const QFont &font);
    QString displayCombining(uint c);

    QString categoryText(QChar::Category category);

    QList<uint> find(const QString &s);

private:
    bool openDataFile();
    quint32 getDetailIndex(uint c) const;
    QSet<uint> getMatchingChars(const QString &s);

    QStringList splitString(const QString &s);
    void appendToIndex(Index *index, quint16 unicode, const QString &s);
    Index createIndex(const QByteArray &dataFile);

    // NerdCharSelect: the extra sections and their blocks follow the Unicode ones
    struct ExtraBlock {
        ExtraSection section;
        int arg; // icon set, emoji group, version or release; -1 for "no longer in Nerd Fonts"
    };
    const QList<ExtraBlock> &extraBlocks();
    int extraBlockIndex(ExtraSection section, int arg); // block index, or -1
    QString extraSectionName(ExtraSection section);
    int unicodeBlockCount();
    int unicodeSectionCount();

    quint16 mapCodePointToDataBase(uint code) const;
    uint mapDataBaseToCodePoint(quint16 code) const;

    QByteArray dataFile;
    QFuture<Index> futureIndex;
    int remapType;
    friend class RunIndexCreation;
};

} // namespace NerdCharSelect

#endif /* #ifndef KCHARSELECTDATA_H */
