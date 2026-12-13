/*
    This file is part of the KDE libraries
    SPDX-FileCopyrightText: 2019 David Faure <faure@kde.org>

    SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "kcharselect.h"

#include <QComboBox>
#include <QLineEdit>
#include <QTest>
#include <QTreeView>

using NerdCharSelect::KCharSelect;

class KCharSelectTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
    }

    void createInstance()
    {
        KCharSelect selector(nullptr, nullptr);
        QCOMPARE(selector.displayedCodePoints().count(), 128);
        QCOMPARE(selector.currentCodePoint(), 0);
    }

    void changeBlock()
    {
        KCharSelect selector(nullptr, nullptr);
        // NerdCharSelect: blocks are chosen in the sidebar
        auto *tree = selector.findChild<QTreeView *>(QStringLiteral("sidebarTree"));
        QVERIFY(tree);
        const QModelIndexList matches =
            tree->model()->match(tree->model()->index(0, 0), Qt::DisplayRole, QStringLiteral("Latin-1 Supplement"), 1, Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(matches.size(), 1);
        tree->setCurrentIndex(matches.first());
        QCOMPARE(selector.currentCodePoint(), 128);
    }

    void search2Chars()
    {
        KCharSelect selector(nullptr, nullptr);
        QLineEdit *searchLineEdit = selector.findChild<QLineEdit *>(QStringLiteral("searchLine"));
        QVERIFY(searchLineEdit);
        searchLineEdit->setText(QStringLiteral("pi"));
        Q_EMIT searchLineEdit->returnPressed();
        QVERIFY(selector.displayedChars().contains(QChar(960))); // 960 == π
    }
};

QTEST_MAIN(KCharSelectTest)

#include "kcharselect_unittest.moc"
