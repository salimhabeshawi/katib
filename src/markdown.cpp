#include "markdown.h"
#include "../third_party/md4c/md4c.h"
extern "C" {
#include "../third_party/md4c/entity.h"
}
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <algorithm>
#include <vector>

namespace Markdown {

using namespace Qt::StringLiterals;

// Of the character at i, which moves to its last half if it has two.
static Direction strongAt(QStringView text, qsizetype &i)
{
    char32_t c = text[i].unicode();
    if (c < 0x80)
        return (c | 0x20) >= 'a' && (c | 0x20) <= 'z' ? Direction::Ltr : Direction::Auto;
    if (text[i].isHighSurrogate() && i + 1 < text.size())
        c = QChar::surrogateToUcs4(text[i], text[i + 1]), ++i;
    switch (QChar::direction(c)) {
    case QChar::DirR:
    case QChar::DirAL:
        return Direction::Rtl;
    case QChar::DirL:
        return Direction::Ltr;
    default:
        return Direction::Auto;
    }
}

Direction firstStrong(QStringView text)
{
    for (qsizetype i = 0; i < text.size(); ++i)
        if (const Direction d = strongAt(text, i); d != Direction::Auto)
            return d;
    return Direction::Auto;
}

Direction textDirection(QStringView text)
{
    const Direction first = firstStrong(text);
    if (first == Direction::Auto)
        return first;
    qsizetype rtl = 0, ltr = 0;
    Direction word = Direction::Auto; // what the word being read has been counted as
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i].isSpace()) {
            word = Direction::Auto;
            continue;
        }
        const Direction d = strongAt(text, i);
        if (d != Direction::Auto && d != word) {
            word = d;
            ++(d == Direction::Rtl ? rtl : ltr);
        }
    }
    if (first == Direction::Rtl)
        return ltr > rtl * 3 ? Direction::Ltr : Direction::Rtl;
    return rtl > ltr ? Direction::Rtl : Direction::Ltr;
}

bool Block::sameAs(const Block &o) const
{
    return type == o.type && level == o.level && text == o.text && runs == o.runs && targets == o.targets && info == o.info
        && ordered == o.ordered && loose == o.loose && task == o.task && checked == o.checked && start == o.start && digits == o.digits
        && delimiter == o.delimiter && align == o.align && rtl == o.rtl
        && std::equal(children.begin(), children.end(), o.children.begin(), o.children.end(),
                      [](const Block &a, const Block &b) { return a.sameAs(b); });
}

QString number(int n, int digits)
{
    QString s = QString::number(n);
    if (digits)
        for (QChar &c : s)
            if (c.isDigit())
                c = QChar(ushort((digits == 1 ? 0x660 : 0x6f0) + c.unicode() - '0'));
    return s;
}

QString marker(const Block &list, int index) { return number(list.start + index, list.digits) + list.delimiter; }

QString plainText(const Block &b)
{
    QString s = b.text;
    s.remove(QChar::ObjectReplacementCharacter);
    for (const Block &c : b.children)
        s += (s.isEmpty() ? QString() : u" "_s) + plainText(c);
    return s.simplified();
}

namespace {

// Builds the tree from the parser's callbacks.
class Builder
{
public:
    Builder(const QByteArray &source, int firstLine) : m_source(source), m_firstLine(firstLine)
    {
        m_lines.push_back(0);
        for (qsizetype i = 0; (i = source.indexOf('\n', i)) >= 0; ++i)
            m_lines.push_back(i + 1);
        m_stack.push_back({});
    }
    Block take()
    {
        closeImplicit();
        return std::move(m_stack.front());
    }

