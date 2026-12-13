/*
 * SPDX-FileCopyrightText: 1999 Reginald Stadlbauer <reggie@kde.org>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <QApplication>
using namespace Qt::Literals::StringLiterals;

#include <QCommandLineParser>

#include <KAboutData>
#include <KCrash>
#include <KLocalizedString>
#include <KIconTheme>
#include <KStyleManager>

#include "nerdcharselect_version.h"
#include "kcharselectdia.h"
#include "charselect/emojidata_p.h"
#include "charselect/nerdfontsdata_p.h"

int main(int argc, char **argv)
{
    KIconTheme::initTheme();

    QApplication app(argc, argv);
    KStyleManager::initStyle();

    KLocalizedString::setApplicationDomain(QByteArrayLiteral("nerdcharselect"));

    KAboutData aboutData(u"nerdcharselect"_s,
                         i18n("NerdCharSelect"),
                         QStringLiteral(NERDCHARSELECT_VERSION_STRING),
                         i18n("Character selector with Nerd Fonts icon names"),
                         KAboutLicense::GPL,
                         QString(),
                         i18n("A fork of KDE's KCharSelect with Nerd Fonts metadata.\n"
                              "Not affiliated with or endorsed by KDE or the Nerd Fonts project."),
                         QString());
    aboutData.setOrganizationDomain("spakov.com");
    aboutData.setDesktopFileName(u"com.spakov.NerdCharSelect"_s);
    aboutData.setHomepage(u"https://github.com/spakov/nerdcharselect"_s);
    aboutData.setBugAddress("https://github.com/spakov/nerdcharselect/issues");

    aboutData.addComponent(i18n("Nerd Fonts glyph names"),
                           i18n("Icon names and code points from the Nerd Fonts project"),
                           NerdCharSelect::NerdFontsData::version(),
                           u"https://www.nerdfonts.com"_s,
                           KAboutLicense::MIT);
    aboutData.addComponent(i18n("Unicode data"),
                           i18n("Character versions (Unicode %1), emoji (Emoji %2) and emoji keywords (CLDR %3), under the Unicode License v3",
                                NerdCharSelect::UnicodeVersions::version(),
                                NerdCharSelect::EmojiData::version(),
                                NerdCharSelect::EmojiData::cldrVersion()),
                           NerdCharSelect::UnicodeVersions::version(),
                           u"https://www.unicode.org"_s,
                           KAboutLicense::Custom);
    aboutData.addComponent(i18n("Nerd Fonts history"),
                           i18n("Glyph names and code points of every Nerd Fonts release from %1 to %2",
                                NerdCharSelect::NerdFontsData::releaseVersion(0),
                                NerdCharSelect::NerdFontsData::version()),
                           NerdCharSelect::NerdFontsData::version(),
                           u"https://github.com/ryanoasis/nerd-fonts"_s,
                           KAboutLicense::MIT);
    aboutData.addComponent(i18n("KCharSelect widget"),
                           i18n("Character table and search from KDE Frameworks KWidgetsAddons, with its Unicode %1 character names",
                                NerdCharSelect::UnicodeVersions::version()),
                           u"6.24.0"_s,
                           u"https://invent.kde.org/frameworks/kwidgetsaddons"_s,
                           KAboutLicense::LGPL_V2);

    aboutData.addAuthor(i18n("Link"), i18n("NerdCharSelect fork maintainer"));

    // Original KCharSelect authors and contributors
    aboutData.addAuthor(i18n("Christoph Feck"), i18n("KF5 port and current maintainer"), u"cfeck@kde.org"_s);
    aboutData.addAuthor(i18n("Daniel Laidig"), i18n("Author and previous maintainer"), u"d.laidig@gmx.de"_s);
    aboutData.addAuthor(i18n("Reginald Stadlbauer"), i18n("Author"), u"reggie@kde.org"_s);

    aboutData.addCredit(i18n("Daniel Laidig"),
                        i18n("New GUI, Unicode information, incremental search,"
                             " and general improvements"),
                        u"d.laidig@gmx.de"_s);
    aboutData.addCredit(i18n("Laurent Montel"), i18n("Porting help"), u"montel@kde.org"_s);
    aboutData.addCredit(i18n("Constantin Berzan"), i18n("Previous maintainer"), u"exit3219@gmail.com"_s);
    aboutData.addCredit(i18n("Nadeem Hasan"), i18n("GUI cleanup and fixes"), u"nhasan@kde.org"_s);
    aboutData.addCredit(i18n("Ryan Cumming"), i18n("GUI cleanup and fixes"), u"bodnar42@phalynx.dhs.org"_s);
    aboutData.addCredit(i18n("Benjamin C. Meyer"), i18n("XMLUI conversion"), u"ben+kcharselect@meyerhome.net"_s);
    aboutData.addCredit(i18n("Bryce Nesbitt"), i18n("RTL support"));

    KAboutData::setApplicationData(aboutData);
    // Installed icon, or the built-in copy when running from the build directory
    app.setWindowIcon(QIcon::fromTheme(u"com.spakov.NerdCharSelect"_s, QIcon(u":/icons/nerdcharselect.svg"_s)));
    KCrash::initialize();

    QCommandLineParser parser;
    aboutData.setupCommandLine(&parser);
    parser.process(app);
    aboutData.processCommandLine(&parser);

    KCharSelectDia *dia = new KCharSelectDia;
    dia->show();

    return app.exec();
}
