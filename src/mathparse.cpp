#include "mathparse.h"
#include <QHash>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace MathText {

QString character(char32_t c) { return c ? QString::fromUcs4(&c, 1) : QString(); }

namespace {

struct Known { const char *name; char32_t ch; Class cls; };
using enum Class;
constexpr Known kSymbols[] = {
    // Greek
    { "alpha", U'α', Ord }, { "beta", U'β', Ord }, { "gamma", U'γ', Ord }, { "delta", U'δ', Ord }, { "epsilon", U'ϵ', Ord }, { "varepsilon", U'ε', Ord },
    { "zeta", U'ζ', Ord }, { "eta", U'η', Ord }, { "theta", U'θ', Ord }, { "vartheta", U'ϑ', Ord }, { "iota", U'ι', Ord }, { "kappa", U'κ', Ord },
    { "lambda", U'λ', Ord }, { "mu", U'μ', Ord }, { "nu", U'ν', Ord }, { "xi", U'ξ', Ord }, { "omicron", U'ο', Ord }, { "pi", U'π', Ord }, { "varpi", U'ϖ', Ord },
    { "rho", U'ρ', Ord }, { "varrho", U'ϱ', Ord }, { "sigma", U'σ', Ord }, { "varsigma", U'ς', Ord }, { "tau", U'τ', Ord }, { "upsilon", U'υ', Ord },
    { "phi", U'ϕ', Ord }, { "varphi", U'φ', Ord }, { "chi", U'χ', Ord }, { "psi", U'ψ', Ord }, { "omega", U'ω', Ord },
    { "Gamma", U'Γ', Ord }, { "Delta", U'Δ', Ord }, { "Theta", U'Θ', Ord }, { "Lambda", U'Λ', Ord }, { "Xi", U'Ξ', Ord }, { "Pi", U'Π', Ord },
    { "Sigma", U'Σ', Ord }, { "Upsilon", U'Υ', Ord }, { "Phi", U'Φ', Ord }, { "Psi", U'Ψ', Ord }, { "Omega", U'Ω', Ord },
    // Letters and signs
    { "infty", U'∞', Ord }, { "partial", U'∂', Ord }, { "nabla", U'∇', Ord }, { "ell", U'ℓ', Ord }, { "hbar", U'ℏ', Ord }, { "hslash", U'ℏ', Ord }, { "Re", U'ℜ', Ord }, { "Im", U'ℑ', Ord },
    { "aleph", U'ℵ', Ord }, { "beth", U'ℶ', Ord }, { "wp", U'℘', Ord }, { "forall", U'∀', Ord }, { "exists", U'∃', Ord }, { "nexists", U'∄', Ord }, { "emptyset", U'∅', Ord }, { "varnothing", U'∅', Ord },
    { "neg", U'¬', Ord }, { "lnot", U'¬', Ord }, { "top", U'⊤', Ord }, { "bot", U'⊥', Ord }, { "angle", U'∠', Ord }, { "measuredangle", U'∡', Ord }, { "triangle", U'△', Ord }, { "square", U'□', Ord }, { "Box", U'□', Ord },
    { "blacksquare", U'■', Ord }, { "degree", U'°', Ord }, { "prime", U'′', Ord }, { "dagger", U'†', Bin }, { "ddagger", U'‡', Bin }, { "imath", U'ı', Ord }, { "jmath", U'ȷ', Ord },
    { "clubsuit", U'♣', Ord }, { "diamondsuit", U'♢', Ord }, { "heartsuit", U'♡', Ord }, { "spadesuit", U'♠', Ord }, { "checkmark", U'✓', Ord }, { "surd", U'√', Ord }, { "backslash", U'\\', Ord },
    { "%", U'%', Ord }, { "$", U'$', Ord }, { "#", U'#', Ord }, { "&", U'&', Ord }, { "_", U'_', Ord }, { "copyright", U'©', Ord }, { "pounds", U'£', Ord }, { "euro", U'€', Ord },
    { "ldots", U'…', Inner }, { "dots", U'…', Inner }, { "dotso", U'…', Inner }, { "dotsc", U'…', Inner }, { "cdots", U'⋯', Inner }, { "dotsb", U'⋯', Inner }, { "dotsm", U'⋯', Inner }, { "dotsi", U'⋯', Inner }, { "vdots", U'⋮', Ord }, { "ddots", U'⋱', Inner },
    // Between two things
    { "pm", U'±', Bin }, { "mp", U'∓', Bin }, { "times", U'×', Bin }, { "div", U'÷', Bin }, { "cdot", U'⋅', Bin }, { "ast", U'∗', Bin }, { "star", U'⋆', Bin }, { "circ", U'∘', Bin }, { "bullet", U'∙', Bin },
    { "cap", U'∩', Bin }, { "cup", U'∪', Bin }, { "uplus", U'⊎', Bin }, { "sqcap", U'⊓', Bin }, { "sqcup", U'⊔', Bin }, { "vee", U'∨', Bin }, { "lor", U'∨', Bin }, { "wedge", U'∧', Bin }, { "land", U'∧', Bin },
    { "setminus", U'∖', Bin }, { "smallsetminus", U'∖', Bin }, { "wr", U'≀', Bin }, { "oplus", U'⊕', Bin }, { "ominus", U'⊖', Bin }, { "otimes", U'⊗', Bin }, { "oslash", U'⊘', Bin }, { "odot", U'⊙', Bin },
    { "diamond", U'⋄', Bin }, { "triangleleft", U'◁', Bin }, { "triangleright", U'▷', Bin }, { "amalg", U'⨿', Bin }, { "ltimes", U'⋉', Bin }, { "rtimes", U'⋊', Bin }, { "boxplus", U'⊞', Bin }, { "boxtimes", U'⊠', Bin },
    // Comparing
    { "le", U'≤', Rel }, { "leq", U'≤', Rel }, { "ge", U'≥', Rel }, { "geq", U'≥', Rel }, { "ne", U'≠', Rel }, { "neq", U'≠', Rel }, { "leqslant", U'⩽', Rel }, { "geqslant", U'⩾', Rel }, { "ll", U'≪', Rel }, { "gg", U'≫', Rel },
    { "lt", U'<', Rel }, { "gt", U'>', Rel }, { "equiv", U'≡', Rel }, { "sim", U'∼', Rel }, { "simeq", U'≃', Rel }, { "approx", U'≈', Rel }, { "cong", U'≅', Rel }, { "propto", U'∝', Rel }, { "asymp", U'≍', Rel }, { "doteq", U'≐', Rel },
    { "triangleq", U'≜', Rel }, { "coloneqq", U'≔', Rel }, { "prec", U'≺', Rel }, { "succ", U'≻', Rel }, { "preceq", U'⪯', Rel }, { "succeq", U'⪰', Rel }, { "lesssim", U'≲', Rel }, { "gtrsim", U'≳', Rel }, { "nless", U'≮', Rel }, { "ngtr", U'≯', Rel }, { "nleq", U'≰', Rel }, { "ngeq", U'≱', Rel },
    { "subset", U'⊂', Rel }, { "supset", U'⊃', Rel }, { "subseteq", U'⊆', Rel }, { "supseteq", U'⊇', Rel }, { "subsetneq", U'⊊', Rel }, { "supsetneq", U'⊋', Rel }, { "nsubseteq", U'⊈', Rel }, { "sqsubseteq", U'⊑', Rel }, { "sqsupseteq", U'⊒', Rel },
    { "in", U'∈', Rel }, { "notin", U'∉', Rel }, { "ni", U'∋', Rel }, { "owns", U'∋', Rel }, { "mid", U'∣', Rel }, { "nmid", U'∤', Rel }, { "parallel", U'∥', Rel }, { "nparallel", U'∦', Rel }, { "perp", U'⟂', Rel }, { "vdash", U'⊢', Rel }, { "dashv", U'⊣', Rel }, { "models", U'⊨', Rel }, { "vDash", U'⊨', Rel }, { "bowtie", U'⋈', Rel },
    { "therefore", U'∴', Rel }, { "because", U'∵', Rel }, { "colon", U':', Punct },
    // Arrows
    { "to", U'→', Rel }, { "rightarrow", U'→', Rel }, { "leftarrow", U'←', Rel }, { "gets", U'←', Rel }, { "leftrightarrow", U'↔', Rel }, { "uparrow", U'↑', Rel }, { "downarrow", U'↓', Rel }, { "updownarrow", U'↕', Rel },
    { "Rightarrow", U'⇒', Rel }, { "Leftarrow", U'⇐', Rel }, { "Leftrightarrow", U'⇔', Rel }, { "Uparrow", U'⇑', Rel }, { "Downarrow", U'⇓', Rel }, { "Updownarrow", U'⇕', Rel }, { "implies", U'⟹', Rel }, { "impliedby", U'⟸', Rel }, { "iff", U'⟺', Rel },
    { "longrightarrow", U'⟶', Rel }, { "longleftarrow", U'⟵', Rel }, { "longleftrightarrow", U'⟷', Rel }, { "Longrightarrow", U'⟹', Rel }, { "Longleftarrow", U'⟸', Rel }, { "Longleftrightarrow", U'⟺', Rel }, { "mapsto", U'↦', Rel }, { "longmapsto", U'⟼', Rel },
    { "hookrightarrow", U'↪', Rel }, { "hookleftarrow", U'↩', Rel }, { "nearrow", U'↗', Rel }, { "searrow", U'↘', Rel }, { "swarrow", U'↙', Rel }, { "nwarrow", U'↖', Rel }, { "rightharpoonup", U'⇀', Rel }, { "rightharpoondown", U'⇁', Rel }, { "leftharpoonup", U'↼', Rel }, { "leftharpoondown", U'↽', Rel },
    { "rightleftharpoons", U'⇌', Rel }, { "leftrightharpoons", U'⇋', Rel }, { "rightleftarrows", U'⇄', Rel }, { "leadsto", U'⇝', Rel }, { "rightsquigarrow", U'⇝', Rel }, { "nrightarrow", U'↛', Rel }, { "nRightarrow", U'⇏', Rel }, { "circlearrowright", U'↻', Rel },
    // Brackets
    { "{", U'{', Open }, { "}", U'}', Close }, { "lbrace", U'{', Open }, { "rbrace", U'}', Close }, { "lbrack", U'[', Open }, { "rbrack", U']', Close }, { "langle", U'⟨', Open }, { "rangle", U'⟩', Close }, { "lfloor", U'⌊', Open }, { "rfloor", U'⌋', Close }, { "lceil", U'⌈', Open }, { "rceil", U'⌉', Close },
    { "|", U'‖', Ord }, { "Vert", U'‖', Ord }, { "vert", U'|', Ord }, { "lvert", U'|', Open }, { "rvert", U'|', Close }, { "lVert", U'‖', Open }, { "rVert", U'‖', Close }, { "lgroup", U'⟮', Open }, { "rgroup", U'⟯', Close }, { "ulcorner", U'⌜', Open }, { "urcorner", U'⌝', Close },
};
constexpr Known kOperators[] = { // Rel here means that scripts stay at the side
    { "sum", U'∑', Op }, { "prod", U'∏', Op }, { "coprod", U'∐', Op }, { "int", U'∫', Rel }, { "iint", U'∬', Rel }, { "iiint", U'∭', Rel }, { "oint", U'∮', Rel }, { "oiint", U'∯', Rel },
    { "bigcap", U'⋂', Op }, { "bigcup", U'⋃', Op }, { "bigvee", U'⋁', Op }, { "bigwedge", U'⋀', Op }, { "bigoplus", U'⨁', Op }, { "bigotimes", U'⨂', Op }, { "bigodot", U'⨀', Op }, { "biguplus", U'⨄', Op }, { "bigsqcup", U'⨆', Op },
};
constexpr const char *kFunctions[] = { "arccos", "arcsin", "arctan", "arg", "cos", "cosh", "cot", "coth", "csc", "deg", "dim", "exp", "hom", "ker", "lg", "ln", "log", "sec", "sin", "sinh", "tan", "tanh", "sgn" };
constexpr const char *kLimitFunctions[] = { "det", "gcd", "inf", "lim", "max", "min", "Pr", "sup", "limsup", "liminf", "argmax", "argmin" };
struct Mark { const char *name; char32_t ch; int flag; }; // 1: under, 2: wide
constexpr Mark kAccents[] = { { "hat", 0x302, 0 }, { "widehat", 0x302, 2 }, { "tilde", 0x303, 0 }, { "widetilde", 0x303, 2 }, { "bar", 0x304, 0 }, { "breve", 0x306, 0 }, { "dot", 0x307, 0 }, { "ddot", 0x308, 0 }, { "dddot", 0x20db, 0 },
    { "mathring", 0x30a, 0 }, { "check", 0x30c, 0 }, { "acute", 0x301, 0 }, { "grave", 0x300, 0 }, { "vec", 0x20d7, 0 }, { "overrightarrow", 0x20d7, 2 }, { "overleftarrow", 0x20d6, 2 },
    { "overbrace", 0x23de, 2 }, { "underbrace", 0x23df, 3 }, { "overparen", 0x23dc, 2 }, { "underparen", 0x23dd, 3 } };
constexpr std::pair<const char *, double> kSpaces[] = { { ",", 3 / 18. }, { "thinspace", 3 / 18. }, { ":", 4 / 18. }, { ">", 4 / 18. }, { "medspace", 4 / 18. }, { ";", 5 / 18. }, { "thickspace", 5 / 18. }, { "!", -3 / 18. }, { "negthinspace", -3 / 18. },
    { " ", .25 }, { "enspace", .5 }, { "quad", 1 }, { "qquad", 2 }, { "space", .25 } };

enum Alphabet { Italic, Upright, Bold, BoldItalic, Double, Script, Fraktur, Sans, Mono };

// The character of a letter in one of the alphabets for mathematics.
char32_t styled(char32_t c, Alphabet a)
{
    if (a == Upright)
        return c;
    if (c >= '0' && c <= '9') {
        const char32_t from = a == Bold || a == BoldItalic ? 0x1d7ce : a == Double ? 0x1d7d8 : a == Sans ? 0x1d7e2 : a == Mono ? 0x1d7f6 : 0;
        return from ? from + (c - '0') : c;
    }
    const bool upper = c >= 'A' && c <= 'Z', lower = c >= 'a' && c <= 'z';
    if (upper || lower) {
        static const QHash<std::pair<int, char32_t>, char32_t> gaps{ { { Italic, 'h' }, U'ℎ' }, { { Double, 'C' }, U'ℂ' }, { { Double, 'H' }, U'ℍ' }, { { Double, 'N' }, U'ℕ' }, { { Double, 'P' }, U'ℙ' }, { { Double, 'Q' }, U'ℚ' }, { { Double, 'R' }, U'ℝ' }, { { Double, 'Z' }, U'ℤ' },
            { { Script, 'B' }, U'ℬ' }, { { Script, 'E' }, U'ℰ' }, { { Script, 'F' }, U'ℱ' }, { { Script, 'H' }, U'ℋ' }, { { Script, 'I' }, U'ℐ' }, { { Script, 'L' }, U'ℒ' }, { { Script, 'M' }, U'ℳ' }, { { Script, 'R' }, U'ℛ' }, { { Script, 'e' }, U'ℯ' }, { { Script, 'g' }, U'ℊ' }, { { Script, 'o' }, U'ℴ' },
            { { Fraktur, 'C' }, U'ℭ' }, { { Fraktur, 'H' }, U'ℌ' }, { { Fraktur, 'I' }, U'ℑ' }, { { Fraktur, 'R' }, U'ℜ' }, { { Fraktur, 'Z' }, U'ℨ' } };
        if (const auto it = gaps.constFind({ int(a), c }); it != gaps.cend())
            return *it;
        static constexpr char32_t from[] = { 0x1d434, 0, 0x1d400, 0x1d468, 0x1d538, 0x1d49c, 0x1d504, 0x1d5a0, 0x1d670 };
        return from[a] + (upper ? c - 'A' : c - 'a' + 26);
    }
    const bool big = c >= U'Α' && c <= U'Ω', small = c >= U'α' && c <= U'ω';
    static constexpr std::u32string_view odd = U"∂ϵϑϰϕϱϖ";
    if (a != Italic && a != Bold && a != BoldItalic)
        return c;
    if (big && a == Italic)
        return c; // capitals stand upright, as in LaTeX
    const char32_t from = a == Bold ? 0x1d6a8 : a == Italic ? 0x1d6e2 : 0x1d71c;
    if (big)
        return from + (c - U'Α');
    if (small)
        return from + 26 + (c - U'α');
    if (const auto at = odd.find(c); at != odd.npos && !(a == Italic && c == U'∂'))
        return from + 51 + char32_t(at);
    return c;
}

bool isRightToLeft(QChar c) { return c.direction() == QChar::DirAL || c.direction() == QChar::DirR || c.direction() == QChar::DirAN; }

class Parser
{
public:
    explicit Parser(const QString &tex) : s(tex) {}
    Node all()
    {
        Node n = row({});
        while (at < s.size()) { // a stray } or \right
            ++at;
            n.kids += row({}).kids;
        }
        return n;
    }

private:
    const QString &s;
    qsizetype at = 0;
    int depth = 0;
    Alphabet alphabet = Italic;
    bool m_chosen = false; // an alphabet was asked for, which numbers follow as well

