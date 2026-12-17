/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "fontcatalog_p.h"
#include "kcharselect.h"

#include <QAction>
#include <QLineEdit>
#include <QTabBar>
#include <QTest>
#include <QTreeView>

using namespace NerdCharSelect;

// Uses whatever fonts are installed, so it checks structure rather than particular fonts
class FontCatalogTest : public QObject
{
    Q_OBJECT

private:
    // An OpenType 'name' table from {platform, encoding, language, name ID, text} records
    struct NameRecord {
        int platform, encoding, language, nameId;
        QString text;
    };
    static QByteArray nameTable(const QList<NameRecord> &records)
    {
        auto u16 = [](QByteArray &out, int v) {
            out.append(char(v >> 8));
            out.append(char(v & 0xff));
        };
        QByteArray storage;
        QByteArray table;
        u16(table, 0);
        u16(table, records.size());
        u16(table, 6 + 12 * records.size());
        for (const NameRecord &r : records) {
            QByteArray bytes;
            if (r.platform == 1) {
                bytes = r.text.toLatin1();
            } else {
                for (QChar ch : r.text) {
                    u16(bytes, ch.unicode());
                }
            }
            u16(table, r.platform);
            u16(table, r.encoding);
            u16(table, r.language);
            u16(table, r.nameId);
            u16(table, bytes.size());
            u16(table, storage.size());
            storage += bytes;
        }
        return table + storage;
    }

private Q_SLOTS:
    void nameStrings()
    {
        const QByteArray table = nameTable({
            {1, 0, 0, 0, QStringLiteral("Mac copyright")},
            {3, 1, 0x0407, 0, QStringLiteral("German copyright")},
            {3, 1, 0x0409, 0, QStringLiteral("© 2000 Someone")},
            {1, 0, 0, 9, QStringLiteral("Mac-only designer")},
            {3, 1, 0x0409, 10, QStringLiteral("  A font  ")},
            {3, 1, 0x0409, 19, QString()}, // empty
        });
        const QHash<int, QString> names = FontCatalog::nameStrings(table);
        QCOMPARE(names.value(FontCatalog::Copyright), QStringLiteral("© 2000 Someone"));
        QCOMPARE(names.value(FontCatalog::Designer), QStringLiteral("Mac-only designer"));
        QCOMPARE(names.value(FontCatalog::Description), QStringLiteral("A font"));
        QVERIFY(!names.contains(FontCatalog::SampleText));
        QVERIFY(FontCatalog::nameStrings(QByteArray()).isEmpty());
        QVERIFY(FontCatalog::nameStrings(table.left(20)).isEmpty()); // truncated
    }

    void layoutFeatures()
    {
        // GSUB header (version 1.0, script list 0, feature list at 10), then the
        // feature list: count, then {tag, offset} records
        QByteArray table("\x00\x01\x00\x00\x00\x00\x00\x0a\x00\x00", 10);
        table += QByteArray("\x00\x04", 2);
        for (const char *tag : {"liga", "ss02", "calt", "liga"}) {
            table += QByteArray(tag, 4) + QByteArray("\x00\x00", 2);
        }
        QCOMPARE(FontCatalog::layoutFeatures(table), (QStringList{QStringLiteral("calt"), QStringLiteral("liga"), QStringLiteral("ss02")}));
        QCOMPARE(FontCatalog::layoutFeatures(table.left(20)), (QStringList{QStringLiteral("liga")})); // truncated
        QVERIFY(FontCatalog::layoutFeatures(QByteArray()).isEmpty());
    }

    void describeFeatures()
    {
        const QStringList tags{QStringLiteral("aalt"),
                               QStringLiteral("calt"),
                               QStringLiteral("ccmp"),
                               QStringLiteral("cv01"),
                               QStringLiteral("kern"),
                               QStringLiteral("liga"),
                               QStringLiteral("ss01"),
                               QStringLiteral("ss02"),
                               QStringLiteral("ss07"),
                               QStringLiteral("zero")};
        const QStringList lines = FontCatalog::describeFeatures(tags);
        QCOMPARE(lines.size(), 5);
        QCOMPARE(lines.at(0), QStringLiteral("Ligatures (calt, liga)"));
        QVERIFY(lines.at(1).contains(QStringLiteral("ss01–ss07")));
        QVERIFY(lines.at(2).contains(QStringLiteral("cv01")));
        QCOMPARE(lines.at(3), QStringLiteral("Alternate zero (zero)"));
        QCOMPARE(lines.at(4), QStringLiteral("Kerning (kern)"));
        QVERIFY(FontCatalog::describeFeatures({QStringLiteral("ccmp"), QStringLiteral("locl")}).isEmpty());
    }

    void parentFamily()
    {
        const QStringList names{QStringLiteral("Noto Sans"),
                                QStringLiteral("Noto Sans Arabic"),
                                QStringLiteral("Noto Sans Arabic UI"),
                                QStringLiteral("Noto Serif"),
                                QStringLiteral("Monofur Nerd Font"),
                                QStringLiteral("Monofur Nerd Font Mono")};
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Noto Sans Arabic"), names), QStringLiteral("Noto Sans"));
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Noto Sans Arabic UI"), names), QStringLiteral("Noto Sans Arabic"));
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Monofur Nerd Font Mono"), names), QStringLiteral("Monofur Nerd Font"));
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Noto Sans"), names), QString());
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Noto Serif"), names), QString()); // "Noto" isn't a family
        QCOMPARE(FontCatalog::parentFamily(QStringLiteral("Noto Sansation"), names), QString()); // whole words only
    }

