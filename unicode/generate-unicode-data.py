#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Link
# SPDX-License-Identifier: GPL-2.0-or-later
"""Convert the pinned Unicode and CLDR files into a C++ include.

Usage: generate-unicode-data.py <DerivedAge.txt> <emoji-test.txt> <cldr-version.txt>
                                <cldr annotations en.xml> <cldr annotationsDerived en.xml>
                                <output.inc>

The output defines, inside namespace NerdCharSelect::UnicodeGenerated:
  kUnicodeVersion, kEmojiVersion, kCldrVersion
  kAgeNames     - Unicode versions, oldest first ("1.1" ... "18.0")
  kAges         - {first, last, age index}: code point ranges, sorted
  kEmojiVersionNames - emoji versions, oldest first ("0.6" ... "18.0")
  kGroups, kSubgroups ({name, group index}) in emoji-test.txt order
  kStrings      - NUL-separated UTF-8 names and keywords
  kCodePoints   - code points of all emoji, one after another
  kEmoji        - {first code point index, count, subgroup, emoji version,
                   name offset, keywords offset} in emoji-test.txt order:
                  the fully-qualified emoji plus the components (skin tones,
                  hair styles)
"""

import re
import sys
import xml.etree.ElementTree as ET


def version_key(v):
    return tuple(int(x) for x in v.split("."))


def cpp_string(s):
    # Octal escapes can't run into the next character the way \x escapes can
    out = []
    for b in s.encode("utf-8"):
        c = chr(b)
        if c in '"\\' or b < 0x20 or b > 0x7E:
            out.append(f"\\{b:03o}")
        else:
            out.append(c)
    return '"' + "".join(out) + '\\0"'


def read_ages(path):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"^# DerivedAge-(\d+\.\d+)\.\d+\.txt", text, re.M)
    if not m:
        sys.exit(f"{path}: missing version header")
    ranges = []
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        cps, age = (part.strip() for part in line.split(";"))
        first, _, last = cps.partition("..")
        ranges.append((int(first, 16), int(last or first, 16), age))
    ranges.sort()
    for a, b in zip(ranges, ranges[1:]):
        if a[1] >= b[0]:
            sys.exit(f"{path}: overlapping ranges at {b[0]:X}")
    return m.group(1), ranges


def read_emoji(path):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"^# Version: (\d+\.\d+)", text, re.M)
    if not m:
        sys.exit(f"{path}: missing version header")
    groups, subgroups, emoji = [], [], []
    line_re = re.compile(r"^([0-9A-F ]+?)\s*; (fully-qualified|component)\s+# \S+ E(\d+\.\d+) (.+)$")
    for line in text.splitlines():
        if line.startswith("# group: "):
            groups.append(line[len("# group: "):])
        elif line.startswith("# subgroup: "):
            subgroups.append((line[len("# subgroup: "):], len(groups) - 1))
        elif line and not line.startswith("#"):
            e = line_re.match(line)
            if e:
                cps = [int(x, 16) for x in e.group(1).split()]
                emoji.append((cps, len(subgroups) - 1, e.group(3), e.group(4)))
            elif "; fully-qualified" in line or "; component" in line:
                sys.exit(f"{path}: can't parse {line!r}")
    if not emoji:
        sys.exit(f"{path}: no emoji found")
    return m.group(1), groups, subgroups, emoji


def read_annotations(version_path, paths):
    """Keywords by emoji string with FE0F removed, as CLDR keys them"""
    with open(version_path, encoding="utf-8") as f:
        version = f.read().strip()
    if not re.fullmatch(r"\d+(\.\d+)*", version):
        sys.exit(f"{version_path}: expected a CLDR version like 49")
    keywords = {}
    for path in paths:
        root = ET.parse(path).getroot()
        for a in root.iter("annotation"):
            if a.get("type") == "tts":
                continue
            words = [w.strip() for w in (a.text or "").split("|") if w.strip()]
            keywords.setdefault(a.get("cp"), words)
    return version, keywords


