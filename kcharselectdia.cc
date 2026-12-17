/*
 * SPDX-FileCopyrightText: 1999 Reginald Stadlbauer <reggie@kde.org>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kcharselectdia.h"
using namespace Qt::Literals::StringLiterals;


#include <QAction>
#include <QApplication>
#include <QActionGroup>
#include <QClipboard>
#include <QCursor>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolTip>
#include <QDesktopServices>
#include <QToolButton>
#include <QUrl>
#include <QDir>
#include <QFontDatabase>
#include <QGridLayout>
#include <QIcon>
#include <QMenu>
#include <QSplitter>
#include <QTextBrowser>
#include <QTextDocumentFragment>

#include <KActionCollection>
#include <KBookmarkManager>
#include <KBookmarkMenu>
#include <KBookmarkOwner>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KStandardAction>
#include <KStandardShortcut>
#include <KToggleAction>
#include <KActionMenu>
#include <KColorSchemeManager>
#include <KColorSchemeMenu>
#include <KMessageWidget>

#include "charselect/emojidata_p.h"
#include "charselect/nerdfontsdata_p.h"

using NerdCharSelect::EmojiData;
using NerdCharSelect::glyphText;

class KCharSelectBookmarkOwner : public KBookmarkOwner
{
public:
    KCharSelectBookmarkOwner(KCharSelectDia *dia)
        : d(dia)
    {
    }
    ~KCharSelectBookmarkOwner() override
    {
    }

    QString currentTitle() const override
    {
        const uint id = d->charSelect->currentCodePoint();
        const char32_t ucs4 = id;
        if (EmojiData::isSequenceId(id) || QChar::isPrint(ucs4)) {
            return glyphText(id) + QLatin1Char(' ') + formatCodePoints(id);
        } else {
            return formatCodePoints(id);
        }
    }

    QUrl currentUrl() const override
    {
        return QUrl(formatCodePoints(d->charSelect->currentCodePoint()));
    }

    void openBookmark(const KBookmark &bm, Qt::MouseButtons, Qt::KeyboardModifiers) override
    {
        // NerdCharSelect: an emoji sequence is bookmarked as "U+1F44B+1F3FB"
        QString c = bm.url().toString(QUrl::PreferLocalFile | QUrl::RemoveScheme);
        if (!c.startsWith(QLatin1String("U+"))) {
            return;
        }
        const QStringList parts = c.mid(2).split(QLatin1Char('+'), Qt::SkipEmptyParts);
        QList<uint> codePoints;
        for (const QString &part : parts) {
            codePoints.append(part.toUInt(nullptr, 16));
        }
        if (codePoints.size() == 1) {
            d->charSelect->setCurrentCodePoint(codePoints.first());
        } else if (codePoints.size() > 1) {
            const int emoji = EmojiData::indexOfText(QString::fromUcs4(reinterpret_cast<const char32_t *>(codePoints.constData()), codePoints.size()));
            if (emoji != -1) {
                d->charSelect->setCurrentCodePoint(EmojiData::id(emoji));
            }
        }
    }

private:
    static QString formatCodePoints(uint id)
    {
        QStringList codes;
        const QList<uint> codePoints = EmojiData::isSequenceId(id) ? EmojiData::codePoints(EmojiData::indexOf(id)) : QList<uint>{id};
        for (uint ucs4 : codePoints) {
            QString c = QString::number(ucs4, 16).toUpper();
            while (c.length() < 4) {
                c.prepend(QLatin1Char('0'));
            }
            codes.append(c);
        }
        return u"U+"_s + codes.join(QLatin1Char('+'));
    }

private:
    KCharSelectDia *d;
};

/******************************************************************/
/* class KCharSelectDia                                           */
/******************************************************************/

