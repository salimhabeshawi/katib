#include "export.h"
#include "pagelayout.h"
#include "theme.h"
#include <QBuffer>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QUrl>

using namespace Qt::StringLiterals;

static QByteArray pdfText(const QString &s)
{
    QByteArray hex = "<FEFF";
    for (QChar c : s)
        hex += QByteArray::number(c.unicode(), 16).rightJustified(4, '0');
    return hex + '>';
}

// Qt writes the pages but not a table of contents. This adds one, together with the
// places that links inside the document lead to, as an update after the end of the file.
static QByteArray withContents(const QByteArray &pdf, const PageLayout &layout, const QList<PageLayout::Page> &pages, const PageSetup &setup)
{
    struct Entry { int level; QString text; QByteArray name, place; };
    static const QRegularExpression root(u"/Root (\\d+) 0 R"_s), size(u"/Size (\\d+)"_s);
    const qsizetype at = pdf.lastIndexOf("trailer");
    const QString trailer = QString::fromLatin1(pdf.sliced(qMax(0, at)));
    const int catalog = root.match(trailer).captured(1).toInt(), objects = size.match(trailer).captured(1).toInt();
    const qsizetype xref = pdf.sliced(pdf.lastIndexOf("startxref") + 9).simplified().split(' ').value(0).toLongLong();
    const auto object = [&](int n) {
        const qsizetype from = pdf.indexOf("\n" + QByteArray::number(n) + " 0 obj");
        const qsizetype start = from < 0 ? -1 : pdf.indexOf("<<", from);
        return start < 0 ? QByteArray() : pdf.sliced(start, pdf.indexOf("endobj", start) - start).trimmed();
    };
    const QByteArray oldCatalog = object(catalog);
    static const QRegularExpression pagesRef(u"/Pages (\\d+) 0 R"_s), reference(u"(\\d+) 0 R"_s);
    const QByteArray tree = object(pagesRef.match(QString::fromLatin1(oldCatalog)).captured(1).toInt());
    const qsizetype kids = tree.indexOf("/Kids");
    QList<QByteArray> pageObjects;
    if (kids >= 0)
        for (auto it = reference.globalMatch(QString::fromLatin1(tree.sliced(kids, tree.indexOf(']') - kids))); it.hasNext();)
            pageObjects << it.next().captured().toLatin1();
    if (at < 0 || !catalog || !objects || pageObjects.size() != pages.size())
        return pdf; // not the file we know how to extend

    const double margin = setup.margin * 72 / 25.4;
    QList<Entry> entries;
    int page = 0;
    for (const auto &h : layout.headings()) {
        while (page + 1 < pages.size() && pages[page + 1].top <= h.y + 1)
            ++page;
        const double y = setup.size().height() - margin - (h.y - pages[page].top + pages[page].headBottom - pages[page].headTop) / PageLayout::UnitsPerPoint;
        entries << Entry{ h.level, h.text, pdfText(h.anchor), '[' + pageObjects[page] + " /XYZ null " + QByteArray::number(qMin(setup.size().height(), y + 6), 'f', 2) + " null]" };
    }

    QByteArray out = pdf;
    if (!out.endsWith('\n'))
        out += '\n';
    int next = objects;
    QList<std::pair<int, qsizetype>> offsets;
    const auto add = [&](int n, const QByteArray &body) {
        offsets << std::pair(n, out.size());
        out += QByteArray::number(n) + " 0 obj\n" + body + "\nendobj\n";
    };
    const auto ref = [](int n) { return QByteArray::number(n) + " 0 R"; };

    QByteArray extra = "/Lang (" + QByteArray(layout.document().rtl ? "ar" : "en") + ")\n/ViewerPreferences << /DisplayDocTitle true"
        + (layout.document().rtl ? " /Direction /R2L" : "") + " >>\n";

    QMap<QByteArray, QByteArray> names; // must be sorted
    for (const Entry &e : entries)
        if (!names.contains(e.name)) // Qt writes the links with the same UTF-16 names
            names.insert(e.name, e.place);
    QByteArray catalogBody = oldCatalog;
    if (!names.isEmpty()) {
        QByteArray list;
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            list += it.key() + ' ' + it.value() + '\n';
        const int n = next++;
        add(n, "<< /Dests << /Limits [" + names.firstKey() + ' ' + names.lastKey() + "] /Names [\n" + list + "] >> >>");
        static const QRegularExpression old(u"/Names \\d+ 0 R"_s);
        catalogBody = QString::fromLatin1(catalogBody).remove(old).toLatin1();
        extra += "/Names " + ref(n) + '\n';
    }

    entries.removeIf([](const Entry &e) { return e.level == 0 || e.text.isEmpty(); }); // footnotes
    if (!entries.isEmpty()) {
        const int outline = next;
        const int count = int(entries.size());
        next += count + 1;
        QList<int> parent(count, -1), previous(count, -1), following(count, -1), first(count, -1), last(count, -1), open;
        int rootFirst = 0, rootLast = 0;
        for (int i = 0; i < count; ++i) {
            while (!open.isEmpty() && entries[open.last()].level >= entries[i].level)
                open.removeLast();
            const int p = open.isEmpty() ? -1 : open.last();
            parent[i] = p;
            const int before = p < 0 ? (i ? rootLast : -1) : last[p];
            if (before >= 0) {
                previous[i] = before;
                following[before] = i;
            }
            if (p < 0)
                rootLast = i;
            else {
                if (first[p] < 0)
                    first[p] = i;
                last[p] = i;
            }
            open << i;
        }
        QList<int> inside(count, 0);
        for (int i = count; i-- > 0;)
            if (parent[i] >= 0)
                inside[parent[i]] += inside[i] + 1;
        const auto item = [&](int i) { return ref(outline + 1 + i); };
        for (int i = 0; i < count; ++i) {
            QByteArray body = "<< /Title " + pdfText(entries[i].text) + " /Parent " + (parent[i] < 0 ? ref(outline) : item(parent[i])) + " /Dest " + entries[i].place;
            if (previous[i] >= 0)
                body += " /Prev " + item(previous[i]);
            if (following[i] >= 0)
                body += " /Next " + item(following[i]);
            if (first[i] >= 0)
                body += " /First " + item(first[i]) + " /Last " + item(last[i]) + " /Count " + QByteArray::number(inside[i]);
            add(outline + 1 + i, body + " >>");
        }
        add(outline, "<< /Type /Outlines /First " + item(rootFirst) + " /Last " + item(rootLast) + " /Count " + QByteArray::number(count) + " >>");
        extra += "/Outlines " + ref(outline) + '\n';
    }
    catalogBody.insert(catalogBody.lastIndexOf(">>"), extra);
    add(catalog, catalogBody);

    std::sort(offsets.begin(), offsets.end());
    const qsizetype table = out.size();
    out += "xref\n";
    for (const auto &[n, offset] : offsets)
        out += QByteArray::number(n) + " 1\n" + QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    QString t = trailer.first(trailer.indexOf(u"startxref"));
    t.replace(size, u"/Size %1\n/Prev %2"_s.arg(next).arg(xref));
    out += t.toLatin1() + "startxref\n" + QByteArray::number(table) + "\n%%EOF\n";
    return out;
}

