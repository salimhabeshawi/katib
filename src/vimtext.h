#pragma once
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <optional>

// Vim's idea of text: numbered lines and columns, words, sentences, paragraphs and
// text objects. Nothing here changes the document or knows about modes.
namespace VimText {

struct Pos {
    int line = 0, col = 0;
    auto operator<=>(const Pos &) const = default;
};

struct Span {
    Pos start, end; // end is the last character, not the one after it
    bool linewise = false;
    bool empty = false; // nothing between the delimiters
};

int charClass(QChar c, bool big); // 0 blank, 1 punctuation, 2 and up letters
bool isKeyword(QChar c);
bool joinsPrevious(QChar c); // combining marks and second halves: never a character of their own

class Lines
{
public:
    explicit Lines(const QTextDocument *doc) : m_doc(doc) {}

    int count() const { return m_doc->blockCount(); }
    QString text(int line) const { return m_doc->findBlockByNumber(line).text(); }
    int length(int line) const { return m_doc->findBlockByNumber(line).length() - 1; }
    int offset(Pos p) const { return m_doc->findBlockByNumber(p.line).position() + p.col; }
    Pos at(int offset) const;
    QString between(int from, int to) const; // offsets; lines end in "\n"
    QString all() const;

    // Columns, by character: letters keep their marks.
    static int next(const QString &s, int col);
    static int previous(const QString &s, int col);
    int lastCol(int line) const; // of the last character; 0 on an empty line
    int firstText(int line) const;
    static int screenCol(const QString &s, int col, int tabs = 8);
    static int colAt(const QString &s, int screen, int tabs = 8); // s.size() when the line is shorter
    bool blank(int line) const { return length(line) == 0; }

    // Movements change p and return false when they could not move at all.
    bool nextWord(Pos &p, int count, bool big, bool stopAtLineEnd) const;
    bool previousWord(Pos &p, int count, bool big) const;
    bool wordEnd(Pos &p, int count, bool big, bool stay = false, bool stopAtEmpty = false) const;
    bool previousWordEnd(Pos &p, int count, bool big) const;
    bool sentence(Pos &p, int count, bool forward) const;
    bool paragraph(Pos &p, int count, bool forward, bool *pastEnd) const;
    bool section(Pos &p, int count, bool forward) const; // Markdown headings
    bool find(Pos &p, const QString &what, int count, bool forward, bool till) const;
    bool unmatched(Pos &p, QChar bracket, int count) const; // [( and friends
    bool match(Pos &p) const;                               // %

    // Text objects. `from` and `to` are the ends of the selection so far, equal at first.
    std::optional<Span> object(QChar kind, bool around, int count, Pos from, Pos to) const;

private:
    QChar charAt(Pos p) const; // null at the end of a line
    int step(Pos &p, bool forward) const; // Vim's inc() and dec(): 0, 1 for a new line, 2 at the end of one, -1
    int classAt(Pos p, bool big) const { const QChar c = charAt(p); return c.isNull() ? 0 : charClass(c, big); }
    bool skipClass(Pos &p, int cls, bool big, bool forward) const;
    std::optional<Span> word(bool around, bool big, int count, Pos from, Pos to) const;
    std::optional<Span> paragraphs(bool around, int count, Pos from, Pos to) const;
    std::optional<Span> sentences(bool around, int count, Pos from, Pos to) const;
    std::optional<Span> quoted(QChar quote, bool around, int count, Pos at) const;
    std::optional<Span> bracketed(QChar open, QChar close, bool around, int count, Pos from, Pos to) const;
    std::optional<Span> tag(bool around, int count, Pos from, Pos to) const;
    bool sentenceStart(const QString &s, int offset) const;

    const QTextDocument *m_doc;
};

// Turns a Vim pattern into a Qt one. `error` is set if that is not possible.
QRegularExpression pattern(const QString &vim, bool ignoreCase, bool smartCase, QString *error);
}
