#include "codelexer.h"
#include "export.h"
#include "mathtext.h"
#include "pagelayout.h"
#include "theme.h"
#include <QBuffer>
#include <QMap>
#include <QUrl>
#include <QtEndian>
#include <array>

using namespace Qt::StringLiterals;
using Markdown::Block;

namespace {

// A .docx file is a zip archive of XML.
class Zip
{
public:
    void add(const QByteArray &name, const QByteArray &data)
    {
        const QByteArray zlib = qCompress(data, 9);
        QByteArray body = zlib.sliced(6, zlib.size() - 10); // without zlib's own header and checksum
        const bool stored = body.size() >= data.size();
        if (stored)
            body = data;
        QByteArray common;
        put16(common, 20);
        put16(common, 0x0800); // names are UTF-8
        put16(common, stored ? 0 : 8);
        put32(common, 0x00210000); // 1980-01-01, so the same document gives the same file
        put32(common, crc(data));
        put32(common, quint32(body.size()));
        put32(common, quint32(data.size()));
        put16(common, quint16(name.size()));
        put16(common, 0);
        m_index += QByteArray("PK\1\2\x14\0", 6) + common;
        m_index += QByteArray(10, '\0');
        put32(m_index, quint32(m_data.size()));
        m_index += name;
        m_data += "PK\3\4" + common + name + body;
        ++m_count;
    }
    QByteArray finish()
    {
        QByteArray end("PK\5\6\0\0\0\0", 8);
        put16(end, m_count);
        put16(end, m_count);
        put32(end, quint32(m_index.size()));
        put32(end, quint32(m_data.size()));
        put16(end, 0);
        return m_data + m_index + end;
    }

private:
    static void put16(QByteArray &to, quint16 v) { v = qToLittleEndian(v); to.append(reinterpret_cast<const char *>(&v), 2); }
    static void put32(QByteArray &to, quint32 v) { v = qToLittleEndian(v); to.append(reinterpret_cast<const char *>(&v), 4); }
    static quint32 crc(const QByteArray &data)
    {
        static const auto table = [] {
            std::array<quint32, 256> t;
            for (quint32 i = 0; i < 256; ++i) {
                quint32 c = i;
                for (int k = 0; k < 8; ++k)
                    c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }();
        quint32 c = ~0u;
        for (char b : data)
            c = table[(c ^ quint8(b)) & 0xff] ^ (c >> 8);
        return ~c;
    }
    QByteArray m_data, m_index;
    quint16 m_count = 0;
};

QString xml(const QString &s)
{
    QString clean;
    for (QChar c : s)
        if (c >= u' ' || c == u'\t' || c == u'\n')
            clean += c;
    return clean.toHtmlEscaped();
}

class Writer
{
public:
    Writer(const PageSetup &page, const QString &folder) : m_page(page), m_folder(folder), t(Theme::paper()) {}
    QString out, relations, numbering, numbers;
    QList<QByteArray> pictures;
    QStringList notes;

    struct Place { int indent = 0; bool rtl = false; QString borders, style, colour; int listId = 0, level = 0; double size = 0; bool tight = false; };

    void children(const Block &b, Place p)
    {
        for (const Block &c : b.children) {
            block(c, p);
            p.listId = 0; // only the first paragraph of an item has the number
        }
    }

    QString footnotes() const { return m_footnotes; }
    void setFootnotes(const Block &section) // Word has real ones
    {
        for (const Block &f : section.children)
            m_notes.insert(f.level, f);
    }
    void writeFootnotes()
    {
        for (auto it = m_notes.cbegin(); it != m_notes.cend(); ++it) {
            const QString saved = std::exchange(out, {});
            Place p;
            p.style = u"FootnoteText"_s;
            m_noteMark = true;
            children(it.value(), p);
            m_footnotes += u"<w:footnote w:id=\"%1\">"_s.arg(it.key()) + (out.isEmpty() ? u"<w:p/>"_s : out) + u"</w:footnote>"_s;
            m_noteMark = false;
            out = saved;
        }
    }
    bool inFootnotes = false;
    QString footnoteRelations;

private:
    static QString hex(const QColor &c) { return c.name().sliced(1).toUpper(); }

