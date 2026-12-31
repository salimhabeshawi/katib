#include "mathtext.h"
#include "mathparse.h"
#include <QCache>
#include <QFile>
#include <QGlyphRun>
#include <QHash>
#include <QPainter>
#include <QRawFont>
#include <QTextLayout>
#include <QtEndian>
#include <cmath>

using namespace Qt::StringLiterals;

namespace MathText {
namespace {

// The font, with its table of measurements for mathematics:
// https://learn.microsoft.com/typography/opentype/spec/math
class Font
{
public:
    enum Constant { ScriptScale, SmallestScale, DelimitedMin, OperatorMin, Leading, Axis, AccentBase, FlatAccentBase, SubDown, SubTopMax, SubDrop, SuperUp, SuperUpCramped,
        SuperBottomMin, SuperDrop, SubSuperGap, SuperBottomMaxWithSub, SpaceAfterScript, UpperGap, UpperRise, LowerGap, LowerDrop, StackTop, StackTopDisplay, StackBottom, StackBottomDisplay,
        StackGap, StackGapDisplay, StretchTop, StretchBottom, StretchGapAbove, StretchGapBelow, Numerator, NumeratorDisplay, Denominator, DenominatorDisplay, NumeratorGap, NumeratorGapDisplay,
        FractionRule, DenominatorGap, DenominatorGapDisplay, SkewedX, SkewedY, OverGap, OverRule, OverExtra, UnderGap, UnderRule, UnderExtra, RootGap, RootGapDisplay, RootRule, RootExtra,
        DegreeBefore, DegreeAfter, DegreeRaise };
    struct Metrics { double width, left, right, ascent, descent; };
    struct Part { quint16 glyph; double start, end, length; bool extends; };

    static Font &get()
    {
        static Font f;
        return f;
    }

    double constant(Constant c) const
    {
        if (c == DegreeRaise)
            return s16(m_constants + 8 + 51 * 4) / 100.;
        if (c <= SmallestScale)
            return s16(m_constants + c * 2) / 100.;
        if (c <= OperatorMin)
            return u16(m_constants + c * 2) / m_em;
        return s16(m_constants + 8 + (c - Leading) * 4) / m_em;
    }
    quint32 glyph(char32_t c)
    {
        auto it = m_glyphs.constFind(c);
        if (it == m_glyphs.cend())
            it = m_glyphs.insert(c, m_raw.glyphIndexesForString(character(c)).value(0));
        return *it;
    }
    const Metrics &metrics(quint32 g)
    {
        auto it = m_metrics.constFind(g);
        if (it == m_metrics.cend()) {
            const QRectF r = m_raw.boundingRect(g);
            it = m_metrics.insert(g, { m_raw.advancesForGlyphIndexes({ g }).value(0).x() / m_em, r.left() / m_em, r.right() / m_em, -r.top() / m_em, r.bottom() / m_em });
        }
        return *it;
    }
    double italics(quint32 g) const { return perGlyph(0, g, 0); }
    double accentAt(quint32 g) // where the middle of an accent goes
    {
        const Metrics &m = metrics(g);
        return perGlyph(2, g, m.width > 0 ? m.width / 2 : (m.left + m.right) / 2);
    }
    // Bigger forms of a glyph, and the parts to build one of any size.
    QList<std::pair<quint32, double>> variants(quint32 g, bool vertical, QList<Part> *parts) const
    {
        QList<std::pair<quint32, double>> all;
        const int v = m_math + u16(m_math + 8);
        const int n = u16(v + 6), i = covered(v + u16(v + (vertical ? 2 : 4)), g);
        if (i < 0 || !u16(v + (vertical ? 2 : 4)))
            return all;
        const int c = v + u16(v + 10 + ((vertical ? 0 : n) + i) * 2);
        for (int k = 0; k < u16(c + 2); ++k)
            all.append({ u16(c + 4 + k * 4), u16(c + 6 + k * 4) / m_em });
        if (const int a = u16(c))
            for (int k = 0; k < u16(c + a + 4); ++k) {
                const int p = c + a + 6 + k * 10;
                parts->append({ quint16(u16(p)), u16(p + 2) / m_em, u16(p + 4) / m_em, u16(p + 6) / m_em, bool(u16(p + 8) & 1) });
            }
        return all;
    }
    double overlap() const { return u16(m_math + u16(m_math + 8)) / m_em; }

