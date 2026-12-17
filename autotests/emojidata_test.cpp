/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "emojidata_p.h"
#include "kcharselect.h"
#include "kcharselectdata_p.h"

#include <QAction>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>
#include <QTreeView>

using namespace NerdCharSelect;

// NerdCharSelect: the names from the sidebar's top level down to its current node
static QStringList sidebarPath(const KCharSelect &selector)
{
    const auto *tree = selector.findChild<QTreeView *>(QStringLiteral("sidebarTree"));
    QStringList path;
    for (QModelIndex index = tree->currentIndex().siblingAtColumn(0); index.isValid(); index = index.parent()) {
        path.prepend(index.data().toString());
    }
    return path;
}

// Expected values are taken from the pinned Unicode 18.0, Emoji 18.0 and CLDR 49 files
class EmojiDataTest : public QObject
{
    Q_OBJECT

private:
    static QString s(std::initializer_list<char32_t> codePoints)
    {
        return QString::fromUcs4(codePoints.begin(), qsizetype(codePoints.size()));
    }

    static int emojiVersion(const QString &name)
    {
        for (int i = 0; i < EmojiData::versionCount(); ++i) {
            if (EmojiData::versionName(i) == name) {
                return i;
            }
        }
        return -1;
    }

private Q_SLOTS:
    void unicodeVersions()
    {
        QCOMPARE(UnicodeVersions::version(), QStringLiteral("18.0"));
        QCOMPARE(UnicodeVersions::name(0), QStringLiteral("1.1"));
        QCOMPARE(UnicodeVersions::name(UnicodeVersions::count() - 1), QStringLiteral("18.0"));
        QCOMPARE(UnicodeVersions::name(-1), QString());

        QCOMPARE(UnicodeVersions::name(UnicodeVersions::age(0x41)), QStringLiteral("1.1"));
        QCOMPARE(UnicodeVersions::name(UnicodeVersions::age(0x20AC)), QStringLiteral("2.1")); // EURO SIGN
        QCOMPARE(UnicodeVersions::name(UnicodeVersions::age(0x1F600)), QStringLiteral("6.1"));
        QCOMPARE(UnicodeVersions::name(UnicodeVersions::age(0x1FAEB)), QStringLiteral("18.0")); // CRACKING FACE
        QCOMPARE(UnicodeVersions::name(UnicodeVersions::age(0xF0000)), QStringLiteral("2.0")); // private use, plane 15
        QCOMPARE(UnicodeVersions::age(0x0378), -1); // unassigned
        QCOMPARE(UnicodeVersions::age(0x110000), -1);

        const int v18 = UnicodeVersions::count() - 1;
        const QList<uint> added = UnicodeVersions::addedIn(v18);
        QVERIFY(added.contains(0x1FAEB));
        QVERIFY(!added.contains(0x41));
        QVERIFY(std::is_sorted(added.cbegin(), added.cend()));
    }

