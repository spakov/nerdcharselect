#!/bin/sh
# SPDX-FileCopyrightText: 2026 Link
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Render the app icon PNGs from the SVG sources. Needs rsvg-convert or ImageMagick.
# 16 and 22 px use the simplified nerdcharselect-small.svg.
set -eu
cd "$(dirname "$0")"
render() { # <svg> <size> <png>
    if command -v rsvg-convert >/dev/null; then
        rsvg-convert -w "$2" -h "$2" "$1" -o "$3"
    else
        magick -background none -density 1200 "$1" -resize "$2x$2" -depth 8 "PNG32:$3"
    fi
}
for size in 16 22; do
    render nerdcharselect-small.svg "$size" "$size-apps-nerdcharselect.png"
done
for size in 32 48 64 128 256 512 1024; do
    render nerdcharselect.svg "$size" "$size-apps-nerdcharselect.png"
done