    void families()
    {
        const QList<FontCatalog::Family> &families = FontCatalog::families();
        QVERIFY(!families.isEmpty());
        for (int i = 0; i < families.size(); ++i) {
            const FontCatalog::Family &family = families.at(i);
            QVERIFY(!family.name.isEmpty());
            QVERIFY(!family.faces.isEmpty());
            QCOMPARE(FontCatalog::family(family.name), &family);
            QSet<QString> styles;
            for (const FontCatalog::Face &face : family.faces) {
                QCOMPARE(face.family, family.name);
                QVERIFY2(!styles.contains(face.style), qPrintable(family.name + QLatin1Char('/') + face.style)); // one face per style
                styles.insert(face.style);
            }
            if (i > 0) {
                QVERIFY(QString::localeAwareCompare(families.at(i - 1).name, family.name) <= 0);
            }
        }
        QCOMPARE(FontCatalog::family(QStringLiteral("No Such Font Family")), nullptr);
    }

    void badges()
    {
        FontCatalog::Family family;
        family.color = true;
        family.monospace = true;
        family.formats = {QStringLiteral("TrueType")};
        QCOMPARE(FontCatalog::badges(family), (QStringList{QStringLiteral("Color"), QStringLiteral("Mono"), QStringLiteral("TrueType")}));
    }

    void coverage()
    {
        if (!FontCatalog::hasFontconfig()) {
            QSKIP("built without fontconfig");
        }
        const QSet<QString> latin = FontCatalog::familiesWith(QStringLiteral("A"));
        QVERIFY(!latin.isEmpty());
        // Everything listed is a known family
        for (const QString &family : latin) {
            QVERIFY2(FontCatalog::family(family), qPrintable(family));
        }
        // Variation selectors alone have no glyph to look for
        QVERIFY(FontCatalog::familiesWith(QString(QChar(0xFE0F))).isEmpty());
        // A noncharacter is in no font
        QVERIFY(FontCatalog::familiesWith(QString(QChar(0xFFFF))).isEmpty());
        // The system emoji font, if any, is a color font
        const QString emoji = FontCatalog::systemEmojiFamily();
        if (!emoji.isEmpty()) {
            QVERIFY(FontCatalog::family(emoji) && FontCatalog::family(emoji)->color);
        }
    }

    void fontsTab()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        auto *tabs = selector.findChild<QTabBar *>(QStringLiteral("sidebarTabs"));
        auto *search = selector.findChild<QLineEdit *>(QStringLiteral("searchLine"));
        auto *fontTree = selector.findChild<QTreeView *>(QStringLiteral("fontTree"));
        QVERIFY(tabs && search && fontTree);
        QCOMPARE(tabs->count(), 3);

        // Find a family with several styles to pick
        const FontCatalog::Family *multi = nullptr;
        for (const FontCatalog::Family &family : FontCatalog::families()) {
            if (family.faces.size() > 1) {
                multi = &family;
                break;
            }
        }
        QVERIFY(multi);

        search->setText(QStringLiteral("latin"));
        const QList<uint> shown = selector.displayedCodePoints();
        tabs->setCurrentIndex(2); // Fonts
        QCOMPARE(search->text(), QString()); // each tab has its own search text
        search->setText(multi->name);
        QCOMPARE(selector.displayedCodePoints(), shown); // filtering fonts leaves the characters alone
        QAbstractItemModel *model = fontTree->model();

        // Pick the family's second style
        QModelIndex familyIndex;
        std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
            for (int row = 0; row < model->rowCount(parent) && !familyIndex.isValid(); ++row) {
                const QModelIndex index = model->index(row, 0, parent);
                if (index.data(Qt::ToolTipRole).toString().contains(QLatin1String("<b>") + multi->name.toHtmlEscaped() + QLatin1String("</b><br />"))) {
                    familyIndex = index;
                }
                walk(index);
            }
        };
        walk(QModelIndex());
        QVERIFY(familyIndex.isValid());
        // Styles are the family's first children, or in a "Styles" node when families are grouped under it
        QModelIndex styles = familyIndex;
        if (!model->index(0, 0, familyIndex).data(Qt::ToolTipRole).toString().contains(QLatin1String("<br />"))) {
            styles = model->index(0, 0, familyIndex);
        }
        QCOMPARE(model->rowCount(styles), multi->faces.size());
        fontTree->setCurrentIndex(model->index(1, 0, styles));
        QCOMPARE(selector.currentFont().family(), multi->name);
        QCOMPARE(selector.currentFont().styleName(), multi->faces.at(1).style);

        tabs->setCurrentIndex(0);
        QCOMPARE(search->text(), QStringLiteral("latin"));

        // The emoji font can be set; an empty string goes back to the system's
        selector.setEmojiFontFamily(multi->name);
        QCOMPARE(selector.emojiFontFamily(), multi->name);
        selector.setEmojiFontFamily(QString());
        QCOMPARE(selector.emojiFontFamily(), FontCatalog::systemEmojiFamily().isEmpty() ? selector.emojiFontFamily() : FontCatalog::systemEmojiFamily());
    }
};

QTEST_MAIN(FontCatalogTest)

#include "fontcatalog_test.moc"