    void skipSpace()
    {
        while (at < s.size()) {
            if (s[at].isSpace())
                ++at;
            else if (s[at] == u'%')
                while (at < s.size() && s[at] != u'\n')
                    ++at;
            else
                break;
        }
    }
    QString command() // after the backslash
    {
        if (at >= s.size())
            return {};
        const qsizetype from = at++;
        if (s[from].unicode() < 0x80 && s[from].isLetter()) {
            while (at < s.size() && s[at].unicode() < 0x80 && s[at].isLetter())
                ++at;
            const QString name = s.sliced(from, at - from);
            if (at < s.size() && s[at] == u'*')
                ++at;
            return name;
        }
        return s.sliced(from, 1);
    }
    QString peekCommand()
    {
        const qsizetype was = at;
        QString name;
        if (at < s.size() && s[at] == u'\\') {
            ++at;
            name = command();
        }
        at = was;
        return name;
    }

    static Node symbol(char32_t c, Class cls = Ord)
    {
        Node n;
        n.kind = Node::Symbol;
        n.ch = c;
        n.cls = cls;
        return n;
    }
    static Node space(double ems)
    {
        Node n;
        n.kind = Node::Space;
        n.size = ems;
        return n;
    }
    static Node with(Node::Kind kind, QList<Node> kids, char32_t ch = 0, int flag = 0)
    {
        Node n;
        n.kind = kind;
        n.kids = std::move(kids);
        n.ch = ch;
        n.flag = flag;
        return n;
    }
    static Node error(const QString &text)
    {
        Node n;
        n.kind = Node::Error;
        n.text = text;
        return n;
    }

