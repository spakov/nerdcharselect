/*
    SPDX-FileCopyrightText: 2026 Link
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef CHARESCAPES_H
#define CHARESCAPES_H

#include <QList>
#include <QString>

namespace NerdCharSelect
{

// Ways to write characters as escape sequences in source code and config files
namespace CharEscapes
{
enum class Format {
    PythonC, // , \U000f02a4: Python, C/C++, Bash $'...', zsh, fish, Go, YAML double quotes
    Json, // , 󰊤 (UTF-16 surrogates): JSON, JavaScript, Java, C#, TOML
    Braces, // \u{f09b}: Rust, Swift, Lua 5.3+, Ruby, JavaScript (ES6), PowerShell 6+
    Utf8Bytes, // \xef\x82\x9b: printf, echo -e, C byte strings
    Css, // \f09b: CSS content property
};

QList<Format> formats();
// Human-readable name with examples, for menus
QString label(Format format);

// Escape every code point outside printable ASCII; printable ASCII is kept as is
QString escape(const QString &text, Format format);
}

} // namespace NerdCharSelect

#endif // CHARESCAPES_H