//==================================================================
KCharSelectDia::KCharSelectDia(QWidget *parent)
    : KXmlGuiWindow(parent)
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig();
    KConfigGroup gr = config->group(u"General"_s);

    // NerdCharSelect: without a saved font, start with an installed Nerd Font
    const QString nerdFontFamily = NerdCharSelect::NerdFontsData::preferredFontFamily(QFontDatabase::families());
    QFont defaultFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    if (!nerdFontFamily.isEmpty()) {
        defaultFont.setFamily(nerdFontFamily);
    }
    vFont = gr.readEntry("selectedFont", defaultFont);
    vChr = gr.readEntry("char", 33);
    // NerdCharSelect: emoji sequence IDs can change between versions, so sequences are saved as text
    const int savedEmoji = EmojiData::indexOfText(gr.readEntry("emoji", QString()));
    if (savedEmoji != -1) {
        vChr = EmojiData::id(savedEmoji);
    } else if (EmojiData::isSequenceId(vChr) || vChr > QChar::LastValidCodePoint) {
        vChr = 33;
    }
    _rtl = gr.readEntry("rtl", false);

    QWidget *mainWidget = new QWidget(this);
    setCentralWidget(mainWidget);

    grid = new QGridLayout(mainWidget);

    // Add character selection widget from library kdeui
    charSelect = new KCharSelect(mainWidget, actionCollection());
    charSelect->setAllPlanesEnabled(true);
    charSelect->setCurrentCodePoint(vChr);
    charSelect->setCurrentFont(vFont);
    charSelect->resize(charSelect->sizeHint());
    connect(charSelect, &KCharSelect::currentCodePointChanged, this, &KCharSelectDia::charChanged);
    connect(charSelect, &KCharSelect::codePointSelected, this, &KCharSelectDia::activate);

    connect(charSelect, &KCharSelect::currentFontChanged, this, &KCharSelectDia::fontSelected);

    // NerdCharSelect: the emoji font picked in the Fonts tab, if any
    charSelect->setEmojiFontFamily(gr.readEntry("emojiFont", QString()));
    connect(charSelect, &KCharSelect::emojiFontFamilyChanged, this, [](const QString &family) {
        KConfigGroup group = KSharedConfig::openConfig()->group(u"General"_s);
        if (family.isEmpty()) {
            group.deleteEntry("emojiFont");
        } else {
            group.writeEntry("emojiFont", family);
        }
        group.sync();
    });

    // NerdCharSelect: restore the sidebar and the pane sizes
    if (auto *splitter = charSelect->findChild<QSplitter *>(u"splitter"_s)) {
        const QByteArray state = gr.readEntry("splitter", QByteArray());
        if (state.isEmpty() || !splitter->restoreState(state)) {
            splitter->setSizes({240, 600, 400});
        }
    }
    if (QAction *showSidebar = actionCollection()->action(u"show_sidebar"_s)) {
        showSidebar->setChecked(gr.readEntry("sidebar", true));
    }
    grid->addWidget(charSelect, 1, 0, 1, 4);

    // NerdCharSelect: Nerd Fonts glyphs need a Nerd Font to be visible
    if (nerdFontFamily.isEmpty()) {
        auto *noNerdFont = new KMessageWidget(mainWidget);
        noNerdFont->setMessageType(KMessageWidget::Warning);
        noNerdFont->setWordWrap(true);
        noNerdFont->setText(i18n("No Nerd Font is installed, so Nerd Fonts icons can't be displayed. "
                                 "Install one from <a href=\"https://www.nerdfonts.com/font-downloads\">nerdfonts.com</a>; "
                                 "the icon-only \"Symbols Nerd Font\" is enough."));
        connect(noNerdFont, &KMessageWidget::linkActivated, this, [](const QString &link) {
            QDesktopServices::openUrl(QUrl(link));
        });
        grid->addWidget(noNerdFont, 0, 0, 1, 4);
    }

    // Build line editor
    lined = new QLineEdit(mainWidget);
    lined->resize(lined->sizeHint());
    lined->setClearButtonEnabled(true);

    setLineEditFont(vFont);

    connect(lined, &QLineEdit::textChanged, this, &KCharSelectDia::lineEditChanged);

    // NerdCharSelect: what double-click (or Enter) on a character does: add it to
    // the text line, or copy it straight to the clipboard
    auto *activateGroup = new QActionGroup(this);
    QAction *addOnActivate = actionCollection()->addAction(u"double_click_adds"_s);
    addOnActivate->setText(i18n("Double-Click &Adds to Text"));
    addOnActivate->setIconText(i18nc("@action:button what double-click does", "Add to Text"));
    addOnActivate->setIcon(QIcon::fromTheme(u"insert-text"_s));
    addOnActivate->setToolTip(i18n("Double-click or Enter adds the character to the text line"));
    addOnActivate->setCheckable(true);
    activateGroup->addAction(addOnActivate);
    copyOnActivateAction = actionCollection()->addAction(u"double_click_copies"_s);
    copyOnActivateAction->setText(i18n("Double-Click &Copies"));
    copyOnActivateAction->setIconText(i18nc("@action:button what double-click does", "Copy"));
    copyOnActivateAction->setIcon(QIcon::fromTheme(u"edit-copy"_s));
    copyOnActivateAction->setToolTip(i18n("Double-click or Enter copies the character to the clipboard"));
    copyOnActivateAction->setCheckable(true);
    activateGroup->addAction(copyOnActivateAction);
    (gr.readEntry("doubleClickCopies", false) ? copyOnActivateAction : addOnActivate)->setChecked(true);

    auto *activateBox = new QWidget(mainWidget);
    auto *activateLayout = new QHBoxLayout(activateBox);
    activateLayout->setContentsMargins(0, 0, 0, 0);
    activateLayout->setSpacing(0);
    auto *activateLabel = new QLabel(i18nc("@label followed by Add to Text / Copy", "Double-click:"), activateBox);
    activateLayout->addWidget(activateLabel);
    activateLayout->addSpacing(activateLabel->fontMetrics().averageCharWidth());
    for (QAction *modeAction : {addOnActivate, copyOnActivateAction}) {
        auto *button = new QToolButton(activateBox);
        button->setDefaultAction(modeAction);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(false);
        activateLayout->addWidget(button);
    }

    bClip = new QPushButton(i18n("&To Clipboard"), mainWidget);
    bClip->setIcon(QIcon::fromTheme(u"edit-copy"_s));
    bClip->setFixedSize(bClip->sizeHint());
    connect(bClip, &QPushButton::clicked, this, &KCharSelectDia::toClip);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->addWidget(activateBox);
    bottomRow->addWidget(lined, 1);
    bottomRow->addWidget(bClip);
    grid->addLayout(bottomRow, 2, 0, 1, 4);

    // Build menu
    KStandardAction::quit(this, SLOT(close()), actionCollection());

    QAction *action = actionCollection()->addAction(u"copy_clip"_s);
    action->setText(i18n("&To Clipboard"));
    action->setIcon(QIcon::fromTheme(u"edit-copy"_s));
    connect(action, &QAction::triggered, this, &KCharSelectDia::toClip);
    actionCollection()->setDefaultShortcuts(action, KStandardShortcut::shortcut(KStandardShortcut::Copy));

    action = actionCollection()->addAction(u"copy_utf_8"_s);
    action->setText(i18n("To Clipboard &UTF-8"));
    connect(action, &QAction::triggered, this, &KCharSelectDia::toClipUTF8);
    action = actionCollection()->addAction(u"copy_html"_s);
    action->setText(i18n("To Clipboard &HTML"));
    connect(action, &QAction::triggered, this, &KCharSelectDia::toClipHTML);

    // NerdCharSelect: copy the Nerd Fonts class name of the current character
    copyNerdFontsNameAction = actionCollection()->addAction(u"copy_nf_name"_s);
    copyNerdFontsNameAction->setText(i18n("Copy &Nerd Fonts Name"));
    connect(copyNerdFontsNameAction, &QAction::triggered, this, &KCharSelectDia::copyNerdFontsName);
    actionCollection()->setDefaultShortcut(copyNerdFontsNameAction, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    copyNerdFontsNameAction->setEnabled(NerdCharSelect::NerdFontsData::contains(vChr));

    // NerdCharSelect: copy as escape sequences (same text as "To Clipboard")
    auto *copyAsMenu = new KActionMenu(i18n("Copy &As"), this);
    copyAsMenu->setPopupMode(QToolButton::InstantPopup);
    actionCollection()->addAction(u"copy_as"_s, copyAsMenu);
    const auto escapeFormats = NerdCharSelect::CharEscapes::formats();
    for (const auto format : escapeFormats) {
        // '&' would be taken as a mnemonic marker
        auto *formatAction = new QAction(NerdCharSelect::CharEscapes::label(format).replace(u'&', u"&&"_s), copyAsMenu);
        connect(formatAction, &QAction::triggered, this, [this, format] {
            copyEscaped(format);
        });
        copyAsMenu->addAction(formatAction);
    }

    action = actionCollection()->addAction(u"from_clip"_s);
    action->setText(i18n("&From Clipboard"));
    action->setIcon(QIcon::fromTheme(u"edit-paste"_s));
    connect(action, &QAction::triggered, this, &KCharSelectDia::fromClip);
    actionCollection()->setDefaultShortcuts(action, KStandardShortcut::shortcut(KStandardShortcut::Paste));
    action = actionCollection()->addAction(u"from_clip_utf8"_s);
    action->setText(i18n("From Clipboard UTF-8"));
    connect(action, &QAction::triggered, this, &KCharSelectDia::fromClipUTF8);

    i18n("From Clipboard HTML"); // Intended for future use

    action = actionCollection()->addAction(u"flip"_s);
    action->setText(i18n("&Flip Text"));
    connect(action, &QAction::triggered, this, &KCharSelectDia::flipText);

    action = new KToggleAction(i18n("&Reverse Direction"), this);
    action->setChecked(_rtl);
    actionCollection()->addAction(u"rtl"_s, action);
    connect(action, &QAction::toggled, this, &KCharSelectDia::setRtl);

    charSelect->setFocus();

    if (_rtl)
        lined->setAlignment(Qt::AlignRight);
    else
        lined->setAlignment(Qt::AlignLeft);

    // Load themes
    KColorSchemeManager *manager = KColorSchemeManager::instance();
    auto *colorSelectionMenu = KColorSchemeMenu::createMenu(manager, this);
    colorSelectionMenu->menu()->setTitle(i18n("&Window Color Scheme"));
    actionCollection()->addAction(u"colorscheme_menu"_s, colorSelectionMenu);

    QString filename = QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"nerdcharselect/bookmarks.xml"_s);
    if (filename.isEmpty()) {
        filename = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/nerdcharselect"_s;
        QDir().mkpath(filename);
        filename += u"/bookmarks.xml"_s;
    }

    bookmarkManager = new KBookmarkManager(filename, this);

    action = actionCollection()->addAction(u"bookmarks"_s);
    action->setText(i18n("Bookmarks"));
    QMenu *bmmenu = new QMenu(this);
    action->setMenu(bmmenu);

    KBookmarkMenu *bm = new KBookmarkMenu(bookmarkManager, new KCharSelectBookmarkOwner(this), bmmenu);
    actionCollection()->addActions(bmmenu->actions());

    bm->setParent(this);

    setupGUI(ToolBar | Keys | Save | Create);
}

