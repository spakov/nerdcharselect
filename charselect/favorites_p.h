/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef FAVORITES_P_H
#define FAVORITES_P_H

#include <QByteArray>
#include <QList>
#include <QString>

namespace NerdCharSelect
{

// The user's favorites: a tree of folders holding characters, saved as JSON.
//
// A favorite is saved as its text (a character or an emoji sequence) and, for a
// Nerd Fonts icon, its class name. Nerd Fonts moves and removes names between
// releases, so on load each favorite is checked against the data: if its name
// moved, the favorite follows it, and it is flagged until the user accepts the
// change. Until then it is saved as it was.
class Favorites
{
public:
    struct Entry {
        enum class Status {
            Ok,
            Moved, // the name is at another code point now
            Replaced, // a legacy nf-mdi-* name, replaced by an nf-md-* glyph
            Removed, // the name is gone and has no replacement
        };

        QString text; // as saved
        QString nerdName; // as saved; empty for anything but a Nerd Fonts icon
        uint id = 0; // what to show: a code point or emoji sequence ID
        Status status = Status::Ok;
        QString note; // what changed, for a flagged entry

        bool changed() const
        {
            return status != Status::Ok;
        }
    };

    struct Folder {
        QString name; // empty for the root
        QList<Entry> entries; // in the order they were added
        QList<Folder> folders;
    };

    // A new favorite for a code point or emoji sequence ID
    static Entry entryFor(uint id);
    // A saved favorite, checked against the current Nerd Fonts data. A Nerd Fonts
    // icon saved without a name gets the name it has now. id is 0 if text isn't one
    // character or a known emoji sequence.
    static Entry resolve(const QString &text, const QString &nerdName);
    // A flagged entry, accepted as it is now
    static Entry accepted(const Entry &entry);

    // The code point or emoji sequence ID for text; 0 if it is neither
    static uint idForText(const QString &text);

    // {"version": 1, "entries": [{"text": "…", "nerdName": "nf-…"}], "folders": [{"name": "…", …}]}.
    // Invalid entries are dropped; unparsable JSON gives an empty root.
    static Folder fromJson(const QByteArray &json);
    static QByteArray toJson(const Folder &root);
};

} // namespace NerdCharSelect

#endif // FAVORITES_P_H
