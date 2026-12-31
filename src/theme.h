#pragma once
#include "settings.h"
#include <QColor>

struct Theme
{
    bool isDark;
    QColor page, panel, hover, selected, line, border;  // surfaces
    QColor text, muted, faint, accent, selection, found, error;
    QColor code, codeText, keyword, string, comment, name, number; // code
    QColor mark; // vowel marks

    static const Theme &current();
    static const Theme &paper(); // for exports, whatever the window looks like
    static const Theme &dark();
    static bool apply(ThemeChoice choice); // true if the colours changed
};
