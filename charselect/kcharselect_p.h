/*
    This file is part of the KDE libraries
    SPDX-FileCopyrightText: 2005 Joseph Wenninger <jowenn@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#ifndef KCHARSELECT_P_H
#define KCHARSELECT_P_H

#include <QAbstractTableModel>
#include <QFont>
#include <QHash>
#include <QMimeData>
#include <QRawFont>
#include <QTableView>
#include <memory>

#include "kcharselectdata_p.h"

// NerdCharSelect: namespaced to avoid clashing with the KF6::WidgetsAddons copy
namespace NerdCharSelect
{

class KCharSelectTablePrivate;

/*!
 * \internal
 * A table widget which displays the characters of a font. Internally
 * used by KCharSelect. See the KCharSelect documentation for further
 * details.
 */
class KCharSelectTable : public QTableView
{
    Q_OBJECT

public:
    /*!
     * Constructor. Using \a _font, draw a table of chars.
     * \sa setContents
     */
    KCharSelectTable(QWidget *parent, const QFont &_font);

    ~KCharSelectTable() override;

    void resizeEvent(QResizeEvent *) override;

    /*! Set the font to be displayed to \a _font . */
    void setFont(const QFont &_font);

    /*! Set the highlighted character to \a c . */
    void setChar(uint c);
    /*! Set the contents of the table to \a chars . */
    void setContents(const QList<uint> &chars);
    // NerdCharSelect: contents with group header rows, maybe drawn with the emoji font
    void setContents(const BlockLayout &layout);
    // NerdCharSelect: whether the table shows emoji with the emoji font
    bool showsEmoji() const;
    // NerdCharSelect: font for emoji cells, or the table font if there is no emoji font
    QFont emojiFont() const;

    /*! Returns Currently highlighted character. */
    uint chr();

    /*!
     * Returns the currently displayed font.
     */
    QFont font() const;
    // NerdCharSelect: the font glyphs are actually drawn with: font(), or its Propo sibling
    QFont drawingFont() const;

    /*!
     * Returns a list of currently displayed characters.
     */
    QList<uint> displayedChars() const;

    /*!
     * Reimplemented.
     */
    void scrollTo(const QModelIndex &index, ScrollHint hint = EnsureVisible) override;

protected:
    /*!
     * Reimplemented.
     */
    void keyPressEvent(QKeyEvent *e) override;

Q_SIGNALS:
    /*! Emitted to indicate that character \a c is activated (such as by double-clicking it). */
    void activated(uint c);
    void focusItemChanged(uint c);
    void showCharRequested(uint c);

private:
    friend class KCharSelectTablePrivate;
    std::unique_ptr<KCharSelectTablePrivate> const d;

    Q_DISABLE_COPY(KCharSelectTable)
};

// NO D-Pointer needed, private internal class, no public API

class KCharSelectItemModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    // NerdCharSelect: takes a layout, so groups can start on their own row under a header
    // NerdCharSelect: glyph coverage and Nerd Fonts version come from font; cells are
    // drawn with drawingFont (KCharSelect::drawingFont(font))
    KCharSelectItemModel(const BlockLayout &layout, const QFont &font, const QFont &drawingFont, const QFont &emojiFont, QObject *parent);

    enum internalRoles {
        CharacterRole = Qt::UserRole,
        HeaderRole, // true for group header cells
    };
    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        if (parent.isValid()) {
            return 0;
        }
        return m_rows;
    }
    int columnCount(const QModelIndex & = QModelIndex()) const override
    {
        return m_columns;
    }

    void setFont(const QFont &font, const QFont &drawingFont, const QFont &emojiFont);

    // NerdCharSelect: whether the font used for c has a glyph for it.
    // QFontMetrics::inFontUcs4() also counts fallback fonts.
    bool fontHasGlyph(uint c) const;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    Qt::DropActions supportedDropActions() const override
    {
        return Qt::CopyAction;
    }
    QStringList mimeTypes() const override
    {
        return {QStringLiteral("text/plain")};
    }
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) override;

    void setColumnCount(int columns);

    QList<uint> chars() const
    {
        return m_layout.chars;
    }
    bool showsEmoji() const
    {
        return m_layout.emoji;
    }
    // Rows holding a group header, which spans all columns
    QList<int> headerRows() const
    {
        return m_headerRows;
    }
    QModelIndex indexOfChar(uint c) const;
    // NerdCharSelect: the position in the layout's chars of a cell; -1 for headers and empty cells
    int positionAt(const QModelIndex &index) const;

private:
    void updateCells();
    bool usesEmojiFont(uint c) const;
    // NerdCharSelect: names at c in the selected font's Nerd Fonts version, if they
    // differ from the current ones; empty otherwise
    QStringList outdatedNames(uint c) const;

    BlockLayout m_layout;
    QFont m_font;
    QFont m_drawingFont; // NerdCharSelect
    QRawFont m_rawFont;
    QFont m_emojiFont;
    int m_columns = 1;
    int m_rows = 0;
    // NerdCharSelect: what each cell (row * columns + column) shows: an index into
    // m_layout.chars, -1 for nothing, or -2 - g for the header of group g
    QList<int> m_cells;
    QList<int> m_cellOfChar;
    QList<int> m_headerRows;
    mutable QHash<uint, bool> m_emojiSupported;
    int m_fontRelease = -1; // NerdCharSelect: Nerd Fonts release the font was made with, if older than the data
    mutable QHash<uint, QStringList> m_outdated;

Q_SIGNALS:
    void showCharRequested(uint c);
};
} // namespace NerdCharSelect
#endif // KCHARSELECT_P_H
