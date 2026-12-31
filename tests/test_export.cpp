#include "data.h"
#include "mathtext.h"
#include "codelexer.h"
#include "export.h"
#include "pagelayout.h"
#include "theme.h"
#include <QPainter>
#include <QPageSize>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using Markdown::Block;
using Markdown::parse;

// The tree as short text: p(...) for a paragraph and so on, with < for right to left.
static QString show(const Block &b)
{
    static const char *names[] = { "doc", "p", "h", "code", "quote", "note", "list", "item", "table", "row", "cell", "rule", "notes", "fn" };
    QString s;
    int at = 0;
    for (const Markdown::Run &r : b.runs) {
        QString t = b.text.sliced(at, r.length);
        at += r.length;
        QString marks;
        for (int i = 0; i < 8; ++i)
            if (r.style & (1 << i))
                marks += u"bisc=u^,"[i];
        if (r.image >= 0)
            t = u"!"_s + b.targets[r.image].alt + u'(' + b.targets[r.image].url + u')';
        if (r.link >= 0)
            t = u'[' + t + u"]("_s + b.targets[r.link].url + u')';
        s += marks.isEmpty() ? t : marks + u'{' + t + u'}';
    }
    s.replace(QChar::LineSeparator, u'|');
    for (const Block &c : b.children)
        s += (s.isEmpty() ? u""_s : u" "_s) + show(c);
    if (b.type == Block::Document)
        return s;
    QString name = QLatin1StringView(names[b.type]);
    if (b.type == Block::Heading)
        name += QString::number(b.level);
    if (b.type == Block::List && b.ordered)
        name += Markdown::marker(b, 0);
    if (b.task)
        name += b.checked ? u"+"_s : u"-"_s;
    return name + (b.rtl ? u"<("_s : u"("_s) + s + u')';
}