//==================================================================
void KCharSelectDia::closeEvent(QCloseEvent *event)
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig();
    KConfigGroup gr = config->group(u"General"_s);

    gr.writeEntry("selectedFont", vFont);
    if (EmojiData::isSequenceId(vChr)) {
        gr.writeEntry("char", 33u);
        gr.writeEntry("emoji", glyphText(vChr));
    } else {
        gr.writeEntry("char", (uint)vChr);
        gr.deleteEntry("emoji");
    }
    gr.writeEntry("rtl", _rtl);
    gr.writeEntry("doubleClickCopies", copyOnActivateAction->isChecked());
    if (auto *splitter = charSelect->findChild<QSplitter *>(u"splitter"_s)) {
        gr.writeEntry("splitter", splitter->saveState());
    }
    if (QAction *showSidebar = actionCollection()->action(u"show_sidebar"_s)) {
        gr.writeEntry("sidebar", showSidebar->isChecked());
    }

    KXmlGuiWindow::closeEvent(event);
}

//==================================================================
void KCharSelectDia::charChanged(char32_t _chr)
{
    vChr = _chr;
    if (copyNerdFontsNameAction) {
        copyNerdFontsNameAction->setEnabled(NerdCharSelect::NerdFontsData::contains(_chr));
    }
}