    // Word shapes Arabic and Latin text with different settings, so a run has one kind only.
    static QList<std::pair<QString, bool>> scripts(const QString &s, bool rtl)
    {
        enum { Latin, Arabic, Neither };
        QList<int> kind(s.size(), Neither);
        for (qsizetype i = 0; i < s.size(); ++i) {
            const ushort u = s[i].unicode();
            const qsizetype width = s[i].isHighSurrogate() && i + 1 < s.size() ? 2 : 1;
            const Direction d = Markdown::firstStrong(QStringView(s).sliced(i, width));
            if (s[i].isMark() && i)
                kind[i] = kind[i - 1];
            else if (d == Direction::Rtl || (u >= 0x660 && u <= 0x669) || (u >= 0x6f0 && u <= 0x6f9))
                kind[i] = Arabic;
            else if (d == Direction::Ltr || (u >= '0' && u <= '9'))
                kind[i] = Latin;
            if (width == 2) {
                kind[i + 1] = kind[i];
                ++i;
            }
        }
        // Punctuation goes with the text on both sides of it, or else with the paragraph.
        for (qsizetype i = 0; i < s.size();) {
            qsizetype e = i;
            while (e < s.size() && kind[e] == Neither)
                ++e;
            const int own = rtl ? Arabic : Latin, before = i ? kind[i - 1] : own, after = e < s.size() ? kind[e] : own;
            for (; i < e; ++i)
                kind[i] = before == after ? before : own;
            ++i;
        }
        QList<std::pair<QString, bool>> parts;
        for (qsizetype i = 0; i < s.size(); ++i) {
            if (parts.isEmpty() || parts.last().second != (kind[i] == Arabic))
                parts << std::pair(QString(), kind[i] == Arabic);
            parts.last().first += s[i];
        }
        return parts;
    }

    struct Font { bool code = false; QString colour; int style = 0; bool link = false; double size = 0; bool bold = false; };

    void run(const QString &s, bool rtl, const Font &f)
    {
        for (const auto &[text, right] : f.code ? QList<std::pair<QString, bool>>{ { s, false } } : scripts(s, rtl)) {
            if (text.isEmpty())
                continue;
            QString p;
            if (f.code)
                p += u"<w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\" w:cs=\"Courier New\"/>"_s;
            if (f.style & Markdown::Bold || f.bold)
                p += u"<w:b/><w:bCs/>"_s;
            if (f.style & Markdown::Italic)
                p += u"<w:i/><w:iCs/>"_s;
            if (f.style & Markdown::Strike)
                p += u"<w:strike/>"_s;
            if (!f.colour.isEmpty())
                p += u"<w:color w:val=\"%1\"/>"_s.arg(f.colour);
            if (f.size > 0)
                p += u"<w:sz w:val=\"%1\"/><w:szCs w:val=\"%1\"/>"_s.arg(qRound(f.size * 2));
            if (f.style & Markdown::Underline)
                p += u"<w:u w:val=\"single\"/>"_s;
            if (f.style & Markdown::Marked || (f.code && f.style & Markdown::Code))
                p += u"<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>"_s.arg(hex(f.code ? t.code : t.found));
            if (f.style & (Markdown::Super | Markdown::Sub))
                p += u"<w:vertAlign w:val=\"%1\"/>"_s.arg(f.style & Markdown::Super ? u"superscript"_s : u"subscript"_s);
            if (right)
                p += u"<w:rtl/>"_s;
            out += u"<w:r>"_s + (p.isEmpty() ? QString() : u"<w:rPr>"_s + p + u"</w:rPr>"_s);
            const QStringList lines = text.split(QChar::LineSeparator);
            for (qsizetype i = 0; i < lines.size(); ++i) {
                if (i)
                    out += u"<w:br/>"_s;
                const QStringList tabs = lines[i].split(u'\t');
                for (qsizetype k = 0; k < tabs.size(); ++k)
                    out += (k ? u"<w:tab/>"_s : QString()) + (tabs[k].isEmpty() ? QString() : u"<w:t xml:space=\"preserve\">"_s + xml(tabs[k]) + u"</w:t>"_s);
            }
            out += u"</w:r>"_s;
        }
    }

    QString relation(const QString &type, const QString &target, bool outside)
    {
        const QString id = u"rId%1"_s.arg(100 + m_relations++);
        (inFootnotes ? footnoteRelations : relations) += u"<Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/%2\" Target=\"%3\"%4/>"_s
            .arg(id, type, xml(target).replace(u'"', u"&quot;"_s), outside ? u" TargetMode=\"External\""_s : QString());
        return id;
    }