    void enter(MD_BLOCKTYPE type, void *detail)
    {
        closeImplicit();
        Block b;
        switch (type) {
        case MD_BLOCK_DOC:
        case MD_BLOCK_THEAD:
            m_header = type == MD_BLOCK_THEAD;
            return;
        case MD_BLOCK_TBODY:
            m_header = false;
            return;
        case MD_BLOCK_BLANK:
            return;
        case MD_BLOCK_QUOTE:
            b.type = Block::Quote;
            break;
        case MD_BLOCK_ADMONITION:
            b.type = Block::Note;
            b.info = attribute(static_cast<MD_BLOCK_ADMONITION_DETAIL *>(detail)->type);
            break;
        case MD_BLOCK_UL:
            b.type = Block::List;
            b.loose = !static_cast<MD_BLOCK_UL_DETAIL *>(detail)->is_tight;
            break;
        case MD_BLOCK_OL: {
            const auto *d = static_cast<MD_BLOCK_OL_DETAIL *>(detail);
            b.type = Block::List;
            b.ordered = true;
            b.loose = !d->is_tight;
            b.start = int(d->start);
            b.digits = d->digits;
            b.delimiter = QLatin1Char(d->mark_delimiter);
            break;
        }
        case MD_BLOCK_LI: {
            const auto *d = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
            b.type = Block::Item;
            b.task = d->is_task;
            b.checked = d->is_task && d->task_mark != ' ';
            break;
        }
        case MD_BLOCK_HR:
            b.type = Block::Rule;
            break;
        case MD_BLOCK_H:
            b.type = Block::Heading;
            b.level = int(static_cast<MD_BLOCK_H_DETAIL *>(detail)->level);
            break;
        case MD_BLOCK_CODE:
            b.type = Block::CodeBlock;
            b.info = attribute(static_cast<MD_BLOCK_CODE_DETAIL *>(detail)->lang);
            break;
        case MD_BLOCK_HTML:
            m_html.clear();
            m_htmlLine = -1;
            m_inHtml = true;
            return;
        case MD_BLOCK_P:
            b.type = Block::Paragraph;
            break;
        case MD_BLOCK_TABLE:
            b.type = Block::Table;
            break;
        case MD_BLOCK_TR:
            b.type = Block::Row;
            b.level = m_header;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            b.type = Block::Cell;
            b.align = int(static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align);
            break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            b.type = Block::Footnotes;
            break;
        case MD_BLOCK_FOOTNOTE_DEF:
            b.type = Block::Footnote;
            b.level = int(static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL *>(detail)->id);
            break;
        }
        push(std::move(b));
    }

    void leave(MD_BLOCKTYPE type)
    {
        closeImplicit();
        switch (type) {
        case MD_BLOCK_DOC:
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
        case MD_BLOCK_BLANK:
            return;
        case MD_BLOCK_HTML:
            m_inHtml = false;
            htmlBlock();
            return;
        default:
            pop();
        }
    }

    void enterSpan(MD_SPANTYPE type, void *detail)
    {
        if (m_imageDepth) { // only its alternative text counts
            m_imageDepth += type == MD_SPAN_IMG;
            return;
        }
        switch (type) {
        case MD_SPAN_A: {
            const auto *d = static_cast<MD_SPAN_A_DETAIL *>(detail);
            openLink(attribute(d->href), attribute(d->title));
            break;
        }
        case MD_SPAN_IMG: {
            const auto *d = static_cast<MD_SPAN_IMG_DETAIL *>(detail);
            leaf().targets.append(Target{ attribute(d->src), attribute(d->title), {} });
            m_imageDepth = 1;
            break;
        }
        case MD_SPAN_FOOTNOTE_REF: {
            const QString n = QString::number(static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL *>(detail)->id);
            const int outer = m_link;
            openLink(u"#fn-"_s + n, {});
            add(n, Super);
            m_link = outer;
            break;
        }
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            m_tex = QString();
            m_inTex = true;
            break;
        default:
            if (const int i = styleIndex(type); i >= 0)
                ++m_depth[i];
        }
    }

    void leaveSpan(MD_SPANTYPE type)
    {
        if (m_imageDepth) {
            if (type == MD_SPAN_IMG && !--m_imageDepth)
                addImage();
            return;
        }
        if (m_inTex) {
            m_inTex = false;
            addMath(m_tex, type == MD_SPAN_LATEXMATH_DISPLAY);
            return;
        }
        if (type == MD_SPAN_A)
            m_link = -1;
        else if (const int i = styleIndex(type); i >= 0 && m_depth[i])
            --m_depth[i];
    }

    void text(MD_TEXTTYPE type, const char *data, qsizetype size)
    {
        if (data >= m_source.constBegin() && data < m_source.constEnd())
            markLine(data - m_source.constBegin());
        if (m_inHtml) {
            m_html += QString::fromUtf8(data, size);
            return;
        }
        if (m_inTex) {
            m_tex += QString::fromUtf8(data, size);
            return;
        }
        QString s;
        switch (type) {
        case MD_TEXT_NULLCHAR: s = QChar(QChar::ReplacementCharacter); break;
        case MD_TEXT_BR: s = QChar(QChar::LineSeparator); break;
        case MD_TEXT_SOFTBR: s = u" "_s; break;
        case MD_TEXT_ENTITY: s = entity(QByteArrayView(data, size)); break;
        case MD_TEXT_HTML: inlineHtml(QString::fromUtf8(data, size)); return;
        default: s = QString::fromUtf8(data, size);
        }
        if (m_imageDepth)
            leaf().targets.last().alt += s;
        else
            add(s);
    }

private:
    static constexpr int kStyles = 8;