    const QRawFont &sized(double size)
    {
        QRawFont &f = m_sizes[qRound(size * 64)];
        if (!f.isValid()) {
            if (m_sizes.size() > 64) {
                m_sizes.clear();
                return sized(size);
            }
            f = m_raw;
            f.setPixelSize(size);
        }
        return f;
    }

private:
    Font()
    {
        QFile f(u":/fonts/STIXTwoMath.ttf"_s);
        if (f.open(QIODevice::ReadOnly))
            m_raw.loadFromData(f.readAll(), 1000, QFont::PreferNoHinting);
        m_em = 1000;
        m_table = m_raw.fontTable("MATH");
        m_constants = u16(4);
    }
    int u16(qsizetype at) const { return at >= 0 && at + 2 <= m_table.size() ? qFromBigEndian<quint16>(m_table.constData() + at) : 0; }
    int s16(qsizetype at) const { return qint16(u16(at)); }
    int covered(int table, quint32 g) const // its place in a coverage table, or -1
    {
        const int format = u16(table), n = u16(table + 2);
        int lo = 0, hi = n - 1;
        while (lo <= hi) {
            const int m = (lo + hi) / 2;
            const int first = u16(table + 4 + m * (format == 1 ? 2 : 6)), last = format == 1 ? first : u16(table + 6 + m * 6);
            if (int(g) < first)
                hi = m - 1;
            else if (int(g) > last)
                lo = m + 1;
            else
                return format == 1 ? m : u16(table + 8 + m * 6) + int(g) - first;
        }
        return -1;
    }
    double perGlyph(int which, quint32 g, double otherwise) const
    {
        const int info = u16(6), t = info + u16(info + which);
        if (!u16(info + which))
            return otherwise;
        const int i = covered(t + u16(t), g);
        return i < 0 ? otherwise : s16(t + 4 + i * 4) / m_em;
    }

    static constexpr int m_math = 0;
    QRawFont m_raw;
    QByteArray m_table;
    int m_constants = 0;
    double m_em = 1000;
    QHash<char32_t, quint32> m_glyphs;
    QHash<quint32, Metrics> m_metrics;
    QHash<int, QRawFont> m_sizes;
};

struct Out : Box
{
    double italic = 0; // how far the top leans over the edge
    double accent = -1;
    bool single = false; // one character, whose scripts sit at fixed heights

    void add(const Out &o, double x, double y) // y counts upwards
    {
        for (Glyph g : o.glyphs) {
            g.at += QPointF(x, -y);
            glyphs << g;
        }
        for (Rule r : o.rules) {
            r.rect.translate(x, -y);
            rules << r;
        }
        for (Words w : o.words) {
            w.at += QPointF(x, -y);
            words << w;
        }
        ascent = qMax(ascent, o.ascent + y);
        descent = qMax(descent, o.descent - y);
    }
    void line(double x, double y, double w, double h) // its middle at y
    {
        rules << Rule{ QRectF(x, -y - h / 2, w, h), {} };
        ascent = qMax(ascent, y + h / 2);
        descent = qMax(descent, h / 2 - y);
    }
};

// 0 display, 1 text, 2 script, 3 smallest
struct Style { int level; bool cramped; };

class Setter
{
public:
    Setter(double size, const QString &family) : m_size(size), m_family(family) {}