//==================================================================
// NerdCharSelect: like the grid, draw a Nerd Font with its Propo sibling, so an
// icon doesn't overlap the character after it
void KCharSelectDia::setLineEditFont(const QFont &font)
{
    lined->setFont(KCharSelect::drawingFont(font));
}

//==================================================================
void KCharSelectDia::fontSelected(const QFont &_font)
{
    setLineEditFont(_font);

    vFont = _font;
}

//==================================================================
void KCharSelectDia::add(char32_t _chr)
{
    charChanged(_chr);

    QString str = lined->text();
    const int pos = lined->cursorPosition();
    const QString text = glyphText(_chr); // NerdCharSelect: may be an emoji sequence
    str.insert(pos, text);
    lined->setText(str);
    lined->setCursorPosition(pos + text.size());
}

//==================================================================
void KCharSelectDia::activate(char32_t _chr)
{
    if (!copyOnActivateAction->isChecked()) {
        add(_chr);
        return;
    }
    charChanged(_chr);
    const QString text = glyphText(_chr); // NerdCharSelect: may be an emoji sequence
    setClipboardText(text);
    QToolTip::showText(QCursor::pos(), i18nc("@info:tooltip %1 is a character", "Copied %1", text), charSelect);
}

//==================================================================
QString KCharSelectDia::stringToCopy()
{
    // Copy selected text from the detail panel if available
    QTextBrowser *detailBrowser = charSelect->findChild<QTextBrowser *>();
    if (detailBrowser) {
        QString selectedText = detailBrowser->textCursor().selection().toPlainText();
        if (!selectedText.isEmpty()) {
            return selectedText;
        }
    }

    // Fall back to line edit
    QString lineEditText = lined->text();
    if (!lineEditText.isEmpty()) {
        return lineEditText;
    }

    // Fall back to the current character (NerdCharSelect: or emoji sequence)
    return glyphText(vChr);
}

