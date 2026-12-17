/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "favorites_p.h"
#include "emojidata_p.h"
#include "nerdfontsdata_p.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace NerdCharSelect
{

namespace
{
QString tr(const char *text)
{
    return QCoreApplication::translate("Favorites", text);
}

QString codePoint(uint c)
{
    return QStringLiteral("U+") + QStringLiteral("%1").arg(c, 4, 16, QLatin1Char('0')).toUpper();
}

// "nf-dev-github" is in the data's newest release at these code points
QList<NerdFontsData::HistoryEntry> currentLocations(const QString &className)
{
    const int latest = NerdFontsData::releaseCount() - 1;
    QList<NerdFontsData::HistoryEntry> result;
    const QList<NerdFontsData::HistoryEntry> history = NerdFontsData::historyOf(className);
    for (const NerdFontsData::HistoryEntry &entry : history) {
        if (entry.last == latest) {
            result.append(entry);
        }
    }
    return result;
}

bool hasNameNow(uint c, const QString &className)
{
    const QList<NerdFontsData::Glyph> glyphs = NerdFontsData::glyphs(c);
    for (const NerdFontsData::Glyph &glyph : glyphs) {
        if (glyph.className == className) {
            return true;
        }
    }
    return false;
}
} // namespace

uint Favorites::idForText(const QString &text)
{
    const int emoji = EmojiData::indexOfText(text);
    if (emoji != -1) {
        return EmojiData::id(emoji);
    }
    const QList<uint> ucs4 = text.toUcs4();
    if (ucs4.size() == 1 && ucs4.first() <= QChar::LastValidCodePoint) {
        return ucs4.first();
    }
    return 0;
}

Favorites::Entry Favorites::entryFor(uint id)
{
    Entry entry;
    entry.text = glyphText(id);
    entry.nerdName = NerdFontsData::primaryClassName(id);
    entry.id = id;
    return entry;
}

Favorites::Entry Favorites::resolve(const QString &text, const QString &nerdName)
{
    Entry entry;
    entry.text = text;
    entry.nerdName = nerdName;
    entry.id = idForText(text);
    if (entry.id == 0) {
        return entry;
    }
    if (nerdName.isEmpty()) {
        // Saved before names were kept: take the name it has now
        entry.nerdName = NerdFontsData::primaryClassName(entry.id);
        return entry;
    }
    if (hasNameNow(entry.id, nerdName)) {
        return entry;
    }

    const uint saved = entry.id;
    const QList<NerdFontsData::HistoryEntry> now = currentLocations(nerdName);
    if (!now.isEmpty()) {
        const NerdFontsData::HistoryEntry &moved = now.first();
        entry.id = moved.codePoint;
        entry.status = Entry::Status::Moved;
        entry.note = tr("Starred as %1 at %2; Nerd Fonts %3 moved it to %4")
                         .arg(nerdName, codePoint(saved), NerdFontsData::releaseVersion(moved.first), codePoint(moved.codePoint));
        return entry;
    }

    const QList<NerdFontsData::LegacyGlyph> legacy = NerdFontsData::legacyAt(saved);
    for (const NerdFontsData::LegacyGlyph &glyph : legacy) {
        if (glyph.className == nerdName && glyph.replacement != 0) {
            entry.id = glyph.replacement;
            entry.status = Entry::Status::Replaced;
            entry.note = tr("Starred as %1 at %2; Nerd Fonts 3.0 replaced it with %3 at %4")
                             .arg(nerdName, codePoint(saved), NerdFontsData::primaryClassName(glyph.replacement), codePoint(glyph.replacement));
            return entry;
        }
    }

    entry.status = Entry::Status::Removed;
    const QString there = NerdFontsData::primaryClassName(saved);
    entry.note = there.isEmpty() ? tr("Starred as %1, which is no longer in Nerd Fonts; nothing is at %2 now").arg(nerdName, codePoint(saved))
                                 : tr("Starred as %1, which is no longer in Nerd Fonts; %2 is %3 now").arg(nerdName, codePoint(saved), there);
    return entry;
}

Favorites::Entry Favorites::accepted(const Entry &entry)
{
    return entryFor(entry.id);
}

namespace
{
Favorites::Folder folderFromJson(const QJsonObject &object)
{
    Favorites::Folder folder;
    folder.name = object.value(QLatin1String("name")).toString();
    const QJsonArray entries = object.value(QLatin1String("entries")).toArray();
    for (const QJsonValue &value : entries) {
        const QJsonObject saved = value.toObject();
        const Favorites::Entry entry =
            Favorites::resolve(saved.value(QLatin1String("text")).toString(), saved.value(QLatin1String("nerdName")).toString());
        if (entry.id != 0) {
            folder.entries.append(entry);
        }
    }
    const QJsonArray folders = object.value(QLatin1String("folders")).toArray();
    for (const QJsonValue &value : folders) {
        folder.folders.append(folderFromJson(value.toObject()));
    }
    return folder;
}

QJsonObject folderToJson(const Favorites::Folder &folder, bool root)
{
    QJsonObject object;
    if (!root) {
        object.insert(QLatin1String("name"), folder.name);
    }
    QJsonArray entries;
    for (const Favorites::Entry &entry : folder.entries) {
        QJsonObject saved;
        saved.insert(QLatin1String("text"), entry.text);
        if (!entry.nerdName.isEmpty()) {
            saved.insert(QLatin1String("nerdName"), entry.nerdName);
        }
        entries.append(saved);
    }
    object.insert(QLatin1String("entries"), entries);
    QJsonArray folders;
    for (const Favorites::Folder &child : folder.folders) {
        folders.append(folderToJson(child, false));
    }
    object.insert(QLatin1String("folders"), folders);
    return object;
}
} // namespace

Favorites::Folder Favorites::fromJson(const QByteArray &json)
{
    Folder root = folderFromJson(QJsonDocument::fromJson(json).object());
    root.name.clear();
    return root;
}

QByteArray Favorites::toJson(const Folder &root)
{
    QJsonObject object = folderToJson(root, true);
    object.insert(QLatin1String("version"), 1);
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

} // namespace NerdCharSelect