    void lookup()
    {
        QCOMPARE(EmojiData::version(), QStringLiteral("18.0"));
        QCOMPARE(EmojiData::cldrVersion(), QStringLiteral("49"));
        QVERIFY(EmojiData::count() > 3900);

        // A single code point is its own ID
        const int grinning = EmojiData::indexOf(0x1F600);
        QVERIFY(grinning >= 0);
        QCOMPARE(EmojiData::id(grinning), 0x1F600u);
        QVERIFY(!EmojiData::isSequenceId(0x1F600));
        QCOMPARE(EmojiData::name(grinning), QStringLiteral("grinning face"));
        QCOMPARE(EmojiData::groupName(EmojiData::group(grinning)), QStringLiteral("Smileys & Emotion"));
        QCOMPARE(EmojiData::subgroupName(EmojiData::subgroup(grinning)), QStringLiteral("face-smiling"));
        QCOMPARE(EmojiData::versionName(EmojiData::emojiVersion(grinning)), QStringLiteral("1.0"));
        QVERIFY(EmojiData::keywords(grinning).contains(QStringLiteral("grin")));
        QVERIFY(!EmojiData::keywords(grinning).contains(QStringLiteral("grinning face"))); // the name isn't repeated

        // A sequence gets an ID above the Unicode range
        const QString wave = s({0x1F44B, 0x1F3FB});
        const int waveIndex = EmojiData::indexOfText(wave);
        QVERIFY(waveIndex >= 0);
        const uint waveId = EmojiData::id(waveIndex);
        QVERIFY(EmojiData::isSequenceId(waveId));
        QVERIFY(waveId > 0x10FFFF);
        QCOMPARE(EmojiData::indexOf(waveId), waveIndex);
        QCOMPARE(EmojiData::name(waveIndex), QStringLiteral("waving hand: light skin tone"));
        QCOMPARE(EmojiData::codePoints(waveIndex), (QList<uint>{0x1F44B, 0x1F3FB}));
        QCOMPARE(glyphText(waveId), wave);
        QCOMPARE(glyphText(0x41), QStringLiteral("A"));

        // Emoji 18.0, Unicode 18.0
        const int cracking = EmojiData::indexOf(0x1FAEB);
        QCOMPARE(EmojiData::name(cracking), QStringLiteral("cracking face"));
        QCOMPARE(EmojiData::versionName(EmojiData::emojiVersion(cracking)), QStringLiteral("18.0"));

        // U+2764 is the text form of ❤️
        const int heart = EmojiData::indexForCodePoint(0x2764);
        QCOMPARE(EmojiData::text(heart), s({0x2764, 0xFE0F}));
        QCOMPARE(EmojiData::name(heart), QStringLiteral("red heart"));
        QCOMPARE(EmojiData::indexOf(0x2764), -1);
        QCOMPARE(EmojiData::indexOfText(s({0x2764})), heart); // variation selector left out
        QCOMPARE(EmojiData::indexForCodePoint(0x41), -1);

        // Flags and keycaps
        QCOMPARE(EmojiData::name(EmojiData::indexOfText(s({0x1F1E8, 0x1F1E6}))), QStringLiteral("flag: Canada"));
        QCOMPARE(EmojiData::name(EmojiData::indexOfText(s({0x0023, 0xFE0F, 0x20E3}))), QStringLiteral("keycap: #"));
        // Non-ASCII names survive
        QCOMPARE(EmojiData::name(EmojiData::indexOf(0x1FA85)), QStringLiteral("piñata"));

        // Components (skin tones) are included
        QCOMPARE(EmojiData::name(EmojiData::indexOf(0x1F3FB)), QStringLiteral("light skin tone"));

        QCOMPARE(EmojiData::indexOf(0x41), -1);
        QCOMPARE(EmojiData::indexOfText(QStringLiteral("abc")), -1);
        QCOMPARE(EmojiData::name(-1), QString());
        QCOMPARE(EmojiData::text(EmojiData::count()), QString());
    }

    void groupsAndVersions()
    {
        QCOMPARE(EmojiData::groupName(0), QStringLiteral("Smileys & Emotion"));
        QCOMPARE(EmojiData::groupName(EmojiData::groupCount() - 1), QStringLiteral("Flags"));
        QCOMPARE(EmojiData::versionName(0), QStringLiteral("0.6"));
        QCOMPARE(EmojiData::versionName(EmojiData::versionCount() - 1), QStringLiteral("18.0"));

        int total = 0;
        for (int group = 0; group < EmojiData::groupCount(); ++group) {
            total += EmojiData::idsInGroup(group).size();
        }
        QCOMPARE(total, EmojiData::count());

        const QList<uint> e18 = EmojiData::idsInVersion(emojiVersion(QStringLiteral("18.0")));
        QVERIFY(e18.contains(0x1FAEB));
        for (uint id : e18) {
            QCOMPARE(EmojiData::versionName(EmojiData::emojiVersion(EmojiData::indexOf(id))), QStringLiteral("18.0"));
        }
    }