    Out set(const Node &n, Style s)
    {
        switch (n.kind) {
        case Node::Row: return row(n.kids, s);
        case Node::Symbol: return symbol(n, s);
        case Node::Words: return words(n.text, n.flag, s, {});
        case Node::Error: return words(n.text, 0, s, QColor(0xd0, 0x30, 0x30));
        case Node::Fraction: return fraction(n, s);
        case Node::Root: return root(n, s);
        case Node::Scripts: return scripts(n, s);
        case Node::Fence: {
            Out in = row(n.kids, s);
            const double axis = c(Font::Axis, s), reach = qMax(in.ascent - axis, in.descent + axis);
            return fenced(in, n.ch, n.ch2, qMax(2 * reach * .901, 2 * reach - em(s) * .5), s);
        }
        case Node::Big: return centred(stretched(n.ch, n.size * em(s), true, s), s);
        case Node::Table: return table(n, s);
        case Node::Accent: return accent(n, s);
        case Node::Line: {
            Out in = set(n.kids[0], n.flag ? s : Style{ s.level, true });
            const double t = c(Font::OverRule, s), gap = c(Font::OverGap, s) * .7;
            in.line(0, n.flag ? -in.descent - gap - t / 2 : in.ascent + gap + t / 2, in.width, t);
            return in;
        }
        case Node::Space: {
            Out o;
            o.width = n.size * em(s);
            return o;
        }
        case Node::Style: return set(n.kids[0], { int(n.size), s.cramped });
        case Node::Colour: {
            Out o = set(n.kids[0], s);
            const auto paint = [&](auto &list) {
                for (auto &i : list)
                    if (!i.color.isValid())
                        i.color = n.colour;
            };
            paint(o.glyphs), paint(o.rules), paint(o.words);
            return o;
        }
        case Node::Phantom: {
            const Out in = set(n.kids[0], s);
            Out o;
            o.width = n.flag == 2 ? 0 : in.width;
            if (n.flag != 1)
                o.ascent = in.ascent, o.descent = in.descent;
            return o;
        }
        case Node::Frame: {
            const Out in = set(n.kids[0], s);
            const double pad = em(s) * .3, t = em(s) * .05;
            Out o;
            o.add(in, pad, 0);
            o.width = in.width + 2 * pad;
            const double top = in.ascent + pad, bottom = in.descent + pad;
            o.line(0, top - t / 2, o.width, t);
            o.line(0, -bottom + t / 2, o.width, t);
            o.rules << Box::Rule{ QRectF(0, -top, t, top + bottom), {} } << Box::Rule{ QRectF(o.width - t, -top, t, top + bottom), {} };
            return o;
        }
        case Node::Cancel: {
            Out o = set(n.kids[0], s);
            // A slanted line, as many small steps would be ugly: the slash of the font, stretched.
            const Out slash = stretched('/', (o.ascent + o.descent) * 1.1, true, s);
            Out all = o;
            const double middle = (o.ascent - o.descent) / 2;
            all.add(slash, (o.width - slash.width) / 2, middle - (slash.ascent - slash.descent) / 2);
            all.width = o.width;
            return all;
        }
        }
        return {};
    }

private:
    double m_size;
    QString m_family;
    Font &f = Font::get();

    double em(Style s) const { return m_size * (s.level < 2 ? 1 : f.constant(s.level == 2 ? Font::ScriptScale : Font::SmallestScale)); }
    double c(Font::Constant which, Style s) const { return f.constant(which) * em(s); }
    static Style super(Style s) { return { s.level < 2 ? 2 : 3, s.cramped }; }
    static Style sub(Style s) { return { s.level < 2 ? 2 : 3, true }; }

    Out glyph(quint32 g, double size)
    {
        const Font::Metrics &m = f.metrics(g);
        Out o;
        o.glyphs << Box::Glyph{ g, {}, size, {} };
        o.width = m.width * size;
        o.ascent = m.ascent * size;
        o.descent = m.descent * size;
        o.italic = f.italics(g) * size;
        o.accent = f.accentAt(g) * size;
        return o;
    }

    Out symbol(const Node &n, Style s)
    {
        if (n.text.isEmpty()) {
            const quint32 g = f.glyph(n.ch);
            if (!g && n.ch)
                return words(character(n.ch), 0, s, {});
            if (n.stretch && n.cls == Class::Op) {
                Out o = s.level == 0 ? stretched(n.ch, c(Font::OperatorMin, s), true, s) : glyph(g, em(s));
                const double italic = o.italic, accent = o.accent;
                o = centred(o, s);
                o.italic = italic;
                o.accent = accent;
                return o;
            }
            Out o = glyph(g, em(s));
            o.single = true;
            return o;
        }
        Out o; // a number or the name of a function
        for (qsizetype i = 0; i < n.text.size(); ++i) {
            char32_t u = n.text[i].unicode();
            if (n.text[i].isHighSurrogate() && i + 1 < n.text.size())
                u = QChar::surrogateToUcs4(n.text[i], n.text[i + 1]), ++i;
            const quint32 g = f.glyph(u);
            if (!g && u != 0x2009 && u != ' ')
                return words(n.text, 0, s, {});
            const Out one = g ? glyph(g, em(s)) : Out();
            o.add(one, o.width, 0);
            o.width += g ? one.width : em(s) / 6;
        }
        o.single = true;
        return o;
    }

