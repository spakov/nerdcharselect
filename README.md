# NerdCharSelect

A KDE character selector that understands [Nerd Fonts](https://www.nerdfonts.com).
It is a fork of KDE's [KCharSelect](https://invent.kde.org/utilities/kcharselect).
Alongside normal Unicode browsing, it identifies Private Use Area glyphs by
their Nerd Fonts names (e.g. `nf-md-github`) and icon sets.

Source and issues: <https://github.com/spakov/nerdcharselect>

NerdCharSelect is not affiliated with or endorsed by KDE or the Nerd Fonts project.

## Features

- A "Nerd Fonts" section with one block per icon set, next to normal Unicode browsing
- Search by Nerd Fonts class name or set name (`github`, `nf-md-github`, `pomicons`)
- Info panel with every class name for a glyph, and identification of legacy
  `nf-mdi-*` glyphs removed in Nerd Fonts 3.0, with links to their replacements
- Edit → Copy Nerd Fonts Name (Ctrl+Shift+C), and Edit → Copy As for escape
  sequences (Python/C/Bash, JSON/JavaScript, Rust/Swift/Lua, UTF-8 bytes, CSS)

## Building

Requires Qt 6, KDE Frameworks 6 (Bookmarks, CoreAddons, Crash, I18n,
WidgetsAddons, XmlGui, ConfigWidgets, IconThemes), extra-cmake-modules and
Python 3 (to generate the Nerd Fonts data at build time).

Glyphs are drawn with your installed fonts. On first start NerdCharSelect
picks an installed Nerd Font (preferring the icon-only "Symbols Nerd Font
Mono") and warns if there is none. Glyphs the selected font lacks are dimmed.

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
- `nerdfonts/glyphnames.json`: Nerd Fonts glyph names under the MIT License,
  Copyright (c) 2014 Ryan L McIntyre. See `nerdfonts/README.md`.
- Original KCharSelect authors and contributors are credited in the About dialog
  and in the git history.