    static int styleIndex(MD_SPANTYPE type)
    {
        switch (type) {
        case MD_SPAN_STRONG: return 0;
        case MD_SPAN_EM: return 1;
        case MD_SPAN_DEL: return 2;
        case MD_SPAN_CODE: return 3;
        case MD_SPAN_MARK: return 4;
        case MD_SPAN_U:
        case MD_SPAN_INS: return 5;
        case MD_SPAN_SUPERSCRIPT: return 6;
        case MD_SPAN_SUBSCRIPT: return 7;
        default: return -1;
        }
    }

    static int styleIndex(const QString &tag)
    {
        static const QHash<QString, int> tags{ { u"b"_s, 0 }, { u"strong"_s, 0 }, { u"i"_s, 1 }, { u"em"_s, 1 }, { u"cite"_s, 1 }, { u"var"_s, 1 },
            { u"s"_s, 2 }, { u"del"_s, 2 }, { u"strike"_s, 2 }, { u"code"_s, 3 }, { u"kbd"_s, 3 }, { u"samp"_s, 3 }, { u"tt"_s, 3 },
            { u"mark"_s, 4 }, { u"u"_s, 5 }, { u"ins"_s, 5 }, { u"sup"_s, 6 }, { u"sub"_s, 7 } };
        return tags.value(tag, -1);
    }