    void findPrefix()
    {
        const QSet<uint> wave = EmojiData::findPrefix(QStringLiteral("Wav"));
        QVERIFY(wave.contains(0x1F44B)); // waving hand
        QVERIFY(wave.contains(0x1F30A)); // water wave
        QVERIFY(wave.contains(EmojiData::id(EmojiData::indexOfText(s({0x1F44B, 0x1F3FB})))));
        // Keywords
        QVERIFY(EmojiData::findPrefix(QStringLiteral("grin")).contains(0x1F600));
        QVERIFY(EmojiData::findPrefix(QString()).isEmpty());
        QVERIFY(EmojiData::findPrefix(QStringLiteral("zzzznotanemoji")).isEmpty());
    }

    void preferredFontFamily()
    {
        using F = QStringList;
        QCOMPARE(EmojiData::preferredFontFamily(F{}), QString());
        QCOMPARE(EmojiData::preferredFontFamily(F{QStringLiteral("Noto Sans"), QStringLiteral("Noto Emoji")}), QString()); // monochrome
        QCOMPARE(EmojiData::preferredFontFamily(F{QStringLiteral("Twemoji"), QStringLiteral("Noto Color Emoji")}), QStringLiteral("Noto Color Emoji"));
        QCOMPARE(EmojiData::preferredFontFamily(F{QStringLiteral("twemoji")}), QStringLiteral("twemoji"));
        QCOMPARE(EmojiData::preferredFontFamily(F{QStringLiteral("Some Color Emoji")}), QStringLiteral("Some Color Emoji"));
    }

    void charSelectData()
    {
        KCharSelectData data;
        const int emojiSection = data.sectionIndex(KCharSelectData::ExtraSection::Emoji);
        QCOMPARE(data.sectionName(emojiSection), QStringLiteral("Emoji"));
        const QList<int> groups = data.sectionContents(emojiSection);
        QCOMPARE(groups.size(), EmojiData::groupCount());
        QCOMPARE(data.blockName(groups.first()), QStringLiteral("Smileys & Emotion"));
        QCOMPARE(data.sectionIndex(groups.first()), emojiSection);

        // Emoji groups are laid out by subgroup
        const BlockLayout smileys = data.blockLayout(groups.first());
        QVERIFY(smileys.emoji);
        QCOMPARE(smileys.chars.first(), 0x1F600u);
        QCOMPARE(smileys.groups.first().start, 0);
        QCOMPARE(smileys.groups.first().label, QStringLiteral("Face smiling"));
        QCOMPARE(data.blockContents(groups.first()), smileys.chars);

        // Sequences have names, a block and a category
        const uint wave = EmojiData::id(EmojiData::indexOfText(s({0x1F44B, 0x1F3FB})));
        QCOMPARE(data.name(wave), QStringLiteral("waving hand: light skin tone"));
        QCOMPARE(data.blockName(data.blockIndex(wave)), QStringLiteral("People & Body"));
        QCOMPARE(data.preferredBlockIndex(wave), data.blockIndex(wave));
        QVERIFY(data.isPrint(wave));
        QVERIFY(data.isDisplayable(wave));
        QCOMPARE(data.block(wave), QString());
        // Single code points keep their Unicode block
        QCOMPARE(data.blockName(data.blockIndex(0x1F600)), QStringLiteral("Emoticons"));

        // Version sections, newest first
        const QList<int> unicodeVersions = data.sectionContents(data.sectionIndex(KCharSelectData::ExtraSection::UnicodeVersions));
        QCOMPARE(data.blockName(unicodeVersions.first()), QStringLiteral("Unicode 18.0"));
        QCOMPARE(unicodeVersions.first(), data.unicodeVersionBlock(UnicodeVersions::count() - 1));
        const BlockLayout u18 = data.blockLayout(unicodeVersions.first());
        QVERIFY(!u18.emoji);
        QVERIFY(u18.chars.contains(0x1FAEB));
        QVERIFY(!u18.groups.isEmpty());
        const QList<int> emojiVersions = data.sectionContents(data.sectionIndex(KCharSelectData::ExtraSection::EmojiVersions));
        QCOMPARE(data.blockName(emojiVersions.first()), QStringLiteral("Emoji 18.0"));
        QVERIFY(data.blockLayout(emojiVersions.first()).emoji);
        const QList<int> releases = data.sectionContents(data.sectionIndex(KCharSelectData::ExtraSection::NerdFontsReleases));
        QCOMPARE(data.blockName(releases.first()), QStringLiteral("Nerd Fonts 3.5.0 (2026-08-02)")); // 3.5.1 added nothing
        QCOMPARE(data.blockName(releases.last()), QStringLiteral("No Longer in Nerd Fonts"));
        QVERIFY(data.blockLayout(releases.last()).chars.contains(0xF900));

        // "All" stays Unicode-only
        for (int block : data.sectionContents(0)) {
            QVERIFY(!groups.contains(block));
            QVERIFY(!unicodeVersions.contains(block));
        }

        // Search: names, keywords and pasted sequences
        QVERIFY(data.find(QStringLiteral("waving")).contains(wave));
        QVERIFY(data.find(QStringLiteral("grinning")).contains(0x1F600));
        QCOMPARE(data.find(s({0x1F44B, 0x1F3FB})), (QList<uint>{wave, 0x1F44B, 0x1F3FB}));
    }

