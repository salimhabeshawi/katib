// Formulas for HTML (MathML) and for Word (Office MathML).
#include "mathparse.h"
#include "mathtext.h"

using namespace Qt::StringLiterals;

namespace MathText {
namespace {

QString escaped(const QString &s) { return s.toHtmlEscaped(); }

// Slanted letters as plain ones: a browser and Word slant a single letter themselves.
QString plain(char32_t c, bool *slanted)
{
    *slanted = true;
    if (c == U'ℎ')
        return u"h"_s;
    if (c >= 0x1d434 && c < 0x1d468)
        return QChar(ushort(c - 0x1d434 < 26 ? 'A' + (c - 0x1d434) : 'a' + (c - 0x1d434 - 26)));
    if (c >= 0x1d6fc && c < 0x1d6fc + 25)
        return QChar(ushort(0x3b1 + (c - 0x1d6fc)));
    static constexpr char16_t odd[] = u"∂ϵϑϰϕϱϖ";
    if (c >= 0x1d715 && c < 0x1d715 + 7)
        return QChar(odd[c - 0x1d715]);
    *slanted = false;
    return character(c);
}

bool isLetter(const Node &n)
{
    if (!n.text.isEmpty() || n.stretch)
        return false;
    bool slanted;
    const QString s = plain(n.ch, &slanted);
    return slanted || QChar::isLetter(n.ch) || n.ch == U'∞' || n.ch == U'∅' || n.ch == U'∂' || n.ch == U'∇';
}

QString accentSign(char32_t c) // the sign as it is on its own
{
    switch (c) {
    case 0x302: return u"^"_s;
    case 0x303: return u"~"_s;
    case 0x304: return u"¯"_s;
    case 0x306: return u"˘"_s;
    case 0x307: return u"˙"_s;
    case 0x308: return u"¨"_s;
    case 0x20db: return u"⃛"_s;
    case 0x30a: return u"˚"_s;
    case 0x30c: return u"ˇ"_s;
    case 0x301: return u"´"_s;
    case 0x300: return u"`"_s;
    case 0x20d7: return u"→"_s;
    case 0x20d6: return u"←"_s;
    default: return character(c);
    }
}

QList<QString> columnsOf(const Node &n)
{
    QList<QString> all;
    for (int k = 0; k < n.columns; ++k)
        all << (n.flag == 1 ? k % 2 ? u"left"_s : u"right"_s : u"center"_s);
    if (n.flag != 1) {
        QString align = n.align;
        align.removeIf([](QChar c) { return c != u'l' && c != u'c' && c != u'r'; });
        for (int k = 0; k < n.columns && !align.isEmpty(); ++k) {
            const QChar a = align[qMin(k, int(align.size()) - 1)];
            all[k] = a == u'l' ? u"left"_s : a == u'r' ? u"right"_s : u"center"_s;
        }
    }
    return all;
}

QString ml(const Node &n);

QString mlRow(const QList<Node> &kids)
{
    QString s;
    for (const Node &k : kids)
        s += ml(k);
    return s;
}
QString mlOne(const Node &n) // exactly one element
{
    if (n.kind == Node::Row)
        return n.kids.size() == 1 ? mlOne(n.kids[0]) : u"<mrow>"_s + mlRow(n.kids) + u"</mrow>"_s;
    const QString s = ml(n);
    return s.isEmpty() ? u"<mrow></mrow>"_s : s;
}
QString mlSign(char32_t c, const QString &attributes) { return c ? u"<mo"_s + attributes + u'>' + escaped(character(c)) + u"</mo>"_s : QString(); }

QString ml(const Node &n)
{
    switch (n.kind) {
    case Node::Row: return n.kids.isEmpty() ? QString() : mlOne(n);
    case Node::Symbol: {
        if (!n.text.isEmpty()) {
            if (n.text[0].isDigit() || n.text[0].isHighSurrogate())
                return u"<mn>"_s + escaped(n.text) + u"</mn>"_s;
            return u"<mi>"_s + escaped(n.text) + (n.cls == Class::Op ? u"</mi><mspace width=\"0.17em\"/>"_s : u"</mi>"_s);
        }
        bool slanted;
        const QString s = escaped(plain(n.ch, &slanted));
        if (n.ch < 0x80 && QChar::isDigit(n.ch))
            return u"<mn>"_s + s + u"</mn>"_s;
        if (isLetter(n))
            return (slanted || n.ch > 0xffff ? u"<mi>"_s : u"<mi mathvariant=\"normal\">"_s) + s + u"</mi>"_s;
        // Brackets that nothing asked to grow stay as they are.
        const bool still = n.cls == Class::Open || n.cls == Class::Close || (n.cls == Class::Ord && (n.ch == '|' || n.ch == U'‖' || n.ch == '/'));
        return mlSign(n.ch, still ? u" stretchy=\"false\""_s : QString());
    }
    case Node::Words: {
        const bool rtl = std::any_of(n.text.begin(), n.text.end(), [](QChar c) { return c.direction() == QChar::DirAL || c.direction() == QChar::DirR; });
        QString text = n.text;
        if (text.startsWith(u' '))
            text[0] = QChar::Nbsp;
        if (text.endsWith(u' '))
            text.back() = QChar::Nbsp;
        return u"<mtext"_s + (rtl ? u" dir=\"rtl\""_s : QString()) + (n.flag == 1 ? u" style=\"font-weight:bold\""_s : n.flag == 2 ? u" style=\"font-style:italic\""_s : QString()) + u'>' + escaped(text) + u"</mtext>"_s;
    }
    case Node::Error: return u"<mtext style=\"color:#d03030\">"_s + escaped(n.text) + u"</mtext>"_s;
    case Node::Fraction: {
        const QString s = (n.flag & 1 ? u"<mfrac linethickness=\"0\">"_s : u"<mfrac>"_s) + mlOne(n.kids[0]) + mlOne(n.kids[1]) + u"</mfrac>"_s;
        return n.ch || n.ch2 ? u"<mrow>"_s + mlSign(n.ch, {}) + s + mlSign(n.ch2, {}) + u"</mrow>"_s : s;
    }
    case Node::Root:
        return n.kids.size() > 1 ? u"<mroot>"_s + mlOne(n.kids[0]) + mlOne(n.kids[1]) + u"</mroot>"_s : u"<msqrt>"_s + mlOne(n.kids[0]) + u"</msqrt>"_s;
    case Node::Scripts: {
        const Node &base = n.kids[0];
        const bool below = !n.kids[1].isEmpty(), above = !n.kids[2].isEmpty();
        const bool stack = n.flag & 1 || n.limits || (base.kind == Node::Accent && base.limits);
        const QString tag = stack ? below && above ? u"munderover"_s : below ? u"munder"_s : u"mover"_s : below && above ? u"msubsup"_s : below ? u"msub"_s : u"msup"_s;
        QString inner;
        if (base.kind == Node::Symbol && base.limits)
            inner = base.text.isEmpty() ? u"<mo movablelimits=\"%1\">"_s.arg(base.flag & 4 ? u"false"_s : u"true"_s) + character(base.ch) + u"</mo>"_s
                                        : u"<mo movablelimits=\"%1\">"_s.arg(base.flag & 4 ? u"false"_s : u"true"_s) + escaped(base.text) + u"</mo>"_s;
        else if (base.kind == Node::Symbol && !base.text.isEmpty() && base.cls == Class::Op)
            inner = u"<mi>"_s + escaped(base.text) + u"</mi>"_s;
        else
            inner = mlOne(base);
        return u'<' + tag + u'>' + inner + (below ? mlOne(n.kids[1]) : QString()) + (above ? mlOne(n.kids[2]) : QString()) + u"</"_s + tag + u'>'
            + (base.cls == Class::Op && !base.text.isEmpty() ? u"<mspace width=\"0.17em\"/>"_s : QString());
    }
    case Node::Fence: return u"<mrow>"_s + mlSign(n.ch, u" fence=\"true\" form=\"prefix\""_s) + mlRow(n.kids) + mlSign(n.ch2, u" fence=\"true\" form=\"postfix\""_s) + u"</mrow>"_s;
    case Node::Big: return mlSign(n.ch, u" stretchy=\"true\" minsize=\"%1em\" maxsize=\"%1em\""_s.arg(n.size));
    case Node::Table: {
        const QList<QString> align = columnsOf(n);
        QString s = u"<mtable"_s + (n.flag ? u" displaystyle=\"true\""_s : QString()) + (n.flag == 1 ? u" columnspacing=\"0em\""_s : QString()) + u'>';
        for (qsizetype i = 0; i < n.kids.size(); ++i) {
            const int k = n.columns ? int(i % n.columns) : 0;
            s += (k ? QString() : u"<mtr>"_s) + u"<mtd style=\"text-align:"_s + align.value(k, u"center"_s)
                + (n.flag == 1 ? k % 2 ? u";padding-left:0"_s : u";padding-right:0"_s : QString()) + u"\">"_s + (n.flag == 1 && k % 2 ? u"<mrow></mrow>"_s : QString()) + ml(n.kids[i]) + u"</mtd>"_s
                + (k + 1 == n.columns ? u"</mtr>"_s : QString());
        }
        s += u"</mtable>"_s;
        return n.ch || n.ch2 ? u"<mrow>"_s + mlSign(n.ch, u" fence=\"true\" form=\"prefix\""_s) + s + mlSign(n.ch2, u" fence=\"true\" form=\"postfix\""_s) + u"</mrow>"_s : s;
    }
    case Node::Accent: {
        const QString tag = n.flag & 1 ? u"munder"_s : u"mover"_s, sign = escaped(accentSign(n.ch));
        return u'<' + tag + (n.flag & 1 ? u" accentunder=\"true\">"_s : u" accent=\"true\">"_s) + mlOne(n.kids[0])
            + u"<mo stretchy=\"%1\">"_s.arg(n.flag & 2 ? u"true"_s : u"false"_s) + sign + u"</mo></"_s + tag + u'>';
    }
    case Node::Line: return n.flag ? u"<munder>"_s + mlOne(n.kids[0]) + u"<mo stretchy=\"true\">_</mo></munder>"_s : u"<mover>"_s + mlOne(n.kids[0]) + u"<mo stretchy=\"true\">¯</mo></mover>"_s;
    case Node::Space: return u"<mspace width=\"%1em\"/>"_s.arg(n.size, 0, 'g', 3);
    case Node::Style: return u"<mstyle displaystyle=\"%1\" scriptlevel=\"%2\">"_s.arg(n.size == 0 ? u"true"_s : u"false"_s).arg(qMax(0, int(n.size) - 1)) + mlRow(n.kids) + u"</mstyle>"_s;
    case Node::Colour: return u"<mstyle mathcolor=\"%1\">"_s.arg(n.colour.isValid() ? n.colour.name() : u"currentcolor"_s) + mlRow(n.kids) + u"</mstyle>"_s;
    case Node::Phantom: return u"<mphantom>"_s + mlRow(n.kids) + u"</mphantom>"_s;
    case Node::Frame: return u"<mrow style=\"border:1px solid;padding:.3em\">"_s + mlRow(n.kids) + u"</mrow>"_s;
    case Node::Cancel: return u"<mrow style=\"text-decoration:line-through;background:linear-gradient(to top right,transparent 47%,currentcolor 47%,currentcolor 53%,transparent 53%)\">"_s + mlRow(n.kids) + u"</mrow>"_s;
    }
    return {};
}

// Word

QString oxml(QString s) // XML has no place for control characters
{
    s.removeIf([](QChar c) { return c.unicode() < 0x20 || c.unicode() >= 0xfffe; });
    return s.toHtmlEscaped();
}
QString om(const Node &n);
QString omText(const QString &s, bool upright, const QString &colour = {}, const char *style = nullptr)
{
    if (s.isEmpty())
        return {};
    return u"<m:r>"_s + (style ? u"<m:rPr><m:nor/></m:rPr>"_s : upright ? u"<m:rPr><m:sty m:val=\"p\"/></m:rPr>"_s : QString())
        + u"<w:rPr><w:rFonts w:ascii=\"Cambria Math\" w:hAnsi=\"Cambria Math\"/>"_s + (style ? QString::fromLatin1(style) : QString()) + (colour.isEmpty() ? QString() : u"<w:color w:val=\""_s + colour + u"\"/>"_s)
        + u"</w:rPr><m:t xml:space=\"preserve\">"_s + oxml(s) + u"</m:t></m:r>"_s;
}
QString part(const char *tag, const QString &inside)
{
    const QString t = QString::fromLatin1(tag);
    return u"<m:"_s + t + u'>' + inside + u"</m:"_s + t + u'>';
}
QString sign(const char *tag, char32_t c) { return u"<m:"_s + QString::fromLatin1(tag) + u" m:val=\""_s + oxml(character(c)) + u"\"/>"_s; }
QString omFence(char32_t open, char32_t close, const QString &inside)
{
    return part("d", u"<m:dPr>"_s + sign("begChr", open) + sign("endChr", close) + u"</m:dPr>"_s + part("e", inside));
}
QString omRow(const QList<Node> &kids)
{
    QString s;
    for (qsizetype i = 0; i < kids.size(); ++i) {
        const Node &n = kids[i];
        const Node *base = n.kind == Node::Scripts ? &n.kids[0] : nullptr;
        if (!base || base->kind != Node::Symbol || !base->stretch || base->cls != Class::Op) {
            s += om(n);
            continue;
        }
        // Sums and integrals own what is summed: everything up to the next sign that compares or adds.
        QString body;
        qsizetype k = i + 1;
        for (; k < kids.size() && kids[k].cls != Class::Rel && kids[k].cls != Class::Bin && kids[k].cls != Class::Punct; ++k) {
            if (kids[k].kind == Node::Scripts && kids[k].kids[0].stretch)
                break;
            body += om(kids[k]);
        }
        const bool below = !n.kids[1].isEmpty(), above = !n.kids[2].isEmpty();
        s += part("nary", u"<m:naryPr>"_s + sign("chr", base->ch) + u"<m:limLoc m:val=\"%1\"/>"_s.arg(base->limits ? u"undOvr"_s : u"subSup"_s) + (below ? QString() : u"<m:subHide m:val=\"1\"/>"_s) + (above ? QString() : u"<m:supHide m:val=\"1\"/>"_s) + u"</m:naryPr>"_s
            + part("sub", om(n.kids[1])) + part("sup", om(n.kids[2])) + part("e", body.isEmpty() ? omText(QString(QChar(0x200b)), true) : body));
        i = k - 1;
    }
    return s;
}

QString om(const Node &n)
{
    switch (n.kind) {
    case Node::Row: return omRow(n.kids);
    case Node::Symbol: {
        if (!n.text.isEmpty())
            return omText(n.text + (n.cls == Class::Op ? QString(QChar(0x2009)) : QString()), true);
        bool slanted;
        const QString s = plain(n.ch, &slanted);
        return omText(s, !slanted);
    }
    case Node::Words: {
        const bool rtl = std::any_of(n.text.begin(), n.text.end(), [](QChar c) { return c.direction() == QChar::DirAL || c.direction() == QChar::DirR || c.direction() == QChar::DirAN; });
        static const char *latin[] = { "", "<w:b/>", "<w:i/>" }, *arabic[] = { "<w:rtl/>", "<w:bCs/><w:rtl/>", "<w:iCs/><w:rtl/>" };
        return omText(n.text, true, {}, (rtl ? arabic : latin)[qBound(0, n.flag, 2)]);
    }
    case Node::Error: return omText(n.text, true, u"D03030"_s, "");
    case Node::Fraction: {
        const QString s = part("f", (n.flag & 1 ? u"<m:fPr><m:type m:val=\"noBar\"/></m:fPr>"_s : QString()) + part("num", om(n.kids[0])) + part("den", om(n.kids[1])));
        return n.ch || n.ch2 ? omFence(n.ch, n.ch2, s) : s;
    }
    case Node::Root:
        return part("rad", (n.kids.size() > 1 ? QString() : u"<m:radPr><m:degHide m:val=\"1\"/></m:radPr>"_s) + part("deg", n.kids.size() > 1 ? om(n.kids[1]) : QString()) + part("e", om(n.kids[0])));
    case Node::Scripts: {
        const Node &base = n.kids[0];
        const bool below = !n.kids[1].isEmpty(), above = !n.kids[2].isEmpty();
        if (base.stretch && base.cls == Class::Op)
            return omRow({ n });
        QString s = om(base);
        if (n.flag & 1 || n.limits || (base.kind == Node::Accent && base.limits)) {
            if (below)
                s = part("limLow", part("e", s) + part("lim", om(n.kids[1])));
            if (above)
                s = part("limUpp", part("e", s) + part("lim", om(n.kids[2])));
            return s;
        }
        if (s.isEmpty())
            s = omText(QString(QChar(0x200b)), true);
        if (below && above)
            return part("sSubSup", part("e", s) + part("sub", om(n.kids[1])) + part("sup", om(n.kids[2])));
        return below ? part("sSub", part("e", s) + part("sub", om(n.kids[1]))) : above ? part("sSup", part("e", s) + part("sup", om(n.kids[2]))) : s;
    }
    case Node::Fence: return omFence(n.ch, n.ch2, omRow(n.kids));
    case Node::Big: return omText(character(n.ch), true);
    case Node::Table: {
        const QList<QString> align = columnsOf(n);
        QString s;
        if (n.flag) { // lines that belong together, lined up where & is
            for (qsizetype i = 0; i < n.kids.size(); i += qMax(1, n.columns)) {
                QString line;
                for (int k = 0; k < n.columns; ++k)
                    line += (k ? u"<m:r><m:rPr><m:aln/></m:rPr><m:t></m:t></m:r>"_s : QString()) + om(n.kids[i + k]);
                s += part("e", line);
            }
            return part("eqArr", s);
        }
        s = u"<m:mPr><m:mcs>"_s;
        for (const QString &a : align)
            s += u"<m:mc><m:mcPr><m:count m:val=\"1\"/><m:mcJc m:val=\""_s + a + u"\"/></m:mcPr></m:mc>"_s;
        s += u"</m:mcs></m:mPr>"_s;
        for (qsizetype i = 0; i < n.kids.size(); i += qMax(1, n.columns)) {
            QString line;
            for (int k = 0; k < n.columns; ++k)
                line += part("e", om(n.kids[i + k]));
            s += part("mr", line);
        }
        s = part("m", s);
        return n.ch || n.ch2 ? omFence(n.ch, n.ch2, s) : s;
    }
    case Node::Accent: {
        if (n.limits || n.flag & 1)
            return part("groupChr", u"<m:groupChrPr>"_s + sign("chr", n.ch) + (n.flag & 1 ? QString() : u"<m:pos m:val=\"top\"/><m:vertJc m:val=\"bot\"/>"_s) + u"</m:groupChrPr>"_s + part("e", om(n.kids[0])));
        return part("acc", part("accPr", sign("chr", n.ch)) + part("e", om(n.kids[0])));
    }
    case Node::Line: return part("bar", u"<m:barPr><m:pos m:val=\"%1\"/></m:barPr>"_s.arg(n.flag ? u"bot"_s : u"top"_s) + part("e", om(n.kids[0])));
    case Node::Space: return n.size <= 0 ? QString() : omText(n.size >= 1.5 ? u"\u2003\u2003"_s : n.size >= .8 ? u"\u2003"_s : n.size >= .4 ? u"\u2002"_s : n.size >= .2 ? u"\u2005"_s : u"\u2009"_s, true);
    case Node::Style: return omRow(n.kids);
    case Node::Colour: {
        QString s = omRow(n.kids);
        if (n.colour.isValid())
            s.replace(u"</w:rPr>"_s, u"<w:color w:val=\""_s + n.colour.name().sliced(1).toUpper() + u"\"/></w:rPr>"_s);
        return s;
    }
    case Node::Phantom: return part("phant", u"<m:phantPr><m:show m:val=\"0\"/></m:phantPr>"_s + part("e", omRow(n.kids)));
    case Node::Frame: return part("borderBox", part("e", omRow(n.kids)));
    case Node::Cancel:
        return part("borderBox", u"<m:borderBoxPr><m:hideTop m:val=\"1\"/><m:hideBot m:val=\"1\"/><m:hideLeft m:val=\"1\"/><m:hideRight m:val=\"1\"/><m:strikeBLTR m:val=\"1\"/></m:borderBoxPr>"_s + part("e", omRow(n.kids)));
    }
    return {};
}
}

QString mathml(const QString &tex, bool display)
{
    return u"<math dir=\"ltr\""_s + (display ? u" display=\"block\""_s : QString()) + u"><semantics><mrow>"_s + mlRow({ parse(tex) })
        + u"</mrow><annotation encoding=\"application/x-tex\">"_s + escaped(tex) + u"</annotation></semantics></math>"_s;
}

QString omml(const QString &tex) { return u"<m:oMath>"_s + om(parse(tex)) + u"</m:oMath>"_s; }
}