    Out words(const QString &text, int flag, Style s, const QColor &colour)
    {
        QFont font(m_family.isEmpty() ? QStringList{ u"IBM Plex Sans Arabic"_s } : QStringList{ m_family, u"IBM Plex Sans Arabic"_s });
        font.setPixelSize(qMax(1, qRound(em(s) * .95)));
        font.setHintingPreference(QFont::PreferNoHinting);
        font.setBold(flag == 1);
        font.setItalic(flag == 2);
        auto layout = std::make_shared<QTextLayout>(text, font);
        layout->setCacheEnabled(true);
        QTextOption option;
        const auto first = std::find_if(text.begin(), text.end(), [](QChar ch) { return ch.isLetter(); });
        option.setTextDirection(first != text.end() && (first->direction() == QChar::DirAL || first->direction() == QChar::DirR) ? Qt::RightToLeft : Qt::LeftToRight);
        option.setAlignment(Qt::AlignLeft | Qt::AlignAbsolute);
        option.setWrapMode(QTextOption::NoWrap);
        option.setFlags(QTextOption::IncludeTrailingSpaces);
        layout->setTextOption(option);
        layout->beginLayout();
        QTextLine line = layout->createLine();
        line.setLineWidth(1e6);
        line.setPosition({ 0, 0 });
        layout->endLayout();
        Out o;
        o.width = line.horizontalAdvance();
        o.words << Box::Words{ layout, QPointF(-line.naturalTextRect().left(), -line.ascent()), colour };
        const QFontMetricsF m(font);
        o.ascent = m.capHeight() * 1.1;
        o.descent = m.descent() * .6;
        return o;
    }

    // A glyph at least this big, in one piece or built from parts. It hangs where the parts put it.
    Out stretched(char32_t ch, double least, bool vertical, Style s)
    {
        const double size = em(s);
        const quint32 g = f.glyph(ch);
        QList<Font::Part> parts;
        const auto all = f.variants(g, vertical, &parts);
        const Font::Metrics &m = f.metrics(g);
        if ((vertical ? m.ascent + m.descent : m.width) * size >= least)
            return glyph(g, size);
        for (const auto &[variant, length] : all)
            if (length * size >= least)
                return glyph(variant, size);
        if (parts.isEmpty())
            return glyph(all.isEmpty() ? g : all.last().first, size);
        const double overlap = f.overlap() * size;
        QList<Font::Part> chain;
        double total = 0;
        for (int times = 1; times < 200; ++times) {
            chain.clear();
            total = 0;
            for (const Font::Part &p : std::as_const(parts))
                for (int k = 0; k < (p.extends ? times : 1); ++k) {
                    total += p.length * size - (chain.isEmpty() ? 0 : overlap);
                    chain << p;
                }
            if (total >= least)
                break;
        }
        // Push the parts together until the length is right.
        const double extra = chain.size() > 1 ? qMax(0., total - least) / double(chain.size() - 1) : 0;
        Out o;
        double at = 0;
        for (qsizetype i = 0; i < chain.size(); ++i) {
            const Out one = glyph(chain[i].glyph, size);
            if (i)
                at -= overlap + qMin(extra, qMax(0., qMin(chain[i - 1].end, chain[i].start) * size - overlap));
            o.add(one, vertical ? 0 : at, vertical ? at + one.descent : 0);
            if (vertical)
                o.width = qMax(o.width, one.width);
            at += chain[i].length * size;
        }
        if (!vertical)
            o.width = at;
        return o;
    }

    Out centred(const Out &in, Style s) // on the height of a minus sign
    {
        Out o;
        o.add(in, 0, c(Font::Axis, s) - (in.ascent - in.descent) / 2);
        o.width = in.width;
        return o;
    }

    Out fenced(const Out &in, char32_t open, char32_t close, double height, Style s)
    {
        Out o;
        const double none = em(s) * .12;
        const auto side = [&](char32_t ch) {
            if (!ch) {
                o.width += none;
                return;
            }
            const Out d = centred(stretched(ch, height, true, s), s);
            o.add(d, o.width, 0);
            o.width += d.width;
        };
        side(open);
        o.add(in, o.width, 0);
        o.width += in.width;
        side(close);
        return o;
    }

