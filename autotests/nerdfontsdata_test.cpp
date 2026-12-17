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

    void releases()
    {
        QCOMPARE(NerdFontsData::releaseCount(), 22); // 1.1.0 to 3.5.1
        QCOMPARE(NerdFontsData::releaseVersion(0), QStringLiteral("1.1.0"));
        QCOMPARE(NerdFontsData::releaseVersion(NerdFontsData::releaseCount() - 1), NerdFontsData::version());
        QCOMPARE(NerdFontsData::releaseDate(NerdFontsData::releaseIndex(QStringLiteral("3.3.0"))), QDate(2024, 11, 18));
        QCOMPARE(NerdFontsData::releaseVersion(-1), QString());

        QCOMPARE(NerdFontsData::releaseIndex(QStringLiteral("v3.2.1")), NerdFontsData::releaseIndex(QStringLiteral("3.2.1")));
        QVERIFY(NerdFontsData::releaseIndex(QStringLiteral("3.2.1")) > 0);
        QCOMPARE(NerdFontsData::releaseIndex(QStringLiteral("3.2.2")), -1);
        QCOMPARE(NerdFontsData::releaseIndex(QStringLiteral("junk")), -1);
        QCOMPARE(NerdFontsData::releaseAtOrBefore(QStringLiteral("3.2.2")), NerdFontsData::releaseIndex(QStringLiteral("3.2.1")));
        QCOMPARE(NerdFontsData::releaseAtOrBefore(QStringLiteral("3.2")), NerdFontsData::releaseIndex(QStringLiteral("3.2.0")));
        QCOMPARE(NerdFontsData::releaseAtOrBefore(QStringLiteral("3.1.9")), NerdFontsData::releaseIndex(QStringLiteral("3.1.1")));
        QCOMPARE(NerdFontsData::releaseAtOrBefore(QStringLiteral("9.0.0")), NerdFontsData::releaseCount() - 1);
        QCOMPARE(NerdFontsData::releaseAtOrBefore(QStringLiteral("1.0.0")), -1);
    }

    void history()
    {
        const int v321 = NerdFontsData::releaseIndex(QStringLiteral("3.2.1"));
        const int v330 = NerdFontsData::releaseIndex(QStringLiteral("3.3.0"));
        const int latest = NerdFontsData::releaseCount() - 1;

        // nf-dev-github moved from U+E70A to U+E709 in 3.3.0
        const auto github = NerdFontsData::historyOf(QStringLiteral("nf-dev-github"));
        QCOMPARE(github.size(), 2);
        QCOMPARE(github[0].codePoint, 0xE70Au);
        QCOMPARE(github[0].first, 0);
        QCOMPARE(github[0].last, v321);
        QCOMPARE(github[1].codePoint, 0xE709u);
        QCOMPARE(github[1].first, v330);
        QCOMPARE(github[1].last, latest);
        QCOMPARE(NerdFontsData::historyOf(QStringLiteral("dev-github")).size(), 2); // prefix optional
        QCOMPARE(NerdFontsData::firstRelease(QStringLiteral("nf-dev-github")), 0);
        QCOMPARE(NerdFontsData::firstRelease(QStringLiteral("nf-md-github")), NerdFontsData::releaseIndex(QStringLiteral("2.3.0")));
        QCOMPARE(NerdFontsData::firstRelease(QStringLiteral("nf-zz-nothing")), -1);

        QCOMPARE(NerdFontsData::classNamesIn(0xE70A, v321), QStringList{QStringLiteral("nf-dev-github")});
        QCOMPARE(NerdFontsData::classNamesIn(0xE70A, latest), QStringList{QStringLiteral("nf-dev-algolia")});
        QVERIFY(NerdFontsData::historyAt(0xE70A).size() >= 1);
        QCOMPARE(NerdFontsData::historyAt(0xE70A).first().className, QStringLiteral("nf-dev-github"));

        // nf-mdi-apple was in 2.0.0 to 3.0.0
        QCOMPARE(NerdFontsData::classNamesIn(0xF534, NerdFontsData::releaseIndex(QStringLiteral("2.3.3"))), QStringList{QStringLiteral("nf-mdi-apple")});
        QVERIFY(NerdFontsData::classNamesIn(0xF534, NerdFontsData::releaseIndex(QStringLiteral("1.2.0"))).isEmpty());
        QVERIFY(NerdFontsData::classNamesIn(0xF534, latest).isEmpty());

        QVERIFY(NerdFontsData::arrivedIn(v330).contains(0xE709));
        QVERIFY(!NerdFontsData::arrivedIn(v330).contains(0xF02A4));
        QVERIFY(NerdFontsData::arrivedIn(NerdFontsData::releaseIndex(QStringLiteral("2.3.0"))).contains(0xF02A4));
        const QList<uint> vacated = NerdFontsData::vacated();
        QVERIFY(vacated.contains(0xF900)); // nf-mdi-pig, now a CJK compatibility ideograph
        QVERIFY(!vacated.contains(0xE709));
        QVERIFY(std::is_sorted(vacated.cbegin(), vacated.cend()));

        QCOMPARE(NerdFontsData::setNameForClass(QStringLiteral("nf-dev-github")), QStringLiteral("Devicons"));
        QCOMPARE(NerdFontsData::setNameForClass(QStringLiteral("nf-mdi-apple")), QStringLiteral("Material Design Icons (legacy nf-mdi)"));
    }

    void versionFromNameTable()
    {
        // A 'name' table with a Windows (UTF-16BE) record for name ID 5
        auto table = [](const QString &version) -> QByteArray {
            QByteArray utf16;
            for (QChar ch : version) {
                utf16.append(char(ch.unicode() >> 8)).append(char(ch.unicode() & 0xFF));
            }
            auto u16 = [](int v) {
                QByteArray bytes;
                bytes.append(char(v >> 8)).append(char(v & 0xFF));
                return bytes;
            };
            return u16(0) + u16(1) + u16(6 + 12) + u16(3) + u16(1) + u16(0x409) + u16(5) + u16(utf16.size()) + u16(0) + utf16;
        };
        QCOMPARE(NerdFontsData::versionFromNameTable(table(QStringLiteral("Version 1.0 2000-03-28;Nerd Fonts 3.5.1"))), QStringLiteral("3.5.1"));
        QCOMPARE(NerdFontsData::versionFromNameTable(table(QStringLiteral("Version 2.0;Nerd Fonts v2.1.0"))), QStringLiteral("2.1.0"));
        QCOMPARE(NerdFontsData::versionFromNameTable(table(QStringLiteral("Version 2.0"))), QString());
        QCOMPARE(NerdFontsData::versionFromNameTable(QByteArray()), QString());
        QCOMPARE(NerdFontsData::versionFromNameTable(table(QStringLiteral("Version 1.0;Nerd Fonts 3.5.1")).left(20)), QString()); // truncated
    }

    void preferredFontFamily()
    {
        using F = QStringList;
        QCOMPARE(NerdFontsData::preferredFontFamily(F{}), QString());
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Noto Sans"), QStringLiteral("Hack")}), QString());
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Mono"), QStringLiteral("Hack Nerd Font")}),
                 QStringLiteral("Hack Nerd Font"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Mono"), QStringLiteral("Hack Nerd Font Propo")}),
                 QStringLiteral("Hack Nerd Font Propo"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Mono")}), QStringLiteral("Hack Nerd Font Mono"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Propo")}), QStringLiteral("Hack Nerd Font Propo"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font Mono"), QStringLiteral("Symbols Nerd Font")}),
                 QStringLiteral("Symbols Nerd Font"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Symbols Nerd Font Mono"), QStringLiteral("Symbols Nerd Font")}),
                 QStringLiteral("Symbols Nerd Font"));
        QCOMPARE(NerdFontsData::preferredFontFamily(F{QStringLiteral("Hack Nerd Font"), QStringLiteral("Symbols Nerd Font Mono")}),
                 QStringLiteral("Symbols Nerd Font Mono"));
    }

    void drawingFamily()
    {
        using F = QStringList;
        const F all{QStringLiteral("Hack Nerd Font"), QStringLiteral("Hack Nerd Font Mono"), QStringLiteral("Hack Nerd Font Propo"),
                    QStringLiteral("Symbols Nerd Font"), QStringLiteral("Noto Sans")};
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Hack Nerd Font"), all), QStringLiteral("Hack Nerd Font Propo"));
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Hack Nerd Font Mono"), all), QStringLiteral("Hack Nerd Font Mono"));
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Hack Nerd Font Propo"), all), QStringLiteral("Hack Nerd Font Propo"));
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Symbols Nerd Font"), all), QStringLiteral("Symbols Nerd Font")); // no Propo
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Noto Sans"), all), QStringLiteral("Noto Sans"));
        QCOMPARE(NerdFontsData::drawingFamily(QStringLiteral("Hack Nerd Font"), F{QStringLiteral("Hack Nerd Font")}), QStringLiteral("Hack Nerd Font"));
    }

    void variant()
    {
        using V = NerdFontsData::Variant;
        QCOMPARE(NerdFontsData::variant(QStringLiteral("Monofur Nerd Font")), V::Default);
        QCOMPARE(NerdFontsData::variant(QStringLiteral("Monofur Nerd Font Mono")), V::Mono);
        QCOMPARE(NerdFontsData::variant(QStringLiteral("Monofur Nerd Font Propo")), V::Propo);
        QCOMPARE(NerdFontsData::variant(QStringLiteral("Monofur")), V::None);
        QCOMPARE(NerdFontsData::variant(QStringLiteral("Nerd Font Fans Sans")), V::None);
    }

    void fontInfo()
    {
        const QByteArray json = R"({"fonts": [
            {"patchedName": "Hack", "unpatchedName": "Hack", "version": "3.003", "licenseId": "MIT",
             "description": "Dotted zero, expands upon Bitstream Vera &amp; DejaVu"},
            {"patchedName": "JetBrainsMono", "unpatchedName": "JetBrains Mono", "version": "2.304", "description": "JB"},
            {"patchedName": "JetBrainsMonoNL", "unpatchedName": "JetBrains Mono NL", "version": "2.304", "description": "NL"},
            {"unpatchedName": "no patched name"}
        ]})";
        const QList<NerdFontsData::FontInfo> infos = NerdFontsData::parseFontInfo(json);
        QCOMPARE(infos.size(), 3);
        QCOMPARE(infos.first().description, QStringLiteral("Dotted zero, expands upon Bitstream Vera & DejaVu"));
        QCOMPARE(infos.first().licenseId, QStringLiteral("MIT"));

        auto find = [&infos](const char *family) {
            const auto info = NerdFontsData::findFontInfo(QString::fromLatin1(family), infos);
            return info ? info->patchedName : QString();
        };
        QCOMPARE(find("Hack Nerd Font Propo"), QStringLiteral("Hack"));
        QCOMPARE(find("JetBrainsMono Nerd Font"), QStringLiteral("JetBrainsMono"));
        QCOMPARE(find("JetBrainsMonoNL Nerd Font Mono"), QStringLiteral("JetBrainsMonoNL"));
        QCOMPARE(find("JetBrainsMonoXX Nerd Font"), QStringLiteral("JetBrainsMono")); // longest prefix
        QCOMPARE(find("Hack"), QString()); // not patched
        QCOMPARE(find("Unknown Nerd Font"), QString());
        QCOMPARE(NerdFontsData::parseFontInfo("not json").size(), 0);

        // The bundled fonts.json
        const auto monofur = NerdFontsData::fontInfo(QStringLiteral("Monofur Nerd Font Mono"));
        QVERIFY(monofur);
        QCOMPARE(monofur->unpatchedName, QStringLiteral("Monofur"));
        QVERIFY(!monofur->description.isEmpty());
        QVERIFY(NerdFontsData::fontInfo(QStringLiteral("Symbols Nerd Font")));
    }

    void upstreamVersion()
    {
        QCOMPARE(NerdFontsData::upstreamVersion(QStringLiteral("Version 1.0 2000-03-28;Nerd Fonts 3.5.1")), QStringLiteral("Version 1.0 2000-03-28"));
        QCOMPARE(NerdFontsData::upstreamVersion(QStringLiteral("Version 2.304")), QString());
        QCOMPARE(NerdFontsData::upstreamVersion(QStringLiteral(";Nerd Fonts 3.5.1")), QString());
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
        // After the Unicode sections: Nerd Fonts, Emoji and the version sections
        QCOMPARE(sections.mid(sections.size() - 5),
                 (QStringList{QStringLiteral("Nerd Fonts"),
                              QStringLiteral("Emoji"),
                              QStringLiteral("Unicode Versions"),
                              QStringLiteral("Emoji Versions"),
                              QStringLiteral("Nerd Fonts Releases")}));
        const int nerdSection = sections.size() - 5;
        QCOMPARE(data.sectionIndex(KCharSelectData::ExtraSection::NerdFonts), nerdSection);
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
        // In 3.3.0, nf-dev-github moved from U+E70A to U+E709 and nf-dev-algolia took its place
        QCOMPARE(data.name(0xE70A), QStringLiteral("nf-dev-algolia"));
        QCOMPARE(data.name(0xE709), QStringLiteral("nf-dev-github"));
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
        QCOMPARE(sidebarPath(selector), (QStringList{QStringLiteral("Nerd Fonts"), QStringLiteral("Material Design Icons")}));
        QVERIFY(selector.displayedCodePoints().contains(0xF02A4));
        QCOMPARE(selector.displayedCodePoints().size(), 6896);
    }

    void widgetSearch()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        QLineEdit *searchLineEdit = selector.findChild<QLineEdit *>(QStringLiteral("searchLine"));
        QVERIFY(searchLineEdit);
        searchLineEdit->setText(QStringLiteral("nf-md-github"));
        Q_EMIT searchLineEdit->returnPressed();
        QCOMPARE(selector.displayedCodePoints(), QList<uint>{0xF02A4});
        QCOMPARE(selector.currentCodePoint(), 0xF02A4u);
        // The search shows as the sidebar's top node
        QCOMPARE(sidebarPath(selector), QStringList{QStringLiteral("Characters matching “nf-md-github”")});

        // Leaving search keeps the glyph selected, inside its icon set
        searchLineEdit->clear();
        QCOMPARE(selector.currentCodePoint(), 0xF02A4u);
        QCOMPARE(selector.displayedCodePoints().size(), 6896);
        QCOMPARE(sidebarPath(selector), (QStringList{QStringLiteral("Nerd Fonts"), QStringLiteral("Material Design Icons")}));
    }
};

QTEST_MAIN(NerdFontsDataTest)

#include "nerdfontsdata_test.moc"
