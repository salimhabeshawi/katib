#include "codelexer.h"
#include "markdown.h"
#include <QHash>
#include <QSet>
#include <vector>

namespace Code {
namespace {

struct Language
{
    QString name;
    QSet<QString> keywords;
    QStringList lineComments;
    QString blockOpen, blockClose;
    QString quotes;         // single-line string delimiters
    QStringList longQuotes; // multi-line string delimiters, at most two
    bool caseless = false;
    bool markup = false;
};

struct Table
{
    std::vector<Language> list;
    QHash<QString, int> ids;

    void add(const char *names, const char *keywords, const char *comments, const char *open, const char *close,
             const char *quotes, const char *longQuotes = "", bool caseless = false, bool markup = false)
    {
        const auto words = [](const char *s) { return QString::fromLatin1(s).split(u' ', Qt::SkipEmptyParts); };
        const QStringList n = words(names), k = words(keywords);
        for (const QString &x : n)
            ids.insert(x, int(list.size()));
        list.push_back({ n.value(0), QSet<QString>(k.begin(), k.end()), words(comments), QString::fromLatin1(open),
                         QString::fromLatin1(close), QString::fromLatin1(quotes), words(longQuotes), caseless, markup });
    }

    Table()
    {
        add("text txt plain", "", "", "", "", "");
        add("python py python3", "and as assert async await break case class continue def del elif else except False finally for from global if import in is lambda match None nonlocal not or pass raise return self True try while with yield", "#", "", "", "\"'", "\"\"\" '''");
        add("javascript js jsx mjs typescript ts tsx", "abstract any as async await boolean break case catch class const continue debugger declare default delete do else enum export extends false finally for from function get if implements import in instanceof interface keyof let namespace new null number of private protected public readonly return set static string super switch this throw true try type typeof undefined unknown var void while yield", "//", "/*", "*/", "\"'", "`");
        add("cpp c++ cc cxx c h hpp objc", "alignas auto bool break case catch char class const consteval constexpr continue co_await co_return co_yield decltype default delete do double else enum explicit export extern false final float for friend goto if inline int long mutable namespace new noexcept nullptr operator override private protected public register requires return short signed sizeof static static_assert struct switch template this throw true try typedef typename union unsigned using virtual void volatile while", "//", "/*", "*/", "\"'");
        add("rust rs", "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while", "//", "/*", "*/", "\"");
        add("go golang", "break case chan const continue default defer else fallthrough false for func go goto if import interface map nil package range return select struct switch true type var", "//", "/*", "*/", "\"'", "`");
        add("java kotlin kt csharp cs c# scala swift dart", "abstract as async await base bool boolean break byte case catch char class companion const continue data default do double else enum extends extension false final finally float for foreach fun func guard if implements import in int interface internal is late let long namespace new nil null object open out override package private protected protocol public readonly record required return sealed short static string struct super switch this throw throws true try typealias using val var virtual void when where while yield", "//", "/*", "*/", "\"'", "\"\"\"");
        add("bash sh shell zsh fish console", "alias break case continue declare do done echo elif else esac eval exec exit export fi for function if in local read readonly return set shift source then trap unset until while", "#", "", "", "\"'");
        add("json jsonc json5", "true false null", "//", "/*", "*/", "\"");
        add("yaml yml", "true false null yes no on off", "#", "", "", "\"'");
        add("toml ini conf cfg", "true false", "# ;", "", "", "\"'", "\"\"\" '''");
        add("sql postgres postgresql mysql sqlite", "add all alter and as asc begin between by case check column commit constraint count create cross database default delete desc distinct drop else end exists foreign from full group having if in index inner insert into is join key left like limit not null offset on or order outer primary references returning right rollback select set table then union unique update using values view when where with", "--", "/*", "*/", "'\"", "", true);
        add("html xml svg vue xhtml", "", "", "<!--", "-->", "\"'", "", false, true);
        add("css scss less", "important media import supports keyframes font-face root hover focus not and", "//", "/*", "*/", "\"'");
        add("ruby rb", "alias and begin break case class def do else elsif end ensure false for if in module next nil not or redo rescue retry return self super then true undef unless until when while yield", "#", "", "", "\"'");
        add("php", "abstract and array as break case catch class const continue default do echo else elseif empty extends false final finally fn for foreach function global if implements interface isset match namespace new null or private protected public readonly return static switch this throw trait true try unset use var while yield", "// #", "/*", "*/", "\"'");
        add("lua", "and break do else elseif end false for function goto if in local nil not or repeat return then true until while", "--", "", "", "\"'");
        add("makefile make dockerfile docker", "add all arg cmd copy define endef endif entrypoint env expose from ifdef ifeq ifndef include run user volume workdir", "#", "", "", "\"'", "", true);
    }
};

const Table &table()
{
    static const Table t;
    return t;
}

bool isWord(QChar c) { return c.isLetterOrNumber() || c == u'_'; }

}

int languageId(const QString &name) { return table().ids.value(name.toLower(), 0); }
QString languageName(int id) { return id >= 0 && id < int(table().list.size()) ? table().list[id].name : QString(); }

QList<Span> lexLine(const QString &s, int language, int &state)
{
    QList<Span> out;
    if (language <= 0 || language >= int(table().list.size()))
        return out;
    const Language &l = table().list[language];
    const int n = int(s.size());
    int i = 0;

    // state 1: inside a block comment; 2 and 3: inside longQuotes[state - 2]
    const auto finish = [&](int start, int from, const QString &close, Token token, int openState) {
        const int end = int(s.indexOf(close, from));
        state = end < 0 ? openState : 0;
        i = end < 0 ? n : end + int(close.size());
        if (i > start)
            out.append({ start, i - start, token });
    };
    if (state == 1)
        finish(0, 0, l.blockClose, Token::Comment, 1);
    else if (state >= 2 && state - 2 < l.longQuotes.size())
        finish(0, 0, l.longQuotes[state - 2], Token::String, state);
    else
        state = 0;

    while (i < n) {
        const QChar c = s[i];
        const auto rest = QStringView(s).sliced(i);
        if (!l.blockOpen.isEmpty() && rest.startsWith(l.blockOpen)) {
            finish(i, i + int(l.blockOpen.size()), l.blockClose, Token::Comment, 1);
            continue;
        }
        bool comment = false;
        for (const QString &m : l.lineComments)
            // "#" and "//" also occur inside words and URLs.
            comment |= rest.startsWith(m) && (i == 0 || (m == u"#" ? s[i - 1].isSpace() : s[i - 1] != u':'));
        if (comment) {
            out.append({ i, n - i, Token::Comment });
            break;
        }
        int longQuote = -1;
        for (int q = 0; q < l.longQuotes.size() && longQuote < 0; ++q)
            if (rest.startsWith(l.longQuotes[q]))
                longQuote = q;
        if (longQuote >= 0) {
            const QString &q = l.longQuotes[longQuote];
            finish(i, i + int(q.size()), q, Token::String, 2 + longQuote);
            continue;
        }
        if (l.quotes.contains(c)) {
            int e = i + 1;
            while (e < n && s[e] != c)
                e += s[e] == u'\\' ? 2 : 1;
            e = qMin(n, e + 1);
            out.append({ i, e - i, Token::String });
            i = e;
            continue;
        }
        if (l.markup && c == u'<') {
            int e = i + 1;
            if (e < n && (s[e] == u'/' || s[e] == u'!'))
                ++e;
            while (e < n && (isWord(s[e]) || s[e] == u'-' || s[e] == u':'))
                ++e;
            out.append({ i, e - i, Token::Keyword });
            i = e;
            continue;
        }
        if (c.isDigit()) {
            int e = i + 1;
            while (e < n && (isWord(s[e]) || (s[e] == u'.' && e + 1 < n && s[e + 1].isDigit())))
                ++e;
            out.append({ i, e - i, Token::Number });
            i = e;
            continue;
        }
        if (isWord(c)) {
            int e = i + 1;
            while (e < n && isWord(s[e]))
                ++e;
            const QString word = s.sliced(i, e - i);
            int next = e;
            while (next < n && s[next] == u' ')
                ++next;
            if (l.keywords.contains(l.caseless ? word.toLower() : word))
                out.append({ i, e - i, Token::Keyword });
            else if (next < n && (s[next] == u'(' || ((l.name == u"yaml" || l.name == u"css") && s[next] == u':')
                                  || (l.name == u"toml" && s[next] == u'=')))
                out.append({ i, e - i, Token::Name });
            i = e;
            continue;
        }
        ++i;
    }
    return out;
}


QList<Stretch> arabicStretches(const QString &line, const QList<Span> &tokens)
{
    const auto direction = [&](qsizetype i) { return Markdown::firstStrong(QStringView(line).sliced(i, 1)); };
    QList<Stretch> all;
    if (Markdown::firstStrong(line) == Direction::Auto)
        return all;
    bool latin = false; // a line without any is prose, not code
    for (qsizetype i = 0; i < line.size() && !latin; ++i)
        latin = direction(i) == Direction::Ltr;
    if (!latin && tokens.isEmpty())
        return all;

    int start = -1;
    for (int i = 0; i < line.size(); ++i) {
        const Direction d = direction(i);
        if (d == Direction::Ltr)
            start = -1;
        if (d != Direction::Rtl)
            continue;
        if (start < 0)
            start = i;
        int next = i + 1; // the letter after this one
        while (next < line.size() && direction(next) == Direction::Auto)
            ++next;
        int end = -1;
        const auto token = std::find_if(tokens.begin(), tokens.end(), [&](const Span &s) { return s.start <= i && i < s.start + s.length; });
        if (token != tokens.end()) {
            // Text in a string or a comment stays whole.
            const int close = token->start + token->length;
            if (close <= next) {
                end = close;
                while (end > i + 1 && QStringView(u"\"'`*/-> ").contains(line[end - 1]))
                    --end;
            }
        } else {
            for (int k = i + 1; k < next && end < 0; ++k)
                if (QStringView(u"\"'`()[]{}<>=,;|+*/\\&").contains(line[k]) || std::any_of(tokens.begin(), tokens.end(), [&](const Span &s) { return s.start == k; }))
                    end = k;
        }
        if (end < 0)
            continue;
        if (end < line.size())
            all.append({ start, end });
        start = -1;
    }
    return all;
}
}
