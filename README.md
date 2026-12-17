# NerdCharSelect

A KDE character selector that understands [Nerd Fonts](https://www.nerdfonts.com).
It is a fork of KDE's [KCharSelect](https://invent.kde.org/utilities/kcharselect).
Alongside normal Unicode browsing, it identifies Private Use Area glyphs by
their Nerd Fonts names (e.g. `nf-md-github`) and icon sets, browses emoji
(including skin tone, flag and ZWJ sequences) in your color emoji font, and
tracks which Unicode, emoji and Nerd Fonts version everything arrived in.

Source and issues: <https://github.com/spakov/nerdcharselect>

NerdCharSelect is not affiliated with or endorsed by KDE or the Nerd Fonts project.

## Features

- A sidebar, like System Settings', with Nerd Fonts (one entry per icon set),
  Emoji, Unicode and Versions, and how many characters each holds. Selecting a
  section shows all its blocks, each under a header. View → Show Sidebar (F9) hides it.
- One search field at the top of the sidebar: typing filters the sidebar
  (`devicons`, `emoji 17`, `cyrillic`) and searches characters, listed under
  "Characters matching …". Search by Nerd Fonts class name or set name
  (`github`, `nf-md-github`, `pomicons`), Unicode name, code point, emoji name or
  keyword, or paste a character or emoji
- Info panel with every class name for a glyph, and identification of legacy
  `nf-mdi-*` glyphs removed in Nerd Fonts 3.0, with links to their replacements
- A Fonts tab in the sidebar:
  - Installed fonts grouped by name (Noto Sans › Arabic, Mono › CJK JP…; Monofur
    Nerd Font › Mono, Propo), with their styles
  - Badges for Nerd Fonts version, color, variable, bitmap, Type 1 and WOFF/WOFF2
    fonts; details (file, format, foundry) in the tooltip
  - Filter by name, or to color, monospaced, variable or Nerd Fonts fonts, or to
    fonts that have the selected character
  - Hover a font to preview the table in it; click to use it, including a
    particular style. Right-click a color font to use it for emoji.
  - A panel below the list about the picked font: a sample in the font itself;
    for Nerd Fonts, Nerd Fonts' description of it, the original font and version
    it was patched from and what its variant (no suffix, Mono, Propo) does; what
    the font says about itself (designer, maker, version, copyright, license);
    and notable OpenType features (ligatures, stylistic sets, character variants…)
- "Fonts with This Character" in the info panel, each drawn in that font
- Emoji use the system's emoji font (fontconfig's `emoji` alias) unless you pick another
- A "Double-click:" switch next to the text line: **Add to Text** (the classic
  compose-then-copy) or **Copy**, which puts the character straight on the
  clipboard. Enter and Space follow it too; it's remembered between runs.
- A Favorites tab in the sidebar, replacing KCharSelect's bookmarks (which are
  imported once):
  - Star a character or emoji with Ctrl+D, Edit → Favorite, right-click, or
    "Add to favorites" in the info panel. It goes into the folder you're looking at.
  - Folders, nested as deep as you like: right-click to add, rename or delete
    them, drag them to rearrange, and drag characters from the table onto one
    to file them there. A character can be in several folders.
  - Clicking a folder shows its favorites, then each folder below it under a
    header. Right-click a favorite to move it earlier or later, or to file it in
    another folder. With double-click set to Copy, this makes a quick picker.
  - Nerd Fonts icons are saved with their name. If a Nerd Fonts update moves a
    name, the favorite follows it and is listed under "Changed since you
    starred them" until you accept it; removed names are flagged the same way.
  - Saved in `favorites.json` in the app's data folder
- Edit → Copy Nerd Fonts Name (Ctrl+Shift+C), and Edit → Copy As for escape
  sequences (Python/C/Bash, JSON/JavaScript, Rust/Swift/Lua, UTF-8 bytes, CSS)
- An "Emoji" section with one block per emoji group and a header row per
  subgroup, drawn with your color emoji font. Emoji sequences are first-class:
  select, copy, search (by CLDR name and keywords, or by pasting one) and star them.
  Emoji your emoji font can't draw as one glyph are dimmed.
- Versions everywhere:
  - The info panel says which Unicode version added a character, which emoji
    version added an emoji, and which Nerd Fonts release added a glyph.
  - Nerd Fonts history back to v1.1.0: where a glyph was before it moved, and
    which names used to be at a code point (e.g. U+E70A was `nf-dev-github`
    until 3.2.1 and is `nf-dev-algolia` since 3.3.0).
  - The selected font's Nerd Fonts version is read from the font. Glyphs that
    mean something else in that version are tinted, and the info panel says what
    the font has there.
  - "Unicode Versions", "Emoji Versions" and "Nerd Fonts Releases" sections list
    what each version added, plus the code points that are no longer in Nerd Fonts.

## Building

Requires Qt 6, KDE Frameworks 6 (CoreAddons, Crash, I18n,
WidgetsAddons, XmlGui, ConfigWidgets, IconThemes), extra-cmake-modules and
Python 3 (to generate the Nerd Fonts data at build time). fontconfig is
recommended: without it, the Fonts tab knows only what Qt does (families,
styles, monospace), and there is no per-character font coverage.

Glyphs are drawn with your installed fonts. On first start NerdCharSelect
picks an installed Nerd Font (preferring the icon-only "Symbols Nerd Font")
and warns if there is none. Glyphs the selected font lacks are dimmed.
A Nerd Font without a variant suffix gives each icon a one-cell advance and
lets it spill over, as a terminal wants, so the grid, the text line and the
details pane draw it with its Propo sibling when installed from the same Nerd
Fonts release: same icons, centered in their cells and not overlapping the
next character. Missing-glyph dimming and version highlighting still check the
font you picked. Pick the Mono or Propo variant to see that one as is.
Emoji are drawn with the first installed color emoji font of Noto Color Emoji,
Twemoji, Apple Color Emoji, Segoe UI Emoji and a few others.

```sh
cmake -B build -G Ninja
cmake --build build
./build/bin/nerdcharselect
ctest --test-dir build   # set QT_QPA_PLATFORM=offscreen when no display is available
```

Flatpak (KDE runtime 6.11):

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.flatpak.Builder org.kde.Sdk//6.11 org.kde.Platform//6.11
flatpak run org.flatpak.Builder --user --install --force-clean build-flatpak .flatpak-manifest.json
flatpak run com.spakov.NerdCharSelect
```

The Flatpak sees the host's system and user fonts, so Nerd Fonts installed
on the host are available inside it.

## Upstream

The `upstream` remote tracks https://invent.kde.org/utilities/kcharselect.

## License

- Application code: GPL-2.0-or-later (inherited from KCharSelect), see `LICENSES/`.
- `charselect/`: the KCharSelect widget, vendored from KDE Frameworks
  KWidgetsAddons under LGPL-2.0-or-later, plus Unicode data under the Unicode
  License v3. See `charselect/UPSTREAM.md`.
- `nerdfonts/glyphnames.json`, `nerdfonts/i_material.sh`, `nerdfonts/history.tsv`
  and `nerdfonts/fonts.json`: Nerd Fonts glyph names and font descriptions under the MIT License, Copyright (c) 2014 Ryan L McIntyre.
  See `nerdfonts/README.md`.
- `unicode/`: Unicode 18.0 ages, Emoji 18.0 data and CLDR 49 emoji keywords
  under the Unicode License v3. No emoji images are included. See `unicode/README.md`.
- Original KCharSelect authors and contributors are credited in the About dialog
  and in the git history.