//==================================================================
void KCharSelectDia::toClip()
{
    setClipboardText(stringToCopy());
}

//==================================================================
void KCharSelectDia::setClipboardText(const QString &text)
{
    QClipboard *cb = QApplication::clipboard();
    cb->setText(text, QClipboard::Clipboard);
    cb->setText(text, QClipboard::Selection);
}

//==================================================================
void KCharSelectDia::copyNerdFontsName()
{
    const QString name = NerdCharSelect::NerdFontsData::primaryClassName(vChr);
    if (!name.isEmpty()) {
        setClipboardText(name);
    }
}

//==================================================================
void KCharSelectDia::copyEscaped(NerdCharSelect::CharEscapes::Format format)
{
    setClipboardText(NerdCharSelect::CharEscapes::escape(stringToCopy(), format));
}

//==================================================================
// UTF-8 is rapidly becoming the favored 8-bit encoding for
// Unicode (iso10646-1).
//
void KCharSelectDia::toClipUTF8()
{
    QString str = stringToCopy();
    QClipboard *cb = QApplication::clipboard();
    cb->setText(QLatin1String(str.toUtf8()));
}

//==================================================================
//  Put valid HTML 4.0 into the clipboard.  Valid ISO-8859-1 Latin 1
//  characters are left undisturbed.  Everything else, including the
//  "c0 control characters" often used by Windows, are clipped
//  as a HTML entity.
//
void KCharSelectDia::toClipHTML()
{
    QString str = stringToCopy();
    QClipboard *cb = QApplication::clipboard();

    // NerdCharSelect: one entity per code point, not per UTF-16 unit, so emoji
    // and other non-BMP characters don't become surrogate halves
    QString html;
    const QList<uint> codePoints = str.toUcs4();
    for (uint c : codePoints) {
        if (c < 256 && QChar(c).toLatin1() && (c < 128 || c >= 128 + 32)) {
            html.append(QChar(c));
        } else {
            html.append(QString::asprintf("&#x%x;", c));
        }
    }
    cb->setText(html);
}

//==================================================================
//
void KCharSelectDia::fromClip()
{
    QClipboard *cb = QApplication::clipboard();
    lined->setText(cb->text());
}

//==================================================================
// UTF-8 is rapidly becoming the favored 8-bit encoding for
// Unicode (iso10646-1).  This function is handy for decoding
// UTF-8 found in legacy applications, consoles, filenames, webpages,
// etc.
//
void KCharSelectDia::fromClipUTF8()
{
    QClipboard *cb = QApplication::clipboard();
    const QString str = cb->text();

    lined->setText(str.fromUtf8(str.toLatin1()));
}

//==================================================================
//  Reverse the text held in the line edit buffer.  This is crucial
//  for dealing with visual vs. logical representations of
//  right to left languages, and handy for working around all
//  manner of legacy character order issues.
//
void KCharSelectDia::flipText()
{
    QString input;
    QString output;
    int i;

    input = lined->text();
    const int nbLength = input.length();
    for (i = 0; i < nbLength; ++i) {
        output.prepend(input.at(i));
    }
    lined->setText(output);
}

//==================================================================
void KCharSelectDia::setRtl(bool rtl)
{
    _rtl = rtl;
    if (_rtl)
        lined->setAlignment(Qt::AlignRight);
    else
        lined->setAlignment(Qt::AlignLeft);
}

//==================================================================
void KCharSelectDia::lineEditChanged()
{
    if (_rtl) {
        if (lined->cursorPosition())
            lined->setCursorPosition(lined->cursorPosition() - 1);
    }
}

#include "moc_kcharselectdia.cpp"
