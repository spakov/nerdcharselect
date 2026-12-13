/*
    This file is part of the KDE libraries
    SPDX-FileCopyrightText: 1999 Reginald Stadlbauer <reggie@kde.org>
    SPDX-FileCopyrightText: 2017 Harald Sitter <sitter@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "kcharselect.h"
#include "emojidata_p.h"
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
#include <QLineEdit>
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

// NerdCharSelect: the installed color emoji font, or an empty string
static QString emojiFontFamily()
{
    static const QString family = EmojiData::preferredFontFamily(QFontDatabase::families());
    return family;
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
        int block = -1; // NerdCharSelect: the block it was shown in, such as an emoji group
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
    QComboBox *sectionCombo = nullptr;
    QComboBox *blockCombo = nullptr;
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
    void sectionSelected(int index);
    void blockSelected(int index);
    void searchEditChanged();
    void search();
    void linkClicked(QUrl url);
    void showBlock(int block); // NerdCharSelect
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
    QTableView::setFont(_font);
    d->font = _font;
    // NerdCharSelect: emoji are drawn at the same size with the color emoji font
    d->emojiFont = _font;
    if (!emojiFontFamily().isEmpty()) {
        d->emojiFont.setFamilies({emojiFontFamily()});
        d->emojiFont.setStyleStrategy(QFont::NoFontMerging);
    }
    if (d->model) {
        d->model->setFont(_font, d->emojiFont);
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
    d->model = new KCharSelectItemModel(layout, d->font, d->emojiFont, this);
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

    QFontMetrics fontMetrics(font);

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

void KCharSelect::initWidget(const Controls controls, QObject *actionParent)
{
    d->actionParent = actionParent;

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    if (SearchLine & controls) {
        QHBoxLayout *searchLayout = new QHBoxLayout();
        mainLayout->addLayout(searchLayout);
        d->searchLine = new QLineEdit(this);
        searchLayout->addWidget(d->searchLine);
        d->searchLine->setPlaceholderText(tr("Enter a search term or character…", "@info:placeholder"));
        d->searchLine->setClearButtonEnabled(true);
        d->searchLine->setToolTip(tr("Enter a search term or character here", "@info:tooltip"));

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
            d->search();
        });
    }

    if ((SearchLine & controls) && ((FontCombo & controls) || (FontSize & controls) || (BlockCombos & controls))) {
        QFrame *line = new QFrame(this);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        mainLayout->addWidget(line);
    }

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

    d->sectionCombo = new QComboBox(this);
    d->sectionCombo->setObjectName(QStringLiteral("sectionCombo"));
    d->sectionCombo->setToolTip(tr("Select a category", "@info:tooltip"));
    comboLayout->addWidget(d->sectionCombo);
    d->blockCombo = new QComboBox(this);
    d->blockCombo->setObjectName(QStringLiteral("blockCombo"));
    d->blockCombo->setToolTip(tr("Select a block to be displayed", "@info:tooltip"));
    d->blockCombo->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    comboLayout->addWidget(d->blockCombo, 1);
    QStringList sectionList = s_data()->sectionList();
    d->sectionCombo->addItems(sectionList);
    d->blockCombo->setMinimumWidth(QFontMetrics(QWidget::font()).averageCharWidth() * 25);

    connect(d->sectionCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        d->sectionSelected(index);
    });

    connect(d->blockCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        d->blockSelected(index);
    });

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
        d->fontSelected();
    });
    connect(d->fontSizeSpinBox, &QSpinBox::valueChanged, this, [this]() {
        d->fontSelected();
    });

    if ((HistoryButtons & controls) || (FontCombo & controls) || (FontSize & controls) || (BlockCombos & controls)) {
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
    if (!(BlockCombos & controls)) {
        d->sectionCombo->hide();
        d->blockCombo->hide();
    }

    QSplitter *splitter = new QSplitter(this);
    if ((CharacterTable & controls) || (DetailBrowser & controls)) {
        mainLayout->addWidget(splitter);
    } else {
        splitter->hide();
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

    setFocusPolicy(Qt::StrongFocus);
    if (SearchLine & controls) {
        setFocusProxy(d->searchLine);
    } else {
        setFocusProxy(d->charTable);
    }

    d->sectionSelected(1); // this will also call blockSelected(0)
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
    d->fontCombo->setCurrentFont(_font);
    d->fontSizeSpinBox->setValue(_font.pointSize());
    d->fontSelected();
}

void KCharSelect::setAllPlanesEnabled(bool all)
{
    d->allPlanesEnabled = all;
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
    int block = s_data()->preferredBlockIndex(c); // NerdCharSelect: open Nerd Fonts glyphs in their icon set
    int section = s_data()->sectionIndex(block);
    d->sectionCombo->setCurrentIndex(section);
    int index = d->blockCombo->findData(block);
    if (index != -1) {
        d->blockCombo->setCurrentIndex(index);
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
    item.block = blockCombo->currentData().isValid() ? blockCombo->currentData().toInt() : -1;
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
        // NerdCharSelect: go back to the block it was in, if it is still there
        if (item.block >= 0 && s_data()->blockContents(item.block).contains(item.c)) {
            showBlock(item.block);
            charTable->setChar(item.c);
        } else {
            q->setCurrentCodePoint(item.c);
        }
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
    QFont font = fontCombo->currentFont();
    font.setPointSize(fontSizeSpinBox->value());
    charTable->setFont(font);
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
    if (searchMode || sectionCombo->currentIndex() == 0) {
        // we are in search mode or all characters are shown. make the two comboboxes show the section & block for this character (only the blockCombo for the
        // all characters mode).
        //(when we are not in search mode nor in the all characters mode the current character always belongs to the current section & block.)
        // NerdCharSelect: in search mode, show Nerd Fonts glyphs in their icon set
        int block = searchMode ? s_data()->preferredBlockIndex(c) : s_data()->blockIndex(c);
        if (searchMode) {
            int section = s_data()->sectionIndex(block);
            sectionCombo->setCurrentIndex(section);
        }
        int index = blockCombo->findData(block);
        if (index != -1) {
            blockCombo->setCurrentIndex(index);
        }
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
    const QFont displayFont = drawnAsEmoji ? charTable->emojiFont() : charTable->font();
    const QList<uint> codePoints = sequence ? EmojiData::codePoints(emoji) : QList<uint>{c};

    QString html = QLatin1String("<p>") + tr("Character:") + QLatin1Char(' ') + s_data()->display(c, displayFont) + QLatin1Char(' ');
    QStringList codes;
    for (uint cp : codePoints) {
        codes.append(s_data()->formatCode(cp));
    }
    html += codes.join(QLatin1Char(' ')) + QLatin1String("<br />");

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

void KCharSelectPrivate::sectionSelected(int index)
{
    blockCombo->clear();
    QList<uint> chars;
    const QList<int> blocks = s_data()->sectionContents(index);
    for (int block : blocks) {
        if (!allPlanesEnabled) {
            const QList<uint> contents = s_data()->blockContents(block);
            if (!contents.isEmpty() && QChar::requiresSurrogates(contents.at(0))) {
                continue;
            }
        }
        blockCombo->addItem(s_data()->blockName(block), QVariant(block));
        if (index == 0) {
            chars << s_data()->blockContents(block);
        }
    }
    if (index == 0) {
        charTable->setContents(chars);
        updateCurrentChar(charTable->chr());
    } else {
        blockCombo->setCurrentIndex(0);
    }
}

void KCharSelectPrivate::blockSelected(int index)
{
    if (index == -1) {
        // the combo box has been cleared and is about to be filled again (because the section has changed)
        return;
    }
    if (searchMode) {
        // we are in search mode, so don't fill the table with this block.
        return;
    }
    int block = blockCombo->itemData(index).toInt();
    if (sectionCombo->currentIndex() == 0 && block == s_data()->blockIndex(charTable->chr())) {
        // the selected block already contains the selected character
        return;
    }
    // NerdCharSelect: extra blocks have group headers and may show emoji
    const BlockLayout layout = s_data()->blockLayout(block);
    if (sectionCombo->currentIndex() > 0) {
        charTable->setContents(layout);
    }
    Q_EMIT q->displayedCharsChanged();
    if (!layout.chars.isEmpty()) {
        charTable->setChar(layout.chars.first());
    }
}

void KCharSelectPrivate::showBlock(int block)
{
    const int section = s_data()->sectionIndex(block);
    sectionCombo->setCurrentIndex(section);
    const int index = blockCombo->findData(block);
    if (index != -1) {
        blockCombo->setCurrentIndex(index);
    }
}

void KCharSelectPrivate::searchEditChanged()
{
    if (searchLine->text().isEmpty()) {
        sectionCombo->setEnabled(true);
        blockCombo->setEnabled(true);

        // upon leaving search mode, keep the same character selected
        searchMode = false;
        uint c = charTable->chr();
        bool oldHistoryEnabled = historyEnabled;
        historyEnabled = false;
        blockSelected(blockCombo->currentIndex());
        historyEnabled = oldHistoryEnabled;
        q->setCurrentCodePoint(c);
    } else {
        sectionCombo->setEnabled(false);
        blockCombo->setEnabled(false);

        int length = searchLine->text().length();
        if (length >= 3) {
            search();
        }
    }
}

void KCharSelectPrivate::search()
{
    if (searchLine->text().isEmpty()) {
        return;
    }
    searchMode = true;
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

KCharSelectItemModel::KCharSelectItemModel(const BlockLayout &layout, const QFont &font, const QFont &emojiFont, QObject *parent)
    : QAbstractTableModel(parent)
    , m_layout(layout)
    , m_font(font)
    , m_rawFont(QRawFont::fromFont(font))
    , m_emojiFont(emojiFont)
    , m_fontRelease(outdatedFontRelease(font))
{
    m_columns = qMax(1, int(layout.chars.size()));
    updateCells();
}

void KCharSelectItemModel::setFont(const QFont &font, const QFont &emojiFont)
{
    beginResetModel();
    m_font = font;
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
    const QFont &font = usesEmojiFont(c) ? m_emojiFont : m_font;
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