    static int space(Class a, Class b) // in the units TeX has: 1 thin, 2 medium, 3 thick; below 0: not in scripts
    {
        static constexpr signed char table[8][8] = {
            { 0, 1, -2, -3, 0, 0, 0, -1 }, { 1, 1, 0, -3, 0, 0, 0, -1 }, { -2, -2, 0, 0, -2, 0, 0, -2 }, { -3, -3, 0, 0, -3, 0, 0, -3 },
            { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 1, -2, -3, 0, 0, 0, -1 }, { -1, -1, 0, -1, -1, -1, -1, -1 }, { -1, 1, -2, -3, -1, 0, -1, -1 } };
        return table[int(a)][int(b)];
    }

    // Groups without a purpose of their own, from \displaystyle and the like, join the row.
    static Class classOf(const Node &n)
    {
        if ((n.kind == Node::Style || n.kind == Node::Colour) && n.kids.size() == 1 && n.cls == Class::Ord) {
            const Node &in = n.kids[0];
            return in.kind == Node::Row && in.kids.size() == 1 ? classOf(in.kids[0]) : in.cls;
        }
        return n.cls;
    }

    Out row(const QList<Node> &kids, Style s)
    {
        QList<Class> classes;
        QList<int> real; // not spaces
        for (int i = 0; i < kids.size(); ++i) {
            classes << classOf(kids[i]);
            if (kids[i].kind != Node::Space && !kids[i].isEmpty())
                real << i;
        }
        // A sign with nothing on one side is not between two things: -1, or (+).
        for (qsizetype k = 0; k < real.size(); ++k) {
            Class &now = classes[real[k]];
            const Class before = k ? classes[real[k - 1]] : Class::Open;
            if (now == Class::Bin && (before == Class::Bin || before == Class::Op || before == Class::Rel || before == Class::Open || before == Class::Punct))
                now = Class::Ord;
            else if (k && classes[real[k - 1]] == Class::Bin && (now == Class::Rel || now == Class::Close || now == Class::Punct))
                classes[real[k - 1]] = Class::Ord;
        }
        if (!real.isEmpty() && classes[real.last()] == Class::Bin)
            classes[real.last()] = Class::Ord;

        // \middle| is as tall as everything else.
        Out o;
        double tall = 0;
        QHash<int, Out> ready;
        const bool bars = std::any_of(kids.begin(), kids.end(), [](const Node &n) { return n.stretch && n.cls == Class::Rel; });
        if (bars)
            for (int i = 0; i < kids.size(); ++i)
                if (!(kids[i].stretch && kids[i].cls == Class::Rel)) {
                    const Out one = ready[i] = set(kids[i], s);
                    tall = qMax(tall, 2 * qMax(one.ascent - c(Font::Axis, s), one.descent + c(Font::Axis, s)));
                }
        int last = -1;
        for (int i = 0; i < kids.size(); ++i) {
            const Node &n = kids[i];
            const bool counts = n.kind != Node::Space && !n.isEmpty();
            if (counts && last >= 0) {
                const int gap = space(classes[last], classes[i]);
                if (gap > 0 || (gap < 0 && s.level < 2))
                    o.width += em(s) * (std::abs(gap) + 2) / 18;
            }
            const Out one = n.stretch && n.cls == Class::Rel && n.kind == Node::Symbol ? centred(stretched(n.ch, tall, true, s), s) : bars ? ready.value(i) : set(n, s);
            o.add(one, o.width, 0);
            // Leaning letters keep clear of upright ones after them.
            const bool leans = i + 1 < kids.size() && one.italic > 0 && n.cls != Class::Op && !(kids[i + 1].kind == Node::Symbol && kids[i + 1].cls == Class::Ord && !kids[i + 1].upright && kids[i + 1].text.isEmpty());
            o.width += one.width + (leans ? one.italic : 0);
            if (kids.size() == 1)
                o.italic = one.italic, o.accent = one.accent, o.single = one.single;
            else if (i + 1 == kids.size())
                o.italic = one.italic;
            if (counts)
                last = i;
        }
        o.width = qMax(0., o.width);
        return o;
    }