    void widget()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        const uint wave = EmojiData::id(EmojiData::indexOfText(s({0x1F44B, 0x1F3FB})));
        selector.setCurrentCodePoint(wave);
        QCOMPARE(selector.currentCodePoint(), wave);
        QCOMPARE(sidebarPath(selector), (QStringList{QStringLiteral("Emoji"), QStringLiteral("People & Body")}));
        QVERIFY(selector.displayedCodePoints().contains(wave));

        // Search for a pasted sequence
        QLineEdit *searchLineEdit = selector.findChild<QLineEdit *>(QStringLiteral("searchLine"));
        searchLineEdit->setText(s({0x1F44B, 0x1F3FB}));
        Q_EMIT searchLineEdit->returnPressed();
        QCOMPARE(selector.displayedCodePoints().first(), wave);
        QCOMPARE(selector.currentCodePoint(), wave);
        searchLineEdit->clear();
        QCOMPARE(selector.currentCodePoint(), wave);
    }

    void sidebar()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        auto *tree = selector.findChild<QTreeView *>(QStringLiteral("sidebarTree"));
        QAbstractItemModel *model = tree->model();
        auto find = [model](const QString &name) {
            const QModelIndexList matches = model->match(model->index(0, 0), Qt::DisplayRole, name, 1, Qt::MatchExactly | Qt::MatchRecursive);
            return matches.isEmpty() ? QModelIndex() : matches.first();
        };
        QStringList top;
        for (int row = 0; row < model->rowCount(); ++row) {
            top.append(model->index(row, 0).data().toString());
        }
        QCOMPARE(top,
                 (QStringList{QStringLiteral("Favorites"), QStringLiteral("Nerd Fonts"), QStringLiteral("Emoji"), QStringLiteral("Unicode"), QStringLiteral("Versions")}));

        // A section shows all its blocks, each under a header
        tree->setCurrentIndex(find(QStringLiteral("Emoji")));
        QCOMPARE(selector.displayedCodePoints().size(), EmojiData::count());
        QCOMPARE(selector.currentCodePoint(), 0x1F600u);
        // Counts in the second column
        QCOMPARE(find(QStringLiteral("Emoji")).siblingAtColumn(1).data().toString(), QLocale().toString(EmojiData::count()));

        // "Versions" opens its first child
        tree->setCurrentIndex(find(QStringLiteral("Versions")));
        QCOMPARE(sidebarPath(selector), (QStringList{QStringLiteral("Versions"), QStringLiteral("Unicode Versions")}));

        // The search field filters the tree and offers a character search
        auto *search = selector.findChild<QLineEdit *>(QStringLiteral("searchLine"));
        search->setText(QStringLiteral("emoji 18"));
        QVERIFY(find(QStringLiteral("Emoji 18.0")).isValid());
        QVERIFY(!find(QStringLiteral("Emoji 17.0")).isValid());
        QVERIFY(!find(QStringLiteral("Devicons")).isValid());
        QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Characters matching “emoji 18”"));
        QVERIFY(find(QStringLiteral("Favorites")).isValid()); // never filtered out
        tree->setCurrentIndex(find(QStringLiteral("Emoji 18.0")));
        QVERIFY(selector.displayedCodePoints().contains(0x1FAEB));
        search->clear();
        QVERIFY(find(QStringLiteral("Devicons")).isValid());
        QCOMPARE(sidebarPath(selector), (QStringList{QStringLiteral("Versions"), QStringLiteral("Emoji Versions"), QStringLiteral("Emoji 18.0")}));
        QVERIFY(selector.displayedCodePoints().contains(0x1FAEB));

        // F9 hides the sidebar
        auto *sidebar = selector.findChild<QWidget *>(QStringLiteral("sidebar"));
        auto *toggle = selector.findChild<QAction *>(QStringLiteral("show_sidebar"));
        QVERIFY(toggle && toggle->isChecked());
        toggle->setChecked(false);
        QVERIFY(sidebar->isHidden());
    }

    void favorites()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        QSignalSpy changed(&selector, &KCharSelect::favoritesChanged);
        const QString wave = QString::fromUcs4(U"\U0001F44B\U0001F3FB", 2); // a sequence
        const uint waveId = EmojiData::id(EmojiData::indexOfText(wave));

        // Text round-trips; unknown multi-character text and duplicates are skipped
        selector.setFavorites({QString::fromUcs4(U"\U000F0369", 1), wave, QStringLiteral("ab"), QStringLiteral("A"), QStringLiteral("A")});
        QCOMPARE(selector.favorites(), (QStringList{QString::fromUcs4(U"\U000F0369", 1), wave, QStringLiteral("A")}));
        QCOMPARE(changed.size(), 1);
        QVERIFY(selector.isFavorite(0xF0369));
        QVERIFY(selector.isFavorite(waveId));
        selector.setFavorites(selector.favorites()); // no change, no signal
        QCOMPARE(changed.size(), 1);

        // The Favorites node shows them in order, and follows changes
        auto *tree = selector.findChild<QTreeView *>(QStringLiteral("sidebarTree"));
        const QModelIndex node = tree->model()->index(0, 0);
        QCOMPARE(node.data().toString(), QStringLiteral("Favorites"));
        tree->setCurrentIndex(node);
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{0xF0369, waveId, 'A'}));
        QCOMPARE(node.siblingAtColumn(1).data().toString(), QStringLiteral("3"));
        selector.setFavorite('B', true);
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{0xF0369, waveId, 'A', 'B'}));
        QCOMPARE(node.siblingAtColumn(1).data().toString(), QStringLiteral("4"));
        QCOMPARE(changed.size(), 2);

        // The action stars and unstars the current character
        auto *action = selector.findChild<QAction *>(QStringLiteral("toggle_favorite"));
        QVERIFY(action);
        selector.setCurrentCodePoint('A');
        QVERIFY(action->isChecked());
        action->trigger();
        QVERIFY(!selector.isFavorite('A'));
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{0xF0369, waveId, 'B'}));
        QCOMPARE(selector.currentCodePoint(), uint('B')); // took A's place
        QVERIFY(action->isChecked());
        selector.setCurrentCodePoint('C');
        QVERIFY(!action->isChecked());
        action->trigger();
        QCOMPARE(selector.favorites().last(), QStringLiteral("C"));
    }
};

QTEST_MAIN(EmojiDataTest)

#include "emojidata_test.moc"
