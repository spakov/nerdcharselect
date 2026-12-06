# Nerd Fonts glyph data

`glyphnames.json` comes from the [Nerd Fonts](https://github.com/ryanoasis/nerd-fonts)
project and is pinned to release tag **`v3.5.1`**:
https://github.com/ryanoasis/nerd-fonts/blob/v3.5.1/glyphnames.json

`i_material.sh`, from the same tag, lists the legacy Material Design names
(`nf-mdi-*`) removed in Nerd Fonts 3.0. NerdCharSelect uses it to identify old
glyphs and point to their `nf-md-*` replacements:
https://github.com/ryanoasis/nerd-fonts/blob/v3.5.1/bin/scripts/lib/i_material.sh

Both files are MIT licensed, Copyright (c) 2014 Ryan L McIntyre (see `LICENSES/MIT.txt`).
They hold only glyph names and code points. NerdCharSelect bundles no fonts and no
icon artwork: glyphs are drawn with fonts installed on your system.

At build time, `generate-nerdfonts-data.py` turns them into a C++ include
(`nerdfontsdata_generated.inc` in the build directory). `charselect/nerdfontsdata.cpp`
compiles that in. The files are committed rather than downloaded so builds work
offline, including Flatpak builds.

## Updating

```sh
nerdfonts/update-glyphnames.sh v3.6.0   # any release tag
```

Then update the tag above, rebuild, and run the tests. The tests check
some values from the pinned data (versions, set sizes, specific glyphs), so
expect to update `autotests/nerdfontsdata_test.cpp` too.

If a release adds a new icon set, the generator prints a warning and uses
the name prefix as the set's display name. Add a proper name to `SET_NAMES`
in `generate-nerdfonts-data.py`.
