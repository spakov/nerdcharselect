#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Link
# SPDX-License-Identifier: GPL-2.0-or-later
"""Convert Nerd Fonts' glyphnames.json into a C++ include for NerdFontsData.

Usage: generate-nerdfonts-data.py <glyphnames.json> <i_material.sh> <history.tsv> <output.inc>

The output defines, inside namespace NerdCharSelect::NerdFontsGenerated:
  kVersion  - Nerd Fonts release the data comes from
  kSets     - icon sets, sorted by display name
  kNames    - NUL-separated glyph names without the "nf-" prefix
  kGlyphs   - {code point, set index, offset into kNames}, sorted by code
              point and then name; a code point can have several entries
  kLegacy   - legacy Material Design names (nf-mdi-*) removed in Nerd Fonts 3.0:
              {old code point, offset into kNames, replacement code point or 0},
              sorted by old code point. The replacement is the nf-md-* glyph
              with the same name, if there is one.
  kReleases - releases covered by history.tsv, oldest first: {version, date}
  kPrefixSets - {name prefix, set display name} for every prefix in the
              history, including removed sets
  kHistory  - {code point, offset into kNames, first release, last release}:
              a name at a code point in releases first..last (indexes into
              kReleases), sorted by code point, then first release
"""

import json
import re
import sys

# Display names for glyph name prefixes. Several prefixes can share a set,
# which merges them into one block in the UI.
SET_NAMES = {
    "cod": "Codicons",
    "custom": "Nerd Fonts Custom",
    "dev": "Devicons",
    "extra": "Progress Indicators",
    "fa": "Font Awesome",
    "fae": "Font Awesome Extension",
    "iec": "IEC Power Symbols",
    "indent": "Indentation",
    "indentation": "Indentation",
    "linux": "Font Logos",
    "md": "Material Design Icons",
    "oct": "Octicons",
    "pl": "Powerline Symbols",
    "ple": "Powerline Extra Symbols",
    "pom": "Pomicons",
    "seti": "Seti-UI",
    "weather": "Weather Icons",
}

# Prefixes only found in older releases (history.tsv)
REMOVED_SET_NAMES = {
    "mdi": "Material Design Icons (legacy nf-mdi)",
}


def cpp_string(s):
    # Names are restricted to [a-z0-9_-] (checked below), so no escaping is needed
    return '"' + s + '\\0"'


def read_legacy(path):
    """Parse i_material.sh lines like: i='<glyph>' i_mdi_name=$i"""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    entries = re.findall(r"^i='(.)' i_mdi_(\w+)=\$i$", text, re.M | re.ASCII)
    expected = sum(1 for line in text.splitlines() if line.startswith("i='"))
    if not entries or len(entries) != expected:
        sys.exit(f"{path}: parsed {len(entries)} of {expected} glyph lines")
    return [(ord(char), "mdi-" + name) for char, name in entries]


def read_history(path, version, current):
    releases, rows = [], []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            fields = line.rstrip("\n").split("\t")
            if fields[0] == "release" and len(fields) == 3:
                releases.append((fields[1].lstrip("v"), fields[2]))
            elif fields[0] == "glyph" and len(fields) == 5:
                rows.append((fields[1], int(fields[2], 16), fields[3].lstrip("v"), fields[4].lstrip("v")))
            else:
                sys.exit(f"{path}: unexpected line {line!r}")
    index = {v: i for i, (v, _) in enumerate(releases)}
    if not releases or releases[-1][0] != version:
        sys.exit(f"{path}: newest release is not {version}; run nerdfonts/update-history.py v{version}")
    history = [(code, name, index[first], index[last]) for name, code, first, last in rows]
    latest = {(name, code) for code, name, _, last in history if last == len(releases) - 1}
    if latest != {(name, code) for name, code in current.items()}:
        sys.exit(f"{path}: newest release doesn't match glyphnames.json")
    if len(releases) > 0xFF:
        sys.exit(f"{path}: too many releases for HistoryEntry")
    history.sort(key=lambda h: (h[0], h[2], h[1]))
    return releases, history


