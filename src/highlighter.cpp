#include "highlighter.h"
#include "codelexer.h"
#include "theme.h"
#include <QRegularExpression>
#include <QTextDocument>

struct Fence { int start = -1, length = 0; bool tilde = false; QString info; };

static Fence parseFence(const QString &line)
{
    int i = 0;
    while (i < line.size() && (line[i] == u' ' || line[i] == u'\t'))
        ++i;
    if (i >= line.size() || (line[i] != u'`' && line[i] != u'~'))
        return {};
    const QChar c = line[i];
    int e = i;
    while (e < line.size() && line[e] == c)
        ++e;
    // An info string with a backtick means this is inline code, as in ```x```.
    if (e - i < 3 || (c == u'`' && line.indexOf(u'`', e) >= 0))
        return {};
    return { i, e - i, c == u'~', line.sliced(e).trimmed() };
}

Highlighter::Highlighter(QTextDocument *document) : QSyntaxHighlighter(document) {}

bool Highlighter::isFence(const QString &line) { return parseFence(line).start >= 0; }

int Highlighter::pack(bool tilde, int length, int language, int lexer)
{
    return Open | (tilde ? 1 << 19 : 0) | (qMin(length, 63) << 10) | (language << 2) | lexer;
}

static int stateBefore(const QTextBlock &block)
{
    return block.previous().isValid() ? block.previous().userState() : -1;
}

bool Highlighter::isCode(const QTextBlock &b) { return stateBefore(b) >= Open || b.userState() >= Open; }
bool Highlighter::isInsideFence(const QTextBlock &b) { return stateBefore(b) >= Open && b.userState() >= Open; }
int Highlighter::codeLanguage(const QTextBlock &b) { return isInsideFence(b) ? languageOf(stateBefore(b)) : 0; }

void Highlighter::setBaseFont(const QFont &font)
{
    const Theme &t = Theme::current();
    const auto coloured = [](const QColor &c) { QTextCharFormat f; f.setForeground(c); return f; };
    m_syntax = coloured(t.faint);
    m_quote = coloured(t.muted);
    m_code = coloured(t.codeText);
    m_codeSpan = coloured(t.codeText);
    m_codeSpan.setBackground(t.code);
    m_strong = {};
    m_strong.setFontWeight(QFont::Bold);
    m_emphasis = {};
    m_emphasis.setFontItalic(true);
    m_strike = coloured(t.muted);
    m_strike.setFontStrikeOut(true);
    m_marked = {};
    m_marked.setBackground(t.found);
    m_link = coloured(t.accent);
    m_url = coloured(t.muted);
    const double scale[6] = { 1.55, 1.35, 1.2, 1.1, 1.05, 1.0 };
    for (int i = 0; i < 6; ++i) {
        m_heading[i] = coloured(t.text);
        m_heading[i].setFontWeight(QFont::Bold);
        m_heading[i].setFontPointSize(font.pointSizeF() * scale[i]);
    }
    m_token[int(Code::Token::Keyword)] = coloured(t.keyword);
    m_token[int(Code::Token::String)] = coloured(t.string);
    m_token[int(Code::Token::Comment)] = coloured(t.comment);
    m_token[int(Code::Token::Name)] = coloured(t.name);
    m_token[int(Code::Token::Number)] = coloured(t.number);
}

// Adds to what is already there, so bold inside a heading keeps the heading's size.
void Highlighter::style(int start, int length, const QTextCharFormat &f)
{
    for (int i = start; i < start + length;) {
        QTextCharFormat merged = format(i);
        const QTextCharFormat before = merged;
        int e = i + 1;
        while (e < start + length && format(e) == before)
            ++e;
        merged.merge(f);
        setFormat(i, e - i, merged);
        i = e;
    }
}

