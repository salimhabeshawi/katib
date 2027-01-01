What Katib is made of, besides its own code. The licences are in this folder unless another is named.

| Part | Licence |
| --- | --- |
| Qt 6 (qtbase, qtsvg), https://www.qt.io | LGPL 3 (LGPL-3.0-only.txt, which adds to GPL-3.0-only.txt) |
| FreeType, © The FreeType Project, https://freetype.org | FreeType License (FTL.txt) |
| HarfBuzz | MIT (MIT.txt) |
| libjpeg-turbo, based in part on the work of the Independent JPEG Group | IJG.txt, BSD-3-Clause.txt |
| libpng | Libpng.txt |
| PCRE2 | PCRE2.txt |
| zlib | Zlib.txt |
| double-conversion | BSD-3-Clause.txt |
| Unicode data | Unicode-3.0.txt |
| md4c | MIT (md4c-LICENSE.md) |
| Hunspell | MPL 1.1 (MPL-1.1.txt); see hunspell.txt |
| IBM Plex Sans Arabic, JetBrains Mono, STIX Two Math | SIL Open Font License (fonts-*-OFL.txt) |
| Dictionaries | see dictionaries.md |
| List of Arabic words | CC BY-SA 4.0; see words.md |
| X11, XCB, xkbcommon, Wayland and libffi (Linux packages) | MIT (MIT.txt) |

Qt is linked statically and slightly changed. To use another Qt, change it or its version in
tools/build-qt.sh of Katib's source and run that script; it builds both. The changes are in
patches/, and the source is at https://github.com/salimhabeshawi/katib and https://download.qt.io.