    static QString entity(QByteArrayView s)
    {
        char32_t c = 0;
        if (s.size() > 3 && s[1] == '#') {
            const bool hex = s[2] == 'x' || s[2] == 'X';
            const QByteArray digits = s.sliced(hex ? 3 : 2).chopped(1).toByteArray();
            c = digits.toUInt(nullptr, hex ? 16 : 10);
            if (!c || c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
                c = 0xfffd;
            return QString::fromUcs4(&c, 1);
        }
        const ENTITY *e = entity_lookup(s.data(), size_t(s.size()));
        if (!e)
            return QString::fromUtf8(s);
        const char32_t both[] = { e->codepoints[0], e->codepoints[1] };
        return QString::fromUcs4(both, both[1] ? 2 : 1);
    }

    static QString attribute(const MD_ATTRIBUTE &a)
    {
        QString s;
        for (int i = 0; a.text && a.size && a.substr_offsets[i] < a.size; ++i) {
            const QByteArrayView part(a.text + a.substr_offsets[i], qsizetype(a.substr_offsets[i + 1] - a.substr_offsets[i]));
            s += a.substr_types[i] == MD_TEXT_ENTITY ? entity(part) : QString::fromUtf8(part);
        }
        return s;
    }

    void push(Block b) { m_stack.push_back(std::move(b)); }
    void pop()
    {
        Block b = std::move(m_stack.back());
        m_stack.pop_back();
        if (b.type == Block::CodeBlock && b.info.compare(u"math", Qt::CaseInsensitive) == 0) {
            const QString tex = std::exchange(b.text, {});
            b.type = Block::Paragraph;
            b.info.clear();
            b.runs.clear();
            m_stack.push_back(std::move(b));
            addMath(tex, true);
            b = std::move(m_stack.back());
            m_stack.pop_back();
        }
        if (b.type == Block::Paragraph && b.runs.size() == 1 && b.runs[0].style & Display && !b.align)
            b.align = 2;
        if (b.type != Block::CodeBlock)
            emoji(b);
        // A paragraph that held nothing but an HTML comment, say.
        if (b.type == Block::Paragraph && b.text.trimmed().isEmpty())
            return;
        if (b.line < 0 && !b.children.isEmpty())
            b.line = b.children.first().line;
        std::fill(std::begin(m_depth), std::end(m_depth), 0); // an HTML tag left open ends here
        m_link = -1;
        m_stack.back().children.append(std::move(b));
    }
    void closeImplicit()
    {
        if (m_implicit) {
            m_implicit = false;
            pop();
        }
    }

    // The block that text goes into. Items of a tight list have no paragraphs of their own.
    Block &leaf()
    {
        const auto t = m_stack.back().type;
        if (t == Block::Item || t == Block::Footnote || t == Block::Quote || t == Block::Note || t == Block::Document) {
            Block p;
            p.type = Block::Paragraph;
            push(std::move(p));
            m_implicit = true;
        }
        return m_stack.back();
    }

    void markLine(qsizetype offset)
    {
        const int line = int(std::upper_bound(m_lines.begin(), m_lines.end(), offset) - m_lines.begin()) - 1 + m_firstLine;
        if (m_inHtml) {
            if (m_htmlLine < 0)
                m_htmlLine = line;
        } else if (Block &b = leaf(); b.line < 0) {
            b.line = line;
        }
    }

    quint16 styleNow() const
    {
        quint16 s = 0;
        for (int i = 0; i < kStyles; ++i)
            s |= m_depth[i] ? 1 << i : 0;
        return s;
    }

    void add(const QString &s, quint16 extra = 0)
    {
        if (s.isEmpty())
            return;
        Block &b = leaf();
        const Run r{ int(s.size()), quint16(styleNow() | extra), m_link, -1 };
        if (!b.runs.isEmpty() && b.runs.last().style == r.style && b.runs.last().link == r.link && b.runs.last().image < 0)
            b.runs.last().length += r.length;
        else
            b.runs.append(r);
        b.text += s;
    }

    void addMath(const QString &tex, bool display)
    {
        if (tex.trimmed().isEmpty())
            return;
        Block &b = leaf();
        b.targets.append(Target{ tex.trimmed(), {}, {} });
        b.runs.append({ 1, quint16(styleNow() | Math | (display ? Display : 0)), m_link, int(b.targets.size()) - 1 });
        b.text += QChar(QChar::ObjectReplacementCharacter);
    }

    // :smile: and the like, by GitHub's names.
    static void emoji(Block &b)
    {
        static const QRegularExpression name(u"(?<![\\p{L}\\p{N}:]):([a-z0-9_+-]+):(?![\\p{L}\\p{N}:])"_s);
        if (b.text.count(u':') < 2)
            return;
        static const QHash<QString, QString> all = [] {
            QHash<QString, QString> h;
            QFile f(u":/words/emoji.txt"_s);
            if (f.open(QIODevice::ReadOnly))
                for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n'))
                    if (const qsizetype space = line.indexOf(u' '); space > 0)
                        h.insert(line.first(space), line.sliced(space + 1));
            return h;
        }();
        int at = 0;
        for (Run &r : b.runs) {
            if (r.image < 0 && !(r.style & Code)) {
                QString s = b.text.sliced(at, r.length);
                qsizetype from = 0;
                for (auto m = name.match(s); m.hasMatch(); m = name.match(s, from)) {
                    const QString with = all.value(m.captured(1));
                    from = m.capturedEnd() - 1;
                    if (!with.isEmpty()) {
                        s.replace(m.capturedStart(), m.capturedLength(), with);
                        from = m.capturedStart() + with.size();
                    }
                }
                b.text.replace(at, r.length, s);
                r.length = int(s.size());
            }
            at += r.length;
        }
    }

    static double htmlSize(const QString &tag, const QString &name) // in pixels; a percentage is below 0
    {
        QString s = htmlAttribute(tag, name);
        static const QRegularExpression style(u"(?:^|;)\\s*(width|height)\\s*:\\s*([^;]+)"_s, QRegularExpression::CaseInsensitiveOption);
        for (auto it = style.globalMatch(htmlAttribute(tag, u"style"_s)); it.hasNext();)
            if (const auto m = it.next(); m.captured(1).toLower() == name)
                s = m.captured(2);
        static const QRegularExpression size(u"^\\s*([0-9]{1,5}(?:\\.[0-9]+)?)\\s*(%|px|em|rem|pt|)\\s*$"_s);
        const auto m = size.match(s);
        const double n = m.captured(1).toDouble();
        const QString unit = m.captured(2);
        return unit == u"%" ? -qMin(n, 100.) / 100 : unit.endsWith(u"em") ? n * 16 : unit == u"pt" ? n / .75 : n;
    }

    void addImage()
    {
        Block &b = leaf();
        b.runs.append({ 1, styleNow(), m_link, int(b.targets.size()) - 1 });
        b.text += QChar(QChar::ObjectReplacementCharacter);
    }

    void openLink(const QString &url, const QString &title)
    {
        Block &b = leaf();
        b.targets.append(Target{ url, title, {} });
        m_link = int(b.targets.size()) - 1;
    }

    // HTML: the common tags are understood, the rest are left out but their text stays.

    static QString htmlAttribute(const QString &tag, const QString &name)
    {
        static QHash<QString, QRegularExpression> known;
        auto &re = known[name];
        if (re.pattern().isEmpty())
            re = QRegularExpression(u"\\s%1\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"_s.arg(name), QRegularExpression::CaseInsensitiveOption);
        const auto m = re.match(tag);
        return decode(m.captured(1) + m.captured(2) + m.captured(3));
    }

    static QString decode(QString s)
    {
        static const QRegularExpression re(u"&(?:#[0-9]{1,7}|#[xX][0-9a-fA-F]{1,6}|[A-Za-z][A-Za-z0-9]{1,47});"_s);
        for (qsizetype from = 0;;) {
            const auto m = re.match(s, from);
            if (!m.hasMatch())
                return s;
            const QString with = entity(m.captured().toUtf8());
            s.replace(m.capturedStart(), m.capturedLength(), with);
            from = m.capturedStart() + with.size();
        }
    }

    static QString tagName(const QString &tag, bool *closing)
    {
        qsizetype i = 1;
        *closing = i < tag.size() && tag[i] == u'/';
        i += *closing;
        const qsizetype from = i;
        while (i < tag.size() && tag[i].isLetterOrNumber())
            ++i;
        return tag.sliced(from, i - from).toLower();
    }

    void inlineHtml(const QString &tag)
    {
        if (m_imageDepth || tag.startsWith(u"<!"))
            return;
        bool closing;
        const QString name = tagName(tag, &closing);
        if (name == u"br") {
            add(QString(QChar::LineSeparator));
        } else if (name == u"img") {
            leaf().targets.append(Target{ htmlAttribute(tag, u"src"_s), htmlAttribute(tag, u"title"_s), htmlAttribute(tag, u"alt"_s),
                                         htmlSize(tag, u"width"_s), qMax(0., htmlSize(tag, u"height"_s)) });
            addImage();
        } else if (name == u"a") {
            m_link = -1;
            if (const QString url = htmlAttribute(tag, u"href"_s); !closing && !url.isEmpty())
                openLink(url, htmlAttribute(tag, u"title"_s));
        } else if (const int i = styleIndex(name); i >= 0) {
            m_depth[i] = qMax(0, m_depth[i] + (closing ? -1 : 1));
        }
    }

    // Tables. Everything else in a cell is text in it.
    bool inTable() const { return std::any_of(m_stack.begin(), m_stack.end(), [](const Block &b) { return b.type == Block::Table; }); }
    void closeTable(Block::Type upTo) // closes what is open, from the inside out
    {
        while (inTable()) {
            const Block::Type t = m_stack.back().type;
            if (t != Block::Cell && t != Block::Row && t != Block::Table)
                break;
            if ((upTo == Block::Cell && t != Block::Cell) || (upTo == Block::Row && t == Block::Table))
                break;
            if (t == Block::Cell) {
                Block &b = m_stack.back();
                while (!b.text.isEmpty() && !b.runs.isEmpty() && b.runs.last().image < 0 && b.text.back().isSpace()) {
                    b.text.chop(1);
                    if (!--b.runs.last().length)
                        b.runs.removeLast();
                }
            }
            const int span = t == Block::Cell ? std::exchange(m_stack.back().start, 1) : 1;
            if (t != Block::Cell && m_stack.back().children.isEmpty())
                m_stack.pop_back();
            else
                pop();
            for (int i = 1; i < span; ++i) { // the rest of a wide cell is empty
                Block empty;
                empty.type = Block::Cell;
                m_stack.back().children.append(empty);
            }
        }
    }
    bool tableTag(const QString &name, bool closing, const QString &tag)
    {
        if (name == u"table") {
            if (closing)
                closeTable(Block::Table);
            else if (!inTable()) {
                closeImplicit();
                Block b;
                b.type = Block::Table;
                b.line = m_htmlLine;
                push(std::move(b));
            }
            return true;
        }
        if (!inTable())
            return false;
        if (name == u"tr" || name == u"td" || name == u"th") {
            closeTable(name == u"tr" ? Block::Row : Block::Cell);
            if (closing)
                return true;
            if (m_stack.back().type == Block::Table) {
                Block row;
                row.type = Block::Row;
                row.line = m_htmlLine;
                row.level = m_stack.back().children.isEmpty(); // unless there is a <td> in it
                push(std::move(row));
            }
            if (name == u"tr")
                return true;
            if (name == u"td")
                m_stack.back().level = 0;
            const int span = qBound(1, htmlAttribute(tag, u"colspan"_s).toInt(), 50);
            Block cell;
            cell.start = span;
            cell.type = Block::Cell;
            const QString a = (htmlAttribute(tag, u"align"_s) + htmlAttribute(tag, u"style"_s)).toLower();
            cell.align = a.contains(u"center") ? 2 : a.contains(u"right") ? 3 : a.contains(u"left") ? 1 : 0;
            push(std::move(cell));
            if (name == u"th")
                m_depth[0] = 1;
            return true;
        }
        if (m_stack.back().type != Block::Cell)
            return name == u"thead" || name == u"tbody" || name == u"tfoot" || name == u"caption" || name == u"colgroup" || name == u"col";
        static const QSet<QString> lines{ u"p"_s, u"div"_s, u"li"_s, u"h1"_s, u"h2"_s, u"h3"_s, u"h4"_s, u"h5"_s, u"h6"_s, u"ul"_s, u"ol"_s, u"center"_s, u"blockquote"_s, u"pre"_s };
        if (!lines.contains(name))
            return false;
        if (!closing && !m_stack.back().text.trimmed().isEmpty())
            add(QString(QChar::LineSeparator));
        return true;
    }

    void htmlBlock()
    {
        static const QRegularExpression token(u"<!--.*?(?:-->|$)|<(script|style|template)\\b.*?(?:</\\1\\s*>|$)|<[!?][^>]*>|</?[a-z][^>]*>"_s,
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
        static const QSet<QString> breaks{ u"p"_s, u"div"_s, u"section"_s, u"article"_s, u"header"_s, u"footer"_s, u"center"_s, u"ul"_s, u"ol"_s,
            u"li"_s, u"table"_s, u"tr"_s, u"details"_s, u"summary"_s, u"blockquote"_s, u"pre"_s, u"figure"_s, u"figcaption"_s,
            u"h1"_s, u"h2"_s, u"h3"_s, u"h4"_s, u"h5"_s, u"h6"_s, u"dl"_s, u"dt"_s, u"dd"_s };
        const QString html = m_html;
        const auto words = [&](const QString &raw) {
            QString s = decode(raw);
            const bool before = !s.isEmpty() && s[0].isSpace(), after = !s.isEmpty() && s.back().isSpace();
            s = s.simplified();
            const bool open = (m_implicit || m_stack.back().type == Block::Cell) && !m_stack.back().text.isEmpty() && !m_stack.back().text.back().isSpace();
            if (s.isEmpty())
                s = open && before ? u" "_s : QString();
            else
                s = (before && open ? u" "_s : QString()) + s + (after ? u" "_s : QString());
            if (inTable() && m_stack.back().type != Block::Cell)
                return; // between the cells
            add(s);
            if (m_implicit && m_stack.back().line < 0)
                m_stack.back().line = m_htmlLine;
        };
        int align = 0;
        qsizetype at = 0;
        for (auto it = token.globalMatch(html); it.hasNext();) {
            const auto m = it.next();
            words(html.sliced(at, m.capturedStart() - at));
            at = m.capturedEnd();
            const QString tag = m.captured();
            if (tag.startsWith(u"<!") || tag.startsWith(u"<?") || !m.captured(1).isEmpty())
                continue;
            bool closing;
            const QString name = tagName(tag, &closing);
            if (const QString dir = htmlAttribute(tag, u"dir"_s).toLower(); !closing && (dir == u"rtl" || dir == u"ltr"))
                m_scopes.append({ name, dir == u"rtl" ? Direction::Rtl : Direction::Ltr, m_scopes.isEmpty() ? 0 : m_scopes.last().align });
            if (tableTag(name, closing, tag))
                continue;
            if (!breaks.contains(name)) {
                inlineHtml(tag);
                continue;
            }
            closeImplicit();
            if (closing) {
                align = 0;
                for (qsizetype i = m_scopes.size(); i-- > 0;)
                    if (m_scopes[i].tag == name) {
                        m_scopes.resize(i);
                        break;
                    }
                continue;
            }
            const QString a = htmlAttribute(tag, u"align"_s).toLower();
            align = a == u"center" || name == u"center" ? 2 : a == u"left" ? 1 : a == u"right" ? 3 : align;
            const bool heading = name.size() == 2 && name[0] == u'h' && name[1].isDigit();
            if (align && !heading && name != u"p") { // it holds for Markdown inside the tag as well
                if (m_scopes.isEmpty() || m_scopes.last().tag != name || htmlAttribute(tag, u"dir"_s).isEmpty())
                    m_scopes.append({ name, m_scopes.isEmpty() ? Direction::Auto : m_scopes.last().direction, align });
                else
                    m_scopes.last().align = align;
            }
            if (heading) {
                Block h;
                h.type = Block::Heading;
                h.level = name[1].digitValue();
                h.align = align;
                push(std::move(h));
                m_implicit = true;
            } else if (align) {
                leaf().align = align;
            }
        }
        words(html.sliced(at));
        closeTable(Block::Table);
        closeImplicit();
        Block marker; // tells the blocks after this one about the tags around them
        marker.type = Block::Document;
        if (!m_scopes.isEmpty()) {
            marker.forced = m_scopes.last().direction;
            marker.align = m_scopes.last().align;
        }
        m_stack.back().children.append(marker);
    }

    const QByteArray &m_source;
    int m_firstLine;
    std::vector<qsizetype> m_lines;
    std::vector<Block> m_stack;
    bool m_header = false, m_implicit = false, m_inHtml = false;
    int m_depth[kStyles] = {};
    int m_link = -1, m_imageDepth = 0;
    QString m_html, m_tex;
    bool m_inTex = false;
    int m_htmlLine = -1;
    struct Scope { QString tag; Direction direction; int align; };
    QList<Scope> m_scopes; // open HTML tags that affect the Markdown inside them
};

// Splits a block's words into those that decide its direction, and code and addresses.
void collectWords(const Block &b, QString &words, QString &others)
{
    int at = 0;
    for (const Run &r : b.runs) {
        const QStringView s = QStringView(b.text).sliced(at, r.length);
        at += r.length;
        const bool address = r.link >= 0 && (s.contains(u"://") || s.contains(u'@') || s.startsWith(u"www."));
        if (r.style & Code || address) {
            others += s;
            others += u' ';
            words += u' ';
        } else {
            words += s;
        }
    }
    if (b.type == Block::Row) {
        for (const Block &c : b.children) {
            collectWords(c, words, others);
            words += u' ';
        }
    }
}

// Direction of a block's own words. Code and addresses only count when there is nothing else.
Direction ownDirection(const Block &b)
{
    QString words, others;
    collectWords(b, words, others);
    if (const Direction d = textDirection(words); d != Direction::Auto)
        return d;
    if (const Direction d = textDirection(others); d != Direction::Auto)
        return d;
    if (b.type == Block::Row)
        return Direction::Auto;
    for (const Block &c : b.children) {
        if (c.type == Block::CodeBlock)
            continue;
        if (const Direction d = ownDirection(c); d != Direction::Auto)
            return d;
    }
    return Direction::Auto;
}

struct Finisher
{
    Direction direction;
    bool last; // blocks without letters follow the text before them
    QHash<QString, int> anchors;

    void run(Block &b, Direction outer)
    {
        Direction inside = outer;
        int align = 0;
        for (qsizetype i = 0; i < b.children.size(); ++i) {
            Block &c = b.children[i];
            if (c.type == Block::Document) {
                inside = c.forced == Direction::Auto ? outer : c.forced;
                align = c.align;
                b.children.removeAt(i--);
                continue;
            }
            Direction d = direction != Direction::Auto ? direction : inside;
            if (d == Direction::Auto)
                d = ownDirection(c);
            c.rtl = d == Direction::Auto ? last : d == Direction::Rtl;
            if (c.type == Block::CodeBlock)
                c.rtl = false;
            else
                last = c.rtl;
            if (!c.align && (c.type == Block::Paragraph || c.type == Block::Heading))
                c.align = align;
            if (c.type == Block::Heading)
                c.info = anchor(c);
            if (c.line < 0 && i) // horizontal rules, for one; keeps the lines in order
                c.line = b.children[i - 1].line;
            run(c, inside);
        }
    }

    QString anchor(const Block &b) // like GitHub's
    {
        QString s;
        for (QChar c : plainText(b).toLower()) {
            if (c.isLetterOrNumber() || c.isMark() || c.isSurrogate() || c == u'-' || c == u'_')
                s += c;
            else if (c.isSpace())
                s += u'-';
        }
        const int n = anchors[s]++;
        return n ? s + u'-' + QString::number(n) : s;
    }
};

} // namespace

// Formulas between lines of $$ become code blocks named math, as GitHub has them too. The
// parser would see lists and headings in lines that start with + or #. The number of lines stays.
static QString withMath(QStringView source)
{
    if (!source.contains(u"$$"))
        return source.toString();
    static const QRegularExpression edge(u"^([ \\t]*(?:>[ \\t]*)*)\\$\\$[ \\t]*$"_s), fence(u"^[ \\t>]*(`{3,}|~{3,})"_s);
    QStringList lines = source.toString().split(u'\n');
    QString code;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (const auto f = fence.match(lines[i]); f.hasMatch()) {
            const QString mark = f.captured(1);
            if (code.isEmpty())
                code = mark;
            else if (mark[0] == code[0] && mark.size() >= code.size())
                code.clear();
            continue;
        }
        if (!code.isEmpty())
            continue;
        const auto open = edge.match(lines[i]);
        if (!open.hasMatch())
            continue;
        qsizetype end = i + 1;
        while (end < lines.size() && !edge.match(lines[end]).hasMatch())
            ++end;
        if (end == lines.size())
            break;
        lines[i] = open.captured(1) + u"~~~~~~~~ math"_s;
        lines[end] = edge.match(lines[end]).captured(1) + u"~~~~~~~~"_s;
        i = end;
    }
    return lines.join(u'\n');
}

static void headings(const Block &b, QList<const Block *> &all)
{
    for (const Block &c : b.children) {
        if (c.type == Block::Heading)
            all << &c;
        headings(c, all);
    }
}

// Puts a list of the headings in place of [TOC].
static void contents(Block &b, const Block &document)
{
    for (Block &c : b.children) {
        if (c.type != Block::Paragraph) {
            contents(c, document);
            continue;
        }
        const QString t = c.text.trimmed();
        if (t.compare(u"[TOC]", Qt::CaseInsensitive) && t.compare(u"[[_TOC_]]", Qt::CaseInsensitive) && t.compare(u"[[TOC]]", Qt::CaseInsensitive))
            continue;
        QList<const Block *> all;
        headings(document, all);
        // One heading alone at the top level is the title of the document.
        int top = 7, tops = 0;
        for (const Block *h : std::as_const(all))
            top = qMin(top, h->level);
        for (const Block *h : std::as_const(all))
            tops += h->level == top;
        if (tops == 1 && all.size() > 1 && all.first()->level == top)
            all.removeFirst();
        Block list;
        list.type = Block::List;
        list.line = c.line;
        list.rtl = document.rtl;
        QList<int> levels;
        const auto add = [&](const Block *h) {
            while (!levels.isEmpty() && levels.last() >= h->level)
                levels.removeLast();
            Block *into = &list;
            for (qsizetype i = 0; i < levels.size(); ++i) { // the last item, and the list in it
                Block &item = into->children.last();
                if (item.children.last().type != Block::List) {
                    Block inner;
                    inner.type = Block::List;
                    inner.rtl = item.rtl;
                    item.children.append(inner);
                }
                into = &item.children.last();
            }
            levels << h->level;
            Block line;
            line.type = Block::Paragraph;
            line.text = h->text;
            line.runs = h->runs;
            line.targets = h->targets;
            line.rtl = h->rtl;
            line.targets.append(Target{ u'#' + h->info, {}, {} });
            for (Run &r : line.runs)
                r.link = int(line.targets.size()) - 1;
            Block item;
            item.type = Block::Item;
            item.rtl = h->rtl;
            item.children << line;
            into->children << item;
        };
        for (const Block *h : std::as_const(all))
            add(h);
        c = list;
    }
}

Block parse(const QString &source, Direction direction)
{
    // Settings at the top, between two lines of dashes, are not part of the text.
    static const QRegularExpression front(u"\\A---[ \\t]*\\n(?=[\\w-]+[ \\t]*:)(?:.*\\n)*?(?:---|\\.\\.\\.)[ \\t]*(?:\\n|\\z)"_s);
    qsizetype skip = 0;
    if (source.startsWith(u"---"))
        skip = front.match(source).capturedLength();
    const QByteArray utf8 = withMath(QStringView(source).sliced(skip)).toUtf8();
    Builder builder(utf8, int(QStringView(source).first(skip).count(u'\n')));

    MD_PARSER parser{};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS
        | MD_FLAG_ADMONITIONS | MD_FLAG_FOOTNOTES | MD_FLAG_HIGHLIGHT
        | MD_FLAG_LATEXMATHSPANS | MD_FLAG_SUPERSCRIPTS | MD_FLAG_SUBSCRIPTS;
    parser.enter_block = [](MD_BLOCKTYPE t, void *d, void *u) { static_cast<Builder *>(u)->enter(t, d); return 0; };
    parser.leave_block = [](MD_BLOCKTYPE t, void *, void *u) { static_cast<Builder *>(u)->leave(t); return 0; };
    parser.enter_span = [](MD_SPANTYPE t, void *d, void *u) { static_cast<Builder *>(u)->enterSpan(t, d); return 0; };
    parser.leave_span = [](MD_SPANTYPE t, void *, void *u) { static_cast<Builder *>(u)->leaveSpan(t); return 0; };
    parser.text = [](MD_TEXTTYPE t, const MD_CHAR *s, MD_SIZE n, void *u) { static_cast<Builder *>(u)->text(t, s, qsizetype(n)); return 0; };
    md_parse(utf8.constData(), MD_SIZE(utf8.size()), &parser, &builder);

    Block document = builder.take();
    Direction start = direction != Direction::Auto ? direction : ownDirection(document);
    const bool rtl = start == Direction::Auto ? QGuiApplication::layoutDirection() == Qt::RightToLeft : start == Direction::Rtl;
    Finisher finisher{ direction, rtl, {} };
    finisher.run(document, Direction::Auto);
    document.rtl = rtl;
    contents(document, document);
    return document;
}

}