void Highlighter::highlightBlock(const QString &text)
{
    const int previous = previousBlockState();
    static const QRegularExpression edge(QStringLiteral("^[ \\t]*(?:>[ \\t]*)*\\$\\$[ \\t]*$"));
    if (previous >= Open && previous & Math) {
        if (edge.match(text).hasMatch()) {
            setFormat(0, int(text.size()), m_syntax);
            setCurrentBlockState(-1);
        } else {
            formula(0, int(text.size()));
            setCurrentBlockState(previous);
        }
        return;
    }
    if (previous >= Open) {
        const Fence f = parseFence(text);
        const bool tilde = previous & (1 << 19);
        if (f.start >= 0 && f.tilde == tilde && f.length >= ((previous >> 10) & 63) && f.info.isEmpty()) {
            setFormat(0, int(text.size()), m_syntax);
            setCurrentBlockState(-1);
            return;
        }
        setFormat(0, int(text.size()), m_code);
        int lexer = previous & 3;
        const int language = languageOf(previous);
        const QList<Code::Span> tokens = language ? Code::lexLine(text, language, lexer) : QList<Code::Span>();
        for (const Code::Span &s : tokens)
            setFormat(s.start, s.length, m_token[int(s.token)]);
        for (const Code::Stretch &s : Code::arabicStretches(text, tokens)) {
            QTextCharFormat f = format(s.end);
            f.setProperty(Code::LeftToRightProperty, true);
            setFormat(s.end, 1, f);
        }
        setCurrentBlockState((previous & ~3) | lexer);
        return;
    }
    setCurrentBlockState(-1);
    if (text.contains(u"$$") && edge.match(text).hasMatch()) {
        setFormat(0, int(text.size()), m_syntax);
        setCurrentBlockState(Open | Math);
        return;
    }
    if (const Fence f = parseFence(text); f.start >= 0) {
        setFormat(0, int(text.size()), m_syntax);
        const QString language = f.info.section(QRegularExpression(QStringLiteral("[\\s{,]")), 0, 0);
        setCurrentBlockState(pack(f.tilde, f.length, Code::languageId(language), 0));
        return;
    }
    if (text.isEmpty())
        return;

    static const QRegularExpression heading(QStringLiteral("^ {0,3}(#{1,6})(?:\\s+|$)"));
    static const QRegularExpression quote(QStringLiteral("^\\s*(?:>\\s?)+"));
    static const QRegularExpression item(QStringLiteral("^\\s*(?:[-+*]|[0-9٠-٩۰-۹]{1,9}[.)])\\s+(?:\\[[ xX]\\]\\s+)?"));
    static const QRegularExpression rule(QStringLiteral("^ {0,3}(?:(?:\\*\\s*){3,}|(?:-\\s*){3,}|(?:_\\s*){3,})$"));

    int from = 0;
    if (const auto m = quote.match(text); m.hasMatch()) {
        from = int(m.capturedEnd());
        setFormat(0, int(text.size()), m_quote);
        setFormat(0, from, m_syntax);
    }
    if (rule.match(text).hasMatch()) {
        setFormat(0, int(text.size()), m_syntax);
        return;
    }
    if (const auto m = heading.match(text); m.hasMatch()) {
        const QTextCharFormat &h = m_heading[m.capturedLength(1) - 1];
        setFormat(0, int(text.size()), h);
        style(0, int(m.capturedEnd()), m_syntax);
        from = int(m.capturedEnd());
    } else if (const auto l = item.match(text); !from && l.hasMatch()) {
        setFormat(0, int(l.capturedEnd()), m_syntax);
        from = int(l.capturedEnd());
    }
    inlineStyles(text, from);
}

// Its commands stand out a little.
void Highlighter::formula(int start, int length)
{
    style(start, length, m_code);
    static const QRegularExpression command(QStringLiteral("\\\\(?:[A-Za-z]+|.)"));
    const QString text = currentBlock().text();
    for (auto it = command.globalMatch(text.first(start + length), start); it.hasNext();) {
        const auto m = it.next();
        style(int(m.capturedStart()), int(m.capturedLength()), m_token[int(Code::Token::Name)]);
    }
}