    Out fraction(const Node &n, Style s)
    {
        const bool display = s.level == 0, line = !(n.flag & 1);
        const Style above{ qMin(s.level + 1, 3), s.cramped }, below{ above.level, true };
        const Out a = set(n.kids[0], above), b = set(n.kids[1], below);
        const double axis = c(Font::Axis, s), t = line ? c(Font::FractionRule, s) : 0;
        double up = c(line ? display ? Font::NumeratorDisplay : Font::Numerator : display ? Font::StackTopDisplay : Font::StackTop, s);
        double down = c(line ? display ? Font::DenominatorDisplay : Font::Denominator : display ? Font::StackBottomDisplay : Font::StackBottom, s);
        if (line) {
            const double gapA = c(display ? Font::NumeratorGapDisplay : Font::NumeratorGap, s), gapB = c(display ? Font::DenominatorGapDisplay : Font::DenominatorGap, s);
            up = qMax(up, axis + t / 2 + gapA + a.descent);
            down = qMax(down, b.ascent + gapB + t / 2 - axis);
        } else if (const double gap = c(display ? Font::StackGapDisplay : Font::StackGap, s) - (up - a.descent + down - b.ascent); gap > 0) {
            up += gap / 2;
            down += gap / 2;
        }
        Out o;
        const double pad = line ? em(s) * .06 : 0;
        o.width = qMax(a.width, b.width) + 2 * pad;
        o.add(a, (o.width - a.width) / 2, up);
        o.add(b, (o.width - b.width) / 2, -down);
        if (line)
            o.line(0, axis, o.width, t);
        const double side = em(s) * .1;
        if (n.ch || n.ch2)
            return fenced(o, n.ch, n.ch2, em(s) * (display ? 2.4 : 1.2), s);
        Out spaced;
        spaced.add(o, side, 0);
        spaced.width = o.width + 2 * side;
        return spaced;
    }

    Out root(const Node &n, Style s)
    {
        const Out in = set(n.kids[0], { s.level, true });
        const double t = c(Font::RootRule, s), gap = c(s.level ? Font::RootGap : Font::RootGapDisplay, s);
        const Out sign = stretched(U'√', in.ascent + in.descent + gap + t, true, s);
        const double height = sign.ascent + sign.descent;
        const double clear = qMax(gap, (gap + height - t - in.ascent - in.descent) / 2); // extra room is shared
        const double top = in.ascent + clear + t;
        Out o;
        double x = 0;
        if (n.kids.size() > 1) {
            const Out degree = set(n.kids[1], { 3, true });
            const double before = c(Font::DegreeBefore, s), after = c(Font::DegreeAfter, s);
            x = qMax(0., before + degree.width + after);
            o.add(degree, x - after - degree.width, top - height + f.constant(Font::DegreeRaise) * height + degree.descent);
        }
        o.add(sign, x, top - sign.ascent);
        x += sign.width;
        o.add(in, x, 0);
        o.line(x, top - t / 2, in.width, t);
        o.width = x + in.width;
        o.ascent = qMax(o.ascent, top + c(Font::RootExtra, s));
        return o;
    }