    // Reads until one of the things a row can end at, which stays unread:
    // } & \\ \right \middle \end or, when asked for, ].
    Node row(QStringView stop)
    {
        Node r;
        if (depth > 60) { // nobody writes this; it would only use up the stack
            at = s.size();
            return error(u"…"_s);
        }
        ++depth;
        const Alphabet before = alphabet;
        const bool chosen = m_chosen;
        while (true) {
            skipSpace();
            if (at >= s.size() || s[at] == u'}' || s[at] == u'&' || stop.contains(s[at]))
                break;
            if (s[at] == u'\\') {
                const QString name = peekCommand();
                if (name == u"\\" || name == u"cr" || name == u"right" || name == u"middle" || name == u"end")
                    break;
                // These hold for the rest of the row.
                static const QHash<QString, int> styles{ { u"displaystyle"_s, 0 }, { u"textstyle"_s, 1 }, { u"scriptstyle"_s, 2 }, { u"scriptscriptstyle"_s, 3 } };
                if (const int style = styles.value(name, -1); style >= 0) {
                    ++at, command();
                    Node n = with(Node::Style, { row(stop) });
                    n.size = style;
                    r.kids << n;
                    break;
                }
                if (name == u"color") {
                    ++at, command();
                    const QColor c = QColor::fromString(raw());
                    Node n = with(Node::Colour, { row(stop) });
                    n.colour = c;
                    r.kids << n;
                    break;
                }
                static const QHash<QString, Alphabet> old{ { u"rm"_s, Upright }, { u"bf"_s, Bold }, { u"it"_s, Italic }, { u"cal"_s, Script } };
                if (const auto it = old.constFind(name); it != old.cend()) {
                    ++at, command();
                    alphabet = *it;
                    m_chosen = true;
                    continue;
                }
            }
            if (s[at] == u'^' || s[at] == u'_' || s[at] == u'\'') {
                scripts(r.kids);
                continue;
            }
            const qsizetype was = at;
            r.kids << atom();
            if (at == was)
                ++at;
        }
        alphabet = before;
        m_chosen = chosen;
        --depth;
        return r;
    }

