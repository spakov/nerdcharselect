/*
    This file is part of the KDE libraries
    SPDX-FileCopyrightText: 1999 Reginald Stadlbauer <reggie@kde.org>
    SPDX-FileCopyrightText: 2017 Harald Sitter <sitter@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "kcharselect.h"
#include "emojidata_p.h"
#include "favorites_p.h"
#include "fontcatalog_p.h"
#include "kcharselect_p.h"
#include "nerdfontsdata_p.h"

#include "loggingcategory.h"

#include <QAction>
#include <QActionEvent>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGlyphRun>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPersistentModelIndex>
#include <QStackedWidget>
#include <QTabBar>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTreeView>
#include <QRegularExpression>
#include <QSplitter>
#include <QTextBrowser>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>

// NerdCharSelect: namespaced to avoid clashing with the KF6::WidgetsAddons copy
namespace NerdCharSelect
{

Q_GLOBAL_STATIC(KCharSelectData, s_data)

// NerdCharSelect: the color emoji font the user picked, or empty for the system's
static QString &emojiFontOverride()
{
    static QString family;
    return family;
}

// NerdCharSelect: the system's color emoji font: fontconfig's "emoji" alias, or
// else the first installed common one; empty if there is none
static QString systemEmojiFontFamily()
{
    static const QString family = [] {
        const QString system = FontCatalog::systemEmojiFamily();
        return system.isEmpty() ? EmojiData::preferredFontFamily(QFontDatabase::families()) : system;
    }();
    return family;
}

// NerdCharSelect: the color emoji font in use, or an empty string
static QString emojiFontFamily()
{
    const QString &chosen = emojiFontOverride();
    if (!chosen.isEmpty() && QFontDatabase::families().contains(chosen)) {
        return chosen;
    }
    return systemEmojiFontFamily();
}

// NerdCharSelect: whether font draws text as one glyph of its own. A color emoji
// font without a newer emoji sequence draws its parts side by side.
static bool drawsAsOneGlyph(const QString &text, const QFont &font)
{
    const QString family = QRawFont::fromFont(font).familyName();
    QTextLayout layout(text, font);
    layout.beginLayout();
    layout.createLine();
    layout.endLayout();
    int glyphs = 0;
    const QList<QGlyphRun> runs = layout.glyphRuns();
    for (const QGlyphRun &run : runs) {
        if (run.rawFont().familyName() != family) {
            return false;
        }
        const QList<quint32> indexes = run.glyphIndexes();
        for (quint32 glyph : indexes) {
            if (glyph == 0) { // .notdef
                return false;
            }
        }
        glyphs += indexes.size();
    }
    return glyphs == 1;
}

// The Nerd Fonts version a patched font was made with, or an empty string
static QString fontNerdFontsVersion(const QFont &font)
{
    static QHash<QString, QString> cache;
    const QString key = font.family() + QLatin1Char('/') + font.styleName();
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return it.value();
    }
    const QRawFont raw = QRawFont::fromFont(font);
    const QString version = raw.isValid() ? NerdFontsData::versionFromNameTable(raw.fontTable("name")) : QString();
    cache.insert(key, version);
    return version;
}

// NerdCharSelect: the release a font was made with, if it's older than the data; -1 otherwise
static int outdatedFontRelease(const QFont &font)
{
    const QString version = fontNerdFontsVersion(font);
    if (version.isEmpty()) {
        return -1;
    }
    const int release = NerdFontsData::releaseAtOrBefore(version);
    return release < NerdFontsData::releaseCount() - 1 ? release : -1;
}

// NerdCharSelect: when c was added, for tooltips: "Added in Unicode 6.0 (Emoji 1.0)",
// "Added in Emoji 13.1", "Added in Nerd Fonts 3.3.0"
static QString addedInText(uint c)
{
    const QString nerdName = NerdFontsData::primaryClassName(c);
    if (!nerdName.isEmpty()) {
        const int release = NerdFontsData::firstRelease(nerdName);
        if (release == 0) {
            return QCoreApplication::translate("KCharSelect", "Added in Nerd Fonts %1 or earlier").arg(NerdFontsData::releaseVersion(release));
        }
        return QCoreApplication::translate("KCharSelect", "Added in Nerd Fonts %1").arg(NerdFontsData::releaseVersion(release));
    }
    const int emoji = EmojiData::indexOf(c);
    if (EmojiData::isSequenceId(c)) {
        return QCoreApplication::translate("KCharSelect", "Added in Emoji %1").arg(EmojiData::versionName(EmojiData::emojiVersion(emoji)));
    }
    const int age = UnicodeVersions::age(c);
    if (age == -1) {
        return QString();
    }
    if (emoji != -1) {
        return QCoreApplication::translate("KCharSelect", "Added in Unicode %1 (Emoji %2)")
            .arg(UnicodeVersions::name(age), EmojiData::versionName(EmojiData::emojiVersion(emoji)));
    }
    return QCoreApplication::translate("KCharSelect", "Added in Unicode %1").arg(UnicodeVersions::name(age));
}

class KCharSelectTablePrivate
{
public:
    KCharSelectTablePrivate(KCharSelectTable *qq)
        : q(qq)
    {
    }

    KCharSelectTable *const q;

    QFont font;
    QFont drawingFont; // NerdCharSelect: font, or its Propo sibling
    QFont emojiFont; // NerdCharSelect
    KCharSelectItemModel *model = nullptr;
    QList<uint> chars;
    uint chr = 0;

    void resizeCells();
    void applySpans(); // NerdCharSelect: group headers span the whole row
    void doubleClicked(const QModelIndex &index);
    void slotSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected);
};

class KCharSelectPrivate
{
    Q_DECLARE_TR_FUNCTIONS(KCharSelect)

public:
    struct HistoryItem {
        uint c;
        bool fromSearch;
        QString searchString;
        QPersistentModelIndex node; // NerdCharSelect: the sidebar node it was shown in
    };

    enum {
        MaxHistoryItems = 100
    };

    KCharSelectPrivate(KCharSelect *qq)
        : q(qq)
    {
    }

    KCharSelect *const q;

    QToolButton *backButton = nullptr;
    QToolButton *forwardButton = nullptr;
    QLineEdit *searchLine = nullptr;
    QFontComboBox *fontCombo = nullptr;
    QSpinBox *fontSizeSpinBox = nullptr;
    // NerdCharSelect: a sidebar (search field above a tree) replaces the section and block combos
    QWidget *sidebar = nullptr;
    QTreeView *sidebarTree = nullptr;
    QStandardItemModel *sidebarModel = nullptr;
    QSortFilterProxyModel *sidebarFilter = nullptr;
    QStandardItem *searchItem = nullptr; // "Characters matching …", while there is search text
    QAction *favoriteAction = nullptr; // NerdCharSelect: toggles the current character
    // NerdCharSelect: the Favorites tab: folders, with their entries as hidden children
    QTreeView *favoritesTree = nullptr;
    QStandardItemModel *favoritesModel = nullptr;
    QSortFilterProxyModel *favoritesFilter = nullptr;
    QStandardItem *favoritesRoot = nullptr; // "Favorites"
    QStandardItem *favoritesChanged = nullptr; // "Changed since you starred them"
    QPersistentModelIndex favoritesNode; // source index of the favorites node shown in the table
    QList<QPersistentModelIndex> favoritesCells; // the entry behind each character shown, in order
    bool syncingFavorites = false;
    QHash<int, QStandardItem *> blockItems;
    QPersistentModelIndex currentNode; // source index of the node shown in the table
    bool syncingSidebar = false; // ignore the tree's selection changes we cause ourselves
    QAction *showSidebarAction = nullptr;
    // NerdCharSelect: the sidebar's Characters and Fonts tabs, each with its own search text
    QTabBar *sidebarTabs = nullptr;
    QStackedWidget *sidebarStack = nullptr;
    QString tabSearchText[3];
    QTreeView *fontTree = nullptr;
    QStandardItemModel *fontModel = nullptr;
    QSortFilterProxyModel *fontFilter = nullptr;
    QLabel *fontCountLabel = nullptr;
    QTextBrowser *fontInfo = nullptr; // about the font picked in the Fonts tab
    QHash<QString, QStandardItem *> fontItems; // by family name
    QAction *filterColor = nullptr;
    QAction *filterMono = nullptr;
    QAction *filterVariable = nullptr;
    QAction *filterNerdFonts = nullptr;
    QAction *filterHasGlyph = nullptr;
    QString selectedStyle; // the style picked in the Fonts tab, kept with the font combo's family
    bool syncingFonts = false;
    bool previewing = false;
    KCharSelectTable *charTable = nullptr;
    QTextBrowser *detailBrowser = nullptr;

    bool searchMode = false; // a search is active
    bool historyEnabled = false;
    bool allPlanesEnabled = false;
    int inHistory = 0; // index of current char in history
    QList<HistoryItem> history;
    QObject *actionParent = nullptr;

    QString createLinks(QString s);
    void historyAdd(uint c, bool fromSearch, const QString &searchString);
    void showFromHistory(int index);
    void updateBackForwardButtons();
    void activateSearchLine();
    void back();
    void forward();
    void fontSelected();
    void charSelected(uint c);
    void updateCurrentChar(uint c);
    void slotUpdateUnicode(uint c);
    void searchEditChanged();
    void search();
    void linkClicked(QUrl url);
    // NerdCharSelect: the sidebar
    void buildSidebar();
    void nodeActivated(const QModelIndex &proxyIndex);
    void showNode(QStandardItem *item);
    // NerdCharSelect: the Favorites tab
    QWidget *createFavoritesPage(QWidget *parent);
    void loadFavorites(const Favorites::Folder &root);
    QStandardItem *addFolderItem(QStandardItem *parent, const QString &name, int row = -1);
    QStandardItem *addEntryItem(QStandardItem *folder, const Favorites::Entry &entry);
    Favorites::Folder folderOf(QStandardItem *folder) const;
    QList<QStandardItem *> entryItems(QStandardItem *folder, bool recursive) const;
    QList<QStandardItem *> folderItems(QStandardItem *folder) const; // direct subfolders
    QList<QStandardItem *> entriesFor(uint c) const; // every entry of c, in any folder
    QStandardItem *targetFolder() const; // where starring adds: the folder shown, or the root
    QString folderPath(QStandardItem *folder, QStandardItem *from = nullptr) const;
    void addFavorite(uint c, QStandardItem *folder);
    void acceptFavoriteChange(QStandardItem *entry);
    void favoritesUpdated(); // save, recount, and refresh what shows the favorites
    void favoriteNodeActivated(const QModelIndex &proxyIndex);
    void showFavoritesNode(QStandardItem *item);
    void favoritesContextMenu(const QPoint &pos);
    void favoritesDrop(const QModelIndex &proxyTarget, const QMimeData *mime, QStandardItem *draggedFolder);
    void tableContextMenu(const QPoint &pos);
    void selectNode(QStandardItem *item); // make it current in the tree, which shows it
    void syncTreeToCurrentNode(); // select currentNode in the tree without showing it again
    void showBlock(int block);
    void runSearch(); // select the search node, or search again if it is selected
    BlockLayout layoutForNode(QStandardItem *item);
    int nodeCount(QStandardItem *item);
    // NerdCharSelect: the Fonts tab
    QWidget *createFontsPage(QWidget *parent);
    void buildFontTree();
    void applyFontFilter();
    void fontNodeActivated(const QModelIndex &proxyIndex);
    void previewFontNode(const QModelIndex &proxyIndex);
    void endFontPreview();
    void selectFont(const QString &family, const QString &style);
    void syncFontTree();
    void fontContextMenu(const QPoint &pos);
    void sidebarTabChanged(int tab);
    void showFontsWithGlyph();
    void showFontInfo(const QString &family, const QString &style);
    void setEmojiFontFamily(const QString &family, bool notify);
};

} // namespace NerdCharSelect

Q_DECLARE_TYPEINFO(NerdCharSelect::KCharSelectPrivate::HistoryItem, Q_RELOCATABLE_TYPE);

namespace NerdCharSelect
{

/******************************************************************/
/* Class: KCharSelectTable                                        */
/******************************************************************/

KCharSelectTable::KCharSelectTable(QWidget *parent, const QFont &_font)
    : QTableView(parent)
    , d(new KCharSelectTablePrivate(this))
{
    d->font = _font;
    d->drawingFont = _font;

    setTabKeyNavigation(false);
    setSelectionBehavior(QAbstractItemView::SelectItems);
    setSelectionMode(QAbstractItemView::SingleSelection);

    QPalette _palette;
    _palette.setColor(backgroundRole(), palette().color(QPalette::Base));
    setPalette(_palette);
    verticalHeader()->setVisible(false);
    verticalHeader()->setSectionResizeMode(QHeaderView::Custom);
    horizontalHeader()->setVisible(false);
    horizontalHeader()->setSectionResizeMode(QHeaderView::Custom);

    setFocusPolicy(Qt::StrongFocus);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(false);
    setDragDropMode(QAbstractItemView::DragDrop);
    setTextElideMode(Qt::ElideNone);

    connect(this, &KCharSelectTable::doubleClicked, this, [this](const QModelIndex &index) {
        d->doubleClicked(index);
    });

    d->resizeCells();
}

KCharSelectTable::~KCharSelectTable() = default;

void KCharSelectTable::setFont(const QFont &_font)
{
    d->font = _font;
    // NerdCharSelect: draw a Nerd Font with its Propo sibling, so wide icons are centered
    d->drawingFont = KCharSelect::drawingFont(_font);
    QTableView::setFont(d->drawingFont);
    // NerdCharSelect: emoji are drawn at the same size with the color emoji font
    d->emojiFont = _font;
    if (!emojiFontFamily().isEmpty()) {
        d->emojiFont.setFamilies({emojiFontFamily()});
        d->emojiFont.setStyleStrategy(QFont::NoFontMerging);
    }
    if (d->model) {
        d->model->setFont(d->font, d->drawingFont, d->emojiFont);
    }
    d->resizeCells();
}

bool KCharSelectTable::showsEmoji() const
{
    return d->model && d->model->showsEmoji();
}

QFont KCharSelectTable::emojiFont() const
{
    return d->emojiFont;
}

uint KCharSelectTable::chr()
{
    return d->chr;
}

QFont KCharSelectTable::font() const
{
    return d->font;
}

QFont KCharSelectTable::drawingFont() const
{
    return d->drawingFont;
}

QList<uint> KCharSelectTable::displayedChars() const
{
    return d->chars;
}

void KCharSelectTable::setChar(uint c)
{
    if (!d->model) {
        return;
    }
    const QModelIndex index = d->model->indexOfChar(c);
    if (index.isValid()) {
        setCurrentIndex(index);
    }
}

void KCharSelectTable::setContents(const QList<uint> &chars)
{
    BlockLayout layout;
    layout.chars = chars;
    setContents(layout);
}

void KCharSelectTable::setContents(const BlockLayout &layout)
{
    d->chars = layout.chars;

    auto oldModel = d->model;
    d->model = new KCharSelectItemModel(layout, d->font, d->drawingFont, d->emojiFont, this);
    setModel(d->model);
    connect(d->model, &QAbstractItemModel::layoutChanged, this, [this]() {
        d->applySpans();
    });
    d->resizeCells();

    // Setting a model changes the selectionModel. Make sure to always reconnect.
    connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, [this](const QItemSelection &selected, const QItemSelection &deselected) {
        d->slotSelectionChanged(selected, deselected);
    });

    connect(d->model, &KCharSelectItemModel::showCharRequested, this, &KCharSelectTable::showCharRequested);

    delete oldModel; // The selection model is thrown away when the model gets destroyed().
}

void KCharSelectTable::scrollTo(const QModelIndex &index, ScrollHint hint)
{
    // this prevents horizontal scrolling when selecting a character in the last column
    if (index.isValid() && index.column() != 0) {
        QTableView::scrollTo(d->model->index(index.row(), 0), hint);
    } else {
        QTableView::scrollTo(index, hint);
    }
}

void KCharSelectTablePrivate::slotSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected)
{
    Q_UNUSED(deselected);
    if (!model || selected.indexes().isEmpty()) {
        return;
    }
    QVariant temp = model->data(selected.indexes().at(0), KCharSelectItemModel::CharacterRole);
    if (temp.userType() != QMetaType::UInt) {
        return;
    }
    uint c = temp.toUInt();
    chr = c;
    Q_EMIT q->focusItemChanged(c);
}

void KCharSelectTable::resizeEvent(QResizeEvent *e)
{
    QTableView::resizeEvent(e);
    if (e->size().width() != e->oldSize().width()) {
        // Resize our cells. But do so asynchronously through the event loop.
        // Otherwise we can end up with an infinite loop as resizing the cells in turn results in
        // a layout change which results in a resize event. More importantly doing this blockingly
        // crashes QAccessible as the resize we potentially cause will discard objects which are
        // still being used in the call chain leading to this event.
        // https://bugs.kde.org/show_bug.cgi?id=374933
        // https://bugreports.qt.io/browse/QTBUG-58153
        // This can be removed once a fixed Qt version is the lowest requirement for Frameworks.
        auto timer = new QTimer(this);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, [&, timer]() {
            d->resizeCells();
            timer->deleteLater();
        });
        timer->start(0);
    }
}

void KCharSelectTablePrivate::resizeCells()
{
    KCharSelectItemModel *model = static_cast<KCharSelectItemModel *>(q->model());
    if (!model) {
        return;
    }

    const int viewportWidth = q->viewport()->size().width();

    QFontMetrics fontMetrics(drawingFont);

    // Determine the max width of the displayed characters
    // fontMetrics.maxWidth() doesn't help because of font fallbacks
    // (testcase: Malayalam characters)
    int maxCharWidth = 0;
    const QList<uint> chars = model->chars();
    const QFontMetrics emojiMetrics(emojiFont);
    for (int i = 0; i < chars.size(); ++i) {
        const uint thisChar = chars.at(i);
        // NerdCharSelect: color emoji are about as wide as they are high, and measuring
        // thousands of sequences is slow
        if (model->showsEmoji() || EmojiData::isSequenceId(thisChar)) {
            maxCharWidth = qMax(maxCharWidth, emojiMetrics.height());
        } else if (s_data()->isPrint(thisChar)) {
            maxCharWidth = qMax(maxCharWidth, fontMetrics.boundingRect(glyphText(thisChar)).width());
        }
    }
    // Avoid too narrow cells
    maxCharWidth = qMax(maxCharWidth, 2 * fontMetrics.xHeight());
    maxCharWidth = qMax(maxCharWidth, fontMetrics.height());
    // Add the necessary padding, trying to match the delegate
    const int textMargin = q->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, q) + 1;
    maxCharWidth += 2 * textMargin;

    const int columns = qMax(1, viewportWidth / maxCharWidth);
    model->setColumnCount(columns);

    const uint oldChar = q->chr();

    const int new_w = viewportWidth / columns;
    const int rows = model->rowCount();
    q->setUpdatesEnabled(false);
    QHeaderView *hHeader = q->horizontalHeader();
    hHeader->setMinimumSectionSize(new_w);
    const int spaceLeft = viewportWidth - new_w * columns;
    for (int i = 0; i <= columns; ++i) {
        if (i < spaceLeft) {
            hHeader->resizeSection(i, new_w + 1);
        } else {
            hHeader->resizeSection(i, new_w);
        }
    }

    QHeaderView *vHeader = q->verticalHeader();