    Out scripts(const Node &n, Style s)
    {
        const Node &base = n.kids[0], &below = n.kids[1], &above = n.kids[2];
        const bool stack = n.flag & 1 || base.flag & 4 || (n.limits && s.level == 0) || (base.kind == Node::Accent && base.limits);
        const Out lower = below.isEmpty() ? Out() : set(below, sub(s)), upper = above.isEmpty() ? Out() : set(above, super(s));
        Out in;
        if (base.kind == Node::Symbol && base.flag == 1 && base.cls == Class::Rel && base.text.isEmpty()) // an arrow under or over words
            in = stretched(base.ch, qMax(qMax(lower.width, upper.width) + em(s) * .7, em(s) * 1.4), false, s);
        else
            in = set(base, s);
        Out o;
        if (stack) {
            const double lean = in.italic / 2;
            const double left = qMax(0., qMax(upper.width / 2 - lean, lower.width / 2 + lean) - in.width / 2);
            o.add(in, left, 0);
            o.width = qMax(left + in.width, left + in.width / 2 + qMax(upper.width / 2 + lean, lower.width / 2 - lean));
            const bool operators = base.cls == Class::Op;
            const double tight = operators ? 1 : .5;
            if (!above.isEmpty())
                o.add(upper, left + in.width / 2 + lean - upper.width / 2, in.ascent + upper.descent + qMax(c(Font::UpperGap, s) * tight, operators ? c(Font::UpperRise, s) - upper.descent : 0.));
            if (!below.isEmpty())
                o.add(lower, left + in.width / 2 - lean - lower.width / 2, -(in.descent + lower.ascent + qMax(c(Font::LowerGap, s) * tight, operators ? c(Font::LowerDrop, s) - lower.ascent : 0.)));
            return o;
        }
        double up = c(s.cramped ? Font::SuperUpCramped : Font::SuperUp, s), down = c(Font::SubDown, s);
        if (!in.single) {
            up = qMax(up, in.ascent - c(Font::SuperDrop, s));
            down = qMax(down, in.descent + c(Font::SubDrop, s));
        }
        if (!above.isEmpty())
            up = qMax(up, upper.descent + c(Font::SuperBottomMin, s));
        if (!below.isEmpty())
            down = qMax(down, lower.ascent - c(Font::SubTopMax, s));
        if (!above.isEmpty() && !below.isEmpty()) {
            double gap = up - upper.descent + down - lower.ascent;
            if (const double least = c(Font::SubSuperGap, s); gap < least) {
                down += least - gap;
                const double raise = qBound(0., c(Font::SuperBottomMaxWithSub, s) - (up - upper.descent), least);
                up += raise;
                down -= raise;
            }
        }
        const bool big = base.stretch && base.cls == Class::Op;
        o.add(in, 0, 0);
        const double topX = in.width + (big ? 0 : in.italic), bottomX = in.width - (big ? in.italic : 0);
        o.width = in.width;
        if (!above.isEmpty()) {
            o.add(upper, topX, up);
            o.width = qMax(o.width, topX + upper.width);
        }
        if (!below.isEmpty()) {
            o.add(lower, bottomX, -down);
            o.width = qMax(o.width, bottomX + lower.width);
        }
        o.width += c(Font::SpaceAfterScript, s);
        return o;
    }

    Out accent(const Node &n, Style s)
    {
        const Out in = set(n.kids[0], { s.level, true });
        const double size = em(s);
        Out o = in;
        o.single = false;
        if (n.flag & 1 || n.limits) { // a brace, flat over or under everything
            const Out brace = stretched(n.ch, in.width, false, s);
            const double gap = size * .12, x = (in.width - brace.width) / 2;
            o.add(brace, x, n.flag & 1 ? -(in.descent + gap + brace.ascent) : in.ascent + gap + brace.descent);
            o.italic = 0;
            return o;
        }
        const Out mark = n.flag & 2 ? stretched(n.ch, in.width, false, s) : glyph(f.glyph(n.ch), size);
        const auto &g = mark.glyphs.first();
        const Font::Metrics &m = f.metrics(g.id);
        const bool one = mark.glyphs.size() == 1;
        const double middle = one ? (m.width > 0 ? mark.accent : f.accentAt(g.id) * size) : mark.width / 2;
        const double over = n.flag & 2 || in.accent < 0 ? in.width / 2 : in.accent;
        o.add(mark, over - middle, in.ascent - qMin(in.ascent, c(Font::AccentBase, s)));
        o.width = in.width;
        return o;
    }

