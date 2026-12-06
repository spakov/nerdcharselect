/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "kcharselect.h"
#include "kcharselectdata_p.h"
#include "nerdfontsdata_p.h"

#include <QComboBox>
#include <QLineEdit>
#include <QTest>

using namespace NerdCharSelect;

// Expected values are taken from the pinned glyphnames.json (Nerd Fonts 3.5.1)
class NerdFontsDataTest : public QObject
{
    Q_OBJECT

private:
    static int setIndex(const QString &name)
    {
        for (int i = 0; i < NerdFontsData::setCount(); ++i) {
            if (NerdFontsData::setName(i) == name) {
                return i;
            }
        }
        return -1;
    }

    static QStringList classNames(uint c)
    {
        QStringList result;
        for (const auto &glyph : NerdFontsData::glyphs(c)) {
            result.append(glyph.className);
        }
        return result;
    }

private Q_SLOTS:
    void version()
    {
        QCOMPARE(NerdFontsData::version(), QStringLiteral("3.5.1"));
    }

    void sets()
    {
        // 17 name prefixes; "indent" and "indentation" share one set
        QCOMPARE(NerdFontsData::setCount(), 16);
        QVERIFY(setIndex(QStringLiteral("Material Design Icons")) >= 0);
        QVERIFY(setIndex(QStringLiteral("Indentation")) >= 0);
        QCOMPARE(NerdFontsData::setName(-1), QString());
        QCOMPARE(NerdFontsData::setName(NerdFontsData::setCount()), QString());

        QCOMPARE(NerdFontsData::setContents(setIndex(QStringLiteral("Material Design Icons"))).size(), 6896);
        QCOMPARE(NerdFontsData::setContents(setIndex(QStringLiteral("IEC Power Symbols"))).size(), 5);
        const QList<uint> pomicons = NerdFontsData::setContents(setIndex(QStringLiteral("Pomicons")));
        QCOMPARE(pomicons.size(), 11);
        QVERIFY(std::is_sorted(pomicons.cbegin(), pomicons.cend()));
    }

    void lookup()
    {
        QCOMPARE(classNames(0xF02A4), QStringList{QStringLiteral("nf-md-github")});
        QCOMPARE(NerdFontsData::glyphs(0xF02A4).first().set, setIndex(QStringLiteral("Material Design Icons")));
        QVERIFY(!NerdFontsData::contains(0x41));
        QVERIFY(NerdFontsData::glyphs(0x41).isEmpty());
        QCOMPARE(NerdFontsData::primarySet(0x41), -1);

        // Aliases, sorted by name
        QCOMPARE(classNames(0xE621),
                 (QStringList{QStringLiteral("nf-indent-dotted_guide"), QStringLiteral("nf-indent-line"), QStringLiteral("nf-indentation-line")}));
        QCOMPARE(classNames(0xE62C), (QStringList{QStringLiteral("nf-custom-elm"), QStringLiteral("nf-seti-elm")}));
        // Prefer the upstream icon set over Nerd Fonts' "custom" alias
        QCOMPARE(NerdFontsData::primarySet(0xE62C), setIndex(QStringLiteral("Seti-UI")));
    }

    void primaryClassName()
    {
        QCOMPARE(NerdFontsData::primaryClassName(0xF02A4), QStringLiteral("nf-md-github"));
        QCOMPARE(NerdFontsData::primaryClassName(0xE62C), QStringLiteral("nf-seti-elm")); // not nf-custom-elm
        QCOMPARE(NerdFontsData::primaryClassName(0x41), QString());
    }