    void picture(const QImage &image, const QString &alt, const Markdown::Target &target)
    {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        pictures << png;
        const int n = int(pictures.size());
        const QString id = relation(u"image"_s, u"media/image%1.png"_s.arg(n), false);
        const QSizeF size = PageLayout::imageSize(image, target, QSizeF(m_page.textWidth(), m_page.textHeight() * 0.9));
        const QString w = QString::number(qRound64(size.width() * 12700)), h = QString::number(qRound64(size.height() * 12700));
        out += u"<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%1\" cy=\"%2\"/><wp:docPr id=\"%3\" name=\"Picture %3\" descr=\"%4\"/>"
               "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
               "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"%3\" name=\"Picture %3\"/><pic:cNvPicPr/></pic:nvPicPr>"
               "<pic:blipFill><a:blip r:embed=\"%5\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
               "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%1\" cy=\"%2\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
               "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>"_s.arg(w, h, QString::number(n), xml(alt), id);
    }

    void inlines(const Block &b, const Font &base)
    {
        int at = 0, link = -1;
        for (const Markdown::Run &r : b.runs) {
            const QString s = b.text.sliced(at, r.length);
            at += r.length;
            const bool note = r.link >= 0 && b.targets[r.link].url.startsWith(u"#fn-") && r.style & Markdown::Super;
            if (r.link != link) {
                if (link >= 0)
                    out += u"</w:hyperlink>"_s;
                link = note ? -1 : r.link;
                if (link >= 0) {
                    const QString &url = b.targets[link].url;
                    if (url.startsWith(u'#'))
                        out += u"<w:hyperlink w:anchor=\"%1\">"_s.arg(bookmark(QUrl::fromPercentEncoding(url.sliced(1).toUtf8())));
                    else
                        out += u"<w:hyperlink r:id=\"%1\">"_s.arg(relation(u"hyperlink"_s, QString::fromLatin1(QUrl(url).toEncoded()), true));
                }
            }
            if (note) {
                out += u"<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/></w:rPr><w:footnoteReference w:id=\"%1\"/></w:r>"_s.arg(s);
                continue;
            }
            Font f = base;
            f.style = r.style;
            f.code = r.style & Markdown::Code;
            if (link >= 0)
                f.colour = hex(t.accent);
            if (r.style & Markdown::Math) {
                const QString m = MathText::omml(b.targets[r.image].url);
                out += r.style & Markdown::Display && b.runs.size() == 1 && link < 0 ? u"<m:oMathPara>"_s + m + u"</m:oMathPara>"_s : m;
                continue;
            }
            if (r.image >= 0) {
                const Markdown::Target &target = b.targets[r.image];
                if (const QImage image = PageLayout::loadImage(target.url, m_folder); !image.isNull())
                    picture(image, target.alt, target);
                else
                    run(target.alt.isEmpty() ? target.url : target.alt, b.rtl, f);
                continue;
            }
            run(s, b.rtl, f);
        }
        if (link >= 0)
            out += u"</w:hyperlink>"_s;
    }

    static QString bookmark(const QString &anchor) // at most 40 letters, so long ones are told apart by a number
    {
        return u"_"_s + QString::number(qHash(anchor.toLower(), 7) & 0xffffffff, 36);
    }

    // The properties of a paragraph, in the order Word insists on.
    QString properties(const Block &b, const Place &p, const QString &style = {}, const QString &extra = {}) const
    {
        QString s;
        const QString name = style.isEmpty() ? p.style : style;
        if (!name.isEmpty())
            s += u"<w:pStyle w:val=\"%1\"/>"_s.arg(name);
        if (p.listId)
            s += u"<w:numPr><w:ilvl w:val=\"%1\"/><w:numId w:val=\"%2\"/></w:numPr>"_s.arg(p.level).arg(p.listId);
        s += p.borders + extra;
        if (b.rtl)
            s += u"<w:bidi/>"_s;
        if (p.tight)
            s += u"<w:spacing w:before=\"0\" w:after=\"40\"/>"_s;
        if (p.indent && !p.listId)
            s += u"<w:ind w:left=\"%1\"/>"_s.arg(p.indent);
        else if (p.listId)
            s += u"<w:ind w:left=\"%1\" w:hanging=\"400\"/>"_s.arg(p.indent);
        if (b.align) // in right-to-left paragraphs Word swaps left and right
            s += u"<w:jc w:val=\"%1\"/>"_s.arg(b.align == 2 ? u"center"_s : (b.align == 1) != b.rtl ? u"left"_s : u"right"_s);
        return s.isEmpty() ? s : u"<w:pPr>"_s + s + u"</w:pPr>"_s;
    }