QByteArray Export::pdf(const Markdown::Block &document, const PageSetup &setup, const QString &title, const QString &folder)
{
    PageLayout::loadFonts();
    PageLayout layout;
    PageLayout::Look look;
    look.width = setup.textWidth();
    look.pageHeight = setup.textHeight();
    look.fontSize = setup.fontSize;
    look.family = setup.font;
    look.theme = &Theme::paper();
    look.folder = folder;
    layout.setDocument(document, look);
    layout.layOut();
    const double unit = PageLayout::UnitsPerPoint, margin = setup.margin * 72 / 25.4 * unit;
    const QList<PageLayout::Page> pages = layout.pages(setup.textHeight() * unit);

    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    QPdfWriter writer(&buffer);
    writer.setTitle(title);
    writer.setCreator(u"Katib"_s);
    writer.setResolution(int(72 * unit)); // the same units as the layout, so nothing is rescaled
    writer.setPageLayout(QPageLayout(QPageSize(setup.size(), QPageSize::Point, QStringLiteral("A4"), QPageSize::ExactMatch), QPageLayout::Portrait, {}, QPageLayout::Point));
    QPainter p;
    if (!p.begin(&writer))
        return {};
    const bool arabicDigits = document.rtl && Markdown::plainText(document).contains(QRegularExpression(u"[٠-٩]"_s));
    const bool persianDigits = document.rtl && !arabicDigits && Markdown::plainText(document).contains(QRegularExpression(u"[۰-۹]"_s));
    for (int i = 0; i < pages.size(); ++i) {
        if (i)
            writer.newPage();
        const PageLayout::Page &page = pages[i];
        const double head = page.headBottom - page.headTop;
        if (head > 0) {
            p.save();
            p.translate(margin, margin - page.headTop);
            layout.paint(p, page.headTop, page.headBottom);
            p.restore();
        }
        p.save();
        p.translate(margin, margin + head - page.top);
        layout.paint(p, page.top, page.bottom);
        p.restore();
        if (setup.numbers && pages.size() > 1) {
            QFont f(setup.font.isEmpty() ? PageLayout::defaultFamily() : setup.font);
            f.setPixelSize(int(setup.fontSize * 0.75 * unit));
            f.setHintingPreference(QFont::PreferNoHinting);
            p.setFont(f);
            p.setPen(Theme::paper().muted);
            p.drawText(QRectF(0, setup.size().height() * unit - margin, setup.size().width() * unit, margin), Qt::AlignCenter,
                       Markdown::number(i + 1, arabicDigits ? 1 : persianDigits ? 2 : 0));
        }
    }
    p.end();
    return withContents(buffer.data(), layout, pages, setup);
}