    void scripts(QList<Node> &kids)
    {
        Node base;
        if (!kids.isEmpty() && kids.last().kind != Node::Space)
            base = kids.takeLast();
        Node lower, upper;
        for (;;) {
            skipSpace();
            if (at >= s.size())
                break;
            if (s[at] == u'\'') {
                int n = 0;
                while (at < s.size() && s[at] == u'\'')
                    ++n, ++at;
                static constexpr char32_t primes[] = { U'′', U'″', U'‴' };
                upper.kids << symbol(primes[qMin(n, 3) - 1]);
                for (; n > 3; --n)
                    upper.kids << symbol(U'′');
            } else if (s[at] == u'^' || s[at] == u'_') {
                Node &which = s[at] == u'^' ? upper : lower;
                ++at;
                which.kids << argument();
            } else {
                break;
            }
        }
        Node n = with(Node::Scripts, { base, lower, upper });
        n.cls = base.cls;
        n.limits = base.limits;
        kids << n;
    }

    // One thing: {a group}, a command with its arguments, or a character.
    Node argument()
    {
        skipSpace();
        if (at >= s.size())
            return {};
        if (depth > 60) {
            at = s.size();
            return error(u"…"_s);
        }
        ++depth;
        Node n = oneArgument();
        --depth;
        return n;
    }
    Node oneArgument()
    {
        if (s[at] == u'{') {
            ++at;
            Node n = row({});
            if (at < s.size() && s[at] == u'}')
                ++at;
            return n;
        }
        if (s[at].isDigit()) // x^23 is x²3
            return symbol(styled(s[at++].unicode(), m_chosen ? alphabet : Upright));
        const qsizetype was = at;
        Node n = atom();
        if (at == was)
            ++at;
        return n;
    }
    QString raw() // the text of a group, as it stands
    {
        skipSpace();
        if (at >= s.size() || s[at] != u'{')
            return at < s.size() ? s.sliced(at++, 1) : QString();
        const qsizetype from = ++at;
        for (int open = 1; at < s.size(); ++at) {
            if (s[at] == u'\\') {
                ++at;
                continue;
            }
            open += s[at] == u'{' ? 1 : s[at] == u'}' ? -1 : 0;
            if (!open)
                break;
        }
        at = qMin(at, s.size());
        const QString text = s.sliced(from, at - from);
        at = qMin(at + 1, s.size());
        return text;
    }
    bool option(QChar open)
    {
        skipSpace();
        if (at < s.size() && s[at] == open) {
            ++at;
            return true;
        }
        return false;
    }