#ifdef Q_OS_WIN
    int new_h = fontMetrics.lineSpacing() + 1;
#else
    int new_h = fontMetrics.xHeight() * 3;
#endif
    const int fontHeight = model->showsEmoji() ? qMax(fontMetrics.height(), emojiMetrics.height()) : fontMetrics.height();
    if (new_h < 5 || new_h < 4 + fontHeight) {
        new_h = qMax(5, 4 + fontHeight);
    }
    // NerdCharSelect: group header rows are sized for their label
    const int headerHeight = QFontMetrics(q->QWidget::font()).height() + 6;
    const QList<int> headerRows = model->headerRows();
    vHeader->setMinimumSectionSize(qMin(new_h, headerHeight));
    for (int i = 0; i < rows; ++i) {
        vHeader->resizeSection(i, headerRows.contains(i) ? headerHeight : new_h);
    }
    applySpans();

    q->setUpdatesEnabled(true);
    q->setChar(oldChar);
}

void KCharSelectTablePrivate::applySpans()
{
    q->clearSpans();
    if (!model || model->columnCount() < 2) {
        return;
    }
    const QList<int> headerRows = model->headerRows();
    for (int row : headerRows) {
        q->setSpan(row, 0, 1, model->columnCount());
    }
}

void KCharSelectTablePrivate::doubleClicked(const QModelIndex &index)
{
    uint c = model->data(index, KCharSelectItemModel::CharacterRole).toUInt();
    if (s_data()->isPrint(c)) {
        Q_EMIT q->activated(c);
    }
}

void KCharSelectTable::keyPressEvent(QKeyEvent *e)
{
    if (d->model) {
        switch (e->key()) {
        case Qt::Key_Space:
            Q_EMIT activated(QChar::Space);
            return;
        case Qt::Key_Enter:
        case Qt::Key_Return: {
            if (!currentIndex().isValid()) {
                return;
            }
            uint c = d->model->data(currentIndex(), KCharSelectItemModel::CharacterRole).toUInt();
            if (s_data()->isPrint(c)) {
                Q_EMIT activated(c);
            }
            return;
        }
        default:
            break;
        }
    }
    QTableView::keyPressEvent(e);
}

/******************************************************************/
/* Class: KCharSelect                                             */
/******************************************************************/

KCharSelect::KCharSelect(QWidget *parent, const Controls controls)
    : QWidget(parent)
    , d(new KCharSelectPrivate(this))
{
    initWidget(controls, nullptr);
}

KCharSelect::KCharSelect(QWidget *parent, QObject *actionParent, const Controls controls)
    : QWidget(parent)
    , d(new KCharSelectPrivate(this))
{
    initWidget(controls, actionParent);
}

void attachToActionParent(QAction *action, QObject *actionParent, const QList<QKeySequence> &shortcuts)
{
    if (!action || !actionParent) {
        return;
    }

    action->setParent(actionParent);

    if (actionParent->inherits("KActionCollection")) {
        QMetaObject::invokeMethod(actionParent, "addAction", Q_ARG(QString, action->objectName()), Q_ARG(QAction *, action));
        QMetaObject::invokeMethod(actionParent, "setDefaultShortcuts", Q_ARG(QAction *, action), Q_ARG(QList<QKeySequence>, shortcuts));
    } else {
        action->setShortcuts(shortcuts);
    }
}

// NerdCharSelect: sidebar node data
namespace
{
enum SidebarRole {
    NodeKindRole = Qt::UserRole + 1,
    NodeArgRole,
};

// NerdCharSelect: sidebar tabs, in order
enum SidebarTab {
    CharactersTab,
    FavoritesTab,
    FontsTab,
};

// NerdCharSelect: the Favorites tab's model holds folders, and each folder's
// favorites as hidden child items
enum FavoriteRole {
    FavKindRole = Qt::UserRole + 1,
    FavTextRole, // entries: as saved
    FavNerdNameRole, // entries: as saved
    FavIdRole, // entries: what is shown
    FavStatusRole, // entries: Favorites::Entry::Status
    FavNoteRole, // entries: what changed
};

enum class FavKind {
    Root = 1, // "Favorites"
    Folder,
    Entry,
    Changed, // "Changed since you starred them"
};

FavKind favKind(const QStandardItem *item)
{
    return item ? FavKind(item->data(FavKindRole).toInt()) : FavKind::Entry;
}

QString folderMimeType()
{
    return QStringLiteral("application/x-nerdcharselect-favorites-folder");
}

// Folders only; while filtering, folders whose name or favorites match, and their parents
class FavoritesFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    QString text;
    bool showChanged = false;

    void refresh()
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateFilter();
#endif
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QModelIndex index = sourceModel()->index(row, 0, parent);
        switch (FavKind(index.data(FavKindRole).toInt())) {
        case FavKind::Entry:
            return false;
        case FavKind::Changed:
            return showChanged;
        case FavKind::Root:
            return true;
        case FavKind::Folder:
            break;
        }
        if (text.isEmpty() || index.data(Qt::DisplayRole).toString().contains(text, Qt::CaseInsensitive)) {
            return true;
        }
        for (int r = 0; r < sourceModel()->rowCount(index); ++r) {
            const QModelIndex child = sourceModel()->index(r, 0, index);
            if (FavKind(child.data(FavKindRole).toInt()) != FavKind::Entry) {
                continue;
            }
            const uint c = child.data(FavIdRole).toUInt();
            if (child.data(FavTextRole).toString() == text || child.data(FavNerdNameRole).toString().contains(text, Qt::CaseInsensitive)
                || s_data()->name(c).contains(text, Qt::CaseInsensitive)) {
                return true;
            }
        }
        return false;
    }
};

// Drag folders to rearrange them; drop characters from the table onto a folder to file them
class FavoritesTree : public QTreeView
{
public:
    using QTreeView::QTreeView;

    std::function<QStandardItem *(const QModelIndex &)> itemAt; // view index -> model item
    std::function<void(const QModelIndex &, const QMimeData *, QStandardItem *)> dropped;

protected:
    void startDrag(Qt::DropActions) override
    {
        QStandardItem *item = itemAt(currentIndex());
        if (favKind(item) != FavKind::Folder) {
            return;
        }
        m_dragged = item;
        auto *mime = new QMimeData();
        mime->setData(folderMimeType(), QByteArray());
        auto *drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->exec(Qt::MoveAction);
        m_dragged = nullptr;
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasFormat(folderMimeType()) || event->mimeData()->hasText()) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (accepts(event->mimeData(), event->position().toPoint())) {
            event->setDropAction(m_dragged ? Qt::MoveAction : Qt::CopyAction);
            event->accept();
        } else {
            event->ignore();
        }
    }

    void dropEvent(QDropEvent *event) override
    {
        const QPoint pos = event->position().toPoint();
        if (!accepts(event->mimeData(), pos)) {
            event->ignore();
            return;
        }
        dropped(indexAt(pos), event->mimeData(), m_dragged);
        event->setDropAction(m_dragged ? Qt::MoveAction : Qt::CopyAction);
        event->accept();
    }

private:
    bool accepts(const QMimeData *mime, const QPoint &pos) const
    {
        QStandardItem *target = itemAt(indexAt(pos));
        if (!target || (favKind(target) != FavKind::Folder && favKind(target) != FavKind::Root)) {
            return false;
        }
        if (mime->hasFormat(folderMimeType())) {
            // Not into itself or one of its own folders
            for (QStandardItem *ancestor = target; m_dragged && ancestor; ancestor = ancestor->parent()) {
                if (ancestor == m_dragged) {
                    return false;
                }
            }
            return m_dragged != nullptr;
        }
        return mime->hasText() && Favorites::idForText(mime->text()) != 0;
    }

    QStandardItem *m_dragged = nullptr;
};

enum class NodeKind {
    Search, // "Characters matching …"
    AllUnicode, // every Unicode block, with block headers
    Section, // the blocks of a section, with block headers
    Block,
    FirstChild, // shows its first child (Versions)
};

// Always keeps the search node; otherwise filters by name, keeping the parents of
// matches and the children of matching parents
class SidebarFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QModelIndex index = sourceModel()->index(row, 0, parent);
        if (index.data(NodeKindRole).toInt() == int(NodeKind::Search)) {
            return true;
        }
        return QSortFilterProxyModel::filterAcceptsRow(row, parent);
    }
};

// The second column (counts, font badges) is computed when a row is first shown:
// some version blocks take a moment
class SidebarModel : public QStandardItemModel
{
public:
    using QStandardItemModel::QStandardItemModel;
    std::function<QString(QStandardItem *)> secondColumn;

    void clearCounts()
    {
        m_counts.clear();
    }

    // Recompute one row's second column, such as the favorites count
    void refreshCount(QStandardItem *item)
    {
        m_counts.remove(item);
        const QModelIndex count = item->index().siblingAtColumn(1);
        Q_EMIT dataChanged(count, count);
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (index.column() == 1 && (role == Qt::DisplayRole || role == Qt::ForegroundRole || role == Qt::TextAlignmentRole)) {
            QStandardItem *nameItem = itemFromIndex(index.siblingAtColumn(0));
            if (role == Qt::ForegroundRole) {
                return QVariant(qApp->palette().color(QPalette::PlaceholderText));
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(Qt::AlignTrailing | Qt::AlignVCenter);
            }
            auto it = m_counts.constFind(nameItem);
            if (it == m_counts.constEnd()) {
                it = m_counts.insert(nameItem, secondColumn ? secondColumn(nameItem) : QString());
            }
            return it.value().isEmpty() ? QVariant() : QVariant(it.value());
        }
        return QStandardItemModel::data(index, role);
    }

private:
    mutable QHash<QStandardItem *, QString> m_counts;
};
} // namespace

void KCharSelect::initWidget(const Controls controls, QObject *actionParent)
{
    d->actionParent = actionParent;

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // NerdCharSelect: the sidebar holds the search field and the tree of sections and blocks
    d->sidebar = new QWidget(this);
    d->sidebar->setObjectName(QStringLiteral("sidebar"));
    QVBoxLayout *sidebarLayout = new QVBoxLayout(d->sidebar);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);

    d->searchLine = new QLineEdit(d->sidebar);
    d->searchLine->setObjectName(QStringLiteral("searchLine"));
    sidebarLayout->addWidget(d->searchLine);

    // NerdCharSelect: Characters and Fonts tabs below the search field
    d->sidebarTabs = new QTabBar(d->sidebar);
    d->sidebarTabs->setObjectName(QStringLiteral("sidebarTabs"));
    d->sidebarTabs->setDocumentMode(true);
    d->sidebarTabs->setExpanding(true);
    d->sidebarTabs->addTab(tr("Characters", "@title:tab"));
    d->sidebarTabs->addTab(tr("Favorites", "@title:tab"));
    d->sidebarTabs->addTab(tr("Fonts", "@title:tab"));
    sidebarLayout->addWidget(d->sidebarTabs);
    d->sidebarStack = new QStackedWidget(d->sidebar);
    sidebarLayout->addWidget(d->sidebarStack, 1);
    d->searchLine->setPlaceholderText(tr("Search…", "@info:placeholder"));
    d->searchLine->setClearButtonEnabled(true);
    d->searchLine->setToolTip(tr("Filter the list, or search for characters by name, code point or the character itself", "@info:tooltip"));

    QAction *findAction = new QAction(this);
    connect(findAction, &QAction::triggered, this, [this]() {
        d->activateSearchLine();
    });
    findAction->setObjectName(QStringLiteral("edit_find"));
    findAction->setText(tr("&Find…", "@action"));
    findAction->setIcon(QIcon::fromTheme(QStringLiteral("edit-find")));
    attachToActionParent(findAction, actionParent, QKeySequence::keyBindings(QKeySequence::Find));

    connect(d->searchLine, &QLineEdit::textChanged, this, [this]() {
        d->searchEditChanged();
    });
    connect(d->searchLine, &QLineEdit::returnPressed, this, [this]() {
        d->runSearch();
    });

    d->sidebarModel = new SidebarModel(this);
    d->sidebarFilter = new SidebarFilter(this);
    d->sidebarFilter->setSourceModel(d->sidebarModel);
    d->sidebarFilter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    d->sidebarFilter->setRecursiveFilteringEnabled(true);
    d->sidebarFilter->setAutoAcceptChildRows(true);
    d->sidebarFilter->setFilterKeyColumn(0);

    d->sidebarTree = new QTreeView(d->sidebar);
    d->sidebarTree->setObjectName(QStringLiteral("sidebarTree"));
    d->sidebarTree->setModel(d->sidebarFilter);
    d->sidebarTree->setHeaderHidden(true);
    d->sidebarTree->setUniformRowHeights(true);
    d->sidebarTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->sidebarTree->setSelectionMode(QAbstractItemView::SingleSelection);
    d->sidebarTree->header()->setStretchLastSection(false);
    d->sidebarStack->addWidget(d->sidebarTree);
    d->sidebarStack->addWidget(d->createFavoritesPage(d->sidebarStack));
    d->sidebarStack->addWidget(d->createFontsPage(d->sidebarStack));
    connect(d->sidebarTabs, &QTabBar::currentChanged, this, [this](int tab) {
        d->sidebarTabChanged(tab);
    });
    connect(d->sidebarTree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &current) {
        d->nodeActivated(current);
    });

    // NerdCharSelect: hide or show the sidebar, like Dolphin's panels
    d->showSidebarAction = new QAction(this);
    d->showSidebarAction->setObjectName(QStringLiteral("show_sidebar"));
    d->showSidebarAction->setText(tr("Show &Sidebar", "@action:inmenu"));
    d->showSidebarAction->setIcon(QIcon::fromTheme(QStringLiteral("sidebar-show-symbolic")));
    d->showSidebarAction->setCheckable(true);
    d->showSidebarAction->setChecked(true);
    connect(d->showSidebarAction, &QAction::toggled, d->sidebar, &QWidget::setVisible);
    attachToActionParent(d->showSidebarAction, actionParent, {QKeySequence(Qt::Key_F9)});

    // NerdCharSelect: star the current character
    d->favoriteAction = new QAction(this);
    d->favoriteAction->setObjectName(QStringLiteral("toggle_favorite"));
    d->favoriteAction->setText(tr("&Favorite", "@action:inmenu"));
    d->favoriteAction->setToolTip(tr("Add the character to Favorites, or remove it", "@info:tooltip"));
    d->favoriteAction->setIcon(QIcon::fromTheme(QStringLiteral("starred-symbolic")));
    d->favoriteAction->setCheckable(true);
    connect(d->favoriteAction, &QAction::triggered, this, [this](bool checked) {
        setFavorite(d->charTable->chr(), checked);
    });
    attachToActionParent(d->favoriteAction, actionParent, {QKeySequence(Qt::CTRL | Qt::Key_D)});

    QHBoxLayout *comboLayout = new QHBoxLayout();

    d->backButton = new QToolButton(this);
    comboLayout->addWidget(d->backButton);
    d->backButton->setEnabled(false);
    d->backButton->setText(tr("Previous in History", "@action:button Goes to previous character"));
    d->backButton->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
    d->backButton->setToolTip(tr("Go to previous character in history", "@info:tooltip"));

    d->forwardButton = new QToolButton(this);
    comboLayout->addWidget(d->forwardButton);
    d->forwardButton->setEnabled(false);
    d->forwardButton->setText(tr("Next in History", "@action:button Goes to next character"));
    d->forwardButton->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
    d->forwardButton->setToolTip(tr("Go to next character in history", "info:tooltip"));

    QAction *backAction = new QAction(this);
    connect(backAction, &QAction::triggered, d->backButton, &QAbstractButton::animateClick);
    backAction->setObjectName(QStringLiteral("go_back"));
    backAction->setText(tr("&Back", "@action go back"));
    backAction->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
    attachToActionParent(backAction, actionParent, QKeySequence::keyBindings(QKeySequence::Back));

    QAction *forwardAction = new QAction(this);
    connect(forwardAction, &QAction::triggered, d->forwardButton, &QAbstractButton::animateClick);
    forwardAction->setObjectName(QStringLiteral("go_forward"));
    forwardAction->setText(tr("&Forward", "@action go forward"));
    forwardAction->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
    attachToActionParent(forwardAction, actionParent, QKeySequence::keyBindings(QKeySequence::Forward));

    if (QApplication::isRightToLeft()) { // swap the back/forward icons
        QIcon tmp = backAction->icon();
        backAction->setIcon(forwardAction->icon());
        forwardAction->setIcon(tmp);
    }

    connect(d->backButton, &QToolButton::clicked, this, [this]() {
        d->back();
    });
    connect(d->forwardButton, &QToolButton::clicked, this, [this]() {
        d->forward();
    });

    comboLayout->addStretch(1);

    d->fontCombo = new QFontComboBox(this);
    comboLayout->addWidget(d->fontCombo);
    d->fontCombo->setEditable(true);
    d->fontCombo->resize(d->fontCombo->sizeHint());
    d->fontCombo->setToolTip(tr("Set font", "@info:tooltip"));

    d->fontSizeSpinBox = new QSpinBox(this);
    comboLayout->addWidget(d->fontSizeSpinBox);
    d->fontSizeSpinBox->setValue(QWidget::font().pointSize());
    d->fontSizeSpinBox->setRange(1, 400);
    d->fontSizeSpinBox->setSingleStep(1);
    d->fontSizeSpinBox->setToolTip(tr("Set font size", "@info:tooltip"));

    connect(d->fontCombo, &QFontComboBox::currentFontChanged, this, [this]() {
        // NerdCharSelect: a family picked in the combo starts with its default style
        if (!d->syncingFonts) {
            d->selectedStyle.clear();
        }
        d->fontSelected();
    });
    connect(d->fontSizeSpinBox, &QSpinBox::valueChanged, this, [this]() {
        d->fontSelected();
    });

    if ((HistoryButtons & controls) || (FontCombo & controls) || (FontSize & controls)) {
        mainLayout->addLayout(comboLayout);
    }
    if (!(HistoryButtons & controls)) {
        d->backButton->hide();
        d->forwardButton->hide();
    }
    if (!(FontCombo & controls)) {
        d->fontCombo->hide();
    }
    if (!(FontSize & controls)) {
        d->fontSizeSpinBox->hide();
    }
    if (!(SearchLine & controls)) {
        d->searchLine->hide();
    }
    if (!(BlockCombos & controls)) {
        d->sidebarTree->hide();
        d->sidebarTabs->hide();
        d->sidebarStack->hide();
    }

    QSplitter *splitter = new QSplitter(this);
    splitter->setObjectName(QStringLiteral("splitter"));
    if ((CharacterTable & controls) || (DetailBrowser & controls) || (SearchLine & controls) || (BlockCombos & controls)) {
        mainLayout->addWidget(splitter);
    } else {
        splitter->hide();
    }
    if ((SearchLine & controls) || (BlockCombos & controls)) {
        splitter->addWidget(d->sidebar);
    } else {
        d->sidebar->hide();
        d->showSidebarAction->setChecked(false);
        d->showSidebarAction->setEnabled(false);
    }
    d->charTable = new KCharSelectTable(this, QFont());
    if (CharacterTable & controls) {
        splitter->addWidget(d->charTable);
    } else {
        d->charTable->hide();
    }

    const QSize sz(200, 200);
    d->charTable->resize(sz);
    d->charTable->setMinimumSize(sz);

    d->charTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // NerdCharSelect: right-click a character to star it
    d->charTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(d->charTable, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        d->tableContextMenu(pos);
    });

    setCurrentFont(QFont());

    connect(d->charTable, &KCharSelectTable::focusItemChanged, this, [this](uint c) {
        d->updateCurrentChar(c);
    });
    connect(d->charTable, &KCharSelectTable::activated, this, [this](uint c) {
        d->charSelected(c);
    });
    connect(d->charTable, &KCharSelectTable::showCharRequested, this, &KCharSelect::setCurrentCodePoint);

    d->detailBrowser = new QTextBrowser(this);
    if (DetailBrowser & controls) {
        splitter->addWidget(d->detailBrowser);
    } else {
        d->detailBrowser->hide();
    }
    d->detailBrowser->setOpenLinks(false);
    connect(d->detailBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        d->linkClicked(url);
    });

    // The table gets the extra room
    splitter->setStretchFactor(splitter->indexOf(d->charTable), 1);
    splitter->setCollapsible(splitter->indexOf(d->charTable), false);
    d->sidebar->setMinimumWidth(QFontMetrics(QWidget::font()).averageCharWidth() * 20);

    setFocusPolicy(Qt::StrongFocus);
    if (SearchLine & controls) {
        setFocusProxy(d->searchLine);
    } else {
        setFocusProxy(d->charTable);
    }

    d->buildSidebar();
    d->buildFontTree();
    d->showBlock(0); // Basic Latin
    setCurrentCodePoint(QChar::Null);

    d->historyEnabled = true;
}