    void noteMark()
    {
        if (std::exchange(m_noteMark, false))
            out += u"<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/></w:rPr><w:footnoteRef/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>"_s;
    }

    void block(const Block &b, const Place &p)
    {
        Font base;
        base.colour = p.colour;
        switch (b.type) {
        case Block::Paragraph:
            out += u"<w:p>"_s + properties(b, p);
            noteMark();
            inlines(b, base);
            out += u"</w:p>"_s;
            break;
        case Block::Heading: {
            const int id = ++m_bookmarks;
            out += u"<w:p>"_s + properties(b, p, u"Heading%1"_s.arg(b.level))
                + u"<w:bookmarkStart w:id=\"%1\" w:name=\"%2\"/>"_s.arg(id).arg(bookmark(b.info));
            inlines(b, base);
            out += u"<w:bookmarkEnd w:id=\"%1\"/></w:p>"_s.arg(id);
            break;
        }
        case Block::CodeBlock: {
            const QColor colours[] = { t.keyword, t.string, t.comment, t.name, t.number };
            const int language = Code::languageId(b.info);
            int state = 0;
            const QStringList lines = (b.text.endsWith(u'\n') ? b.text.chopped(1) : b.text).split(u'\n');
            Place code = p;
            code.listId = 0;
            code.borders.clear();
            code.tight = false;
            Block line;
            for (qsizetype i = 0; i < lines.size(); ++i) {
                out += u"<w:p>"_s + properties(line, code, i + 1 == lines.size() ? u"CodeEnd"_s : u"Code"_s);
                int at = 0;
                const QList<Code::Span> tokens = language ? Code::lexLine(lines[i], language, state) : QList<Code::Span>();
                const QList<Code::Stretch> arabic = Code::arabicStretches(lines[i], tokens);
                const auto part = [&](int from, int length, const QColor &c) {
                    Font f;
                    f.code = true;
                    f.colour = c.isValid() ? hex(c) : QString();
                    const int to = from + length;
                    for (const Code::Stretch &s : arabic) {
                        if (s.end < from || s.end >= to)
                            continue;
                        run(lines[i].sliced(from, s.end - from), false, f);
                        out += u"<w:bdo w:val=\"ltr\">"_s;
                        run(lines[i].sliced(s.end, 1), false, f);
                        out += u"</w:bdo>"_s;
                        from = s.end + 1;
                    }
                    run(lines[i].sliced(from, to - from), false, f);
                };
                for (const Code::Span &s : tokens) {
                    part(at, s.start - at, {});
                    part(s.start, s.length, colours[int(s.token)]);
                    at = s.start + s.length;
                }
                part(at, int(lines[i].size()) - at, {});
                out += u"</w:p>"_s;
            }
            break;
        }
        case Block::Quote:
        case Block::Note: {
            static const QHash<QString, std::pair<int, QString>> kinds{ { u"note"_s, { 0, u"ملاحظة"_s } }, { u"tip"_s, { 1, u"نصيحة"_s } }, { u"important"_s, { 2, u"مهم"_s } },
                { u"warning"_s, { 3, u"تحذير"_s } }, { u"caution"_s, { 4, u"تنبيه"_s } } };
            const QColor colours[] = { t.accent, t.string, t.keyword, t.number, t.error };
            const auto kind = kinds.value(b.info.toLower());
            const bool note = b.type == Block::Note;
            Place inner = p;
            inner.listId = 0;
            inner.tight = false;
            inner.indent += 300;
            inner.borders = u"<w:pBdr><w:%1 w:val=\"single\" w:sz=\"18\" w:space=\"10\" w:color=\"%2\"/></w:pBdr>"_s
                .arg(b.rtl ? u"right"_s : u"left"_s, hex(note ? colours[kind.first] : t.border));
            if (note) {
                Block title;
                title.rtl = b.rtl;
                out += u"<w:p>"_s + properties(title, inner);
                Font f;
                f.bold = true;
                f.colour = hex(colours[kind.first]);
                run(b.rtl ? kind.second : b.info.left(1).toUpper() + b.info.mid(1).toLower(), b.rtl, f);
                out += u"</w:p>"_s;
            } else {
                inner.colour = hex(t.muted);
            }
            children(b, inner);
            break;
        }
        case Block::List: {
            Place item = p;
            item.level = p.level;
            if (m_depth)
                item.level = qMin(8, m_depth);
            const int id = list(b, item.level);
            item.indent = p.indent + 400;
            item.tight = !b.loose;
            item.borders = p.borders;
            ++m_depth;
            for (const Block &c : b.children) {
                Place here = item;
                here.listId = c.task ? 0 : id;
                if (c.children.isEmpty()) {
                    out += u"<w:p>"_s + properties(c, here) + u"</w:p>"_s;
                    continue;
                }
                if (c.task) {
                    Block copy = c;
                    Block &firstChild = copy.children.first();
                    const QString box = c.checked ? u"☑ "_s : u"☐ "_s;
                    firstChild.text.prepend(box);
                    firstChild.runs.prepend({ int(box.size()), 0, -1, -1 });
                    children(copy, here);
                } else {
                    children(c, here);
                }
            }
            --m_depth;
            break;
        }
        case Block::Table: {
            out += u"<w:tbl><w:tblPr>%1<w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders><w:top w:val=\"single\" w:sz=\"4\" w:color=\"%2\"/>"
                   "<w:bottom w:val=\"single\" w:sz=\"4\" w:color=\"%2\"/><w:insideH w:val=\"single\" w:sz=\"4\" w:color=\"%2\"/></w:tblBorders>"
                   "<w:tblCellMar><w:top w:w=\"60\" w:type=\"dxa\"/><w:left w:w=\"120\" w:type=\"dxa\"/><w:bottom w:w=\"60\" w:type=\"dxa\"/><w:right w:w=\"120\" w:type=\"dxa\"/></w:tblCellMar>"
                   "</w:tblPr><w:tblGrid>"_s.arg(b.rtl ? u"<w:bidiVisual/>"_s : u"<w:bidiVisual w:val=\"0\"/>"_s, hex(t.border));
            qsizetype columns = 0;
            for (const Block &row : b.children)
                columns = qMax(columns, row.children.size());
            for (qsizetype i = 0; i < columns; ++i)
                out += u"<w:gridCol w:w=\"%1\"/>"_s.arg(qRound(m_page.textWidth() * 20 / double(columns)));
            out += u"</w:tblGrid>"_s;
            for (const Block &row : b.children) {
                out += u"<w:tr><w:trPr><w:cantSplit/>%1</w:trPr>"_s.arg(row.level ? u"<w:tblHeader/>"_s : QString());
                for (const Block &cell : row.children) {
                    out += u"<w:tc><w:tcPr><w:tcW w:w=\"0\" w:type=\"auto\"/>%1</w:tcPr><w:p>"_s
                        .arg(row.level ? u"<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>"_s.arg(hex(t.panel)) : QString());
                    Block c = cell;
                    if (!c.align && c.rtl != b.rtl)
                        c.align = b.rtl ? 3 : 1;
                    out += properties(c, {}, u"Cell"_s);
                    Font f;
                    f.bold = row.level;
                    inlines(c, f);
                    out += u"</w:p></w:tc>"_s;
                }
                for (qsizetype i = row.children.size(); i < columns; ++i)
                    out += u"<w:tc><w:p/></w:tc>"_s;
                out += u"</w:tr>"_s;
            }
            out += u"</w:tbl><w:p><w:pPr><w:spacing w:before=\"0\" w:after=\"0\" w:line=\"160\" w:lineRule=\"exact\"/></w:pPr></w:p>"_s;
            break;
        }
        case Block::Rule:
            out += u"<w:p><w:pPr><w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"%1\"/></w:pBdr></w:pPr></w:p>"_s.arg(hex(t.border));
            break;
        case Block::Footnotes:
            break;
        default:
            children(b, p);
        }
    }