    char32_t delimiter()
    {
        skipSpace();
        if (at >= s.size())
            return 0;
        if (s[at] == u'\\') {
            ++at;
            const QString name = command();
            for (const Known &k : kSymbols)
                if (name == QLatin1StringView(k.name))
                    return k.ch;
            return 0;
        }
        const QChar c = s[at++];
        return c == u'.' ? 0 : c == u'<' ? U'⟨' : c == u'>' ? U'⟩' : c.unicode();
    }

    Node words(int flag)
    {
        // Text can hold formulas: \text{if $x$}
        QString text = raw();
        Node all;
        const QStringList parts = text.split(u'$');
        for (qsizetype i = 0; i < parts.size(); ++i) {
            if (i % 2 && i + 1 < parts.size()) {
                all.kids << Parser(parts[i]).all();
            } else if (!parts[i].isEmpty()) {
                Node n;
                n.kind = Node::Words;
                n.flag = flag;
                n.text = parts[i];
                static const QRegularExpression escape(u"\\\\([%$#&_{} ])"_s);
                n.text.replace(escape, u"\\1"_s).replace(u'~', QChar::Nbsp);
                all.kids << n;
            }
        }
        return all.kids.size() == 1 ? all.kids.first() : all;
    }

    Node inAlphabet(Alphabet a)
    {
        const Alphabet before = std::exchange(alphabet, a);
        const bool chosen = std::exchange(m_chosen, true);
        Node n = argument();
        alphabet = before;
        m_chosen = chosen;
        return n;
    }

    Node fraction(int style, int flag = 0, char32_t open = 0, char32_t close = 0)
    {
        Node above = argument(), below = argument();
        Node n = with(Node::Fraction, { above, below }, open, flag);
        n.ch2 = close;
        n.cls = Inner;
        if (style < 0)
            return n;
        Node outer = with(Node::Style, { n });
        outer.size = style;
        outer.cls = Inner;
        return outer;
    }

    Node fence()
    {
        Node n = with(Node::Fence, {}, delimiter());
        n.cls = Inner;
        for (;;) {
            Node part = row({});
            n.kids += part.kids;
            const QString name = peekCommand();
            if (name == u"middle") {
                ++at, command();
                Node bar = symbol(delimiter(), Rel);
                bar.stretch = true;
                n.kids << bar;
            } else if (name == u"right") {
                ++at, command();
                n.ch2 = delimiter();
                return n;
            } else {
                return n; // never closed
            }
        }
    }