    void legacy()
    {
        // U+F534 was nf-mdi-apple; it's now nf-md-apple at U+F0035
        const auto apple = NerdFontsData::legacyAt(0xF534);
        QCOMPARE(apple.size(), 1);
        QCOMPARE(apple[0].className, QStringLiteral("nf-mdi-apple"));
        QCOMPARE(apple[0].oldCodePoint, 0xF534u);
        QCOMPARE(apple[0].replacement, 0xF0035u);
        QCOMPARE(NerdFontsData::legacyReplacedBy(0xF0035).size(), 1);
        QCOMPARE(NerdFontsData::legacyReplacedBy(0xF0035)[0].className, QStringLiteral("nf-mdi-apple"));

        // No same-named replacement
        const auto mobileme = NerdFontsData::legacyAt(0xF537);
        QCOMPARE(mobileme.size(), 1);
        QCOMPARE(mobileme[0].replacement, 0u);

        // Old code points now used by other glyphs or by CJK compatibility ideographs
        QCOMPARE(NerdFontsData::legacyAt(0xF500)[0].className, QStringLiteral("nf-mdi-vector_square"));
        QVERIFY(NerdFontsData::contains(0xF500));
        QCOMPARE(NerdFontsData::legacyAt(0xF900)[0].className, QStringLiteral("nf-mdi-pig"));

        QVERIFY(NerdFontsData::legacyAt(0x41).isEmpty());
        QVERIFY(NerdFontsData::legacyReplacedBy(0).isEmpty());

        // Legacy names find their replacement
        QVERIFY(NerdFontsData::findPrefix(QStringLiteral("mdi")).contains(0xF0035));
    }