    // Every list gets a numbering of its own, so each starts where it says.
    int list(const Block &b, int level)
    {
        const int id = ++m_lists;
        numbering += u"<w:abstractNum w:abstractNumId=\"%1\"><w:multiLevelType w:val=\"hybridMultilevel\"/>"_s.arg(id);
        static constexpr char16_t bullets[] = { u'•', u'◦', u'▪' };
        numbering += u"<w:lvl w:ilvl=\"%1\"><w:start w:val=\"%2\"/><w:numFmt w:val=\"%3\"/><w:lvlText w:val=\"%4\"/><w:lvlJc w:val=\"left\"/></w:lvl></w:abstractNum>"_s
            .arg(level).arg(b.start).arg(!b.ordered ? u"bullet"_s : b.digits ? u"hindiNumbers"_s : u"decimal"_s,
                 b.ordered ? u'%' + QString::number(level + 1) + b.delimiter : QString(QChar(bullets[level % 3])));
        numbers += u"<w:num w:numId=\"%1\"><w:abstractNumId w:val=\"%1\"/></w:num>"_s.arg(id);
        return id;
    }

    const PageSetup &m_page;
    QString m_folder, m_footnotes;
    const Theme &t;
    QMap<int, Block> m_notes;
    int m_relations = 0, m_bookmarks = 0, m_lists = 0, m_depth = 0;
    bool m_noteMark = false;
};

}

QByteArray Export::docx(const Block &document, const PageSetup &page, const QString &title, const QString &folder)
{
    const Theme &t = Theme::paper();
    const auto hex = [](const QColor &c) { return c.name().sliced(1).toUpper(); };
    Writer w(page, folder);
    for (const Block &b : document.children)
        if (b.type == Block::Footnotes)
            w.setFootnotes(b);
    w.children(document, {});
    w.inFootnotes = true;
    w.writeFootnotes();

    const QString head = u"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"_s;
    const QString space = u" xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
                          " xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\""
                          " xmlns:m=\"http://schemas.openxmlformats.org/officeDocument/2006/math\""_s;
    const auto twips = [](double points) { return QString::number(qRound(points * 20)); };
    const QString margin = twips(page.margin * 72 / 25.4);

    // Page number in the footer.
    const QString footer = head + u"<w:ftr"_s + space + u"><w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:rPr><w:color w:val=\"%1\"/><w:sz w:val=\"18\"/></w:rPr>"
        "<w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> PAGE </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p></w:ftr>"_s.arg(hex(t.muted));
    const QString body = head + u"<w:document"_s + space + u"><w:body>"_s + w.out
        + u"<w:sectPr>%1<w:pgSz w:w=\"%2\" w:h=\"%3\"/><w:pgMar w:top=\"%4\" w:right=\"%4\" w:bottom=\"%4\" w:left=\"%4\" w:header=\"400\" w:footer=\"400\" w:gutter=\"0\"/>%5</w:sectPr></w:body></w:document>"_s
              .arg(page.numbers ? u"<w:footerReference w:type=\"default\" r:id=\"rId4\"/>"_s : QString(), twips(page.size().width()), twips(page.size().height()), margin,
                   document.rtl ? u"<w:bidi/>"_s : QString());

    const QString font = page.font.isEmpty() ? u"Arial"_s : page.font; // everyone who has Word has it
    const QString size = QString::number(page.fontSize * 2);
    QString styles = head + u"<w:styles"_s + space + u"><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\" w:cs=\"%1\" w:eastAsia=\"%1\"/><w:color w:val=\"%2\"/>"
        "<w:sz w:val=\"%3\"/><w:szCs w:val=\"%3\"/><w:lang w:val=\"en-US\" w:bidi=\"ar-SA\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after=\"160\" w:line=\"300\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"_s.arg(xml(font), hex(t.text), size);
    static constexpr double sizes[] = { 1.9, 1.5, 1.25, 1.1, 1.0, 0.92 };
    for (int i = 0; i < 6; ++i)
        styles += u"<w:style w:type=\"paragraph\" w:styleId=\"Heading%1\"><w:name w:val=\"heading %1\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
                  "<w:pPr><w:keepNext/><w:keepLines/><w:spacing w:before=\"%2\" w:after=\"100\" w:line=\"264\" w:lineRule=\"auto\"/><w:outlineLvl w:val=\"%3\"/></w:pPr>"
                  "<w:rPr><w:b/><w:bCs/>%4<w:sz w:val=\"%5\"/><w:szCs w:val=\"%5\"/></w:rPr></w:style>"_s
                      .arg(i + 1).arg(360 - i * 30).arg(i).arg(i == 5 ? u"<w:color w:val=\"%1\"/>"_s.arg(hex(t.muted)) : QString()).arg(qRound(page.fontSize * sizes[i] * 2));
    const QString codeSize = QString::number(qRound(page.fontSize * 0.85 * 2));
    const auto code = [&](const QString &id, int after) {
        styles += u"<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"%1\"><w:name w:val=\"%1\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%2\"/>"
                  "<w:spacing w:before=\"0\" w:after=\"%3\" w:line=\"276\" w:lineRule=\"auto\"/><w:jc w:val=\"left\"/></w:pPr>"
                  "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\" w:cs=\"Courier New\"/><w:noProof/><w:color w:val=\"%4\"/><w:sz w:val=\"%5\"/><w:szCs w:val=\"%5\"/></w:rPr></w:style>"_s
                      .arg(id, hex(t.code), QString::number(after), hex(t.codeText), codeSize);
    };
    code(u"Code"_s, 0);
    code(u"CodeEnd"_s, 200);
    styles += u"<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Cell\"><w:name w:val=\"Cell\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr></w:style>"
              "<w:style w:type=\"paragraph\" w:styleId=\"FootnoteText\"><w:name w:val=\"footnote text\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"40\"/></w:pPr><w:rPr><w:sz w:val=\"%1\"/><w:szCs w:val=\"%1\"/></w:rPr></w:style>"
              "<w:style w:type=\"character\" w:styleId=\"FootnoteReference\"><w:name w:val=\"footnote reference\"/><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr></w:style></w:styles>"_s
                  .arg(qRound(page.fontSize * 0.85 * 2));

    const QString office = u"http://schemas.openxmlformats.org/officeDocument/2006/relationships/"_s;
    const QString package = u"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"_s;
    const auto rel = [&](const QString &id, const QString &type, const QString &target) {
        return u"<Relationship Id=\"%1\" Type=\"%2\" Target=\"%3\"/>"_s.arg(id, office + type, target);
    };
    const QString word = u"application/vnd.openxmlformats-officedocument.wordprocessingml."_s;
    const auto part = [&](const QString &name, const QString &type) { return u"<Override PartName=\"/word/%1.xml\" ContentType=\"%2+xml\"/>"_s.arg(name, word + type); };
    Zip zip;
    const auto add = [&zip](const char *name, const QString &text) { zip.add(name, text.toUtf8()); };
    add("[Content_Types].xml", head + u"<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"png\" ContentType=\"image/png\"/>"_s
        + part(u"document"_s, u"document.main"_s) + part(u"styles"_s, u"styles"_s) + part(u"numbering"_s, u"numbering"_s) + part(u"footnotes"_s, u"footnotes"_s) + part(u"footer1"_s, u"footer"_s)
        + part(u"settings"_s, u"settings"_s)
        + u"<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/></Types>"_s);
    add("_rels/.rels", head + package + rel(u"rId1"_s, u"officeDocument"_s, u"word/document.xml"_s)
        + u"<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/></Relationships>"_s);
    add("docProps/core.xml", head + u"<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>"_s
        + xml(title) + u"</dc:title></cp:coreProperties>"_s);
    add("word/document.xml", body);
    add("word/styles.xml", styles);
    add("word/settings.xml", head + u"<w:settings"_s + space + u"><w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat></w:settings>"_s);
    add("word/numbering.xml", head + u"<w:numbering"_s + space + u'>' + w.numbering + w.numbers + u"</w:numbering>"_s);
    add("word/footnotes.xml", head + u"<w:footnotes"_s + space + u"><w:footnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:footnote>"
        "<w:footnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:footnote>"_s + w.footnotes() + u"</w:footnotes>"_s);
    add("word/footer1.xml", footer);
    add("word/_rels/document.xml.rels", head + package + rel(u"rId1"_s, u"styles"_s, u"styles.xml"_s) + rel(u"rId2"_s, u"numbering"_s, u"numbering.xml"_s)
        + rel(u"rId3"_s, u"footnotes"_s, u"footnotes.xml"_s) + rel(u"rId4"_s, u"footer"_s, u"footer1.xml"_s) + rel(u"rId5"_s, u"settings"_s, u"settings.xml"_s) + w.relations + u"</Relationships>"_s);
    if (!w.footnoteRelations.isEmpty())
        add("word/_rels/footnotes.xml.rels", head + package + w.footnoteRelations + u"</Relationships>"_s);
    for (qsizetype i = 0; i < w.pictures.size(); ++i)
        zip.add("word/media/image" + QByteArray::number(i + 1) + ".png", w.pictures[i]);
    return zip.finish();
}