KCharSelect::~KCharSelect() = default;

QSize KCharSelect::sizeHint() const
{
    return QWidget::sizeHint();
}

void KCharSelect::setCurrentFont(const QFont &_font)
{
    d->syncingFonts = true;
    d->selectedStyle = _font.styleName(); // NerdCharSelect: keep a style picked in the Fonts tab
    d->fontCombo->setCurrentFont(_font);
    d->fontSizeSpinBox->setValue(_font.pointSize());
    d->syncingFonts = false;
    d->fontSelected();
}

QString KCharSelect::emojiFontFamily() const
{
    return NerdCharSelect::emojiFontFamily();
}

void KCharSelect::setEmojiFontFamily(const QString &family)
{
    d->setEmojiFontFamily(family, false);
}

void KCharSelect::setAllPlanesEnabled(bool all)
{
    if (d->allPlanesEnabled == all) {
        return;
    }
    d->allPlanesEnabled = all;
    // NerdCharSelect: the sidebar leaves out blocks outside the BMP unless all planes are enabled
    const uint c = d->charTable->chr();
    const bool oldHistoryEnabled = d->historyEnabled;
    d->historyEnabled = false;
    d->buildSidebar();
    setCurrentCodePoint(c);
    d->historyEnabled = oldHistoryEnabled;
}

bool KCharSelect::allPlanesEnabled() const
{
    return d->allPlanesEnabled;
}

QChar KCharSelect::currentChar() const
{
    if (d->allPlanesEnabled) {
        qFatal("You must use KCharSelect::currentCodePoint instead of KCharSelect::currentChar");
    }
    return QChar(d->charTable->chr());
}

uint KCharSelect::currentCodePoint() const
{
    return d->charTable->chr();
}

QFont KCharSelect::drawingFont(const QFont &font)
{
    const QString family = NerdFontsData::drawingFamily(font.family(), QFontDatabase::families());
    if (family == font.family()) {
        return font;
    }
    QFont sibling = font;
    sibling.setFamily(family);
    // A sibling from another release may have different glyphs at the same code points
    if (fontNerdFontsVersion(sibling) != fontNerdFontsVersion(font)) {
        return font;
    }
    return sibling;
}

QByteArray KCharSelect::favoritesJson() const
{
    return Favorites::toJson(d->folderOf(d->favoritesRoot));
}

void KCharSelect::setFavoritesJson(const QByteArray &json)
{
    d->loadFavorites(Favorites::fromJson(json));
    const QSignalBlocker blocker(this); // loading isn't a change to save
    d->favoritesUpdated();
}

void KCharSelect::addFavorites(const QStringList &texts)
{
    d->syncingFavorites = true;
    bool added = false;
    for (const QString &text : texts) {
        const uint c = Favorites::idForText(text);
        bool present = c == 0;
        const QList<QStandardItem *> entries = d->entryItems(d->favoritesRoot, false);
        for (QStandardItem *entry : entries) {
            present = present || entry->data(FavIdRole).toUInt() == c;
        }
        if (!present) {
            d->addEntryItem(d->favoritesRoot, Favorites::entryFor(c));
            added = true;
        }
    }
    d->syncingFavorites = false;
    if (added) {
        d->favoritesUpdated();
    }
}

bool KCharSelect::isFavorite(uint codePoint) const
{
    return !d->entriesFor(codePoint).isEmpty();
}

void KCharSelect::setFavorite(uint codePoint, bool favorite)
{
    if (favorite == isFavorite(codePoint)) {
        return;
    }
    if (favorite) {
        d->addFavorite(codePoint, d->targetFolder());
        return;
    }
    d->syncingFavorites = true;
    const QList<QStandardItem *> entries = d->entriesFor(codePoint);
    for (QStandardItem *entry : entries) {
        entry->parent()->removeRow(entry->row());
    }
    d->syncingFavorites = false;
    d->favoritesUpdated();
}

QFont KCharSelect::currentFont() const
{
    return d->charTable->font();
}

QList<QChar> KCharSelect::displayedChars() const
{
    if (d->allPlanesEnabled) {
        qFatal("You must use KCharSelect::displayedCodePoints instead of KCharSelect::displayedChars");
    }
    QList<QChar> result;
    const auto displayedChars = d->charTable->displayedChars();
    result.reserve(displayedChars.size());
    for (uint c : displayedChars) {
        result.append(QChar(c));
    }
    return result;
}

QList<uint> KCharSelect::displayedCodePoints() const
{
    return d->charTable->displayedChars();
}

void KCharSelect::setCurrentChar(const QChar &c)
{
    if (d->allPlanesEnabled) {
        qCritical("You should use KCharSelect::setCurrentCodePoint instead of KCharSelect::setCurrentChar");
    }
    setCurrentCodePoint(c.unicode());
}

void KCharSelect::setCurrentCodePoint(uint c)
{
    if (!d->allPlanesEnabled && QChar::requiresSurrogates(c)) {
        qCritical("You must setAllPlanesEnabled(true) to use non-BMP characters");
        c = QChar::ReplacementCharacter;
    }
    if (c > QChar::LastValidCodePoint && !EmojiData::isSequenceId(c)) { // NerdCharSelect: emoji sequences have IDs above
        qCWarning(NerdCharSelectWidgetLog, "Code point outside Unicode range");
        c = QChar::LastValidCodePoint;
    }
    bool oldHistoryEnabled = d->historyEnabled;
    d->historyEnabled = false;
    // NerdCharSelect: stay in the shown section if it has c; otherwise open c's block,
    // preferring its Nerd Fonts icon set or emoji group
    if (d->searchMode || !d->charTable->displayedChars().contains(c)) {
        d->showBlock(s_data()->preferredBlockIndex(c));
    }
    d->historyEnabled = oldHistoryEnabled;
    d->charTable->setChar(c);
}

void KCharSelectPrivate::historyAdd(uint c, bool fromSearch, const QString &searchString)
{
    // qCDebug(NerdCharSelectWidgetLog) << "about to add char" << c << "fromSearch" << fromSearch << "searchString" << searchString;

    if (!historyEnabled) {
        return;
    }

    if (!history.isEmpty() && c == history.last().c) {
        // avoid duplicates
        return;
    }

    // behave like a web browser, i.e. if user goes back from B to A then clicks C, B is forgotten
    while (!history.isEmpty() && inHistory != history.count() - 1) {
        history.removeLast();
    }

    while (history.size() >= MaxHistoryItems) {
        history.removeFirst();
    }

    HistoryItem item;
    item.c = c;
    item.fromSearch = fromSearch;
    item.searchString = searchString;
    item.node = currentNode;
    history.append(item);

    inHistory = history.count() - 1;
    updateBackForwardButtons();
}

void KCharSelectPrivate::showFromHistory(int index)
{
    Q_ASSERT(index >= 0 && index < history.count());
    Q_ASSERT(index != inHistory);

    inHistory = index;
    updateBackForwardButtons();

    const HistoryItem &item = history[index];
    // qCDebug(NerdCharSelectWidgetLog) << "index" << index << "char" << item.c << "fromSearch" << item.fromSearch
    //    << "searchString" << item.searchString;

    // avoid adding an item from history into history again
    bool oldHistoryEnabled = historyEnabled;
    historyEnabled = false;
    if (item.fromSearch) {
        if (searchLine->text() != item.searchString) {
            searchLine->setText(item.searchString);
            search();
        }
        charTable->setChar(item.c);
    } else {
        searchLine->clear();
        // NerdCharSelect: go back to the sidebar node it was shown in
        if (item.node.isValid()) {
            selectNode(sidebarModel->itemFromIndex(item.node));
        }
        q->setCurrentCodePoint(item.c);
    }
    historyEnabled = oldHistoryEnabled;
}

void KCharSelectPrivate::updateBackForwardButtons()
{
    backButton->setEnabled(inHistory > 0);
    forwardButton->setEnabled(inHistory < history.count() - 1);
}

void KCharSelectPrivate::activateSearchLine()
{
    searchLine->setFocus();
    searchLine->selectAll();
}

void KCharSelectPrivate::back()
{
    Q_ASSERT(inHistory > 0);
    showFromHistory(inHistory - 1);
}

void KCharSelectPrivate::forward()
{
    Q_ASSERT(inHistory + 1 < history.count());
    showFromHistory(inHistory + 1);
}

void KCharSelectPrivate::fontSelected()
{
    if (syncingFonts) {
        return;
    }
    QFont font = fontCombo->currentFont();
    font.setPointSize(fontSizeSpinBox->value());
    // NerdCharSelect: the style picked in the Fonts tab, if the family has it
    if (!selectedStyle.isEmpty() && QFontDatabase::styles(font.family()).contains(selectedStyle)) {
        font.setStyleName(selectedStyle);
    } else {
        selectedStyle.clear();
    }
    previewing = false;
    charTable->setFont(font);
    syncFontTree();
    if (detailBrowser) {
        slotUpdateUnicode(charTable->chr());
    }
    Q_EMIT q->currentFontChanged(font);
}

void KCharSelectPrivate::charSelected(uint c)
{
    if (!allPlanesEnabled) {
        Q_EMIT q->charSelected(QChar(c));
    }
    Q_EMIT q->codePointSelected(c);
}

void KCharSelectPrivate::updateCurrentChar(uint c)
{
    if (!allPlanesEnabled) {
        Q_EMIT q->currentCharChanged(QChar(c));
    }
    Q_EMIT q->currentCodePointChanged(c);
    if (favoriteAction) {
        favoriteAction->setChecked(q->isFavorite(c));
        favoriteAction->setEnabled(s_data()->isPrint(c));
    }
    // NerdCharSelect: keep the Fonts tab's "has the selected character" filter current
    if (filterHasGlyph && filterHasGlyph->isChecked()) {
        applyFontFilter();
    }

    if (searchLine) {
        historyAdd(c, searchMode, searchLine->text());
    }

    slotUpdateUnicode(c);
}

// NerdCharSelect: helpers for the detail browser
namespace
{
QString heading(const QString &title)
{
    return QLatin1String("<p style=\"margin-bottom: 0px;\"><b>") + title.toHtmlEscaped() + QLatin1String("</b></p><ul style=\"margin-top: 0px;\">");
}

QString codeLink(uint c, const QString &label)
{
    return QLatin1String("<a href=\"") + QString::number(c, 16) + QLatin1String("\">") + label + QLatin1String("</a>");
}

QString blockLink(int block, const QString &label)
{
    if (block < 0) {
        return label.toHtmlEscaped();
    }
    return QLatin1String("<a href=\"block:") + QString::number(block) + QLatin1String("\">") + label.toHtmlEscaped() + QLatin1String("</a>");
}

QString code(const QString &className)
{
    return QLatin1String("<code>") + className.toHtmlEscaped() + QLatin1String("</code>");
}

// "3.3.0", or "1.1.0 or earlier" for the oldest release with a glyph list
QString releaseText(int release)
{
    if (release == 0) {
        return QCoreApplication::translate("KCharSelect", "%1 or earlier", "Nerd Fonts version").arg(NerdFontsData::releaseVersion(release));
    }
    return NerdFontsData::releaseVersion(release);
}

QString releaseLink(int release)
{
    return blockLink(s_data()->nerdFontsReleaseBlock(release), releaseText(release));
}

// "in 2.0.0–3.0.0", or "up to 3.2.1" when it was in the oldest release with a glyph list
QString releaseRange(int first, int last)
{
    if (first == 0) {
        return QCoreApplication::translate("KCharSelect", "up to %1", "Nerd Fonts releases").arg(NerdFontsData::releaseVersion(last));
    }
    if (first == last) {
        return QCoreApplication::translate("KCharSelect", "in %1", "Nerd Fonts release").arg(NerdFontsData::releaseVersion(first));
    }
    return QCoreApplication::translate("KCharSelect", "in %1–%2", "Nerd Fonts releases").arg(NerdFontsData::releaseVersion(first), NerdFontsData::releaseVersion(last));
}

} // namespace

