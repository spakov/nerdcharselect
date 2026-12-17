/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "emojidata_p.h"
#include "favorites_p.h"
#include "kcharselect.h"

#include <QAction>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTabBar>
#include <QTest>
#include <QTextBrowser>
#include <QTreeView>

using namespace NerdCharSelect;
using Status = Favorites::Entry::Status;

class FavoritesTest : public QObject
{
    Q_OBJECT

private:
    static QString text(uint c)
    {
        return glyphText(c);
    }

    // The favorites tree's rows below parent, by name
    static QStringList rowNames(QTreeView *tree, const QModelIndex &parent)
    {
        QStringList names;
        for (int row = 0; row < tree->model()->rowCount(parent); ++row) {
            names.append(tree->model()->index(row, 0, parent).data().toString());
        }
        return names;
    }

private Q_SLOTS:
    void resolve()
    {
        // Still where it was
        Favorites::Entry entry = Favorites::resolve(text(0xE709), QStringLiteral("nf-dev-github"));
        QCOMPARE(entry.id, 0xE709u);
        QCOMPARE(entry.status, Status::Ok);

        // nf-dev-github was at U+E70A until 3.2.1; now it's at U+E709
        entry = Favorites::resolve(text(0xE70A), QStringLiteral("nf-dev-github"));
        QCOMPARE(entry.id, 0xE709u);
        QCOMPARE(entry.status, Status::Moved);
        QVERIFY(entry.note.contains(QStringLiteral("U+E70A")));
        QVERIFY(entry.note.contains(QStringLiteral("U+E709")));
        QCOMPARE(entry.text, text(0xE70A)); // saved as it was until accepted
        const Favorites::Entry accepted = Favorites::accepted(entry);
        QCOMPARE(accepted.text, text(0xE709));
        QCOMPARE(accepted.nerdName, QStringLiteral("nf-dev-github"));
        QCOMPARE(accepted.status, Status::Ok);

        // nf-mdi-apple (U+F534) was replaced by nf-md-apple (U+F0035) in 3.0
        entry = Favorites::resolve(text(0xF534), QStringLiteral("nf-mdi-apple"));
        QCOMPARE(entry.status, Status::Replaced);
        QCOMPARE(entry.id, 0xF0035u);

        // nf-mdi-mobileme had no replacement
        entry = Favorites::resolve(text(0xF537), QStringLiteral("nf-mdi-mobileme"));
        QCOMPARE(entry.status, Status::Removed);
        QCOMPARE(entry.id, 0xF537u);
        QVERIFY(!entry.note.isEmpty());

        // Saved without a name: takes the current one
        entry = Favorites::resolve(text(0xE70A), QString());
        QCOMPARE(entry.status, Status::Ok);
        QCOMPARE(entry.nerdName, QStringLiteral("nf-dev-algolia"));

        // Not Nerd Fonts: no name; emoji sequences; junk
        entry = Favorites::resolve(QStringLiteral("A"), QString());
        QCOMPARE(entry.id, uint('A'));
        QVERIFY(entry.nerdName.isEmpty());
        const QString wave = QString::fromUcs4(U"\U0001F44B\U0001F3FB", 2);
        QCOMPARE(Favorites::resolve(wave, QString()).id, EmojiData::id(EmojiData::indexOfText(wave)));
        QCOMPARE(Favorites::resolve(QStringLiteral("ab"), QString()).id, 0u);
    }

    void json()
    {
        Favorites::Folder root;
        root.entries.append(Favorites::entryFor('A'));
        Favorites::Folder git;
        git.name = QStringLiteral("Git");
        git.entries.append(Favorites::entryFor(0xE709));
        Favorites::Folder inner;
        inner.name = QStringLiteral("Inner");
        inner.entries.append(Favorites::entryFor(0xF0369));
        git.folders.append(inner);
        root.folders.append(git);

        const QByteArray json = Favorites::toJson(root);
        QCOMPARE(QJsonDocument::fromJson(json).object().value(QStringLiteral("version")).toInt(), 1);
        const Favorites::Folder loaded = Favorites::fromJson(json);
        QCOMPARE(loaded.entries.size(), 1);
        QCOMPARE(loaded.entries.first().id, uint('A'));
        QVERIFY(loaded.entries.first().nerdName.isEmpty());
        QCOMPARE(loaded.folders.size(), 1);
        QCOMPARE(loaded.folders.first().name, QStringLiteral("Git"));
        QCOMPARE(loaded.folders.first().entries.first().nerdName, QStringLiteral("nf-dev-github"));
        QCOMPARE(loaded.folders.first().folders.first().entries.first().id, 0xF0369u);
        QCOMPARE(Favorites::toJson(loaded), json);

        // Bad input
        QVERIFY(Favorites::fromJson("not json").entries.isEmpty());
        QCOMPARE(Favorites::fromJson(R"({"entries": [{"text": "ab"}, {"text": "B"}]})").entries.size(), 1);
    }