class TestExport : public QObject
{
    Q_OBJECT
    static PageLayout::Look look()
    {
        PageLayout::Look l;
        l.theme = &Theme::paper();
        l.folder = testFolder() + QStringLiteral("/data");
        return l;
    }
    static void lay(PageLayout &layout, const QString &text)
    {
        PageLayout::loadFonts();
        layout.setDocument(parse(text), look());
        layout.layOut();
    }
private slots:
    void centredTag()
    {
        const auto d = parse(u"<div align=\"center\">\n\nنص\n\n# a\n\n</div>\n\nb\n\n<div dir=rtl>\n<center>\n\nc\n\n</center>\n\nd\n\n</div>"_s);
        QList<int> align;
        QList<bool> rtl;
        for (const Block &b : d.children)
            align << b.align, rtl << b.rtl;
        QCOMPARE(align, (QList<int>{ 2, 2, 0, 2, 0 }));
        QCOMPARE(rtl, (QList<bool>{ true, false, false, true, true }));
    }
    void arabicInCode()
    {
        const auto cut = [](const QString &line, const QString &language) {
            int state = 0;
            const int id = Code::languageId(language);
            QStringList all;
            for (const auto &s : Code::arabicStretches(line, id ? Code::lexLine(line, id, state) : QList<Code::Span>()))
                all << line.sliced(s.start, s.end - s.start);
            return all;
        };
        QCOMPARE(cut(u"print(greet(\"سالم\", 3))"_s, u"python"_s), QStringList{ u"سالم"_s });
        QCOMPARE(cut(u"[\"نص أول 1!\", 3, 'ثان']"_s, u"python"_s), (QStringList{ u"نص أول 1!"_s, u"ثان"_s }));
        QCOMPARE(cut(u"f(\"سالم\", 3)"_s, QString()), QStringList{ u"سالم"_s });
        QCOMPARE(cut(u"نص (مثال)، 3"_s, QString()), QStringList());
        QCOMPARE(cut(u"x = 1  # تعليق، ثم (كلام) 3"_s, u"python"_s), QStringList());
        const QString h = QString::fromUtf8(Export::html(parse(u"```python\nf(\"سالم\", 3)\n```"_s), {}, {}, {}));
        QVERIFY(h.contains(u"&quot;<bdi>سالم</bdi>&quot;</span>, <span"));
    }
    void parses_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("tree");
        const auto row = [](const char *name, const QString &a, const QString &b) { QTest::newRow(name) << a << b; };
        row("styles", u"a **b** *c* ~~d~~ `e` ==f=="_s, u"p(a b{b} i{c} s{d} c{e} ={f})"_s);
        row("joined to a letter", u"و**كتاب** و~~قلم~~ و==ورق=="_s, u"p<(وb{كتاب} وs{قلم} و={ورق})"_s);
        row("direction by paragraph", u"مرحبا\n\nhello\n\n123"_s, u"p<(مرحبا) p(hello) p(123)"_s);
        row("code does not decide", u"`npm` أداة"_s, u"p<(c{npm} أداة)"_s);
        row("only code", u"س\n\n`npm`"_s, u"p<(س) p(c{npm})"_s);
        row("arabic numbers", u"٣. أ\n٤. ب"_s, u"list٣.<(item<(p<(أ)) item<(p<(ب)))"_s);
        row("persian numbers", u"۵) پ"_s, u"list۵)<(item<(p<(پ)))"_s);
        row("tasks", u"- [x] a\n- [ ] b"_s, u"list(item+(p(a)) item-(p(b)))"_s);
        row("table", u"| أ | b |\n|---|---|\n| 1 | 2 |"_s, u"table<(row<(cell<(أ) cell(b)) row(cell(1) cell(2)))"_s);
        row("address", u"زر https://a.com/b، ثم https://c.com/d."_s, u"p<(زر [https://a.com/b](https://a.com/b)، ثم [https://c.com/d](https://c.com/d).)"_s);
        row("image in a link", u"[![x](a.png)](b)"_s, u"p([!x(a.png)](b))"_s);
        row("html", u"a<br>b <kbd>c</kbd> <script>x</script>"_s, u"p(a|b c{c} x)"_s);
        row("html block", u"<div align=\"center\"><b>a</b>\nb</div>\n\n<!-- c -->"_s, u"p(b{a} b)"_s);
        row("scripts are left out", u"<script>\nalert(1)\n</script>\n\na"_s, u"p(a)"_s);
        row("mostly Arabic", u"Markdown لغة بسيطة\n\n# HTML داخل الملف\n\nThe word كتاب here\n\nاستخدم Visual Studio Code\n\nTea قهوة"_s,
            u"p<(Markdown لغة بسيطة) h1<(HTML داخل الملف) p(The word كتاب here) p<(استخدم Visual Studio Code) p(Tea قهوة)"_s);
        row("mostly English", u"مرحبا this is all in English"_s, u"p(مرحبا this is all in English)"_s);
        row("direction from html", u"<div dir=\"rtl\">\n\nhello\n\n</div>\n\nhello"_s, u"p<(hello) p(hello)"_s);
        row("front matter", u"---\ntitle: x\n---\n\na"_s, u"p(a)"_s);
        row("not front matter", u"---\n\na"_s, u"rule() p(a)"_s);
        row("note", u"> [!TIP]\n> a"_s, u"note(p(a))"_s);
        row("footnote", u"a[^x]\n\n[^x]: b"_s, u"p(a^{[1](#fn-1)}) notes(fn(p(b)))"_s);
        row("entity", u"&amp;&copy;&#1587;"_s, u"p<(&©س)"_s);
        row("empty", u""_s, u""_s);
    }
    void parses()
    {
        QFETCH(QString, source);
        QFETCH(QString, tree);
        QCOMPARE(show(parse(source)), tree);
    }
    void sourceLines()
    {
        const Block d = parse(u"---\na: b\n---\n# x\n\ny\n\n- z\n- w\n"_s);
        QCOMPARE(d.children[0].line, 3);
        QCOMPARE(d.children[1].line, 5);
        QCOMPARE(d.children[2].children[1].line, 8);
    }
    void anchors()
    {
        const Block d = parse(u"# القوائم والمهام!\n\n# a b\n\n# A B"_s);
        QCOMPARE(d.children[0].info, u"القوائم-والمهام"_s);
        QCOMPARE(d.children[1].info, u"a-b"_s);
        QCOMPARE(d.children[2].info, u"a-b-1"_s);
    }
    void editingKeepsTheRest()
    {
        // Setting a document again after an edit gives the same result as setting it afresh.
        QStringList blocks;
        for (int i = 0; i < 30; ++i)
            blocks << (i % 3 ? u"فقرة %1 فيها نص"_s : u"- a %1\n- b"_s).arg(i);
        PageLayout again;
        lay(again, blocks.join(u"\n\n"_s));
        const auto same = [&](const QString &text) {
            PageLayout fresh;
            lay(fresh, text);
            lay(again, text);
            if (again.height() != fresh.height() || again.text({ 0, 0, 0 }, again.endSpot()) != fresh.text({ 0, 0, 0 }, fresh.endSpot()))
                return false;
            for (int line = 0; line < 100; ++line)
                if (again.yOfLine(line) != fresh.yOfLine(line))
                    return false;
            return true;
        };
        blocks[7] += u" وزيادة"_s;
        QVERIFY(same(blocks.join(u"\n\n"_s)));
        blocks.insert(3, u"# new"_s);
        QVERIFY(same(blocks.join(u"\n\n"_s)));
        blocks.removeAt(12);
        QVERIFY(same(blocks.join(u"\n\n"_s)));
        QVERIFY(same(blocks.join(u"\n\n\n"_s)));
        QVERIFY(same(QString()));
        QVERIFY(same(blocks.join(u"\n\n"_s)));
    }
    void pagesHoldEverythingOnce()
    {
        QString text;
        for (int i = 0; i < 60; ++i)
            text += u"## عنوان %1\n\n"_s.arg(i) + u"كلمة "_s.repeated(20 + i * 7) + u"\n\n- a\n- b\n\n"_s;
        PageLayout l;
        lay(l, text);
        const double page = 700 * PageLayout::UnitsPerPoint;
        const auto pages = l.pages(page);
        QVERIFY(pages.size() > 5);
        for (int i = 0; i < pages.size(); ++i) {
            QVERIFY(pages[i].bottom - pages[i].top <= page + 1);
            if (i)
                QVERIFY(pages[i].top >= pages[i - 1].bottom - 1);
        }
        // No heading is the last thing on a page.
        for (const auto &h : l.headings())
            for (const auto &p : pages)
                if (h.y >= p.top && h.y < p.bottom)
                    QVERIFY2(p.bottom - h.y > 45 * PageLayout::UnitsPerPoint, qPrintable(h.text));
    }
    void tableHeadersRepeat()
    {
        QString text = u"| الاسم | b |\n|---|---|\n"_s;
        for (int i = 0; i < 100; ++i)
            text += u"| %1 | x |\n"_s.arg(i);
        PageLayout l;
        lay(l, text);
        const double page = 700 * PageLayout::UnitsPerPoint;
        const auto pages = l.pages(page);
        QVERIFY(pages.size() >= 3);
        QCOMPARE(pages[0].headBottom, 0.);
        for (int i = 1; i < pages.size(); ++i) {
            QVERIFY(pages[i].headBottom > pages[i].headTop);
            QVERIFY(pages[i].bottom - pages[i].top + pages[i].headBottom - pages[i].headTop <= page + 1);
        }
    }
    void hugeThingsStillFit()
    {
        const double page = 700 * PageLayout::UnitsPerPoint;
        for (const QString &text : { u"```\n"_s + u"x\n"_s.repeated(500) + u"```"_s, u"| a |\n|---|\n| "_s + u"كلمة "_s.repeated(4000) + u"|"_s, u"س"_s.repeated(9000) }) {
            PageLayout l;
            lay(l, text);
            const auto pages = l.pages(page);
            QVERIFY(pages.size() > 2);
            double covered = 0;
            for (const auto &p : pages) {
                QVERIFY(p.bottom > p.top && p.bottom - p.top <= page + 1);
                covered += p.bottom - p.top;
            }
            QVERIFY(covered > l.height() * 0.95);
        }
    }
    void selecting()
    {
        PageLayout l;
        lay(l, u"قال `x()` ثم\n\n1. a\n2. b\n\n| c | d |\n|---|---|\n| e | f |"_s);
        QCOMPARE(l.text({ 0, 0, 0 }, l.endSpot()), u"قال x() ثم\n\n1. a\n2. b\n\nc\td\ne\tf"_s);
        const auto [a, b] = l.find(u"X()"_s, {}, false);
        QVERIFY(a.isValid());
        QCOMPARE(l.text(a, b), u"x()"_s);
        const auto [c, d] = l.wordAt({ 0, 0, 1 });
        QCOMPARE(l.text(c, d), u"قال"_s);
        // A click on a letter finds that letter.
        const auto [q, unused] = l.find(u"ال"_s, {}, false);
        QCOMPARE(l.spotAt(l.rectOf(q).center()), q);
        Q_UNUSED(unused);
    }
    void links()
    {
        PageLayout l;
        lay(l, u"[هنا](#عنوان) و[هناك](https://a.com/b)\n\n# عنوان"_s);
        QSet<QString> found;
        for (double x = 0; x < l.width(); x += 20)
            found.insert(l.linkAt({ x, 80 }));
        QVERIFY(found.contains(u"https://a.com/b"_s));
        QVERIFY(l.yOfAnchor(u"عنوان"_s) > 0);
        QCOMPARE(l.yOfAnchor(u"غيره"_s), -1.);
    }
    void pagesAreA4() // whatever an older version was set to
    {
        QTemporaryDir dir;
        QFile f(dir.filePath(u"native.json"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"page\":{\"paper\":\"Letter\",\"margin\":30}}");
        f.close();
        Settings settings(dir.path());
        settings.load();
        QCOMPARE(settings.page.margin, 30);
        QCOMPARE(QPageSize::id(settings.page.size(), QPageSize::Point, QPageSize::FuzzyMatch), QPageSize::A4);
    }
    void pdf()
    {
        const Block d = parse(u"# أول\n\n[x](#ثان)\n\n## ثان\n\nنص"_s);
        const QByteArray f = Export::pdf(d, {}, u"عنوان"_s, {});
        QVERIFY(f.startsWith("%PDF"));
        QVERIFY(f.contains("/Outlines"));
        QVERIFY(f.contains("/Title <FEFF062306480644>"));
        QVERIFY(f.contains("/Direction /R2L"));
        QByteArray name = "\xfe\xff"; // the link and the place it leads to have the same name
        for (char c : QByteArray("%D8%AB%D8%A7%D9%86"))
            name += QByteArray(1, '\0') + c;
        QVERIFY(f.contains("/Dest (" + name + ")"));
        QVERIFY(f.contains("<" + name.toHex().replace("feff", "FEFF") + "> ["));
        QVERIFY(!Export::pdf(parse(QString()), {}, {}, {}).isEmpty());
    }
    void html()
    {
        const QString h = QString::fromUtf8(Export::html(parse(u"# س\n\nhi <b>x</b> [bad](javascript:alert(1)) & `a<b`\n\n٣. ص\n\n![p](sample.png)"_s), {}, u"<t>"_s, testFolder() + QStringLiteral("/data")));
        QVERIFY(h.contains(u"<html lang=\"ar\" dir=\"rtl\">"));
        QVERIFY(h.contains(u"<title>&lt;t&gt;</title>"));
        QVERIFY(h.contains(u"<h1 id=\"س\">س</h1>"));
        QVERIFY(h.contains(u"<p dir=\"ltr\">hi <strong>x</strong> <a href=\"\">bad</a> &amp; <code dir=\"ltr\">a&lt;b</code></p>"));
        QVERIFY(h.contains(u"<ol start=\"3\" style=\"list-style-type:arabic-indic\">"));
        QVERIFY(h.contains(u"src=\"data:image/png;base64,"));
        QVERIFY(!h.contains(u"javascript:"));
    }
    void docx()
    {
        const QByteArray z = Export::docx(parse(u"# س\n\nx"_s), {}, u"t"_s, {});
        QVERIFY(z.startsWith("PK\3\4"));
        QVERIFY(z.contains("word/document.xml"));
        QVERIFY(z.contains("PK\5\6"));
    }
    void oddInput_data()
    {
        QTest::addColumn<QString>("source");
        const char *odd[] = { "- ", "1.", "> ", "- - - a", "> - > 1. a", "|a|\n|-|", "```", "~~~\n", "#", "[^1]", "<div>", "<b>a", "</div>", "<img>", "![](x)",
            "[](x)", "&#0;", "&#xFFFFFFFF;", "a\n===", "- a\n\n  ```\n  b", "<div dir=rtl><p>a", "[a][b]\n\n[b]: <>", "**", "\xD9\xA1.", "* [ ]", "`` ` ``", "a  \n", "|a|b|\n|-|-|\n|c" };
        for (const char *s : odd)
            QTest::newRow(s) << QString::fromUtf8(s);
    }
    void oddInput()
    {
        QFETCH(QString, source);
        for (const Direction dir : { Direction::Auto, Direction::Rtl }) {
            const Block d = parse(source, dir);
            QVERIFY(!Export::pdf(d, {}, {}, {}).isEmpty());
            QVERIFY(!Export::html(d, {}, {}, {}).isEmpty());
            QVERIFY(!Export::docx(d, {}, {}, {}).isEmpty());
        }
    }

    // Formulas and the other additions to Markdown

    void formulas()
    {
        const Block d = parse(u"سعر $x^2$ هنا\n\n$$\n+ a\n# b\n$$\n\n$$E=mc^2$$\n\n```math\n\\pi\n```\n\n> $$\n> q\n> $$\n\nIt costs $5 and $10, `$x$`"_s);
        QCOMPARE(d.children.size(), 6);
        const auto tex = [](const Block &b) { return b.targets.value(0).url; };
        QVERIFY(d.children[0].rtl);
        QCOMPARE(tex(d.children[0]), u"x^2"_s);
        QCOMPARE(tex(d.children[1]), u"+ a\n# b"_s);
        QVERIFY(d.children[1].runs[0].style & Markdown::Display);
        QCOMPARE(d.children[1].align, 2);
        QCOMPARE(tex(d.children[2]), u"E=mc^2"_s);
        QCOMPARE(tex(d.children[3]), u"\\pi"_s);
        QCOMPARE(tex(d.children[4].children[0]), u"q"_s);
        QVERIFY(d.children[5].targets.isEmpty());
        QCOMPARE(d.children[5].text, u"It costs $5 and $10, $x$"_s);
        QCOMPARE(d.children[2].line, 7); // lines still count from the source
        QVERIFY(parse(u"```\n$$\nx\n$$\n```"_s).children[0].type == Block::CodeBlock);
        QCOMPARE(parse(u"$$\nnever closed"_s).children[0].text, u"$$ never closed"_s);
    }
    void formulasAreSet()
    {
        PageLayout::loadFonts();
        const auto box = [](const QString &s, bool display = true) { return MathText::layOut(s, 100, display, {}); };
        QVERIFY(box(u"\\frac{a}{b}"_s)->ascent > box(u"a"_s)->ascent * 1.8);
        QCOMPARE(box(u"\\frac{a}{b}"_s)->rules.size(), 1);
        QVERIFY(box(u"\\sum_{i=1}^n"_s)->width < box(u"\\sum_{i=1}^n"_s, false)->width); // above and below, or beside
        QVERIFY(box(u"\\left(\\begin{matrix}1\\\\2\\\\3\\\\4\\end{matrix}\\right)"_s)->ascent > 200);
        QVERIFY(box(u"a+b"_s)->width > box(u"a{+}b"_s)->width - 1);
        QVERIFY(box(u"-b"_s)->width < box(u"a-b"_s)->width - box(u"a"_s)->width); // a sign, not a subtraction
        QCOMPARE(box(u"\\text{السرعة}"_s)->words.size(), 1);
        QCOMPARE(MathText::problems(u"\\frac{1}{2} \\foo + \\alpha \\begin{cases} x & y \\end{cases}"_s), QStringList{ u"\\foo"_s });
        const QString html = MathText::mathml(u"\\frac{x}{2} < \\sqrt[3]{y}"_s, false);
        QVERIFY(html.contains(u"<mfrac><mi>x</mi><mn>2</mn></mfrac><mo>&lt;</mo><mroot><mi>y</mi><mn>3</mn></mroot>"_s));
        QVERIFY(MathText::omml(u"\\int_0^1 x\\,dx"_s).contains(u"<m:nary>"_s));
    }
    void additions()
    {
        const Block d = parse(u"H~2~O x^2^ ~~no~~ :smile: :nosuch: 1:100:2 `:smile:`"_s).children[0];
        QCOMPARE(d.text, u"H2O x2 no 😄 :nosuch: 1:100:2 :smile:"_s);
        QCOMPARE(d.runs[1].style, quint16(Markdown::Sub));
        QCOMPARE(d.runs[3].style, quint16(Markdown::Super));
        QCOMPARE(d.runs[5].style, quint16(Markdown::Strike));

        const Block i = parse(u"<img src=\"a.png\" width=\"50\"> <img src=\"a.png\" style=\"height: 20px; width:50%\">"_s).children[0];
        QCOMPARE(i.targets[0].width, 50.);
        QCOMPARE(i.targets[1].width, -.5);
        QCOMPARE(i.targets[1].height, 20.);
        QImage image(200, 100, QImage::Format_RGB32);
        QCOMPARE(PageLayout::imageSize(image, i.targets[0], { 400, 400 }), QSizeF(37.5, 18.75));
        QCOMPARE(PageLayout::imageSize(image, {}, { 75, 400 }), QSizeF(75, 37.5));
    }
    void contentsList()
    {
        const Block d = parse(u"# Title\n\n[TOC]\n\n## One\n### ا\n## Two\n\n`[TOC]` x"_s);
        const Block &list = d.children[1];
        QCOMPARE(list.type, Block::List);
        QCOMPARE(list.children.size(), 2);
        QCOMPARE(list.children[0].children[0].text, u"One"_s);
        QCOMPARE(list.children[0].children[0].targets[0].url, u"#one"_s);
        QCOMPARE(list.children[0].children[1].children[0].children[0].text, u"ا"_s);
        QCOMPARE(parse(u"[TOC]"_s).children[0].children.size(), 0);
    }
    void htmlTables()
    {
        const Block d = parse(u"<table>\n<tr><th>A</th><th align=\"right\">B</th></tr>\n<tr><td>1 <b>x</b></td><td>2<br>3</td></tr>\n<tr><td colspan=\"2\">w</td></tr>\n</table>\n\nafter"_s);
        QCOMPARE(d.children.size(), 2);
        const Block &t = d.children[0];
        QCOMPARE(t.type, Block::Table);
        QCOMPARE(t.children.size(), 3);
        QCOMPARE(t.children[0].level, 1);
        QCOMPARE(t.children[1].level, 0);
        QCOMPARE(t.children[0].children[1].align, 3);
        QCOMPARE(t.children[1].children[0].text, u"1 x"_s);
        QCOMPARE(t.children[1].children[1].text, u"2\u20283"_s);
        QCOMPARE(t.children[2].children.size(), 2);
        QCOMPARE(d.children[1].text, u"after"_s);
        QCOMPARE(parse(u"<table><tr><td>never closed\n\ntext"_s).children.last().text, u"text"_s);
    }

};

QTEST_MAIN(TestExport)
#include "test_export.moc"