void KCharSelectPrivate::slotUpdateUnicode(uint c)
{
    // NerdCharSelect: c may be an emoji sequence ID; the emoji font draws emoji in emoji blocks
    const bool sequence = EmojiData::isSequenceId(c);
    const int emoji = sequence ? EmojiData::indexOf(c) : EmojiData::indexForCodePoint(c);
    const bool drawnAsEmoji = !emojiFontFamily().isEmpty() && (sequence || charTable->showsEmoji());
    const QFont displayFont = drawnAsEmoji ? charTable->emojiFont() : charTable->drawingFont();
    const QList<uint> codePoints = sequence ? EmojiData::codePoints(emoji) : QList<uint>{c};

    QString html = QLatin1String("<p>") + tr("Character:") + QLatin1Char(' ') + s_data()->display(c, displayFont) + QLatin1Char(' ');
    QStringList codes;
    for (uint cp : codePoints) {
        codes.append(s_data()->formatCode(cp));
    }
    html += codes.join(QLatin1Char(' ')) + QLatin1String("<br />");

    // NerdCharSelect: star or unstar it from here too
    if (s_data()->isPrint(c) && favoritesRoot) {
        const QList<QStandardItem *> entries = entriesFor(c);
        if (!entries.isEmpty()) {
            QStringList where;
            QStringList notes;
            for (QStandardItem *entry : entries) {
                where.append(folderPath(entry->parent()));
                if (entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok)) {
                    notes.append(entry->data(FavNoteRole).toString());
                }
            }
            where.removeDuplicates();
            notes.removeDuplicates();
            html += QStringLiteral("★ ") + tr("In %1", "favorite folders").arg(where.join(QStringLiteral(", ")).toHtmlEscaped())
                + QStringLiteral(" · <a href=\"favorite:\">") + tr("Remove") + QLatin1String("</a><br />");
            for (const QString &note : std::as_const(notes)) {
                html += QStringLiteral("<b>⚠ ") + note.toHtmlEscaped() + QStringLiteral("</b> · <a href=\"favorite-accept:\">") + tr("OK")
                    + QLatin1String("</a><br />");
            }
        } else {
            html += QStringLiteral("<a href=\"favorite:\">☆ ") + tr("Add to favorites") + QLatin1String("</a><br />");
        }
    }

    // NerdCharSelect: say when the glyph comes from a fallback font
    if (drawnAsEmoji) {
        if (!drawsAsOneGlyph(glyphText(c), displayFont)) {
            html += QLatin1String("<i>") + tr("Not supported by the emoji font “%1”.").arg(displayFont.family().toHtmlEscaped()) + QLatin1String("</i><br />");
        }
    } else if (s_data()->isPrint(c) && !QRawFont::fromFont(charTable->font()).supportsCharacter(c)) {
        html += QLatin1String("<i>") + tr("Not in the font “%1”; shown with a fallback font if one has it.").arg(charTable->font().family().toHtmlEscaped())
            + QLatin1String("</i><br />");
    }

    QString name = s_data()->name(c);
    if (!name.isEmpty()) {
        // is name ever empty? </p> should always be there...
        html += tr("Name: ") + name.toHtmlEscaped() + QLatin1String("</p>");
    }

    // NerdCharSelect: emoji name, group, version and keywords
    if (emoji != -1) {
        html += heading(tr("Emoji"));
        if (EmojiData::id(emoji) != c) {
            // U+2764 is the text form of ❤️ U+2764 U+FE0F
            html += QLatin1String("<li>") + tr("Emoji form: %1")
                .arg(codeLink(EmojiData::id(emoji), EmojiData::text(emoji).toHtmlEscaped() + QLatin1Char(' ') + EmojiData::name(emoji).toHtmlEscaped()))
                + QLatin1String("</li>");
        } else {
            html += QLatin1String("<li>") + tr("Name: %1").arg(EmojiData::name(emoji).toHtmlEscaped()) + QLatin1String("</li>");
        }
        const int group = EmojiData::group(emoji);
        html += QLatin1String("<li>") + tr("Group: %1 › %2")
            .arg(blockLink(s_data()->emojiGroupBlock(group), EmojiData::groupName(group)),
                 KCharSelectData::subgroupLabel(EmojiData::subgroup(emoji)).toHtmlEscaped())
            + QLatin1String("</li>");
        const int version = EmojiData::emojiVersion(emoji);
        html += QLatin1String("<li>") + tr("Added in: %1").arg(blockLink(s_data()->emojiVersionBlock(version), tr("Emoji %1").arg(EmojiData::versionName(version))))
            + QLatin1String("</li>");
        const QStringList keywords = EmojiData::keywords(emoji);
        if (!keywords.isEmpty()) {
            html += QLatin1String("<li>") + tr("Keywords: %1").arg(keywords.join(QStringLiteral(" · ")).toHtmlEscaped()) + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
        if (sequence) {
            html += heading(tr("Code Points"));
            for (uint cp : codePoints) {
                html += QLatin1String("<li>") + codeLink(cp, s_data()->formatCode(cp) + QLatin1Char(' ') + s_data()->name(cp).toHtmlEscaped())
                    + QLatin1String("</li>");
            }
            html += QLatin1String("</ul>");
        }
    }

    // NerdCharSelect: Nerd Fonts class names and icon sets, and when they got here
    const QList<NerdFontsData::Glyph> nerdGlyphs = NerdFontsData::glyphs(c);
    if (!nerdGlyphs.isEmpty()) {
        html += heading(tr("Nerd Fonts"));
        for (const NerdFontsData::Glyph &glyph : nerdGlyphs) {
            html += QLatin1String("<li>") + code(glyph.className) + QLatin1String(" (") + NerdFontsData::setName(glyph.set).toHtmlEscaped() + QLatin1String(")<br />");
            const QList<NerdFontsData::HistoryEntry> places = NerdFontsData::historyOf(glyph.className);
            if (!places.isEmpty()) {
                html += tr("Added in Nerd Fonts %1").arg(releaseLink(places.first().first));
                // Where the name was before it came here
                for (const NerdFontsData::HistoryEntry &place : places) {
                    if (place.codePoint != c) {
                        html += QLatin1String("<br />")
                            + tr("At %1 %2").arg(codeLink(place.codePoint, s_data()->formatCode(place.codePoint)), releaseRange(place.first, place.last));
                    } else if (place.first != places.first().first) {
                        html += QLatin1String("<br />") + tr("Here since %1").arg(releaseLink(place.first));
                    }
                }
            }
            html += QLatin1String("</li>");
        }
        const QList<NerdFontsData::LegacyGlyph> replaced = NerdFontsData::legacyReplacedBy(c);
        for (const NerdFontsData::LegacyGlyph &legacy : replaced) {
            html += QLatin1String("<li>")
                + tr("Replaces %1, removed in Nerd Fonts 3.0 (was %2)").arg(code(legacy.className), codeLink(legacy.oldCodePoint, s_data()->formatCode(legacy.oldCodePoint)))
                + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    // NerdCharSelect: names that used to be at this code point
    const QList<NerdFontsData::HistoryEntry> history = NerdFontsData::historyAt(c);
    QString earlier;
    for (const NerdFontsData::HistoryEntry &entry : history) {
        if (entry.last == NerdFontsData::releaseCount() - 1) {
            continue; // still here, listed above
        }
        earlier += QLatin1String("<li>") + code(entry.className) + QLatin1String(": ") + tr("here %1").arg(releaseRange(entry.first, entry.last));
        const QList<NerdFontsData::HistoryEntry> places = NerdFontsData::historyOf(entry.className);
        const NerdFontsData::HistoryEntry &latest = places.last();
        if (latest.last == NerdFontsData::releaseCount() - 1) {
            earlier += QLatin1String(", ") + tr("now at %1").arg(codeLink(latest.codePoint, s_data()->formatCode(latest.codePoint)));
        } else {
            earlier += QLatin1String(", ") + tr("removed in %1").arg(releaseLink(latest.last + 1));
            const QList<NerdFontsData::LegacyGlyph> legacy = NerdFontsData::legacyAt(c);
            for (const NerdFontsData::LegacyGlyph &l : legacy) {
                if (l.className == entry.className && l.replacement != 0) {
                    earlier += QLatin1String(", ")
                        + tr("replaced by %1").arg(codeLink(l.replacement, code(NerdFontsData::primaryClassName(l.replacement)) + QLatin1Char(' ') + s_data()->formatCode(l.replacement)));
                }
            }
        }
        earlier += QLatin1String("</li>");
    }
    if (!earlier.isEmpty()) {
        html += heading(tr("Earlier Nerd Fonts Glyphs Here")) + earlier + QLatin1String("</ul>");
    }

    // NerdCharSelect: what this code point is in the selected font's Nerd Fonts version
    if (!history.isEmpty()) {
        const QString fontVersion = fontNerdFontsVersion(charTable->font());
        if (!fontVersion.isEmpty()) {
            html += heading(tr("Selected Font"));
            html += QLatin1String("<li>") + tr("“%1” was made with Nerd Fonts %2").arg(charTable->font().family().toHtmlEscaped(), fontVersion.toHtmlEscaped())
                + QLatin1String("</li>");
            const int release = NerdFontsData::releaseAtOrBefore(fontVersion);
            QStringList current;
            for (const NerdFontsData::Glyph &glyph : nerdGlyphs) {
                current.append(glyph.className);
            }
            current.sort();
            if (release >= 0) {
                const QStringList then = NerdFontsData::classNamesIn(c, release);
                if (then != current) {
                    QStringList names;
                    for (const QString &n : then) {
                        names.append(code(n));
                    }
                    html += QLatin1String("<li><b>")
                        + (then.isEmpty() ? tr("In Nerd Fonts %1, nothing was at this code point").arg(NerdFontsData::releaseVersion(release))
                                          : tr("In Nerd Fonts %1, this code point was %2").arg(NerdFontsData::releaseVersion(release), names.join(QStringLiteral(", "))))
                        + QLatin1String("</b></li>");
                }
            }
            html += QLatin1String("</ul>");
        }
    }

    // NerdCharSelect: installed fonts that have this character, each showing it
    if (FontCatalog::hasFontconfig() && s_data()->isPrint(c)) {
        QStringList families = FontCatalog::familiesWith(glyphText(c)).values();
        if (!families.isEmpty()) {
            std::sort(families.begin(), families.end(), [](const QString &a, const QString &b) {
                return QString::localeAwareCompare(a, b) < 0;
            });
            constexpr int shown = 8;
            html += heading(tr("Fonts with This Character"));
            QString entities;
            for (uint cp : codePoints) {
                entities += QLatin1String("&#") + QString::number(cp) + QLatin1Char(';');
            }
            for (int i = 0; i < qMin(shown, int(families.size())); ++i) {
                const QString family = families.at(i).toHtmlEscaped();
                html += QLatin1String("<li><a href=\"font:") + QString::fromLatin1(QUrl::toPercentEncoding(families.at(i))) + QLatin1String("\"><font face=\"")
                    + family + QLatin1String("\" size=\"+1\">") + entities + QLatin1String("</font>&nbsp; ") + family + QLatin1String("</a></li>");
            }
            if (families.size() > shown) {
                html += QLatin1String("<li><a href=\"fonts-with-character:\">") + tr("All %1 fonts…").arg(families.size()) + QLatin1String("</a></li>");
            }
            html += QLatin1String("</ul>");
        }
    }

    const QStringList aliases = s_data()->aliases(c);
    const QStringList notes = s_data()->notes(c);
    const QList<uint> seeAlso = s_data()->seeAlso(c);
    const QStringList equivalents = s_data()->equivalents(c);
    const QStringList approxEquivalents = s_data()->approximateEquivalents(c);
    const QList<uint> decomposition = s_data()->decomposition(c);
    if (!(aliases.isEmpty() && notes.isEmpty() && seeAlso.isEmpty() && equivalents.isEmpty() && approxEquivalents.isEmpty() && decomposition.isEmpty())) {
        html += QLatin1String("<p><b>") + tr("Annotations and Cross References") + QLatin1String("</b></p>");
    }

    if (!aliases.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("Alias names:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (const QString &alias : aliases) {
            html += QLatin1String("<li>") + alias.toHtmlEscaped() + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    if (!notes.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("Notes:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (const QString &note : notes) {
            html += QLatin1String("<li>") + createLinks(note.toHtmlEscaped()) + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    if (!seeAlso.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("See also:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (uint c2 : seeAlso) {
            if (!allPlanesEnabled && QChar::requiresSurrogates(c2)) {
                continue;
            }
            html += QLatin1String("<li><a href=\"") + QString::number(c2, 16) + QLatin1String("\">");
            if (s_data()->isPrint(c2)) {
                html += QLatin1String("&#8206;&#") + QString::number(c2) + QLatin1String("; ");
            }
            html += s_data()->formatCode(c2) + QLatin1Char(' ') + s_data()->name(c2).toHtmlEscaped() + QLatin1String("</a></li>");
        }
        html += QLatin1String("</ul>");
    }

    if (!equivalents.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("Equivalents:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (const QString &equivalent : equivalents) {
            html += QLatin1String("<li>") + createLinks(equivalent.toHtmlEscaped()) + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    if (!approxEquivalents.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("Approximate equivalents:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (const QString &approxEquivalent : approxEquivalents) {
            html += QLatin1String("<li>") + createLinks(approxEquivalent.toHtmlEscaped()) + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    if (!decomposition.isEmpty()) {
        html += QLatin1String("<p style=\"margin-bottom: 0px;\">") + tr("Decomposition:") + QLatin1String("</p><ul style=\"margin-top: 0px;\">");
        for (uint c2 : decomposition) {
            if (!allPlanesEnabled && QChar::requiresSurrogates(c2)) {
                continue;
            }
            html += QLatin1String("<li>") + createLinks(s_data()->formatCode(c2, 4, QString())) + QLatin1String("</li>");
        }
        html += QLatin1String("</ul>");
    }

    QStringList unihan = s_data()->unihanInfo(c);
    if (unihan.count() == 7) {
        html += QLatin1String("<p><b>") + tr("CJK Ideograph Information") + QLatin1String("</b></p><p>");
        bool newline = true;
        if (!unihan[0].isEmpty()) {
            html += tr("Definition in English: ") + unihan[0];
            newline = false;
        }
        if (!unihan[2].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Mandarin Pronunciation: ") + unihan[2];
            newline = false;
        }
        if (!unihan[1].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Cantonese Pronunciation: ") + unihan[1];
            newline = false;
        }
        if (!unihan[6].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Japanese On Pronunciation: ") + unihan[6];
            newline = false;
        }
        if (!unihan[5].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Japanese Kun Pronunciation: ") + unihan[5];
            newline = false;
        }
        if (!unihan[3].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Tang Pronunciation: ") + unihan[3];
            newline = false;
        }
        if (!unihan[4].isEmpty()) {
            if (!newline) {
                html += QLatin1String("<br>");
            }
            html += tr("Korean Pronunciation: ") + unihan[4];
            newline = false;
        }
        html += QLatin1String("</p>");
    }

    if (!sequence) {
        html += QLatin1String("<p><b>") + tr("General Character Properties") + QLatin1String("</b><br>");
        html += tr("Block: ") + s_data()->block(c) + QLatin1String("<br>");
        html += tr("Unicode category: ") + s_data()->categoryText(s_data()->category(c));
        // NerdCharSelect: the Unicode version
        const int age = UnicodeVersions::age(c);
        if (age != -1) {
            html += QLatin1String("<br>") + tr("Added in: %1").arg(blockLink(s_data()->isCovered(c) ? s_data()->unicodeVersionBlock(age) : -1,
                                                                             tr("Unicode %1").arg(UnicodeVersions::name(age))));
        } else {
            html += QLatin1String("<br>") + tr("Not assigned in Unicode %1").arg(UnicodeVersions::version());
        }
        html += QLatin1String("</p>");
    }

    // NerdCharSelect: an emoji sequence is several code points
    const QString text = glyphText(c);
    const QByteArray utf8 = text.toUtf8();

    html += QLatin1String("<p><b>") + tr("Various Useful Representations") + QLatin1String("</b><br>");
    html += tr("UTF-8:");
    for (unsigned char c : utf8) {
        html += QLatin1Char(' ') + s_data()->formatCode(c, 2, QStringLiteral("0x"));
    }
    html += QLatin1String("<br>") + tr("UTF-16: ");
    QStringList units;
    for (QChar unit : text) {
        units.append(s_data()->formatCode(unit.unicode(), 4, QStringLiteral("0x")));
    }
    html += units.join(QLatin1Char(' '));
    html += QLatin1String("<br>") + tr("C octal escaped UTF-8: ");
    for (unsigned char c : utf8) {
        html += s_data()->formatCode(c, 3, QStringLiteral("\\"), 8);
    }
    html += QLatin1String("<br>") + tr("XML decimal entity:");
    for (uint cp : codePoints) {
        html += QLatin1String(" &amp;#") + QString::number(cp) + QLatin1Char(';');
    }
    html += QLatin1String("</p>");

    detailBrowser->setHtml(html);
}

QString KCharSelectPrivate::createLinks(QString s)
{
    static const QRegularExpression rx(QStringLiteral("\\b([\\dABCDEF]{4,5})\\b"), QRegularExpression::UseUnicodePropertiesOption);
    QRegularExpressionMatchIterator iter = rx.globalMatch(s);
    QRegularExpressionMatch match;
    QSet<QString> chars;
    while (iter.hasNext()) {
        match = iter.next();
        chars.insert(match.captured(1));
    }

    for (const QString &c : std::as_const(chars)) {
        int unicode = c.toInt(nullptr, 16);
        if (!allPlanesEnabled && QChar::requiresSurrogates(unicode)) {
            continue;
        }
        QString link = QLatin1String("<a href=\"") + c + QLatin1String("\">");
        if (s_data()->isPrint(unicode)) {
            link += QLatin1String("&#8206;&#") + QString::number(unicode) + QLatin1String(";&nbsp;");
        }
        link += QLatin1String("U+") + c + QLatin1Char(' ');
        link += s_data()->name(unicode).toHtmlEscaped() + QLatin1String("</a>");
        s.replace(c, link);
    }
    return s;
}

void KCharSelectPrivate::buildSidebar()
{
    syncingSidebar = true;
    auto *model = static_cast<SidebarModel *>(sidebarModel);
    model->clear();
    model->clearCounts();
    model->secondColumn = [this](QStandardItem *item) {
        const int count = nodeCount(item);
        return count >= 0 ? QLocale().toString(count) : QString();
    };
    sidebarModel->setColumnCount(2);
    blockItems.clear();
    searchItem = nullptr;
    currentNode = QPersistentModelIndex();

    auto node = [](const QString &name, NodeKind kind, int arg, const QString &icon = QString()) {
        auto *item = new QStandardItem(name);
        item->setData(int(kind), NodeKindRole);
        item->setData(arg, NodeArgRole);
        item->setEditable(false);
        if (!icon.isEmpty()) {
            item->setIcon(QIcon::fromTheme(icon));
        }
        return item;
    };
    auto append = [](QStandardItem *parent, QStandardItem *child) {
        auto *count = new QStandardItem();
        count->setEditable(false);
        count->setSelectable(true);
        parent->appendRow({child, count});
    };
    auto addBlocks = [&](QStandardItem *parent, int section) {
        const QList<int> blocks = s_data()->sectionContents(section);
        for (int block : blocks) {
            if (!allPlanesEnabled) {
                const QList<uint> contents = s_data()->blockContents(block);
                if (contents.isEmpty() || QChar::requiresSurrogates(contents.at(0))) {
                    continue;
                }
            }
            QStandardItem *item = node(s_data()->blockName(block), NodeKind::Block, block);
            blockItems.insert(block, item);
            append(parent, item);
        }
    };
    using Extra = KCharSelectData::ExtraSection;
    QStandardItem *root = sidebarModel->invisibleRootItem();

    // Nerd Fonts and emoji are mostly outside the BMP
    if (allPlanesEnabled) {
        QStandardItem *nerdFonts =
            node(tr("Nerd Fonts", "sidebar"), NodeKind::Section, s_data()->sectionIndex(Extra::NerdFonts), QStringLiteral("preferences-desktop-font"));
        append(root, nerdFonts);
        addBlocks(nerdFonts, s_data()->sectionIndex(Extra::NerdFonts));
        QStandardItem *emoji = node(tr("Emoji", "sidebar"), NodeKind::Section, s_data()->sectionIndex(Extra::Emoji), QStringLiteral("face-smile"));
        append(root, emoji);
        addBlocks(emoji, s_data()->sectionIndex(Extra::Emoji));
    }

    QStandardItem *unicode = node(tr("Unicode", "sidebar"), NodeKind::AllUnicode, 0, QStringLiteral("character-set"));
    append(root, unicode);
    const QStringList sections = s_data()->sectionList();
    for (int section = 1; section < s_data()->sectionIndex(Extra::NerdFonts); ++section) {
        QStandardItem *item = node(sections.at(section), NodeKind::Section, section);
        append(unicode, item);
        addBlocks(item, section);
        if (!item->hasChildren()) {
            unicode->removeRow(item->row());
        }
    }

    if (allPlanesEnabled) {
        QStandardItem *versions = node(tr("Versions", "sidebar"), NodeKind::FirstChild, 0, QStringLiteral("view-history"));
        append(root, versions);
        for (Extra extra : {Extra::UnicodeVersions, Extra::EmojiVersions, Extra::NerdFontsReleases}) {
            const int section = s_data()->sectionIndex(extra);
            QStandardItem *item = node(sections.at(section), NodeKind::Section, section);
            append(versions, item);
            addBlocks(item, section);
        }
    }

    // Names take the room the counts leave (the columns exist only now)
    sidebarTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    sidebarTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    syncingSidebar = false;
}

int KCharSelectPrivate::nodeCount(QStandardItem *item)
{
    switch (NodeKind(item->data(NodeKindRole).toInt())) {
    case NodeKind::Block:
        return s_data()->blockContents(item->data(NodeArgRole).toInt()).size();
    case NodeKind::Section:
    case NodeKind::AllUnicode: {
        int count = 0;
        for (int row = 0; row < item->rowCount(); ++row) {
            count += nodeCount(item->child(row));
        }
        return count;
    }
    case NodeKind::Search:
    case NodeKind::FirstChild:
        break;
    }
    return -1;
}

BlockLayout KCharSelectPrivate::layoutForNode(QStandardItem *item)
{
    const auto kind = NodeKind(item->data(NodeKindRole).toInt());
    BlockLayout layout;
    if (kind == NodeKind::Block) {
        layout = s_data()->blockLayout(item->data(NodeArgRole).toInt());
    } else if (kind == NodeKind::Section || kind == NodeKind::AllUnicode) {
        // Every block below, each under a header with its name. A block's own groups,
        // such as emoji subgroups, become "Block › group".
        bool allEmoji = item->hasChildren();
        std::function<void(QStandardItem *)> add = [&](QStandardItem *parent) {
            for (int row = 0; row < parent->rowCount(); ++row) {
                QStandardItem *child = parent->child(row);
                if (child->hasChildren()) {
                    add(child);
                    continue;
                }
                const BlockLayout part = s_data()->blockLayout(child->data(NodeArgRole).toInt());
                if (part.chars.isEmpty()) {
                    continue;
                }
                allEmoji = allEmoji && part.emoji;
                const int offset = layout.chars.size();
                if (part.groups.isEmpty() || part.groups.first().start != 0) {
                    layout.groups.append({offset, child->text()});
                }
                for (const BlockLayout::Group &group : part.groups) {
                    layout.groups.append({offset + group.start, child->text() + QStringLiteral(" › ") + group.label});
                }
                layout.chars += part.chars;
            }
        };
        add(item);
        layout.emoji = allEmoji;
    }
    if (!allPlanesEnabled) {
        // Drop characters outside the BMP, moving group starts along
        BlockLayout bmp;
        bmp.emoji = layout.emoji;
        int group = 0;
        for (int i = 0; i < layout.chars.size(); ++i) {
            while (group < layout.groups.size() && layout.groups.at(group).start <= i) {
                bmp.groups.append({int(bmp.chars.size()), layout.groups.at(group).label});
                ++group;
            }
            if (!QChar::requiresSurrogates(layout.chars.at(i))) {
                bmp.chars.append(layout.chars.at(i));
            }
        }
        layout = bmp;
    }
    return layout;
}

void KCharSelectPrivate::nodeActivated(const QModelIndex &proxyIndex)
{
    if (syncingSidebar || !proxyIndex.isValid()) {
        return;
    }
    QStandardItem *item = sidebarModel->itemFromIndex(sidebarFilter->mapToSource(proxyIndex.siblingAtColumn(0)));
    if (!item) {
        return;
    }
    if (item == searchItem) {
        currentNode = item->index();
        search();
        return;
    }
    if (NodeKind(item->data(NodeKindRole).toInt()) == NodeKind::FirstChild) {
        if (item->hasChildren()) {
            selectNode(item->child(0));
        }
        return;
    }
    if (QPersistentModelIndex(item->index()) == currentNode && !searchMode && !favoritesNode.isValid()) {
        return;
    }
    showNode(item);
}

void KCharSelectPrivate::showNode(QStandardItem *item)
{
    searchMode = false;
    currentNode = item->index();
    favoritesNode = QPersistentModelIndex(); // NerdCharSelect: no longer showing favorites
    favoritesCells.clear();
    const BlockLayout layout = layoutForNode(item);
    charTable->setContents(layout);
    Q_EMIT q->displayedCharsChanged();
    if (!layout.chars.isEmpty()) {
        charTable->setChar(layout.chars.first());
    }
}

void KCharSelectPrivate::selectNode(QStandardItem *item)
{
    if (!item) {
        return;
    }
    QModelIndex proxyIndex = sidebarFilter->mapFromSource(item->index());
    if (!proxyIndex.isValid()) {
        // Filtered out by the search text: show it anyway, and keep the tree as it is
        showNode(item);
        syncTreeToCurrentNode();
        return;
    }
    for (QModelIndex parent = proxyIndex.parent(); parent.isValid(); parent = parent.parent()) {
        sidebarTree->expand(parent);
    }
    if (sidebarTree->currentIndex() == proxyIndex) {
        nodeActivated(proxyIndex); // shows it again, e.g. after a search
    } else {
        sidebarTree->setCurrentIndex(proxyIndex);
    }
    sidebarTree->scrollTo(proxyIndex);
}

void KCharSelectPrivate::syncTreeToCurrentNode()
{
    syncingSidebar = true;
    const QModelIndex proxyIndex = currentNode.isValid() ? sidebarFilter->mapFromSource(currentNode) : QModelIndex();
    if (proxyIndex.isValid()) {
        for (QModelIndex parent = proxyIndex.parent(); parent.isValid(); parent = parent.parent()) {
            sidebarTree->expand(parent);
        }
        sidebarTree->setCurrentIndex(proxyIndex);
        sidebarTree->scrollTo(proxyIndex);
    } else {
        sidebarTree->selectionModel()->clear();
    }
    syncingSidebar = false;
}

void KCharSelectPrivate::showBlock(int block)
{
    QStandardItem *item = blockItems.value(block);
    if (!item) {
        // Not in the sidebar (outside the BMP without all planes): show it on its own
        searchMode = false;
        currentNode = QPersistentModelIndex();
        favoritesNode = QPersistentModelIndex();
        favoritesCells.clear();
        charTable->setContents(s_data()->blockLayout(block));
        Q_EMIT q->displayedCharsChanged();
        syncTreeToCurrentNode();
        return;
    }
    selectNode(item);
}

void KCharSelectPrivate::runSearch()
{
    if (!searchItem) {
        return;
    }
    if (QPersistentModelIndex(searchItem->index()) == currentNode && searchMode) {
        search(); // the text changed
    } else {
        selectNode(searchItem);
    }
}

// NerdCharSelect: the Fonts tab
namespace
{
enum FontRole {
    FontKindRole = Qt::UserRole + 1,
    FontFamilyRole,
    FontStyleRole,
};

enum class FontKind {
    Family,
    Style,
    Styles, // holds the styles of a family that also has families grouped under it
};

// Filters families by name and by the Filter menu's features; a family is also
// kept when one of the families grouped under it is
class FontFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    QString text;
    bool color = false;
    bool mono = false;
    bool variable = false;
    bool nerdFonts = false;
    bool hasGlyph = false;
    QSet<QString> withGlyph;

    void refresh()
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateFilter();
#endif
    }

    bool familyMatches(const QString &name) const
    {
        const FontCatalog::Family *family = FontCatalog::family(name);
        if (!family) {
            return false;
        }
        if ((color && !family->color) || (mono && !family->monospace) || (variable && !family->variable) || (nerdFonts && !family->nerdFont)
            || (hasGlyph && !withGlyph.contains(name))) {
            return false;
        }
        return text.isEmpty() || name.contains(text, Qt::CaseInsensitive);
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QModelIndex index = sourceModel()->index(row, 0, parent);
        if (index.data(FontKindRole).toInt() != int(FontKind::Family)) {
            return familyMatches(index.data(FontFamilyRole).toString());
        }
        if (familyMatches(index.data(FontFamilyRole).toString())) {
            return true;
        }
        for (int child = 0; child < sourceModel()->rowCount(index); ++child) {
            if (sourceModel()->index(child, 0, index).data(FontKindRole).toInt() == int(FontKind::Family) && filterAcceptsRow(child, index)) {
                return true;
            }
        }
        return false;
    }
};

// Calls a function when the mouse leaves a widget
class LeaveWatcher : public QObject
{
public:
    LeaveWatcher(QObject *parent, std::function<void()> onLeave)
        : QObject(parent)
        , m_onLeave(std::move(onLeave))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Leave) {
            m_onLeave();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_onLeave;
};

QString fontTooltip(const FontCatalog::Family &family, const FontCatalog::Face *face)
{
    QString tip = QLatin1String("<b>") + family.name.toHtmlEscaped() + QLatin1String("</b>");
    if (face) {
        tip += QLatin1Char(' ') + face->style.toHtmlEscaped();
        if (!face->file.isEmpty()) {
            tip += QLatin1String("<br />") + face->file.toHtmlEscaped();
        }
        if (!face->foundry.isEmpty()) {
            tip += QLatin1String("<br />") + QCoreApplication::translate("KCharSelect", "Foundry: %1").arg(face->foundry.toHtmlEscaped());
        }
    } else {
        tip += QLatin1String("<br />") + QCoreApplication::translate("KCharSelect", "%n style(s)", nullptr, family.faces.size());
    }
    const QStringList badges = FontCatalog::badges(family);
    if (!badges.isEmpty()) {
        tip += QLatin1String("<br />") + badges.join(QStringLiteral(" · ")).toHtmlEscaped();
    }
    return tip;
}

// NerdCharSelect: the Fonts tab's info panel: what Nerd Fonts says about a
// patched font, what the font says about itself, and its OpenType features
QString fontInfoHtml(const QString &familyName, const QString &style)
{
    auto tr = [](const char *text) {
        return QCoreApplication::translate("KCharSelect", text);
    };
    auto heading = [](const QString &text) -> QString {
        return QLatin1String("<p><b>") + text.toHtmlEscaped() + QLatin1String("</b></p>");
    };
    auto link = [](const QString &url) -> QString {
        const QString escaped = url.toHtmlEscaped();
        if (url.startsWith(QLatin1String("http://")) || url.startsWith(QLatin1String("https://"))) {
            return QLatin1String("<a href=\"") + escaped + QLatin1String("\">") + escaped + QLatin1String("</a>");
        }
        return escaped;
    };
    // "Version 1.0" -> "1.0"
    auto bareVersion = [](const QString &version) -> QString {
        return version.startsWith(QLatin1String("Version "), Qt::CaseInsensitive) ? version.mid(8).trimmed() : version;
    };
    auto item = [](const QString &label, const QString &html) -> QString {
        return QLatin1String("<li>") + label.toHtmlEscaped() + QLatin1String(": ") + html + QLatin1String("</li>");
    };

    QFont font(familyName);
    if (!style.isEmpty()) {
        font.setStyleName(style);
    }
    const QRawFont raw = QRawFont::fromFont(font);
    const QHash<int, QString> names = raw.isValid() ? FontCatalog::nameStrings(raw.fontTable("name")) : QHash<int, QString>();

    QString html = QLatin1String("<p><b>") + familyName.toHtmlEscaped() + QLatin1String("</b>");
    if (!style.isEmpty()) {
        html += QLatin1Char(' ') + style.toHtmlEscaped();
    }
    html += QLatin1String("</p>");

    // A sample in the font itself: its own sample text if it has one
    QString sample = names.value(FontCatalog::SampleText);
    if (sample.isEmpty()) {
        sample = tr("Sphinx of black quartz, judge my vow. 0O 1lI {}[] -> !=");
    }
    QString css = QLatin1String("font-family: '") + familyName.toHtmlEscaped().remove(QLatin1Char('\'')) + QLatin1String("'; font-size: large;");
    if (!style.isEmpty()) {
        const QFontInfo info(font);
        css += QStringLiteral(" font-weight: %1;").arg(info.weight());
        if (info.italic()) {
            css += QLatin1String(" font-style: italic;");
        }
    }
    html += QLatin1String("<p style=\"") + css + QLatin1String("\">") + sample.toHtmlEscaped() + QLatin1String("</p>");

    // Nerd Fonts: the patched font's description and what its variant means
    const NerdFontsData::Variant variant = NerdFontsData::variant(familyName);
    if (variant != NerdFontsData::Variant::None) {
        html += heading(tr("Nerd Fonts"));
        html += QLatin1String("<ul>");
        const std::optional<NerdFontsData::FontInfo> info = NerdFontsData::fontInfo(familyName);
        if (info && !info->description.isEmpty()) {
            html += QLatin1String("<li><i>") + info->description.toHtmlEscaped() + QLatin1String("</i></li>");
        }
        const QString versionString = names.value(FontCatalog::Version);
        const QString nerdVersion = raw.isValid() ? NerdFontsData::versionFromNameTable(raw.fontTable("name")) : QString();
        QString upstream = bareVersion(NerdFontsData::upstreamVersion(versionString));
        if (upstream.isEmpty() && info) {
            upstream = info->version;
        }
        if (info && !nerdVersion.isEmpty()) {
            html += QLatin1String("<li>")
                + QCoreApplication::translate("KCharSelect", "Patched from %1 %2 with Nerd Fonts %3")
                      .arg(info->unpatchedName.toHtmlEscaped(), upstream.toHtmlEscaped(), nerdVersion.toHtmlEscaped())
                + QLatin1String("</li>");
        } else if (!nerdVersion.isEmpty()) {
            html += QLatin1String("<li>") + QCoreApplication::translate("KCharSelect", "Patched with Nerd Fonts %1").arg(nerdVersion.toHtmlEscaped())
                + QLatin1String("</li>");
        }
        if (info && !info->licenseId.isEmpty()) {
            html += item(tr("License"), info->licenseId.toHtmlEscaped());
        }
        QString variantText;
        switch (variant) {
        case NerdFontsData::Variant::Default: {
            variantText = tr("No suffix: icons take one cell and spill into the next, the way terminals expect.");
            const QFont drawing = KCharSelect::drawingFont(font);
            if (drawing.family() != familyName) {
                variantText += QLatin1Char(' ')
                    + QCoreApplication::translate("KCharSelect", "NerdCharSelect draws it with “%1”, which has the same icons centered.").arg(drawing.family());
            }
            break;
        }
        case NerdFontsData::Variant::Mono:
            variantText = tr("Mono: icons are shrunk to fit one cell, for terminals that clip or overlap wider ones.");
            break;
        case NerdFontsData::Variant::Propo:
            variantText = tr("Propo: icons are as wide as they're drawn, for ordinary text rather than terminals.");
            break;
        case NerdFontsData::Variant::None:
            break;
        }
        html += item(tr("Variant"), variantText.toHtmlEscaped());
        html += QLatin1String("</ul>");
    }

    // What the font says about itself
    QString about;
    if (const QString description = names.value(FontCatalog::Description); !description.isEmpty()) {
        about += QLatin1String("<li><i>") + description.toHtmlEscaped() + QLatin1String("</i></li>");
    }
    if (const QString designer = names.value(FontCatalog::Designer); !designer.isEmpty()) {
        QString text = designer.toHtmlEscaped();
        if (const QString url = names.value(FontCatalog::DesignerUrl); !url.isEmpty()) {
            text += QLatin1String(" (") + link(url) + QLatin1Char(')');
        }
        about += item(tr("Designer"), text);
    } else if (const QString url = names.value(FontCatalog::DesignerUrl); !url.isEmpty()) {
        about += item(tr("Designer"), link(url));
    }
    if (const QString manufacturer = names.value(FontCatalog::Manufacturer); !manufacturer.isEmpty()) {
        QString text = manufacturer.toHtmlEscaped();
        if (const QString url = names.value(FontCatalog::VendorUrl); !url.isEmpty()) {
            text += QLatin1String(" (") + link(url) + QLatin1Char(')');
        }
        about += item(tr("Made by"), text);
    } else if (const QString url = names.value(FontCatalog::VendorUrl); !url.isEmpty()) {
        about += item(tr("Made by"), link(url));
    }
    if (const QString version = names.value(FontCatalog::Version); !version.isEmpty()) {
        about += item(tr("Version"), bareVersion(version).toHtmlEscaped());
    }
    if (const QString copyright = names.value(FontCatalog::Copyright); !copyright.isEmpty()) {
        about += QLatin1String("<li>") + copyright.toHtmlEscaped() + QLatin1String("</li>");
    }
    if (const QString url = names.value(FontCatalog::LicenseUrl); !url.isEmpty()) {
        about += item(tr("License"), link(url));
    } else if (QString license = names.value(FontCatalog::License); !license.isEmpty()) {
        // Some fonts carry the whole license text
        if (license.size() > 300) {
            license = license.left(300).trimmed() + QStringLiteral("…");
        }
        about += item(tr("License"), license.toHtmlEscaped());
    }
    if (!about.isEmpty()) {
        html += heading(tr("From the Font")) + QLatin1String("<ul>") + about + QLatin1String("</ul>");
    }

    // OpenType features worth knowing about (ligatures, stylistic sets, …)
    if (raw.isValid()) {
        QStringList tags = FontCatalog::layoutFeatures(raw.fontTable("GSUB")) + FontCatalog::layoutFeatures(raw.fontTable("GPOS"));
        tags.removeDuplicates();
        const QStringList features = FontCatalog::describeFeatures(tags);
        if (!features.isEmpty()) {
            html += heading(tr("Features")) + QLatin1String("<ul>");
            for (const QString &feature : features) {
                html += QLatin1String("<li>") + feature.toHtmlEscaped() + QLatin1String("</li>");
            }
            html += QLatin1String("</ul>");
        }
    }
    return html;
}
} // namespace

QWidget *KCharSelectPrivate::createFontsPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    page->setObjectName(QStringLiteral("fontsPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *bar = new QHBoxLayout();
    auto *filterButton = new QToolButton(page);
    filterButton->setObjectName(QStringLiteral("fontFilterButton"));
    filterButton->setText(tr("Filter", "@action:button fonts"));
    filterButton->setIcon(QIcon::fromTheme(QStringLiteral("view-filter")));
    filterButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    filterButton->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(filterButton);
    auto addFilter = [this, menu](const QString &text, const QString &name, const QString &tip) {
        QAction *action = menu->addAction(text);
        action->setObjectName(name);
        action->setToolTip(tip);
        action->setCheckable(true);
        QObject::connect(action, &QAction::toggled, q, [this]() {
            applyFontFilter();
        });
        return action;
    };
    filterColor = addFilter(tr("Color", "font filter"), QStringLiteral("filterColor"), tr("Fonts with color glyphs, such as emoji fonts"));
    filterMono = addFilter(tr("Monospaced", "font filter"), QStringLiteral("filterMono"), tr("Fonts whose glyphs all have the same width"));
    filterVariable = addFilter(tr("Variable", "font filter"), QStringLiteral("filterVariable"), tr("Variable fonts, with adjustable weight or width"));
    filterNerdFonts = addFilter(tr("Nerd Fonts", "font filter"), QStringLiteral("filterNerdFonts"), tr("Fonts patched with Nerd Fonts icons"));
    menu->addSeparator();
    filterHasGlyph = addFilter(tr("Has the Selected Character", "font filter"), QStringLiteral("filterHasGlyph"), tr("Fonts with a glyph for the selected character"));
    filterHasGlyph->setEnabled(FontCatalog::hasFontconfig());
    filterButton->setMenu(menu);
    bar->addWidget(filterButton);
    fontCountLabel = new QLabel(page);
    fontCountLabel->setObjectName(QStringLiteral("fontCountLabel"));
    QPalette dim = fontCountLabel->palette();
    dim.setColor(QPalette::WindowText, dim.color(QPalette::PlaceholderText));
    fontCountLabel->setPalette(dim);
    bar->addWidget(fontCountLabel, 1);
    layout->addLayout(bar);

    fontModel = new SidebarModel(page);
    static_cast<SidebarModel *>(fontModel)->secondColumn = [](QStandardItem *item) {
        if (item->data(FontKindRole).toInt() != int(FontKind::Family)) {
            return QString();
        }
        const FontCatalog::Family *family = FontCatalog::family(item->data(FontFamilyRole).toString());
        if (!family) {
            return QString();
        }
        QStringList badges;
        if (family->nerdFont) {
            // The Nerd Fonts version is in the font's version string
            const QString version = fontNerdFontsVersion(QFont(family->name));
            badges.append(version.isEmpty() ? QStringLiteral("NF") : QStringLiteral("NF ") + version);
        }
        if (family->color) {
            badges.append(QCoreApplication::translate("KCharSelect", "Color", "font badge"));
        }
        if (family->variable) {
            badges.append(QCoreApplication::translate("KCharSelect", "Var", "font badge: variable font"));
        }
        if (family->bitmap) {
            badges.append(QCoreApplication::translate("KCharSelect", "Bitmap", "font badge"));
        }
        for (const QString &format : family->formats) {
            if (format == QLatin1String("WOFF") || format == QLatin1String("WOFF2") || format == QLatin1String("Type 1")) {
                badges.append(format);
            }
        }
        return badges.join(QStringLiteral(" · "));
    };
    auto *filter = new FontFilter(page);
    fontFilter = filter;
    fontFilter->setSourceModel(fontModel);

    fontTree = new QTreeView(page);
    fontTree->setObjectName(QStringLiteral("fontTree"));
    fontTree->setModel(fontFilter);
    fontTree->setHeaderHidden(true);
    fontTree->setUniformRowHeights(true);
    fontTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    fontTree->setSelectionMode(QAbstractItemView::SingleSelection);
    fontTree->header()->setStretchLastSection(false);
    fontTree->setMouseTracking(true);
    fontTree->setContextMenuPolicy(Qt::CustomContextMenu);

    // NerdCharSelect: about the font picked in the list, below it
    fontInfo = new QTextBrowser(page);
    fontInfo->setObjectName(QStringLiteral("fontInfo"));
    fontInfo->setOpenExternalLinks(true);
    fontInfo->document()->setIndentWidth(fontInfo->fontMetrics().averageCharWidth() * 2); // the sidebar is narrow
    auto *fontSplitter = new QSplitter(Qt::Vertical, page);
    fontSplitter->setObjectName(QStringLiteral("fontSplitter"));
    fontSplitter->setChildrenCollapsible(false);
    fontSplitter->addWidget(fontTree);
    fontSplitter->addWidget(fontInfo);
    fontSplitter->setStretchFactor(0, 3);
    fontSplitter->setStretchFactor(1, 2);
    layout->addWidget(fontSplitter, 1);

    QObject::connect(fontTree->selectionModel(), &QItemSelectionModel::currentChanged, q, [this](const QModelIndex &current) {
        const QModelIndex index = current.siblingAtColumn(0);
        if (const QString family = index.data(FontFamilyRole).toString(); !family.isEmpty()) {
            showFontInfo(family, index.data(FontStyleRole).toString());
        }
        fontNodeActivated(current);
    });
    // Hovering a font previews it in the table; leaving the list ends the preview
    QObject::connect(fontTree, &QAbstractItemView::entered, q, [this](const QModelIndex &index) {
        previewFontNode(index);
    });
    fontTree->viewport()->installEventFilter(new LeaveWatcher(fontTree, [this]() {
        endFontPreview();
    }));
    QObject::connect(fontTree, &QWidget::customContextMenuRequested, q, [this](const QPoint &pos) {
        fontContextMenu(pos);
    });
    return page;
}

void KCharSelectPrivate::buildFontTree()
{
    syncingFonts = true;
    auto *model = static_cast<SidebarModel *>(fontModel);
    model->clear();
    model->clearCounts();
    model->setColumnCount(2);
    fontItems.clear();

    const QList<FontCatalog::Family> &families = FontCatalog::families();
    QStringList names;
    for (const FontCatalog::Family &family : families) {
        names.append(family.name);
    }
    QHash<QString, QString> parents;
    QSet<QString> hasSubfamilies;
    for (const FontCatalog::Family &family : families) {
        const QString parentName = FontCatalog::parentFamily(family.name, names);
        parents.insert(family.name, parentName);
        hasSubfamilies.insert(parentName);
    }
    // Families are sorted, so a family's parent ("Noto Sans" for "Noto Sans Arabic") comes first
    for (const FontCatalog::Family &family : families) {
        const QString parentName = parents.value(family.name);
        QStandardItem *parent = fontItems.value(parentName, model->invisibleRootItem());
        // Grouped families are shown by what they add to the group's name
        const QString label = parentName.isEmpty() ? family.name : family.name.mid(parentName.size() + 1);
        auto *item = new QStandardItem(label);
        item->setEditable(false);
        item->setData(int(FontKind::Family), FontKindRole);
        item->setData(family.name, FontFamilyRole);
        item->setToolTip(fontTooltip(family, nullptr));
        if (family.faces.size() > 1) {
            // Styles go first, or into a node of their own when families are grouped under this one
            QStandardItem *styleParent = item;
            if (hasSubfamilies.contains(family.name)) {
                styleParent = new QStandardItem(tr("Styles (%1)", "font styles").arg(family.faces.size()));
                styleParent->setEditable(false);
                styleParent->setData(int(FontKind::Styles), FontKindRole);
                styleParent->setData(family.name, FontFamilyRole);
                auto *empty = new QStandardItem();
                empty->setEditable(false);
                item->appendRow({styleParent, empty});
            }
            for (const FontCatalog::Face &face : family.faces) {
                auto *style = new QStandardItem(face.style);
                style->setEditable(false);
                style->setData(int(FontKind::Style), FontKindRole);
                style->setData(family.name, FontFamilyRole);
                style->setData(face.style, FontStyleRole);
                style->setToolTip(fontTooltip(family, &face));
                auto *empty = new QStandardItem();
                empty->setEditable(false);
                styleParent->appendRow({style, empty});
            }
        }
        auto *badges = new QStandardItem();
        badges->setEditable(false);
        parent->appendRow({item, badges});
        fontItems.insert(family.name, item);
    }
    fontTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    fontTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    syncingFonts = false;
    applyFontFilter();
}

void KCharSelectPrivate::applyFontFilter()
{
    auto *filter = static_cast<FontFilter *>(fontFilter);
    filter->text = tabSearchText[FontsTab];
    filter->color = filterColor->isChecked();
    filter->mono = filterMono->isChecked();
    filter->variable = filterVariable->isChecked();
    filter->nerdFonts = filterNerdFonts->isChecked();
    filter->hasGlyph = filterHasGlyph->isChecked();
    if (filter->hasGlyph) {
        filter->withGlyph = FontCatalog::familiesWith(glyphText(charTable ? charTable->chr() : 0));
    }
    syncingFonts = true;
    filter->refresh();
    syncingFonts = false;

    // Open groups while filtering, so matches inside them show
    const bool filtering = !filter->text.isEmpty() || filter->color || filter->mono || filter->variable || filter->nerdFonts || filter->hasGlyph;
    int shown = 0;
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
        for (int row = 0; row < fontFilter->rowCount(parent); ++row) {
            const QModelIndex index = fontFilter->index(row, 0, parent);
            if (index.data(FontKindRole).toInt() != int(FontKind::Family)) {
                continue;
            }
            shown += filter->familyMatches(index.data(FontFamilyRole).toString()) ? 1 : 0;
            bool hasSubfamilies = false;
            for (int child = 0; child < fontFilter->rowCount(index); ++child) {
                hasSubfamilies = hasSubfamilies || fontFilter->index(child, 0, index).data(FontKindRole).toInt() == int(FontKind::Family);
            }
            if (filtering && hasSubfamilies) {
                fontTree->expand(index);
            }
            walk(index);
        }
    };
    if (!filtering) {
        fontTree->collapseAll();
    }
    walk(QModelIndex());
    fontCountLabel->setText(filtering ? tr("%1 of %2 families").arg(shown).arg(FontCatalog::families().size())
                                      : tr("%n families", nullptr, FontCatalog::families().size()));
    syncFontTree();
}

void KCharSelectPrivate::showFontInfo(const QString &family, const QString &style)
{
    if (!fontInfo) {
        return;
    }
    fontInfo->setHtml(fontInfoHtml(family, style));
}

void KCharSelectPrivate::fontNodeActivated(const QModelIndex &proxyIndex)
{
    if (syncingFonts || !proxyIndex.isValid()) {
        return;
    }
    const QModelIndex index = proxyIndex.siblingAtColumn(0);
    selectFont(index.data(FontFamilyRole).toString(), index.data(FontStyleRole).toString());
}

void KCharSelectPrivate::selectFont(const QString &family, const QString &style)
{
    if (family.isEmpty()) {
        return;
    }
    selectedStyle = style;
    syncingFonts = true;
    fontCombo->setCurrentFont(QFont(family));
    syncingFonts = false;
    fontSelected();
}

void KCharSelectPrivate::previewFontNode(const QModelIndex &proxyIndex)
{
    const QModelIndex index = proxyIndex.siblingAtColumn(0);
    const QString family = index.data(FontFamilyRole).toString();
    if (family.isEmpty()) {
        return;
    }
    QFont font(family);
    font.setPointSize(fontSizeSpinBox->value());
    const QString style = index.data(FontStyleRole).toString();
    if (!style.isEmpty()) {
        font.setStyleName(style);
    }
    previewing = true;
    charTable->setFont(font);
}

void KCharSelectPrivate::endFontPreview()
{
    if (!previewing) {
        return;
    }
    previewing = false;
    QFont font = fontCombo->currentFont();
    font.setPointSize(fontSizeSpinBox->value());
    if (!selectedStyle.isEmpty()) {
        font.setStyleName(selectedStyle);
    }
    charTable->setFont(font);
}

void KCharSelectPrivate::syncFontTree()
{
    if (!fontTree || fontItems.isEmpty()) {
        return;
    }
    QStandardItem *item = fontItems.value(fontCombo->currentFont().family());
    if (item && !selectedStyle.isEmpty()) {
        // The style is a child, or in the family's "Styles" node
        QStandardItem *styles = item;
        for (int row = 0; row < item->rowCount(); ++row) {
            if (item->child(row)->data(FontKindRole).toInt() == int(FontKind::Styles)) {
                styles = item->child(row);
            }
        }
        for (int row = 0; row < styles->rowCount(); ++row) {
            if (styles->child(row)->data(FontStyleRole).toString() == selectedStyle) {
                item = styles->child(row);
                break;
            }
        }
    }
    const QModelIndex proxyIndex = item ? fontFilter->mapFromSource(item->index()) : QModelIndex();
    syncingFonts = true;
    if (proxyIndex.isValid()) {
        fontTree->setCurrentIndex(proxyIndex);
        fontTree->scrollTo(proxyIndex);
    } else {
        fontTree->selectionModel()->clear();
        fontTree->scrollToTop();
        // NerdCharSelect: the selected font isn't in the list (filtered out), but still say what it is
        showFontInfo(fontCombo->currentFont().family(), selectedStyle);
    }
    syncingFonts = false;
}

void KCharSelectPrivate::fontContextMenu(const QPoint &pos)
{
    const QModelIndex index = fontTree->indexAt(pos).siblingAtColumn(0);
    const QString family = index.data(FontFamilyRole).toString();
    if (family.isEmpty()) {
        return;
    }
    const QString style = index.data(FontStyleRole).toString();
    QMenu menu(fontTree);
    menu.addAction(tr("Use for Characters", "@action:inmenu font"), q, [this, family, style]() {
        selectFont(family, style);
    });
    const FontCatalog::Family *info = FontCatalog::family(family);
    QAction *emoji = menu.addAction(tr("Use for Emoji", "@action:inmenu font"), q, [this, family]() {
        setEmojiFontFamily(family, true);
    });
    emoji->setEnabled(info && info->color && family != emojiFontFamily());
    if (!emojiFontOverride().isEmpty()) {
        menu.addAction(tr("Use the System Emoji Font (%1)", "@action:inmenu font").arg(systemEmojiFontFamily()), q, [this]() {
            setEmojiFontFamily(QString(), true);
        });
    }
    menu.exec(fontTree->viewport()->mapToGlobal(pos));
}

void KCharSelectPrivate::setEmojiFontFamily(const QString &family, bool notify)
{
    if (emojiFontOverride() == family) {
        return;
    }
    emojiFontOverride() = family;
    charTable->setFont(charTable->font()); // recomputes the emoji font
    slotUpdateUnicode(charTable->chr());
    if (notify) {
        Q_EMIT q->emojiFontFamilyChanged(family);
    }
}

QWidget *KCharSelectPrivate::createFavoritesPage(QWidget *parent)
{
    auto *model = new SidebarModel(parent);
    model->secondColumn = [this](QStandardItem *item) -> QString {
        const FavKind kind = favKind(item);
        if (kind == FavKind::Changed) {
            int changed = 0;
            const QList<QStandardItem *> entries = entryItems(favoritesRoot, true);
            for (QStandardItem *entry : entries) {
                changed += entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok) ? 1 : 0;
            }
            return QLocale().toString(changed);
        }
        if (kind != FavKind::Root && kind != FavKind::Folder) {
            return QString();
        }
        const QList<QStandardItem *> entries = entryItems(item, true);
        bool changed = false;
        for (QStandardItem *entry : entries) {
            changed = changed || entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok);
        }
        return (changed ? QStringLiteral("⚠ ") : QString()) + QLocale().toString(entries.size());
    };
    favoritesModel = model;
    favoritesModel->setColumnCount(2);

    auto *filter = new FavoritesFilter(parent);
    filter->setRecursiveFilteringEnabled(true);
    filter->setSourceModel(favoritesModel);
    favoritesFilter = filter;

    auto *tree = new FavoritesTree(parent);
    tree->setObjectName(QStringLiteral("favoritesTree"));
    tree->itemAt = [this](const QModelIndex &proxyIndex) -> QStandardItem * {
        return proxyIndex.isValid() ? favoritesModel->itemFromIndex(favoritesFilter->mapToSource(proxyIndex.siblingAtColumn(0))) : nullptr;
    };
    tree->dropped = [this](const QModelIndex &target, const QMimeData *mime, QStandardItem *dragged) {
        favoritesDrop(target, mime, dragged);
    };
    favoritesTree = tree;
    tree->setModel(filter);
    tree->setHeaderHidden(true);
    tree->setUniformRowHeights(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setEditTriggers(QAbstractItemView::EditKeyPressed);
    tree->setDragEnabled(true);
    tree->setAcceptDrops(true);
    tree->setDragDropMode(QAbstractItemView::DragDrop);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->setToolTip(tr("Right-click to add folders; drag characters from the table onto a folder to file them", "@info:tooltip"));

    QObject::connect(tree->selectionModel(), &QItemSelectionModel::currentChanged, q, [this](const QModelIndex &current) {
        favoriteNodeActivated(current);
    });
    QObject::connect(tree, &QWidget::customContextMenuRequested, q, [this](const QPoint &pos) {
        favoritesContextMenu(pos);
    });
    // A folder renamed in place
    QObject::connect(favoritesModel, &QStandardItemModel::itemChanged, q, [this](QStandardItem *item) {
        if (syncingFavorites || favKind(item) != FavKind::Folder) {
            return;
        }
        if (item->text().trimmed().isEmpty()) {
            syncingFavorites = true;
            item->setText(tr("Folder", "favorites folder"));
            syncingFavorites = false;
        }
        favoritesUpdated();
    });

    loadFavorites(Favorites::Folder());
    return tree;
}

QStandardItem *KCharSelectPrivate::addFolderItem(QStandardItem *parent, const QString &name, int row)
{
    auto *item = new QStandardItem(QIcon::fromTheme(QStringLiteral("folder")), name);
    item->setData(int(FavKind::Folder), FavKindRole);
    item->setEditable(true);
    item->setDropEnabled(true);
    auto *count = new QStandardItem();
    count->setEditable(false);
    // Folders come first, in their own order; then the parent's favorites
    parent->insertRow(row >= 0 ? row : int(folderItems(parent).size()), {item, count});
    return item;
}

QStandardItem *KCharSelectPrivate::addEntryItem(QStandardItem *folder, const Favorites::Entry &entry)
{
    auto *item = new QStandardItem(entry.text);
    item->setEditable(false);
    item->setData(int(FavKind::Entry), FavKindRole);
    item->setData(entry.text, FavTextRole);
    item->setData(entry.nerdName, FavNerdNameRole);
    item->setData(entry.id, FavIdRole);
    item->setData(int(entry.status), FavStatusRole);
    item->setData(entry.note, FavNoteRole);
    folder->appendRow(item);
    return item;
}

void KCharSelectPrivate::loadFavorites(const Favorites::Folder &root)
{
    syncingFavorites = true;
    favoritesModel->removeRows(0, favoritesModel->rowCount());
    favoritesNode = QPersistentModelIndex();
    favoritesCells.clear();

    favoritesChanged = new QStandardItem(QIcon::fromTheme(QStringLiteral("dialog-warning")), tr("Changed since you starred them", "favorites"));
    favoritesChanged->setData(int(FavKind::Changed), FavKindRole);
    favoritesChanged->setToolTip(tr("Nerd Fonts icons that moved or were removed since you starred them. Each one's info panel says what "
                                    "changed; click OK there to keep it as it is now.",
                                    "@info:tooltip"));
    favoritesChanged->setEditable(false);
    favoritesChanged->setDropEnabled(false);
    favoritesChanged->setDragEnabled(false);
    auto *changedCount = new QStandardItem();
    changedCount->setEditable(false);
    favoritesModel->appendRow({favoritesChanged, changedCount});

    favoritesRoot = new QStandardItem(QIcon::fromTheme(QStringLiteral("starred-symbolic")), tr("Favorites", "favorites"));
    favoritesRoot->setData(int(FavKind::Root), FavKindRole);
    favoritesRoot->setEditable(false);
    favoritesRoot->setDragEnabled(false);
    auto *rootCount = new QStandardItem();
    rootCount->setEditable(false);
    favoritesModel->appendRow({favoritesRoot, rootCount});

    std::function<void(QStandardItem *, const Favorites::Folder &)> fill = [&](QStandardItem *item, const Favorites::Folder &folder) {
        for (const Favorites::Folder &child : folder.folders) {
            fill(addFolderItem(item, child.name), child);
        }
        for (const Favorites::Entry &entry : folder.entries) {
            addEntryItem(item, entry);
        }
    };
    fill(favoritesRoot, root);
    syncingFavorites = false;
    favoritesTree->expand(favoritesFilter->mapFromSource(favoritesRoot->index()));
}

Favorites::Folder KCharSelectPrivate::folderOf(QStandardItem *folder) const
{
    Favorites::Folder result;
    result.name = folder == favoritesRoot ? QString() : folder->text();
    for (int row = 0; row < folder->rowCount(); ++row) {
        QStandardItem *child = folder->child(row);
        if (favKind(child) == FavKind::Folder) {
            result.folders.append(folderOf(child));
        } else if (favKind(child) == FavKind::Entry) {
            Favorites::Entry entry;
            entry.text = child->data(FavTextRole).toString();
            entry.nerdName = child->data(FavNerdNameRole).toString();
            result.entries.append(entry);
        }
    }
    return result;
}

QList<QStandardItem *> KCharSelectPrivate::entryItems(QStandardItem *folder, bool recursive) const
{
    QList<QStandardItem *> result;
    if (!folder) {
        return result;
    }
    for (int row = 0; row < folder->rowCount(); ++row) {
        if (favKind(folder->child(row)) == FavKind::Entry) {
            result.append(folder->child(row));
        }
    }
    if (recursive) {
        const QList<QStandardItem *> folders = folderItems(folder);
        for (QStandardItem *child : folders) {
            result += entryItems(child, true);
        }
    }
    return result;
}

QList<QStandardItem *> KCharSelectPrivate::folderItems(QStandardItem *folder) const
{
    QList<QStandardItem *> result;
    for (int row = 0; folder && row < folder->rowCount(); ++row) {
        if (favKind(folder->child(row)) == FavKind::Folder) {
            result.append(folder->child(row));
        }
    }
    return result;
}

QList<QStandardItem *> KCharSelectPrivate::entriesFor(uint c) const
{
    QList<QStandardItem *> result;
    const QList<QStandardItem *> entries = entryItems(favoritesRoot, true);
    for (QStandardItem *entry : entries) {
        if (entry->data(FavIdRole).toUInt() == c) {
            result.append(entry);
        }
    }
    return result;
}

QStandardItem *KCharSelectPrivate::targetFolder() const
{
    QStandardItem *item = favoritesNode.isValid() ? favoritesModel->itemFromIndex(favoritesNode) : nullptr;
    return favKind(item) == FavKind::Folder || favKind(item) == FavKind::Root ? item : favoritesRoot;
}

QString KCharSelectPrivate::folderPath(QStandardItem *folder, QStandardItem *from) const
{
    if (!from) {
        from = favoritesRoot;
    }
    if (folder == from || folder == favoritesRoot) {
        return folder->text();
    }
    QStringList parts;
    for (QStandardItem *item = folder; item && item != from && item != favoritesRoot; item = item->parent()) {
        parts.prepend(item->text());
    }
    return parts.join(QStringLiteral(" › "));
}

void KCharSelectPrivate::addFavorite(uint c, QStandardItem *folder)
{
    const QList<QStandardItem *> entries = entryItems(folder, false);
    for (QStandardItem *entry : entries) {
        if (entry->data(FavIdRole).toUInt() == c) {
            return;
        }
    }
    syncingFavorites = true;
    addEntryItem(folder, Favorites::entryFor(c));
    syncingFavorites = false;
    favoritesUpdated();
}

void KCharSelectPrivate::acceptFavoriteChange(QStandardItem *entry)
{
    if (entry->data(FavStatusRole).toInt() == int(Favorites::Entry::Status::Ok)) {
        return;
    }
    const Favorites::Entry accepted = Favorites::entryFor(entry->data(FavIdRole).toUInt());
    syncingFavorites = true;
    entry->setText(accepted.text);
    entry->setData(accepted.text, FavTextRole);
    entry->setData(accepted.nerdName, FavNerdNameRole);
    entry->setData(int(Favorites::Entry::Status::Ok), FavStatusRole);
    entry->setData(QString(), FavNoteRole);
    syncingFavorites = false;
}

void KCharSelectPrivate::favoritesUpdated()
{
    auto *model = static_cast<SidebarModel *>(favoritesModel);
    model->clearCounts();
    favoritesTree->viewport()->update();

    bool anyChanged = false;
    const QList<QStandardItem *> entries = entryItems(favoritesRoot, true);
    for (QStandardItem *entry : entries) {
        anyChanged = anyChanged || entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok);
    }
    auto *filter = static_cast<FavoritesFilter *>(favoritesFilter);
    if (filter->showChanged != anyChanged) {
        filter->showChanged = anyChanged;
        syncingFavorites = true;
        filter->refresh();
        syncingFavorites = false;
    }
    if (sidebarTabs) {
        sidebarTabs->setTabIcon(FavoritesTab, anyChanged ? QIcon::fromTheme(QStringLiteral("dialog-warning")) : QIcon());
        sidebarTabs->setTabToolTip(FavoritesTab, anyChanged ? tr("Some favorites changed since you starred them", "@info:tooltip") : QString());
    }

    if (charTable) {
        // Showing favorites: show the change. "Changed" with nothing left shows them all.
        if (favoritesNode.isValid()) {
            QStandardItem *item = favoritesModel->itemFromIndex(favoritesNode);
            if (favKind(item) == FavKind::Changed && !anyChanged) {
                item = favoritesRoot;
            }
            showFavoritesNode(item);
        }
        if (favoriteAction) {
            favoriteAction->setChecked(q->isFavorite(charTable->chr()));
        }
        if (detailBrowser) {
            slotUpdateUnicode(charTable->chr());
        }
    }
    Q_EMIT q->favoritesChanged();
}

void KCharSelectPrivate::favoriteNodeActivated(const QModelIndex &proxyIndex)
{
    if (syncingFavorites || !proxyIndex.isValid()) {
        return;
    }
    QStandardItem *item = favoritesModel->itemFromIndex(favoritesFilter->mapToSource(proxyIndex.siblingAtColumn(0)));
    if (item && favKind(item) != FavKind::Entry) {
        showFavoritesNode(item);
    }
}

void KCharSelectPrivate::showFavoritesNode(QStandardItem *item)
{
    if (!item || !charTable) {
        return;
    }
    const uint c = charTable->chr();
    const bool same = favoritesNode.isValid() && QPersistentModelIndex(item->index()) == favoritesNode;
    const qsizetype oldPosition = same ? charTable->displayedChars().indexOf(c) : -1;

    BlockLayout layout;
    favoritesCells.clear();
    auto add = [&](const QList<QStandardItem *> &entries) {
        for (QStandardItem *entry : entries) {
            const uint id = entry->data(FavIdRole).toUInt();
            if (!allPlanesEnabled && QChar::requiresSurrogates(id)) {
                continue;
            }
            layout.chars.append(id);
            favoritesCells.append(QPersistentModelIndex(entry->index()));
        }
    };
    if (favKind(item) == FavKind::Changed) {
        QList<QStandardItem *> changed;
        const QList<QStandardItem *> entries = entryItems(favoritesRoot, true);
        for (QStandardItem *entry : entries) {
            if (entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok)) {
                changed.append(entry);
            }
        }
        add(changed);
    } else {
        // The folder's own favorites, then each folder below it under a header
        const bool headers = !folderItems(item).isEmpty();
        const QList<QStandardItem *> own = entryItems(item, false);
        if (headers && !own.isEmpty()) {
            layout.groups.append({0, item->text()});
        }
        add(own);
        std::function<void(QStandardItem *)> addFolder = [&](QStandardItem *folder) {
            const QList<QStandardItem *> entries = entryItems(folder, false);
            if (!entries.isEmpty()) {
                layout.groups.append({int(layout.chars.size()), folderPath(folder, item)});
                add(entries);
            }
            const QList<QStandardItem *> folders = folderItems(folder);
            for (QStandardItem *child : folders) {
                addFolder(child);
            }
        };
        const QList<QStandardItem *> folders = folderItems(item);
        for (QStandardItem *child : folders) {
            addFolder(child);
        }
    }
    layout.emoji = !layout.chars.isEmpty() && std::all_of(layout.chars.cbegin(), layout.chars.cend(), [](uint id) {
        return EmojiData::isSequenceId(id) || EmojiData::indexForCodePoint(id) != -1;
    });

    searchMode = false;
    favoritesNode = QPersistentModelIndex(item->index());
    charTable->setContents(layout);
    Q_EMIT q->displayedCharsChanged();
    if (layout.chars.contains(c)) {
        charTable->setChar(c);
    } else if (oldPosition >= 0 && !layout.chars.isEmpty()) {
        // The current one was removed: the one that took its place
        charTable->setChar(layout.chars.at(qBound(qsizetype(0), oldPosition, layout.chars.size() - 1)));
    } else if (!layout.chars.isEmpty()) {
        charTable->setChar(layout.chars.first());
    }
}

void KCharSelectPrivate::favoritesContextMenu(const QPoint &pos)
{
    QStandardItem *item = static_cast<FavoritesTree *>(favoritesTree)->itemAt(favoritesTree->indexAt(pos));
    QMenu menu(favoritesTree);
    QStandardItem *folder = !item ? favoritesRoot : (favKind(item) == FavKind::Folder || favKind(item) == FavKind::Root) ? item : nullptr;
    if (folder) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("folder-new")), tr("New Folder", "@action:inmenu favorites"), q, [this, folder]() {
            syncingFavorites = true;
            QStandardItem *created = addFolderItem(folder, tr("New Folder", "favorites folder"));
            syncingFavorites = false;
            favoritesUpdated();
            favoritesTree->expand(favoritesFilter->mapFromSource(folder->index()));
            const QModelIndex proxyIndex = favoritesFilter->mapFromSource(created->index());
            favoritesTree->setCurrentIndex(proxyIndex);
            favoritesTree->edit(proxyIndex);
        });
    }
    if (item && favKind(item) == FavKind::Folder) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), tr("Rename", "@action:inmenu favorites"), q, [this, item]() {
            favoritesTree->edit(favoritesFilter->mapFromSource(item->index()));
        });
        menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Delete Folder…", "@action:inmenu favorites"), q, [this, item]() {
            const int count = int(entryItems(item, true).size());
            if (count > 0
                && QMessageBox::question(favoritesTree,
                                         tr("Delete Folder", "@title:window"),
                                         tr("Delete “%1” and the %n favorite(s) in it?", nullptr, count).arg(item->text()))
                    != QMessageBox::Yes) {
                return;
            }
            // Showing it, or a folder in it: show its parent instead
            QStandardItem *shown = favoritesNode.isValid() ? favoritesModel->itemFromIndex(favoritesNode) : nullptr;
            bool showingIt = false;
            for (QStandardItem *ancestor = shown; ancestor; ancestor = ancestor->parent()) {
                showingIt = showingIt || ancestor == item;
            }
            QStandardItem *parent = item->parent();
            syncingFavorites = true;
            parent->removeRow(item->row());
            syncingFavorites = false;
            if (showingIt) {
                favoritesTree->setCurrentIndex(favoritesFilter->mapFromSource(parent->index()));
                showFavoritesNode(parent);
            }
            favoritesUpdated();
        });
    }
    if (item && favKind(item) == FavKind::Changed) {
        menu.addAction(tr("Accept All Changes", "@action:inmenu favorites"), q, [this]() {
            const QList<QStandardItem *> entries = entryItems(favoritesRoot, true);
            for (QStandardItem *entry : entries) {
                acceptFavoriteChange(entry);
            }
            favoritesUpdated();
        });
    }
    if (!menu.isEmpty()) {
        menu.exec(favoritesTree->viewport()->mapToGlobal(pos));
    }
}