def main(argv):
    if len(argv) != 7:
        sys.exit(__doc__)
    unicode_version, ages = read_ages(argv[1])
    emoji_version, groups, subgroups, emoji = read_emoji(argv[2])
    cldr_version, keywords = read_annotations(argv[3], argv[4:6])

    age_names = sorted({a for _, _, a in ages}, key=version_key)
    emoji_versions = sorted({e[2] for e in emoji}, key=version_key)

    strings = {}
    pool = []
    offset = 0

    def intern(s):
        nonlocal offset
        if s not in strings:
            strings[s] = offset
            pool.append(s)
            offset += len(s.encode("utf-8")) + 1
        return strings[s]

    intern("")
    rows = []
    code_points = []
    missing_keywords = 0
    for cps, subgroup, version, name in emoji:
        key = "".join(chr(c) for c in cps if c != 0xFE0F)
        words = keywords.get(key)
        if words is None:
            missing_keywords += 1
            words = []
        # The name is always a keyword in CLDR; don't store it twice
        words = [w for w in words if w != name]
        rows.append((len(code_points), len(cps), subgroup, emoji_versions.index(version), intern(name), intern(" | ".join(words))))
        code_points.extend(cps)
    # Field sizes in EmojiEntry and AgeRange (see charselect/emojidata.cpp)
    if len(code_points) > 0xFFFF or max(len(cps) for cps, *_ in emoji) > 0xFF:
        sys.exit("too many emoji code points for EmojiEntry")
    if len(subgroups) > 0xFF or len(emoji_versions) > 0xFF or len(age_names) > 0xFF:
        sys.exit("too many subgroups or versions for EmojiEntry/AgeRange")
    if missing_keywords > len(emoji) // 10:
        sys.exit(f"CLDR annotations: no keywords for {missing_keywords} of {len(emoji)} emoji; wrong files?")

    out = []
    out.append("// Generated by unicode/generate-unicode-data.py. Do not edit.")
    out.append("// Unicode Character Database, emoji data and CLDR: Unicode License v3, Copyright (c) Unicode, Inc.")
    out.append("")
    out.append("namespace NerdCharSelect::UnicodeGenerated")
    out.append("{")
    out.append(f'static constexpr char kUnicodeVersion[] = "{unicode_version}";')
    out.append(f'static constexpr char kEmojiVersion[] = "{emoji_version}";')
    out.append(f'static constexpr char kCldrVersion[] = "{cldr_version}";')
    out.append("")
    out.append("static constexpr const char *kAgeNames[] = {" + ", ".join(f'"{a}"' for a in age_names) + "};")
    out.append("static constexpr AgeRange kAges[] = {")
    out.extend(f"    {{0x{a:X}, 0x{b:X}, {age_names.index(age)}}}," for a, b, age in ages)
    out.append("};")
    out.append("")
    out.append("static constexpr const char *kEmojiVersionNames[] = {" + ", ".join(f'"{v}"' for v in emoji_versions) + "};")
    out.append("static constexpr const char *kGroups[] = {")
    out.extend("    " + cpp_string(g)[:-3] + '",' for g in groups)
    out.append("};")
    out.append("static constexpr Subgroup kSubgroups[] = {")
    out.extend(f"    {{{cpp_string(s)[:-3]}\", {g}}}," for s, g in subgroups)
    out.append("};")
    out.append("")
    out.append("static constexpr char kStrings[] =")
    out.extend("    " + cpp_string(s) for s in pool)
    out.append("    ;")
    out.append("")
    out.append("static constexpr char32_t kCodePoints[] = {")
    for i in range(0, len(code_points), 12):
        out.append("    " + " ".join(f"0x{c:X}," for c in code_points[i:i + 12]))
    out.append("};")
    out.append("")
    out.append("static constexpr EmojiEntry kEmoji[] = {")
    out.extend(f"    {{{a}, {b}, {c}, {d}, {e}, {f}}}," for a, b, c, d, e, f in rows)
    out.append("};")
    out.append("} // namespace NerdCharSelect::UnicodeGenerated")
    out.append("")

    with open(argv[6], "w", encoding="utf-8") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main(sys.argv)
