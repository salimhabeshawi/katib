#include "vimtext.h"

namespace VimText {

bool joinsPrevious(QChar c) { return c.isMark() || c.isLowSurrogate(); }

int charClass(QChar c, bool big)
{
    if (c == u' ' || c == u'\t' || c.isNull() || c == QChar::Nbsp)
        return 0;
    if (big)
        return 1;
    const char16_t u = c.unicode();
    if (u < 0x80)
        return c.isLetterOrNumber() || c == u'_' ? 2 : 1;
    if (u < 0x100)
        return u >= 0xC0 || u == 0xB5 ? 2 : 1;
    if (c.isSpace())
        return 0;
    if (u >= 0x3040 && u <= 0x309F) return 3; // each script is its own kind of word
    if (u >= 0x30A0 && u <= 0x30FF) return 4;
    if (u >= 0x4E00 && u <= 0x9FFF) return 5;
    if (u >= 0xAC00 && u <= 0xD7A3) return 6;
    if (c.isHighSurrogate()) return 7;
    return c.isLetterOrNumber() || c.isMark() || u == 0x0640 || u == 0x200C || u == 0x200D ? 2 : 1;
}

bool isKeyword(QChar c) { return charClass(c, false) >= 2; }

Pos Lines::at(int offset) const
{
    QTextBlock b = m_doc->findBlock(qBound(0, offset, m_doc->characterCount() - 1));
    return { b.blockNumber(), offset - b.position() };
}

QString Lines::all() const { return m_doc->toRawText().replace(QChar::ParagraphSeparator, u'\n'); }

QString Lines::between(int from, int to) const
{
    QString out;
    for (QTextBlock b = m_doc->findBlock(from); b.isValid() && b.position() < to; b = b.next()) {
        const int start = qMax(0, from - b.position());
        out += QStringView(b.text()).mid(start, qMin(b.length() - 1, to - b.position()) - start);
        if (b.position() + b.length() <= to)
            out += u'\n';
    }
    return out;
}

int Lines::next(const QString &s, int col)
{
    if (col >= s.size())
        return int(s.size());
    ++col;
    while (col < s.size() && joinsPrevious(s[col]))
        ++col;
    return col;
}

int Lines::previous(const QString &s, int col)
{
    if (col <= 0)
        return 0;
    --col;
    while (col > 0 && joinsPrevious(s[col]))
        --col;
    return col;
}

int Lines::lastCol(int line) const
{
    const QString s = text(line);
    return previous(s, int(s.size()));
}

int Lines::firstText(int line) const
{
    const QString s = text(line);
    int i = 0;
    while (i < s.size() && (s[i] == u' ' || s[i] == u'\t'))
        ++i;
    return i == s.size() ? lastCol(line) : i;
}

static int width(QChar c, int at, int tabs)
{
    if (c == u'\t')
        return tabs - at % tabs;
    const int cls = charClass(c, false);
    return cls >= 3 ? 2 : 1;
}

int Lines::screenCol(const QString &s, int col, int tabs)
{
    int w = 0;
    for (int i = 0; i < col && i < s.size(); i = next(s, i))
        w += width(s[i], w, tabs);
    return w;
}

int Lines::colAt(const QString &s, int screen, int tabs)
{
    int w = 0;
    for (int i = 0; i < s.size(); i = next(s, i)) {
        w += width(s[i], w, tabs);
        if (w > screen)
            return i;
    }
    return int(s.size());
}

QChar Lines::charAt(Pos p) const
{
    const QTextBlock b = m_doc->findBlockByNumber(p.line);
    if (!b.isValid() || p.col >= b.length() - 1)
        return {};
    return m_doc->characterAt(b.position() + p.col);
}

int Lines::step(Pos &p, bool forward) const
{
    if (forward) {
        const QString s = text(p.line);
        if (p.col < s.size()) {
            p.col = next(s, p.col);
            return p.col < s.size() ? 0 : 2;
        }
        if (p.line + 1 >= count())
            return -1;
        p = { p.line + 1, 0 };
        return 1;
    }
    if (p.col > 0) {
        p.col = previous(text(p.line), p.col);
        return 0;
    }
    if (p.line == 0)
        return -1;
    p = { p.line - 1, length(p.line - 1) };
    return 1;
}

bool Lines::skipClass(Pos &p, int cls, bool big, bool forward) const
{
    while (classAt(p, big) == cls)
        if (step(p, forward) == -1)
            return false;
    return true;
}

bool Lines::nextWord(Pos &p, int n, bool big, bool eol) const
{
    while (--n >= 0) {
        const int cls = classAt(p, big);
        const bool last = p.line == count() - 1;
        int i = step(p, true);
        if (i == -1 || (i >= 1 && last))
            return false;
        if (i >= 1 && eol && n == 0)
            return true;
        if (cls)
            while (classAt(p, big) == cls) {
                i = step(p, true);
                if (i == -1 || (i >= 1 && eol && n == 0))
                    return true;
            }
        while (classAt(p, big) == 0) {
            if (p.col == 0 && blank(p.line))
                break;
            i = step(p, true);
            if (i == -1 || (i >= 1 && last))
                return true;
        }
    }
    return true;
}

bool Lines::previousWord(Pos &p, int n, bool big) const
{
    while (--n >= 0) {
        if (step(p, false) == -1)
            return false;
        bool stop = false;
        while (classAt(p, big) == 0) {
            if (p.col == 0 && blank(p.line)) {
                stop = true;
                break;
            }
            if (step(p, false) == -1)
                return true;
        }
        if (stop)
            continue;
        if (!skipClass(p, classAt(p, big), big, false))
            return true;
        step(p, true);
        if (charAt(p).isNull()) // stepped back over a line break
            step(p, true);
    }
    return true;
}

bool Lines::wordEnd(Pos &p, int n, bool big, bool stay, bool stopAtEmpty) const
{
    while (--n >= 0) {
        const int cls = classAt(p, big);
        if (step(p, true) == -1)
            return false;
        bool done = false;
        if (cls && classAt(p, big) == cls) {
            if (!skipClass(p, cls, big, true))
                return false;
        } else if (!stay || cls == 0) {
            while (classAt(p, big) == 0) {
                if (stopAtEmpty && p.col == 0 && blank(p.line)) {
                    done = true;
                    break;
                }
                if (step(p, true) == -1)
                    return false;
            }
            if (!done && !skipClass(p, classAt(p, big), big, true))
                return false;
        }
        if (!done)
            step(p, false);
        stay = false;
    }
    return true;
}

bool Lines::previousWordEnd(Pos &p, int n, bool big) const
{
    while (--n >= 0) {
        const int cls = classAt(p, big);
        if (step(p, false) == -1)
            return false;
        if (cls)
            while (classAt(p, big) == cls)
                if (step(p, false) == -1)
                    return true;
        while (classAt(p, big) == 0) {
            if (p.col == 0 && blank(p.line))
                break;
            if (step(p, false) == -1)
                return true;
        }
    }
    return true;
}

// Sentences work on the whole text, where the rules are simplest. A sentence starts
// after ". ", "! " or "? ", and paragraph breaks are starts of their own.
static bool endsSentence(QChar c) { return QStringView(u".!?؟۔").contains(c); }

bool Lines::sentenceStart(const QString &s, int i) const
{
    if (i == 0)
        return true;
    const auto emptyLine = [&](int at) { return (at == 0 || s[at - 1] == u'\n') && (at >= s.size() || s[at] == u'\n'); };
    if (emptyLine(i))
        return !(i >= 1 && emptyLine(i - 1)); // the first of several empty lines
    if (i >= s.size() || s[i].isSpace())
        return false;
    int j = i - 1;
    if (!s[j].isSpace())
        return false;
    while (j >= 0 && s[j].isSpace()) {
        if (emptyLine(j))
            return true;
        --j;
    }
    while (j >= 0 && QStringView(u")]\"'»").contains(s[j]))
        --j;
    return j < 0 || endsSentence(s[j]);
}

bool Lines::sentence(Pos &p, int n, bool forward) const
{
    const QString s = all();
    int i = offset(p);
    const int end = int(s.size());
    while (n-- > 0) {
        if (forward) {
            if (i >= end - 1 && i > 0)
                return false;
            do
                ++i;
            while (i < end && !sentenceStart(s, i));
        } else {
            if (i == 0)
                return false;
            while (i > 1 && s[i - 1] == u'\n' && s[i - 2] == u'\n' && (i >= end || s[i] == u'\n'))
                --i; // out of a run of empty lines
            do
                --i;
            while (i > 0 && !sentenceStart(s, i) && !(s[i] == u'\n' && s[i - 1] == u'\n'));
        }
    }
    p = at(qMin(i, end));
    if (i >= end && !blank(p.line))
        p.col = length(p.line);
    return true;
}

bool Lines::paragraph(Pos &p, int n, bool forward, bool *pastEnd) const
{
    int line = p.line;
    const int dir = forward ? 1 : -1;
    *pastEnd = false;
    while (n-- > 0) {
        bool skipped = false;
        for (bool first = true;; first = false) {
            if (!blank(line))
                skipped = true;
            if (!first && skipped && blank(line))
                break;
            if (line + dir < 0 || line + dir >= count()) {
                if (n > 0)
                    return false;
                if (forward) {
                    p = { count() - 1, length(count() - 1) };
                    if (p.col) {
                        p.col = lastCol(p.line);
                        *pastEnd = true;
                    }
                } else {
                    p = { 0, 0 };
                }
                return true;
            }
            line += dir;
        }
    }
    p = { line, 0 };
    return true;
}

bool Lines::section(Pos &p, int n, bool forward) const
{
    static const QRegularExpression heading(QStringLiteral("^#{1,6}(\\s|$)"));
    int line = p.line;
    bool fence = false;
    QList<int> starts;
    for (int i = 0; i < count(); ++i) {
        const QString s = text(i);
        if (s.startsWith(u"```") || s.startsWith(u"~~~"))
            fence = !fence;
        else if (!fence && heading.match(s).hasMatch())
            starts << i;
    }
    while (n-- > 0) {
        int to = forward ? count() - 1 : 0;
        if (forward) {
            for (int s : starts)
                if (s > line) { to = s; break; }
        } else {
            for (int s : starts)
                if (s < line) to = s;
        }
        line = to;
    }
    if (line == p.line && p.col == 0)
        return false;
    p = { line, 0 };
    return true;
}

bool Lines::find(Pos &p, const QString &what, int n, bool forward, bool till) const
{
    const QString s = text(p.line);
    int i = p.col;
    while (n-- > 0) {
        do {
            const int j = forward ? next(s, i) : previous(s, i);
            if (forward ? j >= s.size() : i == 0)
                return false;
            i = j;
        } while (s.mid(i, what.size()) != what);
    }
    p.col = till ? (forward ? previous(s, i) : next(s, i)) : i;
    return true;
}

static QChar partner(QChar c, bool *forward)
{
    static const QString open = QStringLiteral("([{«<"), close = QStringLiteral(")]}»>");
    if (const qsizetype i = open.indexOf(c); i >= 0) {
        *forward = true;
        return close[i];
    }
    if (const qsizetype i = close.indexOf(c); i >= 0) {
        *forward = false;
        return open[i];
    }
    return {};
}

bool Lines::unmatched(Pos &p, QChar bracket, int n) const
{
    bool forward;
    const QChar other = partner(bracket, &forward); // looking for "(" means going backward
    int i = offset(p), depth = 0;
    const int end = m_doc->characterCount() - 1;
    bool moved = false;
    while (n > 0) {
        i += forward ? -1 : 1;
        if (i < 0 || i >= end)
            break;
        const QChar c = m_doc->characterAt(i);
        if (c == other) {
            ++depth;
        } else if (c == bracket) {
            if (depth) {
                --depth;
            } else {
                --n;
                p = at(i);
                moved = true;
            }
        }
    }
    return moved;
}

bool Lines::match(Pos &p) const
{
    const QString s = text(p.line);
    int i = p.col;
    while (i < s.size() && !QStringView(u"()[]{}").contains(s[i]))
        ++i;
    if (i >= s.size())
        return false;
    bool forward;
    const QChar c = s[i], other = partner(c, &forward);
    const int end = m_doc->characterCount() - 1;
    int depth = 0;
    for (int j = offset({ p.line, i }); j >= 0 && j < end; j += forward ? 1 : -1) {
        const QChar d = m_doc->characterAt(j);
        if (d == c)
            ++depth;
        else if (d == other && --depth == 0) {
            p = at(j);
            return true;
        }
    }
    return false;
}

// Text objects

std::optional<Span> Lines::object(QChar kind, bool around, int n, Pos from, Pos to) const
{
    switch (kind.unicode()) {
    case u'w': return word(around, false, n, from, to);
    case u'W': return word(around, true, n, from, to);
    case u'p': return paragraphs(around, n, from, to);
    case u's': return sentences(around, n, from, to);
    case u'(': case u')': case u'b': return bracketed(u'(', u')', around, n, from, to);
    case u'{': case u'}': case u'B': return bracketed(u'{', u'}', around, n, from, to);
    case u'[': case u']': return bracketed(u'[', u']', around, n, from, to);
    case u'<': case u'>': return bracketed(u'<', u'>', around, n, from, to);
    case u'«': case u'»': return bracketed(u'«', u'»', around, n, from, to);
    case u't': return tag(around, n, from, to);
    case u'"': case u'\'': case u'`': return quoted(kind, around, n, to);
    // Emphasis in Markdown, which Vim itself has no object for.
    case u'*': case u'_': return quoted(kind, around, n, to);
    default: return {};
    }
}

// Follows current_word() in Vim.
std::optional<Span> Lines::word(bool around, bool big, int n, Pos from, Pos to) const
{
    const auto startOfRun = [&](Pos p) {
        const int cls = classAt(p, big);
        const QString s = text(p.line);
        while (p.col > 0 && charClass(s[previous(s, p.col)], big) == cls)
            p.col = previous(s, p.col);
        return p;
    };
    // Goes to the last character of the run that starts at or contains p, in its line.
    const auto endOfRun = [&](Pos p) {
        const int cls = classAt(p, big);
        const QString s = text(p.line);
        while (next(s, p.col) < s.size() && charClass(s[next(s, p.col)], big) == cls)
            p.col = next(s, p.col);
        return p;
    };
    Pos start = from, p = to;
    bool includeWhite = false;
    const bool extending = from != to;
    if (!extending) {
        start = p = startOfRun(p);
        includeWhite = classAt(p, big) == 0;
        if (around && includeWhite) { // blanks and then the word after them
            if (!wordEnd(p, 1, big, true, true))
                return {};
        } else if (around) {
            nextWord(p, 1, big, true);
            if (p.col == 0 && p.line > start.line)
                p = { p.line - 1, length(p.line - 1) };
            p.col = p.col ? previous(text(p.line), p.col) : 0;
            if (classAt(p, big) != 0)
                includeWhite = true;
        } else {
            p = endOfRun(p);
        }
        --n;
    }
    bool onlyWord = extending ? false : around && includeWhite && classAt(start, big) != 0;
    while (n-- > 0) {
        if (step(p, true) == 2)
            step(p, true);
        if (p.line >= count())
            return {};
        if (!around) {
            p = endOfRun(p);
        } else if (classAt(p, big) == 0) {
            if (!wordEnd(p, 1, big, true, true))
                return {};
            onlyWord = false;
        } else {
            nextWord(p, 1, big, true);
            if (p.col == 0 && p.line > 0)
                p = { p.line - 1, length(p.line - 1) };
            p.col = p.col ? previous(text(p.line), p.col) : 0;
            onlyWord = classAt(p, big) != 0;
        }
    }
    // No blanks after the word: take those before it, unless they are the indent.
    if (onlyWord && start.col > 0) {
        const QString s = text(start.line);
        Pos q { start.line, previous(s, start.col) };
        if (classAt(q, big) == 0) {
            q = startOfRun(q);
            if (q.col > 0)
                start = q;
        }
    }
    return Span { start, p };
}

std::optional<Span> Lines::paragraphs(bool around, int n, Pos from, Pos to) const
{
    const auto empty = [&](int l) { return text(l).trimmed().isEmpty(); };
    int start = from.line, end = to.line;
    if (from == to || start == end) {
        const bool white = empty(start);
        while (start > 0 && empty(start - 1) == white)
            --start;
        while (end + 1 < count() && empty(end + 1) == white)
            ++end;
        if (around) {
            if (end + 1 >= count() && white)
                return {};
            while (end + 1 < count() && empty(end + 1) != white)
                ++end;
        }
        --n;
    }
    while (n-- > 0) {
        for (int part = 0; part < (around ? 2 : 1); ++part) {
            if (end + 1 >= count()) {
                if (!part)
                    return {};
                break;
            }
            const bool white = empty(++end);
            while (end + 1 < count() && empty(end + 1) == white)
                ++end;
        }
    }
    if (around && from == to && !empty(start) && !empty(end)) // no blank lines after it: those before
        while (start > 0 && empty(start - 1))
            --start;
    return Span { { start, 0 }, { end, 0 }, true };
}

std::optional<Span> Lines::sentences(bool around, int n, Pos from, Pos to) const
{
    const QString s = all();
    const int size = int(s.size());
    const auto textEnd = [&](int i) { // end of the sentence that starts at i, without the blanks after it
        int j = qMin(i + 1, size);
        while (j < size && !sentenceStart(s, j))
            ++j;
        while (j > i + 1 && s[j - 1].isSpace())
            --j;
        return j;
    };
    const auto whiteEnd = [&](int i) {
        while (i < size && s[i].isSpace() && s[i] != u'\n')
            ++i;
        return i;
    };
    int start = offset(from), end = offset(to);
    if (from == to) {
        const int cursor = start;
        while (start > 0 && !sentenceStart(s, start))
            --start;
        const int stop = textEnd(start);
        if (cursor >= stop && cursor < size && s[cursor].isSpace()) { // on the blanks between two
            start = stop;
            end = whiteEnd(stop);
            if (around)
                end = textEnd(end);
        } else {
            end = stop;
            if (around)
                end = whiteEnd(stop);
        }
        --n;
    } else {
        ++end;
    }
    while (n-- > 0 && end < size) {
        if (s[end] == u'\n') {
            ++end;
            if (!around) // a line break counts like the blanks between two
                continue;
        }
        const int white = whiteEnd(end);
        if (around)
            end = whiteEnd(textEnd(white));
        else
            end = white > end ? white : textEnd(end);
    }
    if (end <= start)
        return {};
    if (around && from == to && !s[start].isSpace() && s[end - 1] != u' ') // no blanks after it: those before
        while (start > 0 && s[start - 1] == u' ')
            --start;
    return Span { at(start), at(end - 1) };
}

std::optional<Span> Lines::quoted(QChar quote, bool around, int n, Pos p) const
{
    const QString s = text(p.line);
    const auto escaped = [&](int i) {
        int slashes = 0;
        while (i - slashes > 0 && s[i - slashes - 1] == u'\\')
            ++slashes;
        return slashes % 2 == 1;
    };
    QList<int> marks;
    for (int i = 0; i < s.size(); ++i)
        if (s[i] == quote && !escaped(i))
            marks << i;
    int a = -1, b = -1;
    if (const int on = int(marks.indexOf(p.col)); on >= 0) { // on a quote: pair them from the start of the line
        const int first = on - on % 2;
        if (first + 1 >= marks.size())
            return {};
        a = marks[first];
        b = marks[first + 1];
    } else {
        for (int m : marks) {
            if (m < p.col)
                a = m;
            else if (b < 0)
                b = m;
        }
        if (b < 0)
            return {};
        if (a < 0) { // the first quoted text after the cursor
            const int i = int(marks.indexOf(b));
            if (i + 1 >= marks.size())
                return {};
            a = b;
            b = marks[i + 1];
        }
    }
    if (!around && n < 2)
        return Span { { p.line, a + 1 }, { p.line, qMax(a + 1, previous(s, b)) }, false, b == a + 1 };
    int end = b;
    if (around) {
        while (end + 1 < s.size() && s[end + 1].isSpace())
            ++end;
        if (end == b)
            while (a > 0 && s[a - 1].isSpace())
                --a;
    }
    return Span { { p.line, a }, { p.line, end } };
}

std::optional<Span> Lines::bracketed(QChar open, QChar close, bool around, int n, Pos from, Pos to) const
{
    Pos a = from;
    const bool extending = from != to;
    // Every level asked for must exist.
    const auto unmatched = [this](Pos &p, QChar bracket, int n) {
        while (n-- > 0)
            if (!this->unmatched(p, bracket, 1))
                return false;
        return true;
    };
    if (extending && charAt(from) != open) { // a selection of the inside grows to the next level
        Pos before = from;
        if (step(before, false) != -1 && !unmatched(a, open, n + (charAt(before) == open ? 1 : 0)))
            return {};
    } else if (!extending && charAt(a) == open) {
        --n;
        if (n > 0 && !unmatched(a, open, n))
            return {};
    } else if (!unmatched(a, open, n)) {
        // Outside of any brackets: the next ones.
        if (extending || n > 1)
            return {};
        int i = offset(from);
        while (i < m_doc->characterCount() - 1 && m_doc->characterAt(i) != open)
            ++i;
        a = at(i);
    }
    // The matching end
    const int size = m_doc->characterCount() - 1;
    int depth = 0, i = offset(a);
    for (; i < size; ++i) {
        const QChar c = m_doc->characterAt(i);
        if (c == open)
            ++depth;
        else if (c == close && --depth == 0)
            break;
    }
    if (i >= size)
        return {};
    Pos b = at(i);
    if (around)
        return Span { a, b };
    // Inside: when the brackets are on lines of their own, only the lines between them.
    Pos first { a.line, a.col + 1 };
    const int inside = offset(first);
    if (inside == i)
        return Span { first, first, false, true };
    if (first.col >= length(a.line) && a.line + 1 <= b.line) {
        first = { a.line + 1, 0 };
        if (text(b.line).left(b.col).trimmed().isEmpty()) {
            if (first.line > b.line - 1)
                return Span { first, first, false, true };
            return Span { first, { b.line - 1, lastCol(b.line - 1) }, true };
        }
    }
    Pos last = b;
    step(last, false);
    return Span { first, last };
}

std::optional<Span> Lines::tag(bool around, int n, Pos from, Pos to) const
{
    static const QRegularExpression re(QStringLiteral("<(/?)([^\\s>/!][^\\s>/]*)((?:[^>\"']|\"[^\"]*\"|'[^']*')*)>"));
    const QString s = all();
    const int start = offset(from), end = offset(to);
    struct Open { QString name; int start, end; };
    QList<Open> stack;
    for (auto it = re.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        if (m.captured(3).endsWith(u'/'))
            continue;
        if (m.captured(1).isEmpty()) {
            stack << Open { m.captured(2), int(m.capturedStart()), int(m.capturedEnd()) };
            continue;
        }
        int i = int(stack.size()) - 1;
        while (i >= 0 && stack[i].name != m.captured(2))
            --i;
        if (i < 0)
            continue;
        const Open o = stack[i];
        stack.resize(i);
        // Pairs close from the inside out, so the first ones around the cursor are the closest.
        if (o.start > start || m.capturedEnd() <= end)
            continue;
        if (start != end && !around && o.end >= start && m.capturedStart() - 1 <= end)
            continue; // already selected
        if (start != end && around && o.start == start && m.capturedEnd() - 1 == end)
            continue;
        if (--n > 0)
            continue;
        if (around)
            return Span { at(o.start), at(int(m.capturedEnd()) - 1) };
        if (o.end == m.capturedStart())
            return Span { at(o.end), at(o.end), false, true };
        return Span { at(o.end), at(int(m.capturedStart()) - 1) };
    }
    return {};
}

// Patterns

QRegularExpression pattern(const QString &vim, bool ignoreCase, bool smartCase, QString *error)
{
    enum { VeryNo, No, Magic, Very } magic = Magic;
    int forced = 0; // \c is 1, \C is 2
    bool upper = false;
    QString out;
    qsizetype atom = 0;    // where the last atom starts in `out`, for \@ and \zs
    QList<qsizetype> groups;
    bool start = true;     // where "^" and a literal "*" have their special meaning
    static const QString word = QStringLiteral("[\\p{L}\\p{N}\\p{M}_\\x{0640}\\x{200C}\\x{200D}]");

    const auto classOf = [](QChar c) -> QString {
        switch (c.unicode()) {
        case u's': return QStringLiteral("[ \\t]");
        case u'S': return QStringLiteral("[^ \\t\\n]");
        case u'd': return QStringLiteral("[0-9]");
        case u'D': return QStringLiteral("[^0-9\\n]");
        case u'w': return QStringLiteral("[0-9A-Za-z_]");
        case u'W': return QStringLiteral("[^0-9A-Za-z_\\n]");
        case u'a': return QStringLiteral("[A-Za-z]");
        case u'A': return QStringLiteral("[^A-Za-z\\n]");
        case u'l': return QStringLiteral("(?-i:[a-z])");
        case u'L': return QStringLiteral("(?-i:[^a-z\\n])");
        case u'u': return QStringLiteral("(?-i:[A-Z])");
        case u'U': return QStringLiteral("(?-i:[^A-Z\\n])");
        case u'x': return QStringLiteral("[0-9A-Fa-f]");
        case u'X': return QStringLiteral("[^0-9A-Fa-f\\n]");
        case u'h': return QStringLiteral("[A-Za-z_]");
        case u'H': return QStringLiteral("[^A-Za-z_\\n]");
        case u'o': return QStringLiteral("[0-7]");
        case u'i': case u'k': return word;
        case u'I': case u'K': return QStringLiteral("(?![0-9])") + word;
        case u'p': return QStringLiteral("[^\\n\\p{Cc}]");
        case u'f': return QStringLiteral("[^\\s]");
        default: return {};
        }
    };

    for (qsizetype i = 0; i < vim.size(); ++i) {
        QChar c = vim[i];
        bool special; // has its special meaning, given the level of magic
        if (c == u'\\') {
            if (++i >= vim.size())
                break;
            c = vim[i];
            if (c == u'v') { magic = Very; continue; }
            if (c == u'm') { magic = Magic; continue; }
            if (c == u'M') { magic = No; continue; }
            if (c == u'V') { magic = VeryNo; continue; }
            if (c == u'c') { forced = 1; continue; }
            if (c == u'C') { forced = 2; continue; }
            special = c.isLetterOrNumber() ? true
                : QStringView(u"^$").contains(c) ? magic == VeryNo
                : QStringView(u".*[~").contains(c) ? magic <= No
                : magic != Very;
            if (c.isLetterOrNumber()) { // \s, \zs, \1 ...
                if (c.isDigit() && c != u'0') {
                    atom = out.size();
                    out += u'\\' + QString(c);
                    if (i + 1 < vim.size() && vim[i + 1].isDigit())
                        out += QStringLiteral("(?:)");
                } else if (c == u'n') { atom = out.size(); out += QStringLiteral("\\n");
                } else if (c == u't') { atom = out.size(); out += QStringLiteral("\\t");
                } else if (c == u'e') { atom = out.size(); out += QStringLiteral("\\x1b");
                } else if (c == u'r') { atom = out.size(); out += QStringLiteral("\\r");
                } else if (c == u'z' && i + 1 < vim.size()) {
                    const QChar z = vim[++i];
                    if (z == u's') {
                        out += QStringLiteral("\\K");
                    } else if (z == u'e') { // the rest only has to follow
                        out += QStringLiteral("(?=");
                        groups << -1;
                    }
                } else if (c == u'_' && i + 1 < vim.size()) {
                    const QChar k = vim[++i];
                    atom = out.size();
                    if (k == u'^') out += u'^';
                    else if (k == u'$') out += u'$';
                    else if (k == u'.') out += QStringLiteral("(?:.|\\n)");
                    else if (const QString set = classOf(k); !set.isEmpty()) out += QStringLiteral("(?:") + set + QStringLiteral("|\\n)");
                } else if (const QString set = classOf(c); !set.isEmpty()) {
                    atom = out.size();
                    out += set;
                } else {
                    atom = out.size();
                    out += c;
                }
                start = false;
                continue;
            }
            if (c == u'_')
                special = false;
        } else {
            if (c.isUpper())
                upper = true;
            special = QStringView(u"^$").contains(c) ? magic >= No
                : QStringView(u".*[~").contains(c) ? magic >= Magic
                : magic == Very && QStringView(u"(){}|+=?@<>%&").contains(c);
        }

        if (!special) {
            atom = out.size();
            QString literal = c;
            if (c.isHighSurrogate() && i + 1 < vim.size())
                literal += vim[++i];
            out += QRegularExpression::escape(literal);
            start = false;
            continue;
        }
        switch (c.unicode()) {
        case u'^':
            atom = out.size();
            out += start || magic == Very ? QStringLiteral("^") : QStringLiteral("\\^");
            continue; // "^*" keeps the star literal
        case u'$': {
            const QStringView rest = QStringView(vim).sliced(i + 1);
            const bool end = rest.isEmpty() || rest.startsWith(u"\\|") || rest.startsWith(u"\\)") || rest.startsWith(u"\\n")
                || (magic == Very && (rest.startsWith(u'|') || rest.startsWith(u')')));
            atom = out.size();
            out += end || magic == Very ? QStringLiteral("$") : QStringLiteral("\\$");
            break;
        }
        case u'.': atom = out.size(); out += QStringLiteral("."); break;
        case u'*': out += start ? QStringLiteral("\\*") : QStringLiteral("*"); break;
        case u'+': out += u'+'; break;
        case u'=': case u'?': out += u'?'; break;
        case u'(':
            groups << out.size();
            out += u'(';
            start = true;
            continue;
        case u'%':
            if (i + 1 < vim.size() && vim[i + 1] == u'(') {
                ++i;
                groups << out.size();
                out += QStringLiteral("(?:");
                start = true;
                continue;
            }
            *error = QStringLiteral("%%%1 is not supported in patterns").arg(vim.mid(i + 1, 1));
            return {};
        case u')':
            while (!groups.isEmpty() && groups.last() < 0) {
                out += u')';
                groups.removeLast();
            }
            if (groups.isEmpty()) {
                *error = QStringLiteral("Unmatched \\)");
                return {};
            }
            atom = groups.takeLast();
            out += u')';
            break;
        case u'|':
            out += u'|';
            start = true;
            continue;
        case u'&':
            out = QStringLiteral("(?=") + out + u')';
            start = true;
            continue;
        case u'<': atom = out.size(); out += QStringLiteral("(?<!%1)(?=%1)").arg(word); start = false; continue;
        case u'>': atom = out.size(); out += QStringLiteral("(?<=%1)(?!%1)").arg(word); break;
        case u'{': {
            qsizetype end = vim.indexOf(u'}', i);
            if (end < 0) {
                *error = QStringLiteral("Missing } in pattern");
                return {};
            }
            QString body = vim.mid(i + 1, end - i - 1);
            if (body.endsWith(u'\\'))
                body.chop(1);
            i = end;
            const bool lazy = body.startsWith(u'-');
            if (lazy)
                body.remove(0, 1);
            if (body.isEmpty() || body == u",")
                out += u'*';
            else
                out += u'{' + (body.startsWith(u',') ? u'0' + body : body) + u'}';
            if (lazy)
                out += u'?';
            break;
        }
        case u'@': { // look around
            QString kind;
            while (i + 1 < vim.size() && QStringView(u"=!<>").contains(vim[i + 1])) {
                kind += vim[++i];
                if (kind != u"<")
                    break;
            }
            const QString with = kind == u"=" ? QStringLiteral("(?=") : kind == u"!" ? QStringLiteral("(?!")
                : kind == u"<=" ? QStringLiteral("(?<=") : kind == u"<!" ? QStringLiteral("(?<!") : QStringLiteral("(?>");
            out.insert(atom, with);
            out += u')';
            break;
        }
        case u'[': {
            qsizetype j = i + 1;
            QString set = QStringLiteral("[");
            bool negated = false;
            if (j < vim.size() && vim[j] == u'^') {
                negated = true;
                set += u'^';
                ++j;
            }
            if (j < vim.size() && vim[j] == u']') {
                set += QStringLiteral("\\]");
                ++j;
            }
            while (j < vim.size() && vim[j] != u']') {
                if (vim[j] == u'[' && j + 1 < vim.size() && vim[j + 1] == u':') {
                    const qsizetype e = vim.indexOf(QStringLiteral(":]"), j);
                    if (e > 0) {
                        set += vim.mid(j, e + 2 - j);
                        j = e + 2;
                        continue;
                    }
                }
                if (vim[j] == u'\\' && j + 1 < vim.size() && QStringView(u"\\]^-etrn").contains(vim[j + 1])) {
                    set += vim[j + 1] == u'e' ? QStringLiteral("\\x1b") : u'\\' + QString(vim[j + 1]);
                    j += 2;
                    continue;
                }
                if (vim[j].isUpper())
                    upper = true;
                if (vim[j] == u'\\' || vim[j] == u'[')
                    set += u'\\';
                set += vim[j++];
            }
            atom = out.size();
            if (j >= vim.size()) { // no end: an ordinary bracket
                out += QStringLiteral("\\[");
            } else {
                out += set + (negated ? QStringLiteral("\\n]") : QStringLiteral("]"));
                i = j;
            }
            break;
        }
        case u'~': break;
        default: atom = out.size(); out += QRegularExpression::escape(QString(c)); break;
        }
        start = false;
    }
    while (!groups.isEmpty()) {
        if (groups.takeLast() >= 0) {
            *error = QStringLiteral("Unmatched \\(");
            return {};
        }
        out += u')';
    }
    QRegularExpression::PatternOptions options = QRegularExpression::MultilineOption | QRegularExpression::UseUnicodePropertiesOption;
    if (forced == 1 || (forced == 0 && ignoreCase && !(smartCase && upper)))
        options |= QRegularExpression::CaseInsensitiveOption;
    QRegularExpression re(out, options);
    if (!re.isValid())
        *error = re.errorString();
    return re;
}
}
