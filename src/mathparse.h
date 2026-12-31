#pragma once
#include <QColor>
#include <QList>
#include <QString>

// The tree of a formula, between the LaTeX and what is made of it.
namespace MathText {

enum class Class : quint8 { Ord, Op, Bin, Rel, Open, Close, Punct, Inner };

struct Node
{
    enum Kind : quint8 {
        Row,      // kids
        Symbol,   // ch, or for a number or a function's name, text
        Words,    // text in the font of the document; flag 1 bold, 2 italic
        Fraction, // kids: above, below; flag 1: without a line; ch, ch2: brackets around it
        Root,     // kids: inside, and maybe the degree
        Scripts,  // kids: base, lower, upper; the last two may be empty rows
        Fence,    // kids; ch and ch2 around them, 0 for none
        Big,      // ch, made `size` high (in ems)
        Table,    // rows of kids; `columns` of each, `align` for the columns, ch and ch2 around it
        Accent,   // kids: base; ch over it, or under it with flag 1; flag 2: as wide as the base
        Line,     // kids: base; a line over it, or under it with flag 1
        Space,    // size, in ems
        Style,    // kids; size 0-3 for display, text, script and smallest
        Colour,   // kids; colour
        Phantom,  // kids take up space only
        Frame,    // kids in a box
        Cancel,   // kids with a line through
        Error     // text
    };
    Kind kind = Row;
    Class cls = Class::Ord;
    char32_t ch = 0, ch2 = 0;
    int flag = 0, columns = 0;
    double size = 0;
    bool limits = false;   // scripts go above and below in display style
    bool upright = false;  // a letter that is not slanted
    bool stretch = false;  // a big operator
    QString text, align;
    QColor colour;
    QList<Node> kids;

    bool isEmpty() const { return kind == Row && kids.isEmpty(); }
};

Node parse(const QString &tex);
QString character(char32_t c);
}
