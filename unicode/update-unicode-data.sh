#!/bin/sh
# SPDX-FileCopyrightText: 2026 Link
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Replace the pinned Unicode and CLDR files with those from a Unicode version and a CLDR release.
# Usage: unicode/update-unicode-data.sh 18.0.0 release-49
set -eu
unicode="${1:?usage: $0 <Unicode version, e.g. 18.0.0> <CLDR release tag, e.g. release-49>}"
cldr="${2:?usage: $0 <Unicode version, e.g. 18.0.0> <CLDR release tag, e.g. release-49>}"
dir="$(dirname "$0")"
fetch() {
    tmp="$(mktemp)"
    curl -fsSL "$1" -o "$tmp"
    chmod 644 "$tmp"
    mv "$tmp" "$2"
}
fetch "https://www.unicode.org/Public/${unicode}/emoji/emoji-test.txt" "$dir/emoji-test.txt"
fetch "https://www.unicode.org/Public/${unicode}/ucd/DerivedAge.txt" "$dir/DerivedAge.txt"
fetch "https://raw.githubusercontent.com/unicode-org/cldr/${cldr}/common/annotations/en.xml" "$dir/cldr-annotations-en.xml"
fetch "https://raw.githubusercontent.com/unicode-org/cldr/${cldr}/common/annotationsDerived/en.xml" "$dir/cldr-annotationsDerived-en.xml"
echo "${cldr#release-}" | tr - . >"$dir/cldr-version.txt"
grep -m1 '^# Version:' "$dir/emoji-test.txt"
grep -m1 '^# DerivedAge-' "$dir/DerivedAge.txt"
echo "Updated $dir to Unicode $unicode and CLDR $cldr. Update the versions in unicode/README.md, rebuild, and run the tests."