    Node table(const QString &name)
    {
        Node n;
        n.kind = Node::Table;
        const QString kind = name.endsWith(u'*') ? name.chopped(1) : name;
        const QHash<QString, std::pair<char32_t, char32_t>> brackets{ { u"pmatrix"_s, { '(', ')' } }, { u"bmatrix"_s, { '[', ']' } }, { u"Bmatrix"_s, { '{', '}' } }, { u"vmatrix"_s, { '|', '|' } },
            { u"Vmatrix"_s, { U'‖', U'‖' } }, { u"cases"_s, { '{', 0 } }, { u"rcases"_s, { 0, '}' } } };
        std::tie(n.ch, n.ch2) = brackets.value(kind);
        if (kind.endsWith(u"cases"))
            n.align = u"l"_s;
        else if (kind.startsWith(u"align") || kind == u"split" || kind == u"eqnarray")
            n.flag = 1; // pairs of columns that meet at the = sign
        else if (kind.startsWith(u"gather") || kind == u"equation" || kind == u"multline")
            n.flag = 2;
        if (kind == u"alignedat" || kind == u"alignat")
            raw();
        if (kind == u"array")
            n.align = raw();
        if (kind == u"smallmatrix")
            n.size = 2;
        n.cls = n.ch || n.ch2 ? Inner : Ord;
        QList<QList<Node>> rows{ {} };
        for (;;) {
            Node cell = row({});
            rows.last() << cell;
            if (at < s.size() && s[at] == u'&') {
                ++at;
                continue;
            }
            const QString next = peekCommand();
            if (next == u"\\" || next == u"cr") {
                ++at, command();
                if (option(u'[')) // extra space between rows
                    while (at < s.size() && s[at++] != u']') { }
                while (peekCommand() == u"hline")
                    ++at, command(), skipSpace();
                skipSpace();
                rows << QList<Node>();
                continue;
            }
            if (next == u"end") {
                ++at, command();
                raw();
                break;
            }
            if (next == u"right" || next == u"middle") {
                ++at, command();
                delimiter();
                continue;
            }
            if (at >= s.size())
                break;
            ++at; // a stray }
        }
        if (rows.size() > 1 && rows.last().size() == 1 && rows.last().first().isEmpty())
            rows.removeLast();
        for (const auto &r : std::as_const(rows))
            n.columns = qMax(n.columns, int(r.size()));
        if (rows.size() * n.columns > 5000)
            return error(u"…"_s);
        for (auto &r : rows) {
            r.resize(n.columns);
            n.kids += r;
        }
        return n;
    }

    Node atom()
    {
        const QChar c = s[at];
        if (c == u'{') {
            Node n = argument();
            return n;
        }
        if (c == u'\\') {
            ++at;
            return named(command());
        }
        if (c == u'~') {
            ++at;
            return space(.25);
        }
        if (c >= u'0' && c <= u'9') { // a whole number, with its point
            Node n = symbol(0);
            while (at < s.size() && ((s[at] >= u'0' && s[at] <= u'9') || ((s[at] == u'.' || s[at] == u',') && at + 1 < s.size() && s[at + 1] >= u'0' && s[at + 1] <= u'9' && s[at] == u'.')))
                n.text += character(styled(s[at++].unicode(), m_chosen ? alphabet : Upright));
            return n;
        }
        if (isRightToLeft(c)) { // Arabic needs its letters joined, so a word stays whole
            Node n;
            n.kind = Node::Words;
            while (at < s.size() && (isRightToLeft(s[at]) || s[at].isMark()))
                n.text += s[at++];
            return n;
        }
        char32_t u = c.unicode();
        ++at;
        if (c.isHighSurrogate() && at < s.size())
            u = QChar::surrogateToUcs4(c, s[at++]);
        switch (u) {
        case '+': return symbol('+', Bin);
        case '-': return symbol(U'−', Bin);
        case '*': return symbol(U'∗', Bin);
        case '/': return symbol('/', Ord);
        case '=': case '<': case '>': case ':': return symbol(u, Rel);
        case ',': case ';': return symbol(u, Punct);
        case '(': case '[': return symbol(u, Open);
        case ')': case ']': case '!': case '?': return symbol(u, Close);
        default: break;
        }
        for (const Known &k : kSymbols)
            if (k.ch == u && u > 0x7f)
                return known(k);
        for (const Known &k : kOperators)
            if (k.ch == u)
                return big(k);
        Node n = symbol(styled(u, alphabet));
        n.upright = alphabet == Upright;
        return n;
    }

    Node known(const Known &k)
    {
        const bool greek = (k.ch >= U'Α' && k.ch <= U'ω') || k.ch == U'ϵ' || k.ch == U'ϑ' || k.ch == U'ϕ' || k.ch == U'ϱ' || k.ch == U'ϖ';
        Node n = symbol(greek || (k.ch == U'∂' && alphabet != Italic) ? styled(k.ch, alphabet == Bold ? BoldItalic : alphabet) : k.ch, k.cls);
        n.upright = true;
        return n;
    }
    static Node big(const Known &k)
    {
        Node n = symbol(k.ch, Op);
        n.stretch = true;
        n.limits = k.cls == Op;
        return n;
    }
    static Node function(const QString &name, bool limits)
    {
        Node n = symbol(0, Op);
        n.text = name;
        n.limits = limits;
        n.upright = true;
        return n;
    }