    Out table(const Node &n, Style s)
    {
        const int columns = qMax(1, n.columns), rows = int(n.kids.size()) / columns;
        const bool pairs = n.flag == 1, lines = n.flag > 0;
        const Style inner{ n.size == 2 ? 2 : lines ? 0 : 1, s.cramped };
        const double e = em(inner);
        QList<Out> cells;
        QList<double> widths(columns, 0), above(rows, e * .7), below(rows, e * .3);
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < columns; ++k) {
                const Node &cell = n.kids[r * columns + k];
                cells << (pairs && k % 2 ? continued(cell, inner) : set(cell, inner));
                widths[k] = qMax(widths[k], cells.last().width);
                above[r] = qMax(above[r], cells.last().ascent);
                below[r] = qMax(below[r], cells.last().descent);
            }
        QString align;
        QList<int> bars;
        for (QChar ch : n.align) {
            if (ch == u'l' || ch == u'c' || ch == u'r')
                align += ch;
            else if (ch == u'|')
                bars << int(align.size());
        }
        const double gap = e * (n.size == 2 ? .5 : 1), lead = e * (n.size == 2 ? .1 : lines ? .35 : .2);
        double height = 0;
        for (int r = 0; r < rows; ++r)
            height += above[r] + below[r] + (r ? lead : 0);
        Out o;
        double x = 0;
        QList<double> lefts;
        for (int k = 0; k < columns; ++k) {
            if (k)
                x += pairs ? k % 2 ? 0 : e * 2 : gap;
            lefts << x;
            x += widths[k];
        }
        const double middle = c(Font::Axis, s);
        double y = middle + height / 2;
        for (int r = 0; r < rows; ++r) {
            y -= above[r];
            for (int k = 0; k < columns; ++k) {
                const Out &cell = cells[r * columns + k];
                const QChar a = pairs ? k % 2 ? u'l' : u'r' : align.isEmpty() ? u'c' : align[qMin(k, int(align.size()) - 1)];
                o.add(cell, lefts[k] + (a == u'l' ? 0 : a == u'r' ? widths[k] - cell.width : (widths[k] - cell.width) / 2), y);
            }
            y -= below[r] + lead;
        }
        o.width = x;
        o.ascent = qMax(o.ascent, middle + height / 2);
        o.descent = qMax(o.descent, height / 2 - middle);
        for (int bar : std::as_const(bars)) {
            const double at = bar <= 0 ? -gap / 2 : bar >= columns ? x + gap / 2 : lefts[bar] - gap / 2;
            o.rules << Box::Rule{ QRectF(at, -(middle + height / 2), e * .05, height), {} };
        }
        if (n.ch || n.ch2) {
            Out padded;
            padded.add(o, n.ch ? e * .1 : 0, 0);
            padded.width = o.width + (n.ch ? e * .1 : 0) + (n.ch2 ? e * .1 : 0);
            return fenced(padded, n.ch, n.ch2, qMax(o.ascent - middle, o.descent + middle) * 2 * .98, s);
        }
        return o;
    }

    Out continued(const Node &cell, Style s) // what stands after an & goes on from what is before it
    {
        Node row;
        if (cell.kind == Node::Row)
            row.kids = cell.kids;
        else
            row.kids << cell;
        Node nothing;
        nothing.kind = Node::Phantom;
        nothing.kids << Node();
        row.kids.prepend(nothing);
        return set(row, s);
    }
};

} // namespace

void Box::paint(QPainter &p, QPointF baseline, const QColor &color) const
{
    p.save();
    p.translate(baseline);
    p.setRenderHint(QPainter::Antialiasing);
    for (qsizetype i = 0; i < glyphs.size();) {
        QList<quint32> ids;
        QList<QPointF> at;
        const Glyph &first = glyphs[i];
        for (; i < glyphs.size() && glyphs[i].size == first.size && glyphs[i].color == first.color; ++i) {
            ids << glyphs[i].id;
            at << glyphs[i].at;
        }
        QGlyphRun run;
        run.setRawFont(Font::get().sized(first.size));
        run.setGlyphIndexes(ids);
        run.setPositions(at);
        p.setPen(first.color.isValid() ? first.color : color);
        p.drawGlyphRun({}, run);
    }
    for (const Rule &r : rules)
        p.fillRect(r.rect, r.color.isValid() ? r.color : color);
    for (const Words &w : words) {
        p.setPen(w.color.isValid() ? w.color : color);
        w.layout->draw(&p, w.at);
    }
    p.restore();
}

std::shared_ptr<const Box> layOut(const QString &tex, double size, bool display, const QString &family)
{
    static QCache<QString, std::shared_ptr<const Box>> cache(500);
    const QString key = QString::number(size) + (display ? u'D' : u'T') + family + u'\n' + tex;
    if (const auto *known = cache.object(key))
        return *known;
    Setter setter(size, family);
    const Out out = setter.set(parse(tex), { display ? 0 : 1, false });
    auto box = std::make_shared<const Box>(static_cast<const Box &>(out));
    cache.insert(key, new std::shared_ptr<const Box>(box));
    return box;
}

static void collect(const Node &n, QStringList &all)
{
    if (n.kind == Node::Error)
        all << n.text;
    for (const Node &k : n.kids)
        collect(k, all);
}
QStringList problems(const QString &tex)
{
    QStringList all;
    collect(parse(tex), all);
    return all;
}
}
