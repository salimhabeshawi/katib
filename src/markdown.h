#pragma once
#include "settings.h"
#include <QList>
#include <QString>

// Markdown as a tree of blocks. The preview and every export start from this.
namespace Markdown {

enum Style : quint16 { Bold = 1, Italic = 2, Strike = 4, Code = 8, Marked = 16, Underline = 32, Super = 64, Sub = 128,
    Math = 256, Display = 512 }; // a formula is one U+FFFC, and the url of its `image` is its LaTeX

struct Run // a stretch of text with one look
{
    int length = 0;
    quint16 style = 0;
    int link = -1, image = -1; // into Block::targets; an image is one U+FFFC
    bool operator==(const Run &) const = default;
};

struct Target // of a link or an image
{
    QString url, title, alt;
    double width = 0, height = 0; // of an image, in pixels; below 0 for a part of the page's width
    bool operator==(const Target &) const = default;
};

struct Block
{
    enum Type { Document, Paragraph, Heading, CodeBlock, Quote, Note, List, Item, Table, Row, Cell, Rule, Footnotes, Footnote };

    Type type = Document;
    int level = 0;            // heading 1-6; a footnote's number; 1 for a table's header row
    int line = -1;            // where it starts in the source, or -1
    QString text;             // hard line breaks are U+2028; code lines end in \n
    QList<Run> runs;
    QList<Target> targets;
    QString info;             // code language, kind of note, or a heading's anchor
    bool ordered = false, loose = false, task = false, checked = false;
    int start = 1, digits = 0; // digits: 0 for 0-9, 1 for ٠-٩, 2 for ۰-۹
    QChar delimiter;
    int align = 0;            // 1 left, 2 centre, 3 right
    bool rtl = false;
    Direction forced = Direction::Auto; // from dir="rtl" in HTML around it
    QList<Block> children;

    bool sameAs(const Block &other) const; // ignores source lines
};

Block parse(const QString &source, Direction direction = Direction::Auto);

QString number(int n, int digits);
QString marker(const Block &list, int index); // "3." or "٣."
QString plainText(const Block &block);
Direction firstStrong(QStringView text);

// The direction for a paragraph, from the words in it. Text that starts in a right-to-left
// language stays that way even with many foreign names in it; text that starts with a Latin
// word is still right to left when most of its words are.
Direction textDirection(QStringView text);
}