def main(argv):
    if len(argv) != 5:
        sys.exit(__doc__)
    with open(argv[1], encoding="utf-8") as f:
        data = json.load(f)

    version = data.pop("METADATA", {}).get("version")
    if not version:
        sys.exit("glyphnames.json: missing METADATA.version")

    glyphs = []
    for key, value in data.items():
        if not all(c.isascii() and (c.isalnum() or c in "-_") for c in key) or "-" not in key:
            sys.exit(f"glyphnames.json: unexpected glyph name {key!r}")
        prefix = key.split("-", 1)[0]
        set_name = SET_NAMES.get(prefix)
        if set_name is None:
            # A new icon set appeared upstream: still usable, just not prettily named
            set_name = prefix.capitalize()
            print(f"warning: no display name for Nerd Fonts prefix {prefix!r}, using {set_name!r}", file=sys.stderr)
        code = int(value["code"], 16)
        if not 0 < code <= 0x10FFFF:
            sys.exit(f"glyphnames.json: invalid code point for {key!r}")
        glyphs.append((code, key, set_name))

    set_names = sorted({g[2] for g in glyphs}, key=str.casefold)
    set_index = {name: i for i, name in enumerate(set_names)}
    glyphs.sort(key=lambda g: (g[0], g[1]))

    out = []
    out.append("// Generated by nerdfonts/generate-nerdfonts-data.py from glyphnames.json. Do not edit.")
    out.append("// Nerd Fonts glyph names: MIT License, Copyright (c) 2014 Ryan L McIntyre")
    out.append("")
    out.append("namespace NerdCharSelect::NerdFontsGenerated")
    out.append("{")
    out.append(f'static constexpr char kVersion[] = "{version}";')
    out.append("")
    out.append("static constexpr const char *kSets[] = {")
    out.extend(f'    "{name}",' for name in set_names)
    out.append("};")
    out.append("")

    offsets = []
    offset = 0
    current = {key: code for code, key, _ in glyphs}
    legacy = sorted(read_legacy(argv[2]))
    legacy_offsets = []
    releases, history = read_history(argv[3], version, current)
    name_offsets = {}

    out.append("static constexpr char kNames[] =")
    def intern(key):
        nonlocal offset
        if key not in name_offsets:
            if not all(c.isascii() and (c.isalnum() or c in "-_") for c in key):
                sys.exit(f"unexpected glyph name {key!r}")
            name_offsets[key] = offset
            offset += len(key) + 1
            out.append("    " + cpp_string(key))
        return name_offsets[key]

    for _, key, _ in glyphs:
        offsets.append(intern(key))
    for _, key in legacy:
        legacy_offsets.append(intern(key))
    history_offsets = [intern(name) for _, name, _, _ in history]
    out.append("    ;")
    out.append("")
    out.append("static constexpr GlyphEntry kGlyphs[] = {")
    for (code, _, set_name), name_offset in zip(glyphs, offsets):
        out.append(f"    {{0x{code:X}, {set_index[set_name]}, {name_offset}}},")
    out.append("};")
    out.append("")
    out.append("static constexpr LegacyEntry kLegacy[] = {")
    for (code, key), name_offset in zip(legacy, legacy_offsets):
        replacement = current.get("md-" + key[len("mdi-"):], 0)
        out.append(f"    {{0x{code:X}, {name_offset}, 0x{replacement:X}}},")
    out.append("};")
    out.append("")
    out.append("static constexpr Release kReleases[] = {")
    out.extend(f'    {{"{v}", "{d}"}},' for v, d in releases)
    out.append("};")
    out.append("")
    prefixes = sorted({name.split("-", 1)[0] for _, name, _, _ in history})
    out.append("static constexpr PrefixSet kPrefixSets[] = {")
    for prefix in prefixes:
        set_name = SET_NAMES.get(prefix) or REMOVED_SET_NAMES.get(prefix)
        if set_name is None:
            set_name = prefix.capitalize()
            print(f"warning: no display name for Nerd Fonts prefix {prefix!r}, using {set_name!r}", file=sys.stderr)
        out.append(f'    {{"{prefix}", "{set_name}"}},')
    out.append("};")
    out.append("")
    out.append("static constexpr HistoryEntry kHistory[] = {")
    for (code, _, first, last), name_offset in zip(history, history_offsets):
        out.append(f"    {{0x{code:X}, {name_offset}, {first}, {last}}},")
    out.append("};")
    out.append("} // namespace NerdCharSelect::NerdFontsGenerated")
    out.append("")

    with open(argv[4], "w", encoding="utf-8") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main(sys.argv)