    void widget()
    {
        KCharSelect selector(nullptr, nullptr);
        selector.setAllPlanesEnabled(true);
        auto *tabs = selector.findChild<QTabBar *>(QStringLiteral("sidebarTabs"));
        auto *tree = selector.findChild<QTreeView *>(QStringLiteral("favoritesTree"));
        auto *action = selector.findChild<QAction *>(QStringLiteral("toggle_favorite"));
        QVERIFY(tabs && tree && action);
        QCOMPARE(tabs->tabText(1), QStringLiteral("Favorites"));
        QSignalSpy changed(&selector, &KCharSelect::favoritesChanged);

        // A saved tree, with one Nerd Fonts icon that moved since it was starred
        selector.setFavoritesJson(QStringLiteral(R"({"entries": [{"text": "A"}, {"text": "%1", "nerdName": "nf-dev-github"}],
                                                     "folders": [{"name": "Git", "entries": [{"text": "B"}],
                                                                  "folders": [{"name": "Inner", "entries": [{"text": "C"}]}]}]})")
                                      .arg(text(0xE70A))
                                      .toUtf8());
        QCOMPARE(changed.size(), 0); // loading isn't a change
        QVERIFY(selector.isFavorite('A'));
        QVERIFY(selector.isFavorite(0xE709)); // followed the name
        QVERIFY(!selector.isFavorite(0xE70A));
        QVERIFY(!tabs->tabToolTip(1).isEmpty()); // flagged on the tab

        // "Changed since you starred them", then "Favorites" with its folders
        QCOMPARE(rowNames(tree, QModelIndex()), (QStringList{QStringLiteral("Changed since you starred them"), QStringLiteral("Favorites")}));
        const QModelIndex root = tree->model()->index(1, 0);
        QCOMPARE(rowNames(tree, root), QStringList{QStringLiteral("Git")}); // entries are hidden
        QCOMPARE(root.siblingAtColumn(1).data().toString(), QStringLiteral("⚠ 4"));

        // The Favorites tab shows the root: its own favorites, then each folder under a header
        tabs->setCurrentIndex(1);
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{'A', 0xE709, 'B', 'C'}));
        const QModelIndex git = tree->model()->index(0, 0, root);
        tree->setCurrentIndex(git);
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{'B', 'C'}));
        tree->setCurrentIndex(tree->model()->index(0, 0));
        QCOMPARE(selector.displayedCodePoints(), QList<uint>{0xE709});

        // Accepting the change saves it where it is now and clears the flag
        selector.setCurrentCodePoint(0xE709);
        QVERIFY(QString::fromUtf8(selector.favoritesJson()).contains(text(0xE70A)));
        auto *details = selector.findChild<QTextBrowser *>();
        QVERIFY(details->toPlainText().contains(QStringLiteral("U+E70A")));
        Q_EMIT details->anchorClicked(QUrl(QStringLiteral("favorite-accept:"))); // the info panel's "OK"
        QVERIFY(!QString::fromUtf8(selector.favoritesJson()).contains(text(0xE70A)));
        QVERIFY(QString::fromUtf8(selector.favoritesJson()).contains(text(0xE709)));
        QVERIFY(tabs->tabToolTip(1).isEmpty());
        QCOMPARE(rowNames(tree, QModelIndex()), QStringList{QStringLiteral("Favorites")}); // nothing changed now

        // Starring adds to the folder shown; un-starring takes it out of every folder
        tree->setCurrentIndex(tree->model()->index(0, 0, tree->model()->index(0, 0)));
        QCOMPARE(tree->currentIndex().data().toString(), QStringLiteral("Git"));
        selector.setCurrentCodePoint('B');
        selector.setFavorite('Z', true);
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{'B', 'Z', 'C'}));
        selector.setCurrentCodePoint('Z');
        QVERIFY(action->isChecked());
        action->trigger();
        QVERIFY(!selector.isFavorite('Z'));
        QCOMPARE(selector.displayedCodePoints(), (QList<uint>{'B', 'C'}));
        QVERIFY(changed.size() >= 3);

        // addFavorites puts text at the top level, once
        selector.addFavorites({QStringLiteral("B"), QStringLiteral("Q"), QStringLiteral("Q"), QStringLiteral("not one")});
        const Favorites::Folder saved = Favorites::fromJson(selector.favoritesJson());
        QStringList top;
        for (const Favorites::Entry &entry : saved.entries) {
            top.append(entry.text);
        }
        QCOMPARE(top.last(), QStringLiteral("Q"));
        QCOMPARE(top.count(QStringLiteral("B")), 1);
        QCOMPARE(saved.folders.first().entries.first().text, QStringLiteral("B")); // B is in Git and the top level

        // Back on the Characters tab, the table shows characters again
        tabs->setCurrentIndex(0);
        QVERIFY(selector.displayedCodePoints().size() > 10);
    }
};

QTEST_MAIN(FavoritesTest)

#include "favorites_test.moc"