void Highlighter::inlineStyles(const QString &text, int from)
{
    // Most lines have no inline markup, so skip the expressions for them.
    if (!text.contains(u'*') && !text.contains(u'_') && !text.contains(u'`') && !text.contains(u'[') && !text.contains(u'~') && !text.contains(u"==") && !text.contains(u'$'))
        return;

    // Code spans first: markup inside them is literal.
    QString rest = text;
    static const QRegularExpression span(QStringLiteral("(?<!`)(`+)(?!`)(.+?)(?<!`)\\1(?!`)"));
    for (auto it = span.globalMatch(text, from); it.hasNext();) {
        const auto m = it.next();
        style(int(m.capturedStart()), int(m.capturedLength()), m_syntax);
        style(int(m.capturedStart(2)), int(m.capturedLength(2)), m_codeSpan);
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i)
            rest[i] = u'\uFFFC';
    }
    static const QRegularExpression math(QStringLiteral("(?<![\\\\$])(\\${1,2})(?![\\s$])([^$]*?[^\\s\\\\$])\\1(?![0-9$])"));
    if (text.contains(u'$'))
        for (auto it = math.globalMatch(rest, from); it.hasNext();) {
            const auto m = it.next();
            if (m.captured().contains(u'\uFFFC'))
                continue;
            style(int(m.capturedStart()), int(m.capturedLength()), m_syntax);
            formula(int(m.capturedStart(2)), int(m.capturedLength(2)));
            for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i)
                rest[i] = u'\uFFFC';
        }
    static const QRegularExpression link(QStringLiteral("(!?\\[)([^\\]]*)(\\]\\()([^)]*)(\\))"));
    for (auto it = link.globalMatch(rest, from); it.hasNext();) {
        const auto m = it.next();
        for (int g : { 1, 3, 5 })
            style(int(m.capturedStart(g)), int(m.capturedLength(g)), m_syntax);
        style(int(m.capturedStart(2)), int(m.capturedLength(2)), m_link);
        style(int(m.capturedStart(4)), int(m.capturedLength(4)), m_url);
        for (qsizetype i = m.capturedStart(4); i < m.capturedEnd(4); ++i)
            rest[i] = u'\uFFFC';
    }
    struct Rule { QRegularExpression re; int marker; const QTextCharFormat *a, *b; };
    static const auto pattern = [](const char *s) { return QRegularExpression(QString::fromLatin1(s)); };
    static const QRegularExpression star3 = pattern("(?<![\\\\*])\\*{3}(?![\\s*])(.+?)(?<![\\s\\\\*])\\*{3}(?!\\*)");
    static const QRegularExpression star2 = pattern("(?<![\\\\*])\\*{2}(?![\\s*])(.+?)(?<![\\s\\\\*])\\*{2}(?!\\*)");
    static const QRegularExpression star1 = pattern("(?<![\\\\*])\\*(?![\\s*])(.+?)(?<![\\s\\\\*])\\*(?!\\*)");
    static const QRegularExpression under3(QStringLiteral("(?<![\\w\\\\])_{3}(?![\\s_])(.+?)(?<![\\s\\\\_])_{3}(?!\\w)"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression under2(QStringLiteral("(?<![\\w\\\\])_{2}(?![\\s_])(.+?)(?<![\\s\\\\_])_{2}(?!\\w)"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression under1(QStringLiteral("(?<![\\w\\\\])_(?![\\s_])(.+?)(?<![\\s\\\\_])_(?!\\w)"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression strike = pattern("(?<![\\\\~])~~(?![\\s~])(.+?)(?<![\\s\\\\~])~~(?!~)");
    static const QRegularExpression marked = pattern("(?<![\\\\=])==(?![\\s=])(.+?)(?<![\\s\\\\=])==(?!=)");
    const Rule rules[] = {
        { star3, 3, &m_strong, &m_emphasis }, { under3, 3, &m_strong, &m_emphasis },
        { star2, 2, &m_strong, nullptr }, { under2, 2, &m_strong, nullptr },
        { star1, 1, &m_emphasis, nullptr }, { under1, 1, &m_emphasis, nullptr },
        { strike, 2, &m_strike, nullptr }, { marked, 2, &m_marked, nullptr },
    };
    for (const Rule &r : rules) {
        for (auto it = r.re.globalMatch(rest, from); it.hasNext();) {
            const auto m = it.next();
            const int start = int(m.capturedStart()), end = int(m.capturedEnd());
            style(start, r.marker, m_syntax);
            style(end - r.marker, r.marker, m_syntax);
            style(start + r.marker, end - start - 2 * r.marker, *r.a);
            if (r.b)
                style(start + r.marker, end - start - 2 * r.marker, *r.b);
        }
    }
}