    void preferredFontFamily()
    {
        using F = QStringList;
        QCOMPARE(NerdFontsData::preferredFontFamily(F{}), QString());
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Noto Sans"), QStringLiteral("Hack")}), QString());
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font"), QStringLiteral("Hack Nerd Font Mono")}),
                 QStringLiteral("Hack Nerd Font Mono"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Propo")}), QStringLiteral("Hack Nerd Font Propo"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Mono"), QStringLiteral("Symbols Nerd Font")}),
                 QStringLiteral("Symbols Nerd Font"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Symbols Nerd Font"), QStringLiteral("Symbols Nerd Font Mono")}),
                 QStringLiteral("Symbols Nerd Font Mono"));
    }

    void findPrefix()
    {
        const QSet<uint> github = NerdFontsData::findPrefix(QStringLiteral("GitHub"));
        for (uint c : {0xF02A4u, 0xF09Bu, 0xF408u, 0xE709u}) {
            QVERIFY2(github.contains(c), qPrintable(QString::number(c, 16)));
        }
        // Set names are searchable too
        QCOMPARE(NerdFontsData::findPrefix(QStringLiteral("pomicons")).size(), 11);
        QVERIFY(NerdFontsData::findPrefix(QString()).isEmpty());
        QVERIFY(NerdFontsData::findPrefix(QStringLiteral("zzzznotaglyph")).isEmpty());
    }

    void charSelectData()
    {
        KCharSelectData data;
        const QStringList sections = data.sectionList();
        QCOMPARE(sections.last(), QStringLiteral("Nerd Fonts"));
        const int nerdSection = sections.size() - 1;
        QCOMPARE(data.sectionName(nerdSection), QStringLiteral("Nerd Fonts"));

        const QList<int> blocks = data.sectionContents(nerdSection);
        QCOMPARE(blocks.size(), NerdFontsData::setCount());
        for (int i = 0; i < blocks.size(); ++i) {
            QCOMPARE(data.blockName(blocks[i]), NerdFontsData::setName(i));
            QCOMPARE(data.sectionIndex(blocks[i]), nerdSection);
            QCOMPARE(data.blockContents(blocks[i]), NerdFontsData::setContents(i));
        }
        // "All" stays Unicode-only, so PUA glyphs aren't listed twice
        for (int block : data.sectionContents(0)) {
            QVERIFY(!blocks.contains(block));
        }

        const int mdBlock = blocks[setIndex(QStringLiteral("Material Design Icons"))];
        QCOMPARE(data.preferredBlockIndex(0xF02A4), mdBlock);
        QCOMPARE(data.preferredBlockIndex(0x41), data.blockIndex(0x41));

        // Names: Nerd Fonts names for private use, Unicode names otherwise
        QCOMPARE(data.name(0xF02A4), QStringLiteral("nf-md-github"));
        QCOMPARE(data.name(0xE000), QStringLiteral("nf-pom-clean_code"));
        QCOMPARE(data.name(0x23FB), QStringLiteral("POWER SYMBOL"));
        QCOMPARE(data.name(0xE100), QStringLiteral("<Private Use>")); // no Nerd Fonts glyph at U+E100
        QCOMPARE(data.name(0xE62C), QStringLiteral("nf-seti-elm"));
        QCOMPARE(data.name(0xF534), QStringLiteral("nf-mdi-apple (removed)"));
        QCOMPARE(data.name(0xF500), NerdFontsData::primaryClassName(0xF500)); // current glyph wins over the legacy one
        QCOMPARE(data.name(0xF900), QStringLiteral("CJK COMPATIBILITY IDEOGRAPH-F900"));
        QCOMPARE(data.block(0xF02A4), QStringLiteral("Supplementary Private Use Area-A"));
        QCOMPARE(data.block(0xEB99), QStringLiteral("Private Use Area"));
        QCOMPARE(data.block(0xF8FF), QStringLiteral("Private Use Area"));
        QCOMPARE(data.block(0x41), QStringLiteral("Basic Latin"));

        // Search
        QVERIFY(data.find(QStringLiteral("nf-md-github")).contains(0xF02A4));
        const QList<uint> github = data.find(QStringLiteral("github"));
        QVERIFY(github.contains(0xF02A4));
        QVERIFY(github.contains(0xF09B));
        QVERIFY(data.find(QStringLiteral("clean code")).contains(0xE000));
        QVERIFY(data.find(QStringLiteral("nf-mdi-apple")).contains(0xF0035));
        // Unicode search still works
        QVERIFY(data.find(QStringLiteral("latin capital letter a")).contains(0x41));
    }

    void widgetNavigation()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        selector.setCurrentCodePoint(0xF02A4);
        QCOMPARE(selector.currentCodePoint(), 0xF02A4u);
        QCOMPARE(selector.findChild<QComboBox *>(QStringLiteral("sectionCombo"))->currentText(), QStringLiteral("Nerd Fonts"));
        QCOMPARE(selector.findChild<QComboBox *>(QStringLiteral("blockCombo"))->currentText(), QStringLiteral("Material Design Icons"));
        QVERIFY(selector.displayedCodePoints().contains(0xF02A4));
        QCOMPARE(selector.displayedCodePoints().size(), 6896);
    }

    void widgetSearch()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        QLineEdit *searchLineEdit = selector.findChild<QLineEdit *>();
        QVERIFY(searchLineEdit);
        searchLineEdit->setText(QStringLiteral("nf-md-github"));
        Q_EMIT searchLineEdit->returnPressed();
        QCOMPARE(selector.displayedCodePoints(), QList<uint>{0xF02A4});
        // The search result's icon set is shown in the combos
        QCOMPARE(selector.currentCodePoint(), 0xF02A4u);
        QCOMPARE(selector.findChild<QComboBox *>(QStringLiteral("sectionCombo"))->currentText(), QStringLiteral("Nerd Fonts"));
        QCOMPARE(selector.findChild<QComboBox *>(QStringLiteral("blockCombo"))->currentText(), QStringLiteral("Material Design Icons"));

        // Leaving search keeps the glyph selected, inside its icon set
        searchLineEdit->clear();
        QCOMPARE(selector.currentCodePoint(), 0xF02A4u);
        QCOMPARE(selector.displayedCodePoints().size(), 6896);
    }
};

QTEST_MAIN(NerdFontsDataTest)

#include "nerdfontsdata_test.moc"