void KCharSelectPrivate::favoritesDrop(const QModelIndex &proxyTarget, const QMimeData *mime, QStandardItem *draggedFolder)
{
    QStandardItem *folder = static_cast<FavoritesTree *>(favoritesTree)->itemAt(proxyTarget);
    if (!folder) {
        return;
    }
    if (draggedFolder) {
        if (draggedFolder->parent() == folder) {
            return;
        }
        QStandardItem *shown = favoritesNode.isValid() ? favoritesModel->itemFromIndex(favoritesNode) : nullptr;
        syncingFavorites = true;
        const QList<QStandardItem *> row = draggedFolder->parent()->takeRow(draggedFolder->row());
        folder->insertRow(int(folderItems(folder).size()), row);
        syncingFavorites = false;
        favoritesTree->expand(favoritesFilter->mapFromSource(folder->index()));
        if (shown && !favoritesNode.isValid()) {
            favoritesNode = QPersistentModelIndex(shown->index());
        }
        favoritesUpdated();
        return;
    }
    const uint c = Favorites::idForText(mime->text());
    if (c != 0) {
        addFavorite(c, folder);
    }
}

void KCharSelectPrivate::tableContextMenu(const QPoint &pos)
{
    const QModelIndex index = charTable->indexAt(pos);
    if (!index.isValid() || index.data(KCharSelectItemModel::HeaderRole).toBool() || index.data(KCharSelectItemModel::CharacterRole).isNull()) {
        return;
    }
    charTable->setCurrentIndex(index);
    const uint c = charTable->chr();
    QMenu menu(charTable);
    menu.addAction(favoriteAction);

    // Add to (or take out of) a particular folder
    QMenu *folders = menu.addMenu(QIcon::fromTheme(QStringLiteral("folder")), tr("Favorites Folder", "@action:inmenu"));
    std::function<void(QStandardItem *)> addFolder = [&](QStandardItem *folder) {
        bool inIt = false;
        const QList<QStandardItem *> entries = entryItems(folder, false);
        for (QStandardItem *entry : entries) {
            inIt = inIt || entry->data(FavIdRole).toUInt() == c;
        }
        QAction *action = folders->addAction(folderPath(folder), q, [this, folder, c, inIt]() {
            if (inIt) {
                const QList<QStandardItem *> entries = entryItems(folder, false);
                for (QStandardItem *entry : entries) {
                    if (entry->data(FavIdRole).toUInt() == c) {
                        syncingFavorites = true;
                        folder->removeRow(entry->row());
                        syncingFavorites = false;
                        break;
                    }
                }
                favoritesUpdated();
            } else {
                addFavorite(c, folder);
            }
        });
        action->setCheckable(true);
        action->setChecked(inIt);
        const QList<QStandardItem *> children = folderItems(folder);
        for (QStandardItem *child : children) {
            addFolder(child);
        }
    };
    addFolder(favoritesRoot);

    // Arrange favorites while showing them
    const int position = favoritesNode.isValid() ? static_cast<KCharSelectItemModel *>(charTable->model())->positionAt(index) : -1;
    QStandardItem *entry = position >= 0 && position < favoritesCells.size() ? favoritesModel->itemFromIndex(favoritesCells.at(position)) : nullptr;
    if (entry) {
        QStandardItem *folder = entry->parent();
        menu.addSeparator();
        QAction *earlier = menu.addAction(QIcon::fromTheme(QStringLiteral("go-previous")), tr("Move Earlier", "@action:inmenu favorite"), q, [this, entry]() {
            QStandardItem *folder = entry->parent();
            const int row = entry->row();
            syncingFavorites = true;
            folder->insertRow(row - 1, folder->takeRow(row));
            syncingFavorites = false;
            favoritesUpdated();
        });
        earlier->setEnabled(entry->row() > 0 && favKind(folder->child(entry->row() - 1)) == FavKind::Entry);
        QAction *later = menu.addAction(QIcon::fromTheme(QStringLiteral("go-next")), tr("Move Later", "@action:inmenu favorite"), q, [this, entry]() {
            QStandardItem *folder = entry->parent();
            const int row = entry->row();
            syncingFavorites = true;
            folder->insertRow(row + 1, folder->takeRow(row));
            syncingFavorites = false;
            favoritesUpdated();
        });
        later->setEnabled(entry->row() + 1 < folder->rowCount());
        menu.addAction(QIcon::fromTheme(QStringLiteral("list-remove")),
                       tr("Remove from “%1”", "@action:inmenu favorite").arg(folderPath(folder)),
                       q,
                       [this, entry]() {
                           syncingFavorites = true;
                           entry->parent()->removeRow(entry->row());
                           syncingFavorites = false;
                           favoritesUpdated();
                       });
        if (entry->data(FavStatusRole).toInt() != int(Favorites::Entry::Status::Ok)) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("dialog-ok")), tr("Accept Change", "@action:inmenu favorite"), q, [this, entry]() {
                acceptFavoriteChange(entry);
                favoritesUpdated();
            });
        }
    }
    menu.exec(charTable->viewport()->mapToGlobal(pos));
}