    Node named(const QString &name)
    {
        if (name.isEmpty())
            return error(u"\\"_s);
        for (const Known &k : kSymbols)
            if (name == QLatin1StringView(k.name))
                return known(k);
        for (const Known &k : kOperators)
            if (name == QLatin1StringView(k.name))
                return withLimits(big(k));
        for (const char *f : kFunctions)
            if (name == QLatin1StringView(f))
                return function(name, false);
        for (const char *f : kLimitFunctions)
            if (name == QLatin1StringView(f)) {
                QString shown = name;
                if (name.size() == 6 && (name.startsWith(u"lim") || name.startsWith(u"arg")))
                    shown.insert(3, QChar(0x2009));
                return withLimits(function(shown, true));
            }
        for (const Mark &m : kAccents)
            if (name == QLatin1StringView(m.name)) {
                Node n = with(Node::Accent, { argument() }, m.ch, m.flag);
                n.limits = m.ch == 0x23de || m.ch == 0x23df || m.ch == 0x23dc || m.ch == 0x23dd; // a note above or below the brace
                if (n.limits)
                    n.cls = Op;
                return n;
            }
        for (const auto &[n, ems] : kSpaces)
            if (name == QLatin1StringView(n))
                return space(ems);
        if (name == u"frac" || name == u"cfrac")
            return fraction(name == u"cfrac" ? 0 : -1);
        if (name == u"dfrac")
            return fraction(0);
        if (name == u"tfrac")
            return fraction(1);
        if (name == u"binom" || name == u"dbinom" || name == u"tbinom")
            return fraction(name[0] == u'd' ? 0 : name[0] == u't' ? 1 : -1, 1, '(', ')');
        if (name == u"sqrt") {
            Node degree;
            const bool has = option(u'[');
            if (has) {
                degree = row(u"]");
                if (at < s.size())
                    ++at;
            }
            Node n = with(Node::Root, { argument() });
            if (has)
                n.kids << degree;
            return n;
        }
        if (name == u"left")
            return fence();
        if (name == u"begin")
            return table(raw());
        static const QHash<QString, std::pair<double, Class>> sizes{ { u"big"_s, { 1.2, Ord } }, { u"Big"_s, { 1.8, Ord } }, { u"bigg"_s, { 2.4, Ord } }, { u"Bigg"_s, { 3, Ord } },
            { u"bigl"_s, { 1.2, Open } }, { u"Bigl"_s, { 1.8, Open } }, { u"biggl"_s, { 2.4, Open } }, { u"Biggl"_s, { 3, Open } }, { u"bigr"_s, { 1.2, Close } }, { u"Bigr"_s, { 1.8, Close } }, { u"biggr"_s, { 2.4, Close } }, { u"Biggr"_s, { 3, Close } },
            { u"bigm"_s, { 1.2, Rel } }, { u"Bigm"_s, { 1.8, Rel } } };
        if (const auto it = sizes.constFind(name); it != sizes.cend()) {
            Node n = with(Node::Big, {}, delimiter());
            n.size = it->first;
            n.cls = it->second;
            return n;
        }
        static const QHash<QString, Alphabet> alphabets{ { u"mathrm"_s, Upright }, { u"mathup"_s, Upright }, { u"mathbf"_s, Bold }, { u"mathit"_s, Italic }, { u"mathnormal"_s, Italic }, { u"boldsymbol"_s, BoldItalic }, { u"bm"_s, BoldItalic },
            { u"mathbb"_s, Double }, { u"mathcal"_s, Script }, { u"mathscr"_s, Script }, { u"mathfrak"_s, Fraktur }, { u"mathsf"_s, Sans }, { u"mathtt"_s, Mono } };
        if (const auto it = alphabets.constFind(name); it != alphabets.cend())
            return inAlphabet(*it);
        static const QHash<QString, int> fonts{ { u"text"_s, 0 }, { u"textrm"_s, 0 }, { u"textnormal"_s, 0 }, { u"mbox"_s, 0 }, { u"hbox"_s, 0 }, { u"textsf"_s, 0 }, { u"texttt"_s, 0 }, { u"textbf"_s, 1 }, { u"textit"_s, 2 }, { u"emph"_s, 2 } };
        if (const auto it = fonts.constFind(name); it != fonts.cend())
            return words(*it);
        if (name == u"operatorname") {
            const bool limits = at && s[at - 1] == u'*';
            return withLimits(function(raw().remove(u'\\').remove(u','), limits));
        }
        if (name == u"overline" || name == u"underline")
            return with(Node::Line, { argument() }, 0, name == u"underline");
        if (name == u"overset" || name == u"underset" || name == u"stackrel") {
            Node mark = argument(), base = argument();
            Node n = with(Node::Scripts, name == u"underset" ? QList<Node>{ base, mark, Node() } : QList<Node>{ base, Node(), mark });
            n.cls = name == u"stackrel" ? Rel : base.kind == Node::Row && base.kids.size() == 1 ? base.kids.first().cls : base.cls;
            n.flag = 1; // above and below in every style
            return n;
        }
        if (name == u"xrightarrow" || name == u"xleftarrow" || name == u"xRightarrow" || name == u"xleftrightarrow") {
            Node below;
            if (option(u'[')) {
                below = row(u"]");
                if (at < s.size())
                    ++at;
            }
            Node arrow = symbol(name == u"xrightarrow" ? U'→' : name == u"xleftarrow" ? U'←' : name == u"xRightarrow" ? U'⇒' : U'↔', Rel);
            arrow.flag = 1; // as wide as what is over it
            Node n = with(Node::Scripts, { arrow, below, argument() });
            n.cls = Rel;
            n.flag = 1;
            return n;
        }
        if (name == u"substack") {
            Node n;
            n.kind = Node::Table;
            n.size = 2;
            n.columns = 1;
            if (option(u'{')) {
                for (;;) {
                    n.kids << row({});
                    if (peekCommand() != u"\\")
                        break;
                    ++at, command();
                }
                if (at < s.size())
                    ++at;
            }
            return n;
        }
        if (name == u"textcolor" || name == u"colorbox") {
            const QColor colour = QColor::fromString(raw());
            Node n = with(Node::Colour, { argument() });
            n.colour = colour;
            return n;
        }
        if (name == u"phantom" || name == u"hphantom" || name == u"vphantom")
            return with(Node::Phantom, { argument() }, 0, name[0] == u'h' ? 1 : name[0] == u'v' ? 2 : 0);
        if (name == u"boxed" || name == u"fbox")
            return with(Node::Frame, { argument() });
        if (name == u"cancel" || name == u"bcancel" || name == u"xcancel")
            return with(Node::Cancel, { argument() }, 0, name[0] == u'b' ? 1 : name[0] == u'x' ? 2 : 0);
        if (name == u"not") {
            Node n = argument();
            static const QHash<char32_t, char32_t> without{ { '=', U'≠' }, { U'∈', U'∉' }, { U'∃', U'∄' }, { '<', U'≮' }, { '>', U'≯' }, { U'≤', U'≰' }, { U'≥', U'≱' }, { U'⊂', U'⊄' }, { U'⊃', U'⊅' }, { U'⊆', U'⊈' }, { U'⊇', U'⊉' }, { U'≡', U'≢' }, { U'∼', U'≁' }, { U'≈', U'≉' }, { U'≅', U'≇' }, { U'∣', U'∤' }, { U'∥', U'∦' }, { U'→', U'↛' }, { U'⇒', U'⇏' } };
            if (const char32_t c = without.value(n.ch); c && n.kind == Node::Symbol) {
                n.ch = c;
                return n;
            }
            const Class cls = n.cls;
            n = with(Node::Cancel, { n });
            n.cls = cls;
            return n;
        }
        if (name == u"bmod" || name == u"mod") {
            Node n = function(u"mod"_s, false);
            n.cls = Bin;
            return n;
        }
        if (name == u"pmod") {
            Node n;
            n.kids << space(1) << symbol('(', Open) << function(u"mod"_s, false) << space(1 / 3.) << argument() << symbol(')', Close);
            return n;
        }
        if (name == u"tag") {
            Node n;
            n.kids << space(2) << symbol('(', Open) << words(0) << symbol(')', Close);
            return n;
        }
        if (name == u"hspace" || name == u"mspace" || name == u"kern" || name == u"mkern") {
            const QString length = raw();
            static const QRegularExpression re(u"^\\s*(-?[\\d.]+)\\s*(em|ex|mu|pt|cm|mm|px)"_s);
            const auto m = re.match(length);
            static const QHash<QString, double> units{ { u"em"_s, 1 }, { u"ex"_s, .45 }, { u"mu"_s, 1 / 18. }, { u"pt"_s, .1 }, { u"px"_s, .075 }, { u"mm"_s, .285 }, { u"cm"_s, 2.85 } };
            return space(qBound(-20., m.captured(1).toDouble() * units.value(m.captured(2)), 40.));
        }
        if (name == u"mathop" || name == u"mathbin" || name == u"mathrel" || name == u"mathord" || name == u"mathopen" || name == u"mathclose") {
            Node n = with(Node::Row, { argument() });
            n.cls = name == u"mathop" ? Op : name == u"mathbin" ? Bin : name == u"mathrel" ? Rel : name == u"mathopen" ? Open : name == u"mathclose" ? Close : Ord;
            return n.cls == Op ? withLimits(n) : n;
        }
        if (name == u"label") {
            raw();
            return {};
        }
        static const QStringList nothing{ u"limits"_s, u"nolimits"_s, u"nonumber"_s, u"notag"_s, u"hline"_s, u"strut"_s, u"mathstrut"_s, u"relax"_s, u"allowbreak"_s, u"-"_s, u"/"_s };
        if (nothing.contains(name))
            return {};
        return error(u'\\' + name);
    }

    Node withLimits(Node n)
    {
        for (skipSpace(); ; skipSpace()) {
            const QString next = peekCommand();
            if (next != u"limits" && next != u"nolimits")
                return n;
            ++at, command();
            n.limits = next == u"limits";
            if (n.limits)
                n.flag |= 4; // even within a line
        }
    }
};
}

Node parse(const QString &tex) { return Parser(tex).all(); }
}
