#!/bin/sh
# SPDX-FileCopyrightText: 2026 Link
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Replace the pinned glyphnames.json and i_material.sh with the ones from a Nerd Fonts release tag.
# Usage: nerdfonts/update-glyphnames.sh v3.5.1
set -eu
tag="${1:?usage: $0 <nerd-fonts release tag, e.g. v3.5.1>}"
dir="$(dirname "$0")"
tmp="$(mktemp)"
trap 'rm -f "$tmp"' EXIT
curl -fsSL "https://raw.githubusercontent.com/ryanoasis/nerd-fonts/${tag}/glyphnames.json" -o "$tmp"
python3 -I -c 'import json, sys; print("Nerd Fonts", json.load(open(sys.argv[1]))["METADATA"]["version"])' "$tmp"
mv "$tmp" "$dir/glyphnames.json"
trap - EXIT
curl -fsSL "https://raw.githubusercontent.com/ryanoasis/nerd-fonts/${tag}/bin/scripts/lib/i_material.sh" -o "$dir/i_material.sh"
echo "Updated $dir/glyphnames.json and $dir/i_material.sh to $tag. Update the tag in nerdfonts/README.md, rebuild, and run the tests."