void KCharSelectPrivate::sidebarTabChanged(int tab)
{
    // Each tab keeps its own search text
    endFontPreview();
    const QSignalBlocker blocker(searchLine);
    searchLine->setText(tabSearchText[tab]);
    sidebarStack->setCurrentIndex(tab);
    searchLine->setPlaceholderText(tab == CharactersTab ? tr("Search…", "@info:placeholder")
                                       : tab == FavoritesTab ? tr("Filter favorites…", "@info:placeholder")
                                                             : tr("Filter fonts…", "@info:placeholder"));
    if (tab == FontsTab) {
        applyFontFilter();
    }
    // NerdCharSelect: the Favorites tab shows its folder in the table; Characters shows its node again
    if (tab == FavoritesTab) {
        static_cast<FavoritesFilter *>(favoritesFilter)->text = tabSearchText[FavoritesTab];
        static_cast<FavoritesFilter *>(favoritesFilter)->refresh();
        QModelIndex current = favoritesTree->currentIndex();
        if (!current.isValid()) {
            current = favoritesFilter->mapFromSource(favoritesRoot->index());
        }
        QStandardItem *item = favoritesModel->itemFromIndex(favoritesFilter->mapToSource(current.siblingAtColumn(0)));
        if (item && QPersistentModelIndex(item->index()) != favoritesNode) {
            const QSignalBlocker treeBlocker(favoritesTree->selectionModel());
            favoritesTree->setCurrentIndex(current);
            showFavoritesNode(item);
        }
    } else if (tab == CharactersTab && favoritesNode.isValid()) {
        const uint c = charTable->chr();
        if (QStandardItem *item = currentNode.isValid() ? sidebarModel->itemFromIndex(currentNode) : nullptr) {
            showNode(item);
            charTable->setChar(c);
        } else {
            showBlock(s_data()->preferredBlockIndex(c));
            charTable->setChar(c);
        }
    }
}

