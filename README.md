# Katib · كاتب

A small, fast Markdown editor made for Arabic as much as for English. For Linux and Windows.

- **Each line takes its own direction.** Arabic and English mix freely, also in lists, tables and code.
- **The PDF looks like the preview**, page by page, and its Arabic text can be searched and copied. Word and HTML too.
- **Math** in LaTeX's notation: `$x^2$` in a line, `$$…$$` on its own. Word gets equations it can edit.
- **Spellcheck** for Arabic, Persian, Urdu and English, without the internet.
- **Arabic from Latin letters**: type `mar7aba` and get مرحبا.
- **Vim keys**, with visual modes, registers, macros and `:` commands.
- Light and dark, in English or Arabic. Saves as you write.

It starts in about a tenth of a second and is a download of 11 to 13 MB (28 MB for the portable Windows program).

![Writing in Arabic and English](docs/screenshots/editor.png)

![The preview, which the PDF matches](docs/screenshots/preview.png)

## Install

| System | Download |
| --- | --- |
| Windows 10 and 11 | [Installer](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-setup.exe), or [one file](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-portable.exe) that needs no installing |
| Linux | [AppImage](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-x86_64.AppImage) ([ARM](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-aarch64.AppImage)): make it executable and open it |
| Linux with Flatpak | [Flatpak](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-x86_64.flatpak) ([ARM](https://github.com/salimhabeshawi/katib/releases/latest/download/Katib-aarch64.flatpak)): `flatpak install --user Katib-x86_64.flatpak` |

The AppImage runs on systems from 2018 or later; for Alpine and NixOS, use the Flatpak.
Windows may warn about an unknown publisher, because the files are not signed: choose "More info", then "Run anyway".
What is new is in the [changelog](CHANGELOG.md).

## Use

Open a folder of Markdown files, or start a new one. `Ctrl+Shift+P` finds every command and file.

| Keys | |
| --- | --- |
| `Ctrl+P` | preview |
| `Ctrl+Shift+E` | export as PDF |
| `Ctrl+Shift+A` | Arabic from Latin letters |
| `F7` | next spelling mistake |
| `Ctrl+Alt+D` | change text direction |
| `Ctrl+Alt+V` | Vim keys |
| `Tab` | indent a list item, or leave a pair such as `**bold**` |

## Build

With CMake, a C++20 compiler and Qt 6.8 or later:

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

More is in [Working on Katib](docs/development.md). What Katib is made of, with the licences, is in [third_party](third_party/licences/README.md).