void KCharSelectPrivate::showFontsWithGlyph()
{
    if (!q->findChild<QWidget *>(QStringLiteral("sidebar"))->isVisible() && showSidebarAction->isEnabled()) {
        showSidebarAction->setChecked(true);
    }
    filterHasGlyph->setChecked(true);
    sidebarTabs->setCurrentIndex(FontsTab);
}

void KCharSelectPrivate::searchEditChanged()
{
    const QString text = searchLine->text();
    // NerdCharSelect: on the Fonts tab, the search field filters fonts
    if (sidebarTabs && sidebarTabs->currentIndex() == FontsTab) {
        tabSearchText[FontsTab] = text;
        applyFontFilter();
        return;
    }
    // NerdCharSelect: on the Favorites tab, it filters folders (by name, or a favorite's name)
    if (sidebarTabs && sidebarTabs->currentIndex() == FavoritesTab) {
        tabSearchText[FavoritesTab] = text;
        static_cast<FavoritesFilter *>(favoritesFilter)->text = text;
        static_cast<FavoritesFilter *>(favoritesFilter)->refresh();
        favoritesTree->expandAll();
        return;
    }
    tabSearchText[CharactersTab] = text;

    // Filter the tree, keeping what is shown in the table
    syncingSidebar = true;
    if (text.isEmpty()) {
        if (searchItem) {
            sidebarModel->removeRow(searchItem->row());
            searchItem = nullptr;
        }
        sidebarFilter->setFilterFixedString(QString());
        sidebarTree->collapseAll();
    } else {
        const QString label = tr("Characters matching “%1”", "sidebar").arg(text);
        if (!searchItem) {
            searchItem = new QStandardItem(QIcon::fromTheme(QStringLiteral("edit-find")), label);
            searchItem->setData(int(NodeKind::Search), NodeKindRole);
            searchItem->setEditable(false);
            auto *count = new QStandardItem();
            count->setEditable(false);
            sidebarModel->insertRow(0, {searchItem, count});
        } else {
            searchItem->setText(label);
        }
        sidebarFilter->setFilterFixedString(text);
        sidebarTree->expandAll();
    }
    syncingSidebar = false;

    if (text.isEmpty()) {
        if (searchMode) {
            // upon leaving search mode, keep the same character selected, in its block
            searchMode = false;
            const uint c = charTable->chr();
            const bool oldHistoryEnabled = historyEnabled;
            historyEnabled = false;
            showBlock(s_data()->preferredBlockIndex(c));
            historyEnabled = oldHistoryEnabled;
            charTable->setChar(c);
        }
        syncTreeToCurrentNode();
        return;
    }

    syncTreeToCurrentNode();
    // Search as you type from three characters on; a single character or emoji searches at once
    if (text.length() >= 3 || EmojiData::indexOfText(text) != -1 || !text.at(0).isLetterOrNumber()) {
        runSearch();
    }
}

void KCharSelectPrivate::search()
{
    if (searchLine->text().isEmpty()) {
        return;
    }
    searchMode = true;
    favoritesNode = QPersistentModelIndex();
    favoritesCells.clear();
    if (searchItem) {
        currentNode = searchItem->index();
        syncTreeToCurrentNode();
    }
    QList<uint> contents = s_data()->find(searchLine->text());
    if (!allPlanesEnabled) {
        contents.erase(std::remove_if(contents.begin(), contents.end(), QChar::requiresSurrogates), contents.end());
    }

    // NerdCharSelect: group results by kind when there's more than one
    BlockLayout layout;
    QList<uint> kinds[3];
    for (uint c : std::as_const(contents)) {
        kinds[EmojiData::isSequenceId(c) ? 2 : NerdFontsData::contains(c) ? 1 : 0].append(c);
    }
    const QString labels[3] = {tr("Characters"), tr("Nerd Fonts"), tr("Emoji Sequences")};
    const int nonEmpty = int(!kinds[0].isEmpty()) + int(!kinds[1].isEmpty()) + int(!kinds[2].isEmpty());
    // The best match (an exact code point or pasted emoji) comes first, so its group does too
    QList<int> order{0, 1, 2};
    if (!contents.isEmpty()) {
        const int firstKind = EmojiData::isSequenceId(contents.first()) ? 2 : NerdFontsData::contains(contents.first()) ? 1 : 0;
        order.removeOne(firstKind);
        order.prepend(firstKind);
    }
    for (int kind : std::as_const(order)) {
        if (kinds[kind].isEmpty()) {
            continue;
        }
        if (nonEmpty > 1) {
            layout.groups.append({int(layout.chars.size()), labels[kind]});
        }
        layout.chars += kinds[kind];
    }

    charTable->setContents(layout);
    Q_EMIT q->displayedCharsChanged();
    if (!layout.chars.isEmpty()) {
        charTable->setChar(layout.chars.first());
    }
}

void KCharSelectPrivate::linkClicked(QUrl url)
{
    QString hex = url.toString();
    // NerdCharSelect: "font:<family>" selects a font; "fonts-with-character:" lists them all
    if (hex.startsWith(QLatin1String("font:"))) {
        selectFont(QUrl::fromPercentEncoding(hex.mid(5).toUtf8()), QString());
        return;
    }
    if (hex == QLatin1String("fonts-with-character:")) {
        showFontsWithGlyph();
        return;
    }
    if (hex == QLatin1String("favorite:")) {
        const uint c = charTable->chr();
        q->setFavorite(c, !q->isFavorite(c));
        return;
    }
    if (hex == QLatin1String("favorite-accept:")) {
        const QList<QStandardItem *> entries = entriesFor(charTable->chr());
        for (QStandardItem *entry : entries) {
            acceptFavoriteChange(entry);
        }
        favoritesUpdated();
        return;
    }
    // NerdCharSelect: "block:<index>" opens a block, such as the emoji added in a version
    if (hex.startsWith(QLatin1String("block:"))) {
        bool ok = false;
        const int block = QStringView(hex).mid(6).toInt(&ok);
        if (ok) {
            searchLine->clear();
            showBlock(block);
        }
        return;
    }
    if (hex.size() > 6) {
        return;
    }
    uint unicode = hex.toUInt(nullptr, 16);
    if (unicode > QChar::LastValidCodePoint && !EmojiData::isSequenceId(unicode)) {
        return;
    }
    searchLine->clear();
    q->setCurrentCodePoint(unicode);
}

////

KCharSelectItemModel::KCharSelectItemModel(const BlockLayout &layout,
                                           const QFont &font,
                                           const QFont &drawingFont,
                                           const QFont &emojiFont,
                                           QObject *parent)
    : QAbstractTableModel(parent)
    , m_layout(layout)
    , m_font(font)
    , m_drawingFont(drawingFont)
    , m_rawFont(QRawFont::fromFont(font))
    , m_emojiFont(emojiFont)
    , m_fontRelease(outdatedFontRelease(font))
{
    m_columns = qMax(1, int(layout.chars.size()));
    updateCells();
}

void KCharSelectItemModel::setFont(const QFont &font, const QFont &drawingFont, const QFont &emojiFont)
{
    beginResetModel();
    m_font = font;
    m_drawingFont = drawingFont;
    m_rawFont = QRawFont::fromFont(font);
    m_emojiFont = emojiFont;
    m_emojiSupported.clear();
    m_fontRelease = outdatedFontRelease(font);
    m_outdated.clear();
    endResetModel();
}

// NerdCharSelect: lay out groups, each starting on a new row under its header
void KCharSelectItemModel::updateCells()
{
    m_cells.clear();
    m_headerRows.clear();
    m_cellOfChar.fill(-1, m_layout.chars.size());

    const int count = m_layout.chars.size();
    QList<BlockLayout::Group> groups = m_layout.groups;
    if (groups.isEmpty() || groups.first().start != 0) {
        groups.prepend({0, QString()});
    }
    for (int g = 0; g < groups.size(); ++g) {
        const int start = groups.at(g).start;
        const int end = g + 1 < groups.size() ? groups.at(g + 1).start : count;
        if (start >= end) {
            continue;
        }
        // The rows of one group are filled up to the last column; the next group starts fresh
        while (m_cells.size() % m_columns != 0) {
            m_cells.append(-1);
        }
        if (!groups.at(g).label.isEmpty()) {
            m_headerRows.append(m_cells.size() / m_columns);
            m_cells.append(-2 - g);
            m_cells.append(QList<int>(m_columns - 1, -1));
        }
        for (int i = start; i < end; ++i) {
            m_cellOfChar[i] = m_cells.size();
            m_cells.append(i);
        }
    }
    m_rows = (m_cells.size() + m_columns - 1) / m_columns;
    // Keep the header labels for data()
    m_layout.groups = groups;
}

QModelIndex KCharSelectItemModel::indexOfChar(uint c) const
{
    const int i = m_layout.chars.indexOf(c);
    if (i == -1 || m_cellOfChar.at(i) < 0) {
        return QModelIndex();
    }
    const int cell = m_cellOfChar.at(i);
    return index(cell / m_columns, cell % m_columns);
}

int KCharSelectItemModel::positionAt(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return -1;
    }
    const int position = m_cells.value(index.row() * m_columns + index.column(), -1);
    return position >= 0 ? position : -1;
}

bool KCharSelectItemModel::usesEmojiFont(uint c) const
{
    return !emojiFontFamily().isEmpty() && (m_layout.emoji || EmojiData::isSequenceId(c));
}

QStringList KCharSelectItemModel::outdatedNames(uint c) const
{
    if (m_fontRelease < 0 || usesEmojiFont(c)) {
        return QStringList();
    }
    const auto cached = m_outdated.constFind(c);
    if (cached != m_outdated.constEnd()) {
        return cached.value();
    }
    QStringList result;
    if (!NerdFontsData::historyAt(c).isEmpty()) {
        QStringList current;
        const QList<NerdFontsData::Glyph> glyphs = NerdFontsData::glyphs(c);
        for (const NerdFontsData::Glyph &glyph : glyphs) {
            current.append(glyph.className);
        }
        current.sort();
        const QStringList then = NerdFontsData::classNamesIn(c, m_fontRelease);
        if (then != current && !then.isEmpty()) {
            result = then;
        }
    }
    m_outdated.insert(c, result);
    return result;
}

bool KCharSelectItemModel::fontHasGlyph(uint c) const
{
    if (!usesEmojiFont(c)) {
        return m_rawFont.isValid() ? m_rawFont.supportsCharacter(c) : QFontMetrics(m_font).inFontUcs4(c);
    }
    // NerdCharSelect: an emoji is supported if the emoji font draws it as one glyph
    const auto cached = m_emojiSupported.constFind(c);
    if (cached != m_emojiSupported.constEnd()) {
        return cached.value();
    }
    const bool supported = drawsAsOneGlyph(glyphText(c), m_emojiFont);
    m_emojiSupported.insert(c, supported);
    return supported;
}

Qt::ItemFlags KCharSelectItemModel::flags(const QModelIndex &index) const
{
    const int pos = m_columns * index.row() + index.column();
    if (!index.isValid() || pos >= m_cells.size() || index.row() < 0 || index.column() < 0 || m_cells.at(pos) < 0) {
        return m_cells.value(pos) <= -2 ? Qt::NoItemFlags : Qt::ItemIsDropEnabled;
    }
    return (Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled | Qt::ItemIsSelectable | Qt::ItemIsEnabled);
}

QMimeData *KCharSelectItemModel::mimeData(const QModelIndexList &indexes) const
{
    if (indexes.size() != 1) {
        return nullptr;
    }
    const QVariant character = data(indexes[0], CharacterRole);
    if (character.userType() != QMetaType::UInt) {
        return nullptr;
    }
    QMimeData *mimeData = new QMimeData();
    mimeData->setText(glyphText(character.toUInt()));
    return mimeData;
}

QVariant KCharSelectItemModel::data(const QModelIndex &index, int role) const
{
    const int pos = m_columns * (index.row()) + index.column();
    const int cell = m_cells.value(pos, -1);
    if (!index.isValid() || index.row() < 0 || index.column() < 0 || cell == -1) {
        if (role == Qt::BackgroundRole) {
            return QVariant(qApp->palette().color(QPalette::Button));
        }
        return QVariant();
    }

    // NerdCharSelect: group header
    if (cell <= -2) {
        switch (role) {
        case Qt::DisplayRole:
            return m_layout.groups.at(-2 - cell).label;
        case Qt::FontRole: {
            QFont font = qApp->font();
            font.setBold(true);
            return font;
        }
        case Qt::TextAlignmentRole:
            return QVariant(Qt::AlignLeading | Qt::AlignVCenter);
        case Qt::BackgroundRole:
            return QVariant(qApp->palette().color(QPalette::Window));
        case Qt::ForegroundRole:
            return QVariant(qApp->palette().color(QPalette::WindowText));
        case HeaderRole:
            return true;
        default:
            return QVariant();
        }
    }

    const uint c = m_layout.chars.at(cell);
    const QFont &font = usesEmojiFont(c) ? m_emojiFont : m_drawingFont;
    if (role == Qt::ToolTipRole) {
        QString result = s_data()->display(c, font) + QLatin1String("<br />") + s_data()->name(c).toHtmlEscaped() + QLatin1String("<br />");
        if (EmojiData::isSequenceId(c)) {
            // NerdCharSelect
            QStringList codes;
            const QList<uint> codePoints = EmojiData::codePoints(EmojiData::indexOf(c));
            for (uint cp : codePoints) {
                codes.append(s_data()->formatCode(cp));
            }
            result += tr("Code points:") + QLatin1Char(' ') + codes.join(QLatin1Char(' '));
        } else {
            result += tr("Unicode code point:") + QLatin1Char(' ') + s_data()->formatCode(c) + QLatin1String("<br />") + tr("In decimal", "Character")
                + QLatin1Char(' ') + QString::number(c);
        }
        // NerdCharSelect: when it was added
        const QString added = addedInText(c);
        if (!added.isEmpty()) {
            result += QLatin1String("<br />") + added.toHtmlEscaped();
        }
        if (s_data()->isPrint(c) && !fontHasGlyph(c)) {
            result += QLatin1String("<br /><i>") + (usesEmojiFont(c) ? tr("Not supported by the emoji font") : tr("Not in the selected font"))
                + QLatin1String("</i>");
        } else if (const QStringList then = outdatedNames(c); !then.isEmpty()) {
            result += QLatin1String("<br /><i>")
                + tr("The selected font (Nerd Fonts %1) has %2 here").arg(NerdFontsData::releaseVersion(m_fontRelease), then.join(QStringLiteral(", ")).toHtmlEscaped())
                + QLatin1String("</i>");
        }
        return QVariant(result);
    } else if (role == Qt::TextAlignmentRole) {
        return QVariant(Qt::AlignHCenter | Qt::AlignVCenter);
    } else if (role == Qt::DisplayRole) {
        if (s_data()->isPrint(c)) {
            return QVariant(glyphText(c));
        }
        return QVariant();
    } else if (role == Qt::BackgroundRole) {
        // NerdCharSelect: shade glyphs the selected font lacks, even if a fallback font draws them
        if (fontHasGlyph(c) && s_data()->isPrint(c)) {
            // NerdCharSelect: tint glyphs that mean something else in the font's older Nerd Fonts version
            if (!outdatedNames(c).isEmpty()) {
                const QColor base = qApp->palette().color(QPalette::Base);
                const QColor warning(0xF6, 0x74, 0x00); // Breeze "neutral" orange
                return QVariant(QColor::fromRgbF(base.redF() * 0.7f + warning.redF() * 0.3f,
                                                 base.greenF() * 0.7f + warning.greenF() * 0.3f,
                                                 base.blueF() * 0.7f + warning.blueF() * 0.3f));
            }
            return QVariant(qApp->palette().color(QPalette::Base));
        } else {
            return QVariant(qApp->palette().color(QPalette::Button));
        }
    } else if (role == Qt::ForegroundRole) {
        // NerdCharSelect: dim glyphs drawn with a fallback font
        if (s_data()->isPrint(c) && !fontHasGlyph(c)) {
            return QVariant(qApp->palette().color(QPalette::Disabled, QPalette::Text));
        }
        return QVariant();
    } else if (role == Qt::FontRole) {
        return QVariant(font);
    } else if (role == CharacterRole) {
        return QVariant(c);
    }
    return QVariant();
}

bool KCharSelectItemModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent)
{
    Q_UNUSED(row)
    Q_UNUSED(parent)
    if (action == Qt::IgnoreAction) {
        return true;
    }

    if (!data->hasText()) {
        return false;
    }

    if (column > 0) {
        return false;
    }
    QString text = data->text();
    if (text.isEmpty()) {
        return false;
    }
    // NerdCharSelect: a dropped emoji sequence shows that emoji
    const int emoji = EmojiData::indexOfText(text.trimmed());
    Q_EMIT showCharRequested(emoji != -1 ? EmojiData::id(emoji) : text.toUcs4().at(0));
    return true;
}

void KCharSelectItemModel::setColumnCount(int columns)
{
    if (columns == m_columns) {
        return;
    }
    Q_EMIT layoutAboutToBeChanged();
    m_columns = columns;
    updateCells();
    Q_EMIT layoutChanged();
}

} // namespace NerdCharSelect

#include "moc_kcharselect.cpp"
#include "moc_kcharselect_p.cpp"
