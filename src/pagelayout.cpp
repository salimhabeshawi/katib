#include "pagelayout.h"
#include "codelexer.h"
#include "theme.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImageReader>
#include <QPainter>
#include <QTextBoundaryFinder>
#include <QUrl>
#include <algorithm>
#include <numeric>

using namespace Qt::StringLiterals;
using Markdown::Block;

static constexpr double U = PageLayout::UnitsPerPoint;
static constexpr QChar kIsolate(0x2066), kEndIsolate(0x2069); // keep code left to right inside Arabic text

QString PageLayout::defaultFamily() { return u"IBM Plex Sans Arabic"_s; }
QString PageLayout::codeFamily() { return u"JetBrains Mono"_s; }

void PageLayout::loadFonts()
{
    static const bool once = [] {
        for (const char *f : { "IBMPlexSansArabic-Regular", "IBMPlexSansArabic-Bold", "JetBrainsMono-Regular", "JetBrainsMono-Bold" })
            QFontDatabase::addApplicationFont(u":/fonts/"_s + QLatin1StringView(f) + u".ttf"_s);
        return true;
    }();
    Q_UNUSED(once);
}

QImage PageLayout::loadImage(const QString &url, const QString &folder)
{
    static QHash<QString, std::pair<QDateTime, QImage>> cache;
    if (url.startsWith(u"data:image/")) {
        const qsizetype comma = url.indexOf(u',');
        return comma > 0 && url.first(comma).endsWith(u";base64") ? QImage::fromData(QByteArray::fromBase64(url.sliced(comma + 1).toLatin1())) : QImage();
    }
    if (url.contains(u"://") && !url.startsWith(u"file://")) // nothing is ever fetched from the internet
        return {};
    QString path = url.startsWith(u"file://") ? QUrl(url).toLocalFile() : QUrl::fromPercentEncoding(url.toUtf8());
    path = QDir(folder).absoluteFilePath(path);
    const QFileInfo info(path);
    if (!info.isFile())
        return {};
    auto &known = cache[path];
    if (known.first != info.lastModified()) {
        if (cache.size() > 64) {
            cache.clear();
            return loadImage(url, folder);
        }
        QImageReader reader(path);
        reader.setAutoTransform(true); // phones store photos sideways
        reader.setDecideFormatFromContent(true);
        known = { info.lastModified(), reader.read() };
    }
    return known.second;
}

QSizeF PageLayout::imageSize(const QImage &image, const Markdown::Target &target, QSizeF room)
{
    QSizeF size = QSizeF(image.size()) * 0.75;
    const double w = target.width < 0 ? -target.width * room.width() : target.width * 0.75, h = target.height * 0.75;
    if (w > 0 && h > 0)
        size = { w, h };
    else if (w > 0)
        size *= w / size.width();
    else if (h > 0)
        size *= h / size.height();
    if (size.width() > room.width() || size.height() > room.height())
        size.scale(room, Qt::KeepAspectRatio);
    return size;
}

// An address that fits both a PDF and QUrl. Names of headings are always encoded the same way.
static QString address(const QString &url)
{
    if (url.startsWith(u'#'))
        return u'#' + QString::fromLatin1(QUrl::toPercentEncoding(QUrl::fromPercentEncoding(url.sliced(1).toUtf8())));
    QString s = QString::fromLatin1(QUrl(url).toEncoded());
    return s.replace(u'(', u"%28"_s).replace(u')', u"%29"_s).remove(u'\\');
}

static QColor mix(const QColor &a, const QColor &b, double f)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * f), float(a.greenF() + (b.greenF() - a.greenF()) * f),
                            float(a.blueF() + (b.blueF() - a.blueF()) * f));
}

// Sets one block of the document.
class PageLayout::Setter
{
public:
    Setter(Part &part, const Look &look)
        : part(part), look(look), t(*look.theme), em(look.fontSize * U),
          family{ look.family.isEmpty() ? defaultFamily() : look.family, defaultFamily() }, mono{ codeFamily(), defaultFamily() } {}

    void run(const Block &b)
    {
        block(b, 0, look.width * U, { em, t.text });
        part.after = gap;
        part.height = y;
        part.done = true;
    }

private:
    struct Type { double size; QColor color; bool bold = false; double pitch = 1.7; };
    struct Copy // text ready to be set
    {
        QString text;
        QList<QTextLayout::FormatRange> formats;
        struct Range { int start, length; QColor color; };
        QList<Range> backgrounds;
        struct Inline { int at; QImage image; QSizeF size; };
        QList<Inline> images;
        struct Math { int at; std::shared_ptr<const MathText::Box> box; double scale; QColor color; QString tex; };
        QList<Math> formulas;
    };
    struct Placed { double width = 0, height = 0; QList<std::pair<double, double>> lines; };
    enum Breaks { Free, Together, None };

    void need(double space) { gap = qMax(gap, space); }
    void begin()
    {
        if (std::exchange(joined, false))
            gap = 0;
        if (first)
            part.before = gap;
        else
            y += gap;
        first = false;
        gap = 0;
    }
    void mark(const Block &b)
    {
        if (b.line >= 0)
            part.lines.push_back({ b.line, y });
    }

    QFont font(const Type &type, bool code = false) const
    {
        QFont f(code ? mono : family);
        f.setPixelSize(qRound(type.size));
        f.setHintingPreference(QFont::PreferNoHinting);
        f.setBold(type.bold);
        if (code)
            f.setFeature("calt", 0); // it would draw -> as an arrow
        return f;
    }

    static bool looksLikeAddress(QStringView s) { return s.contains(u"://") || s.startsWith(u"www.") || (s.contains(u'@') && !s.contains(u' ')); }

    Copy compose(const Block &b, const Type &type, double width) const
    {
        Copy c;
        int at = 0;
        for (const Markdown::Run &r : b.runs) {
            QString s = b.text.sliced(at, r.length);
            at += r.length;
            QTextCharFormat f;
            const bool code = r.style & Markdown::Code;
            if (r.link >= 0) {
                f.setAnchor(true);
                f.setAnchorHref(address(b.targets[r.link].url));
                f.setForeground(t.accent);
            }
            // A space stretched to the width of a picture or formula holds its place in the line.
            const auto hold = [&](double wide) {
                s = QChar(QChar::Nbsp);
                QFont held = font(type);
                held.setLetterSpacing(QFont::AbsoluteSpacing, wide - QFontMetricsF(held).horizontalAdvance(s));
                f.setFont(held);
            };
            if (r.style & Markdown::Math) {
                const QString &tex = b.targets[r.image].url;
                const auto box = MathText::layOut(tex, type.size * 1.08, r.style & Markdown::Display, look.family);
                const double scale = qMin(1., width / qMax(1., box->width)); // too wide for the page: smaller
                hold(qMax(1., box->width * scale));
                c.formulas.append({ int(c.text.size()), box, scale, r.link >= 0 ? t.accent : type.color, r.style & Markdown::Display ? u"$$"_s + tex + u"$$"_s : u'$' + tex + u'$' });
            } else if (r.image >= 0) {
                const Markdown::Target &target = b.targets[r.image];
                const QImage image = loadImage(target.url, look.folder);
                if (!image.isNull()) {
                    const QSizeF size = imageSize(image, target, QSizeF(width / U, look.pageHeight * 0.9)) * U;
                    hold(size.width());
                    c.images.append({ int(c.text.size()), image, size });
                } else { // not on this computer, or not a picture
                    s = target.alt.isEmpty() ? target.url : target.alt;
                    f.setFontItalic(true);
                    f.setForeground(r.link >= 0 ? t.accent : t.muted);
                    if (r.link < 0 && target.url.contains(u"://")) {
                        f.setAnchor(true);
                        f.setAnchorHref(address(target.url));
                    }
                }
            }
            if (r.style & Markdown::Bold)
                f.setFontWeight(QFont::Bold);
            if (r.style & Markdown::Italic)
                f.setFontItalic(true);
            if (r.style & Markdown::Strike)
                f.setFontStrikeOut(true);
            if (r.style & Markdown::Underline)
                f.setFontUnderline(true);
            if (r.style & Markdown::Super)
                f.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
            if (r.style & Markdown::Sub)
                f.setVerticalAlignment(QTextCharFormat::AlignSubScript);
            if (code) {
                QFont m = font({ type.size * 0.87, {}, bool(r.style & Markdown::Bold) || type.bold }, true);
                m.setItalic(r.style & Markdown::Italic);
                m.setStrikeOut(r.style & Markdown::Strike);
                m.setUnderline(r.style & Markdown::Underline);
                f.setFont(m);
                if (r.link < 0)
                    f.setForeground(t.codeText);
            }
            const bool isolate = code || (r.link >= 0 && r.image < 0 && looksLikeAddress(s));
            if (isolate)
                c.text += kIsolate;
            const int start = int(c.text.size());
            c.text += s;
            if (!f.isEmpty())
                c.formats.append({ start, int(s.size()), f });
            if (code || r.style & Markdown::Marked)
                c.backgrounds.append({ start, int(s.size()), code ? t.code : t.found });
            if (isolate)
                c.text += kEndIsolate;
        }
        return c;
    }

    std::unique_ptr<QTextLayout> prepare(const Copy &c, const Type &type, bool rtl, Qt::Alignment align, bool code = false) const
    {
        auto layout = std::make_unique<QTextLayout>(c.text, font(type, code));
        QTextOption o;
        o.setTextDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        o.setAlignment((align ? align : Qt::Alignment(rtl ? Qt::AlignRight : Qt::AlignLeft)) | Qt::AlignAbsolute);
        o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        o.setTabStopDistance(type.size * 2.4); // four letters of code
        layout->setTextOption(o);
        QList<QTextLayout::FormatRange> formats;
        QTextCharFormat base;
        base.setForeground(type.color);
        formats.append({ 0, int(c.text.size()), base });
        formats += c.formats;
        layout->setFormats(formats);
        return layout;
    }

    // The width this would take on one line, or with a break after every word.
    double measure(const Copy &c, const Type &type, bool rtl, bool words) const
    {
        const auto layout = prepare(c, type, rtl, {});
        QTextOption o = layout->textOption();
        o.setWrapMode(QTextOption::WordWrap);
        layout->setTextOption(o);
        double widest = 0;
        layout->beginLayout();
        for (QTextLine line = layout->createLine(); line.isValid(); line = layout->createLine()) {
            line.setLineWidth(words ? 1 : 1e7);
            widest = qMax(widest, line.naturalTextWidth());
        }
        layout->endLayout();
        return widest + 1;
    }

    // Puts text at y without moving on. `above` and `below` are padding that belongs to
    // the first and last lines when the page is divided.
    Placed put(const Copy &c, double x, double top, double w, const Type &type, bool rtl, Qt::Alignment align, Breaks breaks,
               double above = 0, double below = 0, bool code = false, bool isMarker = false, int cell = 0)
    {
        Box box;
        box.at = { x, top };
        box.marker = isMarker;
        box.cell = cell;
        box.layout = prepare(c, type, rtl, align, code);
        const QFontMetricsF metrics(font(type, code));
        const double pitch = type.size * type.pitch;
        const double baseline = (pitch - metrics.ascent() - metrics.descent()) / 2 + metrics.ascent();
        Placed placed;
        double at = 0;
        QTextLayout &l = *box.layout;
        l.beginLayout();
        for (QTextLine line = l.createLine(); line.isValid(); line = l.createLine()) {
            line.setLineWidth(w);
            // Equal line spacing whatever fonts are in the line, unless something is really tall.
            double extra = qMax(0., line.ascent() - baseline * 1.25);
            for (const auto &i : c.images)
                if (i.at >= line.textStart() && i.at < line.textStart() + line.textLength())
                    extra = qMax(extra, i.size.height() + pitch * 0.1 - baseline);
            double extraBelow = qMax(0., line.descent() - (pitch - baseline) * 1.4);
            for (const auto &i : c.formulas)
                if (i.at >= line.textStart() && i.at < line.textStart() + line.textLength()) {
                    extra = qMax(extra, i.box->ascent * i.scale + pitch * 0.12 - baseline);
                    extraBelow = qMax(extraBelow, i.box->descent * i.scale + pitch * 0.12 - (pitch - baseline));
                }
            line.setPosition({ 0, at + extra + baseline - line.ascent() });
            const double height = extra + pitch + extraBelow;
            placed.lines.append({ top + at, top + at + height });
            placed.width = qMax(placed.width, line.naturalTextWidth());
            at += height;
        }
        l.endLayout();
        placed.height = box.height = at;

        const auto span = [](const QTextLine &line, int from, int to) { // where a stretch of text is
            double a = 1e9, b = -1e9;
            for (const QGlyphRun &run : line.glyphRuns(from, to - from)) {
                a = qMin(a, run.boundingRect().left());
                b = qMax(b, run.boundingRect().right());
            }
            return std::pair(a, qMax(a, b));
        };
        for (const auto &r : c.backgrounds) {
            for (int i = 0; i < l.lineCount(); ++i) {
                const QTextLine line = l.lineAt(i);
                const int from = qMax(r.start, line.textStart());
                int to = qMin(r.start + r.length, line.textStart() + line.textLength());
                while (to > from && i + 1 < l.lineCount() && c.text[to - 1].isSpace())
                    --to; // the space a line was broken at
                if (from >= to)
                    continue;
                const auto [x1, x2] = span(line, from, to);
                const double middle = placed.lines[i].second - pitch / 2, pad = type.size * 0.12, tall = type.size * 0.72;
                part.shapes.push_back({ Shape::Fill, QRectF(x + x1 - pad, middle - tall, x2 - x1 + 2 * pad, 2 * tall), r.color, type.size * 0.25 });
            }
        }
        for (const auto &i : c.images) {
            const QTextLine line = l.lineForTextPosition(i.at);
            const auto [x1, x2] = span(line, i.at, i.at + 1);
            part.pictures.push_back({ QRectF(x + x1, top + line.y() + line.ascent() - i.size.height(), x2 - x1, i.size.height()), i.image });
        }
        for (const auto &i : c.formulas) {
            const QTextLine line = l.lineForTextPosition(i.at);
            const auto [x1, x2] = span(line, i.at, i.at + 1);
            // The space may not have come out quite as wide as was asked for.
            part.formulas.push_back({ QPointF(x + (x1 + x2 - i.box->width * i.scale) / 2, top + line.y() + line.ascent()), i.box, i.scale, i.color });
            box.formulas.insert(i.at, i.tex);
        }
        if (breaks != None) {
            const int n = int(placed.lines.size());
            for (int i = 0; i < n; ++i) {
                Unit u{ placed.lines[i].first, placed.lines[i].second, false, -1 };
                if (i == 0)
                    u.top -= above;
                if (i == n - 1)
                    u.bottom += below;
                // No single line is left behind at the end of a page or the start of the next.
                u.keep = breaks == Together || (n > 1 && (i == 0 || i == n - 2));
                part.units.push_back(u);
            }
        }
        part.boxes.push_back(std::move(box));
        return placed;
    }

    static Qt::Alignment alignment(int a) { return a == 1 ? Qt::AlignLeft : a == 2 ? Qt::AlignHCenter : a == 3 ? Qt::AlignRight : Qt::Alignment(); }

    void children(const Block &b, double x, double w, const Type &type)
    {
        for (const Block &c : b.children)
            block(c, x, w, type);
    }

    void block(const Block &b, double x, double w, const Type &type)
    {
        const double e = type.size;
        switch (b.type) {
        case Block::Paragraph: {
            if (!tight)
                need(e * 0.85);
            begin();
            mark(b);
            y += put(compose(b, type, w), x, y, w, type, b.rtl, alignment(b.align), Free).height;
            need(tight ? e * 0.2 : e * 0.85);
            break;
        }
        case Block::Heading: {
            static constexpr double size[] = { 1.9, 1.5, 1.25, 1.1, 1.0, 0.92 }, above[] = { 1.6, 1.7, 1.5, 1.3, 1.2, 1.2 };
            const int l = qBound(1, b.level, 6) - 1;
            const Type h{ e * size[l], l == 5 ? t.muted : type.color, true, 1.45 };
            need(e * above[l]);
            begin();
            mark(b);
            part.anchors.push_back({ address(u'#' + b.info).sliced(1), y, b.level, Markdown::plainText(b) });
            y += put(compose(b, h, w), x, y, w, h, b.rtl, alignment(b.align), Together).height;
            need(e * 0.5);
            break;
        }
        case Block::CodeBlock:
            code(b, x, w, type);
            break;
        case Block::Quote:
        case Block::Note:
            quote(b, x, w, type);
            break;
        case Block::List:
            list(b, x, w, type);
            break;
        case Block::Table:
            table(b, x, w, type);
            break;
        case Block::Rule: {
            need(e * 1.4);
            begin();
            const double h = qMax(e * 0.06, 4.);
            part.shapes.push_back({ Shape::Fill, QRectF(x, y, w, h), t.border });
            part.units.push_back({ y, y + h, false, -1 });
            y += h;
            need(e * 1.4);
            break;
        }
        case Block::Footnotes: {
            need(e * 2);
            begin();
            const double h = qMax(e * 0.06, 4.), wide = w * 0.3;
            part.shapes.push_back({ Shape::Fill, QRectF(b.rtl ? x + w - wide : x, y, wide, h), t.border });
            part.units.push_back({ y, y + h, true, -1 });
            y += h;
            need(e);
            const Type small{ e * 0.88, t.muted, false, type.pitch };
            for (const Block &f : b.children) {
                begin();
                part.anchors.push_back({ u"fn-"_s + QString::number(f.level), y, 0, {} });
                item(f, QString::number(f.level) + u'.', x, w, e * 1.6, small, f.rtl);
                need(e * 0.3);
            }
            break;
        }
        default:
            children(b, x, w, type);
        }
    }

    void code(const Block &b, double x, double w, const Type &type)
    {
        const double e = type.size, pad = e * 0.95, padY = e * 0.75;
        need(e * 0.9);
        begin();
        mark(b);
        Copy c;
        c.text = b.text.endsWith(u'\n') ? b.text.chopped(1) : b.text;
        const int language = Code::languageId(b.info);
        const QColor colours[] = { t.keyword, t.string, t.comment, t.name, t.number };
        int state = 0, at = 0;
        for (const QString &line : c.text.split(u'\n')) {
            const QList<Code::Span> tokens = language ? Code::lexLine(line, language, state) : QList<Code::Span>();
            for (const Code::Span &s : tokens) {
                QTextCharFormat f;
                f.setForeground(colours[int(s.token)]);
                c.formats.append({ at + s.start, s.length, f });
            }
            for (const Code::Stretch &s : Code::arabicStretches(line, tokens)) {
                QTextCharFormat f;
                f.setProperty(Code::LeftToRightProperty, true);
                c.formats.append({ at + s.end, 1, f });
            }
            at += int(line.size()) + 1;
        }
        c.text.replace(u'\n', QChar::LineSeparator);
        const Type mono{ e * 0.85, t.codeText, false, 1.6 };
        const size_t under = part.shapes.size();
        const double h = put(c, x + pad, y + padY, w - 2 * pad, mono, false, {}, Free, padY, padY, true).height + 2 * padY;
        part.shapes.insert(part.shapes.begin() + qsizetype(under), { Shape::Fill, QRectF(x, y, w, h), t.code, e * 0.5 });
        y += h;
        need(e * 0.9);
    }

    void quote(const Block &b, double x, double w, const Type &type)
    {
        const double e = type.size, bar = e * 0.2, in = e * 1.15;
        need(e * 0.9);
        begin();
        const double top = y;
        Type inner = type;
        QColor colour = mix(t.border, t.muted, 0.35);
        const double left = b.rtl ? x : x + in;
        if (b.type == Block::Note) {
            static const QHash<QString, std::pair<int, const char *>> kinds{ { u"note"_s, { 0, "Note" } }, { u"tip"_s, { 1, "Tip" } },
                { u"important"_s, { 2, "Important" } }, { u"warning"_s, { 3, "Warning" } }, { u"caution"_s, { 4, "Caution" } } };
            static const char *arabic[] = { "ملاحظة", "نصيحة", "مهم", "تحذير", "تنبيه" };
            const auto kind = kinds.value(b.info.toLower(), { 0, "Note" });
            const QColor colours[] = { t.accent, t.string, t.keyword, t.number, t.error };
            colour = colours[kind.first];
            Copy title;
            title.text = QString::fromUtf8(b.rtl ? arabic[kind.first] : kind.second);
            const Type bold{ e * 0.95, colour, true, type.pitch };
            y += put(title, left, y, w - in, bold, b.rtl, {}, Together).height;
            gap = 0;
        } else {
            inner.color = t.muted;
        }
        const bool wasTight = std::exchange(tight, false);
        joined = true;
        children(b, left, w - in, inner);
        joined = false;
        tight = wasTight;
        gap = 0;
        part.shapes.push_back({ Shape::Fill, QRectF(b.rtl ? x + w - bar : x, top, bar, y - top), colour, bar / 2 });
        need(e * 0.9);
    }

    // One list item or footnote: its number or bullet, then its contents beside it.
    void item(const Block &b, const QString &label, double x, double w, double in, const Type &type, bool rtl)
    {
        const double e = type.size, space = e * 0.5, left = rtl ? x : x + in;
        if (b.task) {
            const double side = e * 0.95, middle = y + e * type.pitch / 2;
            const QRectF r(rtl ? x + w - in + space : x + in - space - side, middle - side / 2, side, side);
            part.shapes.push_back({ b.checked ? Shape::Fill : Shape::Frame, r, b.checked ? t.accent : t.faint, e * 0.2 });
            if (b.checked)
                part.shapes.push_back({ Shape::Tick, r, t.page });
        } else {
            Copy c;
            c.text = label;
            Type m = type;
            m.color = t.muted;
            const double wide = 4 * in; // long numbers reach outwards
            put(c, rtl ? x + w - in + space : x + in - space - wide, y, wide, m, rtl, rtl ? Qt::AlignRight : Qt::AlignLeft, None, 0, 0, false, true);
            Box &box = part.boxes.back();
            const double text = box.layout->lineAt(0).naturalTextWidth();
            box.at.rx() += rtl ? text - wide : wide - text;
        }
        if (b.children.isEmpty()) {
            part.units.push_back({ y, y + e * type.pitch, false, -1 });
            y += e * type.pitch;
        }
        joined = true; // the first paragraph starts on the marker's line
        children(b, left, w - in, type);
        joined = false;
    }

    void list(const Block &b, double x, double w, const Type &type)
    {
        const double e = type.size;
        const bool nested = depth > 0;
        need(nested ? e * 0.2 : e * 0.85);
        const bool wasTight = std::exchange(tight, !b.loose);
        ++depth;
        double in = e * 1.7;
        if (b.ordered) {
            const QFontMetricsF metrics(font(type));
            for (int i : { 0, int(b.children.size()) - 1 })
                in = qMax(in, metrics.horizontalAdvance(Markdown::marker(b, i)) + e * 0.7);
        }
        static constexpr char16_t bullets[] = { u'•', u'◦', u'▪' };
        for (int i = 0; i < b.children.size(); ++i) {
            const Block &c = b.children[i];
            begin();
            item(c, b.ordered ? Markdown::marker(b, i) : QString(QChar(bullets[(depth - 1) % 3])), x, w, in, type, c.rtl);
            gap = 0;
            need(b.loose ? e * 0.7 : e * 0.2);
        }
        --depth;
        tight = wasTight;
        gap = 0;
        need(nested ? e * 0.2 : e * 0.85);
    }

    void table(const Block &b, double x, double w, const Type &type)
    {
        const double e = type.size, padX = e * 0.65, padY = e * 0.3, hair = qMax(e * 0.06, 4.);
        qsizetype columns = 0;
        for (const Block &row : b.children)
            columns = qMax(columns, row.children.size());
        if (!columns)
            return;
        need(e * 0.9);
        begin();
        mark(b);
        const Type body{ e * 0.95, type.color, false, 1.6 }, head{ e * 0.95, type.color, true, 1.6 };

        std::vector<std::vector<Copy>> cells;
        QList<double> natural(columns, 0), least(columns, 0);
        const double room = qMax(w - 2 * padX * double(columns), w * 0.2);
        for (const Block &row : b.children) {
            auto &line = cells.emplace_back();
            for (qsizetype i = 0; i < row.children.size(); ++i) {
                line.push_back(compose(row.children[i], row.level ? head : body, room));
                natural[i] = qMax(natural[i], measure(line.back(), row.level ? head : body, row.children[i].rtl, false));
            }
        }
        QList<double> widths = natural;
        const double wanted = std::accumulate(natural.begin(), natural.end(), 0.);
        if (wanted <= room) {
            for (double &c : widths)
                c += (room - wanted) / double(columns);
        } else {
            for (size_t r = 0; r < cells.size(); ++r)
                for (size_t i = 0; i < cells[r].size(); ++i) {
                    const Block &row = b.children[qsizetype(r)];
                    least[qsizetype(i)] = qMax(least[qsizetype(i)], measure(cells[r][i], row.level ? head : body, row.children[qsizetype(i)].rtl, true));
                }
            const double minimum = std::accumulate(least.begin(), least.end(), 0.);
            for (qsizetype i = 0; i < columns; ++i)
                widths[i] = minimum >= room ? room * least[i] / minimum
                                            : least[i] + (room - minimum) * (natural[i] - least[i]) / qMax(1., wanted - minimum);
        }

        int header = -1;
        for (qsizetype r = 0; r < b.children.size(); ++r) {
            const Block &row = b.children[r];
            mark(row);
            const Type &type = row.level ? head : body;
            const double top = y;
            const size_t under = part.shapes.size();
            double height = body.size * body.pitch, at = b.rtl ? x + w : x;
            QList<Placed> placed;
            for (qsizetype i = 0; i < row.children.size(); ++i) {
                const Block &cell = row.children[i];
                const double wide = widths[i] + 2 * padX;
                if (b.rtl)
                    at -= wide;
                const Qt::Alignment align = cell.align ? alignment(cell.align) : Qt::Alignment(b.rtl ? Qt::AlignRight : Qt::AlignLeft);
                placed << put(cells[size_t(r)][size_t(i)], at + padX, top + padY, widths[i], type, cell.rtl, align, None, 0, 0, false, false,
                              i + 1 == row.children.size() ? 2 : 1);
                height = qMax(height, placed.last().height);
                if (!b.rtl)
                    at += wide;
            }
            height += 2 * padY + hair;
            y = top + height;
            if (row.level) {
                part.shapes.insert(part.shapes.begin() + qsizetype(under), { Shape::Fill, QRectF(x, top, w, height), t.panel });
                header = int(part.heads.size());
                part.heads.push_back({ top, y });
            }
            part.shapes.push_back({ Shape::Fill, QRectF(x, y - hair, w, hair), t.border });
            // A row only continues on the next page when it is very tall, and never mid-line.
            double from = top;
            if (height > look.pageHeight * U / 2) {
                QList<double> cuts;
                for (const Placed &p : placed)
                    for (const auto &line : p.lines)
                        cuts << line.second;
                std::sort(cuts.begin(), cuts.end());
                for (double cut : cuts) {
                    const bool clean = std::all_of(placed.begin(), placed.end(), [cut](const Placed &p) {
                        return std::none_of(p.lines.begin(), p.lines.end(), [cut](const auto &l) { return l.first < cut - 1 && l.second > cut + 1; });
                    });
                    if (clean && cut > from + 1 && cut < y - padY - hair - 1) {
                        part.units.push_back({ from, cut, false, header });
                        from = cut;
                    }
                }
            }
            part.units.push_back({ from, y, row.level == 1, header });
        }
        need(e * 0.9);
    }

    Part &part;
    const Look &look;
    const Theme &t;
    const double em;
    const QStringList family, mono;
    double y = 0, gap = 0;
    bool first = true, tight = false;
    bool joined = false; // the next block starts right here, without space above it
    int depth = 0;
};

// The document as a whole

static void collectLines(const Block &b, std::vector<int> &lines)
{
    const bool counts = b.type == Block::Paragraph || b.type == Block::Heading || b.type == Block::CodeBlock || b.type == Block::Table || b.type == Block::Row;
    if (counts && b.line >= 0)
        lines.push_back(b.line);
    if (b.type != Block::Row)
        for (const Block &c : b.children)
            collectLines(c, lines);
}

void PageLayout::setDocument(const Block &document, const Look &look)
{
    const QList<Block> old = std::exchange(m_document, document).children;
    const QList<Block> &now = m_document.children;
    const bool same = look == m_look;
    m_look = look;
    std::vector<std::shared_ptr<Part>> parts(size_t(now.size()));
    qsizetype head = 0, tail = 0;
    const qsizetype most = qMin(old.size(), now.size());
    if (same) {
        while (head < most && old[head].sameAs(now[head]))
            ++head;
        while (tail < most - head && old[old.size() - 1 - tail].sameAs(now[now.size() - 1 - tail]))
            ++tail;
    }
    std::vector<int> lines;
    for (qsizetype i = 0; i < now.size(); ++i) {
        const qsizetype from = i < head ? i : i >= now.size() - tail ? i - now.size() + old.size() : -1;
        if (from < 0) {
            parts[size_t(i)] = std::make_shared<Part>();
            continue;
        }
        parts[size_t(i)] = std::move(m_parts[size_t(from)]);
        Part &part = *parts[size_t(i)];
        if (part.done && old[from].line != now[i].line) { // text above it grew or shrank
            lines.clear();
            collectLines(now[i], lines);
            for (size_t k = 0; k < qMin(lines.size(), part.lines.size()); ++k)
                part.lines[k].first = lines[k];
        }
    }
    m_parts = std::move(parts);
    m_done = 0;
    layOut(0);
}

void PageLayout::place(int i)
{
    Part &part = *m_parts[size_t(i)];
    if (!part.done)
        Setter(part, m_look).run(m_document.children[i]);
    if (!i) {
        part.y = 0;
        return;
    }
    const Part &above = *m_parts[size_t(i) - 1];
    part.y = above.y + above.height + qMax(above.after, part.before);
}

bool PageLayout::layOut(int milliseconds)
{
    QElapsedTimer clock;
    clock.start();
    while (!isDone()) {
        if (milliseconds >= 0 && !m_parts[size_t(m_done)]->done && clock.elapsed() >= milliseconds)
            return false;
        place(m_done++);
    }
    return true;
}

void PageLayout::layOutTo(double y)
{
    while (!isDone() && (!m_done || m_parts[size_t(m_done) - 1]->y + m_parts[size_t(m_done) - 1]->height < y))
        place(m_done++);
}

void PageLayout::layOutLine(int line)
{
    while (!isDone() && (!m_done || m_document.children[m_done - 1].line <= line))
        place(m_done++);
}

double PageLayout::height() const
{
    if (!m_done)
        return 0;
    const Part &last = *m_parts[size_t(m_done) - 1];
    return (last.y + last.height) * double(m_parts.size()) / m_done; // a guess for the rest
}

int PageLayout::partAt(double y) const
{
    const auto end = m_parts.begin() + m_done;
    const auto it = std::upper_bound(m_parts.begin(), end, y, [](double v, const auto &p) { return v < p->y; });
    return qMax(0, int(it - m_parts.begin()) - 1);
}

void PageLayout::paint(QPainter &p, double top, double bottom, Spot from, Spot to) const
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = partAt(top); i < m_done; ++i) {
        const Part &part = *m_parts[size_t(i)];
        if (part.y > bottom)
            break;
        p.save();
        p.translate(0, part.y);
        const double t = top - part.y, b = bottom - part.y;
        // Coloured areas are cut where the page is; text is drawn by whole lines.
        const QRectF slice(-width(), t, 3 * width(), b - t);
        for (const Shape &s : part.shapes) {
            if (!s.rect.intersects(slice))
                continue;
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::NoBrush);
            if (s.kind == Shape::Frame) {
                p.setPen(QPen(s.color, s.rect.width() * 0.09));
                const double in = s.rect.width() * 0.045;
                p.drawRoundedRect(s.rect.adjusted(in, in, -in, -in), s.radius, s.radius);
            } else if (s.kind == Shape::Tick) {
                p.setPen(QPen(s.color, s.rect.width() * 0.13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                const auto at = [&](double x, double y) { return QPointF(s.rect.x() + x * s.rect.width(), s.rect.y() + y * s.rect.height()); };
                p.drawPolyline(QPolygonF({ at(0.25, 0.53), at(0.43, 0.71), at(0.76, 0.32) }));
            } else if (slice.contains(s.rect) || !s.radius) {
                p.setBrush(s.color);
                const QRectF r = s.rect.intersected(slice);
                s.radius ? p.drawRoundedRect(r, s.radius, s.radius) : p.drawRect(r);
            } else {
                QPainterPath whole, cut;
                whole.addRoundedRect(s.rect, s.radius, s.radius);
                cut.addRect(slice);
                p.fillPath(whole.intersected(cut), s.color);
            }
        }
        for (const Picture &picture : part.pictures)
            if (picture.rect.intersects(slice))
                p.drawImage(picture.rect, picture.image);
        const double in = m_look.fontSize * U * 0.3; // less than half of any line
        const QRectF lines(-width(), t + in, 3 * width(), b - t - 2 * in);
        for (int k = 0; k < int(part.boxes.size()); ++k) {
            const Box &box = part.boxes[size_t(k)];
            if (box.at.y() > b || box.at.y() + box.height < t)
                continue;
            QList<QTextLayout::FormatRange> selected;
            const Spot start{ i, k, 0 }, end{ i, k, int(box.layout->text().size()) };
            if (!box.marker && from < to && from <= end && to >= start) {
                const int a = from > start ? from.offset : 0, z = to < end ? to.offset : end.offset;
                QTextCharFormat f;
                f.setBackground(m_look.theme->selection);
                if (z > a)
                    selected.append({ a, z - a, f });
            }
            box.layout->draw(&p, box.at, selected, lines);
        }
        for (const Formula &m : part.formulas) {
            const double top = m.baseline.y() - m.box->ascent * m.scale, bottom = m.baseline.y() + m.box->descent * m.scale;
            // On the page that its line is on, which is the one with its baseline.
            if (bottom < t || top > b || m.baseline.y() < t || m.baseline.y() > b)
                continue;
            p.save();
            p.translate(m.baseline);
            p.scale(m.scale, m.scale);
            m.box->paint(p, {}, m.color);
            p.restore();
        }
        p.restore();
    }
}

QList<PageLayout::Page> PageLayout::pages(double pageHeight) const
{
    struct Line { double top, bottom; bool keep; const Head *head; double y; };
    std::vector<Line> lines;
    for (int i = 0; i < m_done; ++i) {
        const Part &part = *m_parts[size_t(i)];
        for (const Unit &u : part.units)
            lines.push_back({ part.y + u.top, part.y + u.bottom, u.keep, u.table >= 0 ? &part.heads[size_t(u.table)] : nullptr, part.y });
    }
    QList<Page> pages;
    for (size_t i = 0; i < lines.size();) {
        Page page{ lines[i].top, 0 };
        if (const Head *h = lines[i].head; h && lines[i].top > lines[i].y + h->top + 1 && h->bottom - h->top < pageHeight / 3) {
            page.headTop = lines[i].y + h->top;
            page.headBottom = lines[i].y + h->bottom;
        }
        const double room = pageHeight - (page.headBottom - page.headTop) + 0.5;
        size_t last = i;
        while (last + 1 < lines.size() && lines[last + 1].bottom - page.top <= room)
            ++last;
        if (last + 1 < lines.size()) {
            size_t better = last;
            while (better > i && lines[better].keep)
                --better;
            if (!lines[better].keep)
                last = better;
        }
        if (lines[last].bottom - page.top > room) { // taller than a page: continue it on the next one
            page.bottom = page.top + room;
            lines[i].top = page.bottom;
            pages << page;
            continue;
        }
        page.bottom = lines[last].bottom;
        pages << page;
        i = last + 1;
    }
    if (pages.isEmpty())
        pages << Page{ 0, 0 };
    return pages;
}

double PageLayout::yOfLine(double line) const
{
    std::pair<double, double> before(0, 0), after(-1, 0);
    const auto &blocks = m_document.children;
    // Blocks are in source order, except footnotes at the end.
    int i = int(std::partition_point(blocks.begin(), blocks.begin() + m_done, [line](const Block &b) { return b.type != Block::Footnotes && b.line <= line; }) - blocks.begin());
    for (i = qMax(0, i - 2); i < m_done; ++i) {
        for (const auto &[l, y] : m_parts[size_t(i)]->lines) {
            if (l <= line) {
                before = { l, m_parts[size_t(i)]->y + y };
            } else {
                after = { l, m_parts[size_t(i)]->y + y };
                break;
            }
        }
        if (after.first >= 0)
            break;
    }
    if (after.first < 0)
        return before.second;
    return before.second + (after.second - before.second) * (line - before.first) / qMax(1., after.first - before.first);
}

double PageLayout::lineAt(double y) const
{
    std::pair<double, double> before(0, 0);
    for (int i = qMax(0, partAt(y) - 2); i < m_done; ++i) {
        for (const auto &[l, ly] : m_parts[size_t(i)]->lines) {
            const double at = m_parts[size_t(i)]->y + ly;
            if (at > y)
                return before.first + (l - before.first) * (y - before.second) / qMax(1., at - before.second);
            before = { l, at };
        }
    }
    return before.first;
}

double PageLayout::yOfAnchor(const QString &anchor) const
{
    const QString name = address(u'#' + anchor).sliced(1);
    for (int i = 0; i < m_done; ++i)
        for (const Anchor &a : m_parts[size_t(i)]->anchors)
            if (!a.name.compare(name, Qt::CaseInsensitive))
                return m_parts[size_t(i)]->y + a.y;
    return -1;
}

QList<PageLayout::Heading> PageLayout::headings() const
{
    QList<Heading> all;
    for (int i = 0; i < m_done; ++i)
        for (const Anchor &a : m_parts[size_t(i)]->anchors)
            all << Heading{ a.level, a.text, a.name, m_parts[size_t(i)]->y + a.y };
    return all;
}

// Selecting

PageLayout::Spot PageLayout::spotAt(QPointF at) const
{
    if (!m_done)
        return {};
    Spot best;
    double nearest = 1e18;
    const int middle = partAt(at.y());
    for (int i = qMax(0, middle - 1); i < qMin(m_done, middle + 2); ++i) {
        const Part &part = *m_parts[size_t(i)];
        const QPointF p = at - QPointF(0, part.y);
        for (int k = 0; k < int(part.boxes.size()); ++k) {
            const Box &box = part.boxes[size_t(k)];
            if (box.marker)
                continue;
            double wide = 0;
            for (int l = 0; l < box.layout->lineCount(); ++l)
                wide = qMax(wide, box.layout->lineAt(l).width());
            const auto outside = [](double v, double a, double b) { return v < a ? a - v : v > b ? v - b : 0; };
            const double far = outside(p.y(), box.at.y(), box.at.y() + box.height) * 1000 + outside(p.x(), box.at.x(), box.at.x() + wide);
            if (far >= nearest)
                continue;
            nearest = far;
            best = { i, k, 0 };
            for (int l = 0; l < box.layout->lineCount(); ++l) {
                const QTextLine line = box.layout->lineAt(l);
                best.offset = line.xToCursor(p.x() - box.at.x());
                if (p.y() - box.at.y() < line.y() + line.height())
                    break;
            }
        }
    }
    return best;
}

QString PageLayout::linkAt(QPointF at) const
{
    if (!m_done)
        return {};
    const int middle = partAt(at.y());
    for (int i = qMax(0, middle - 1); i < qMin(m_done, middle + 2); ++i) {
        const Part &part = *m_parts[size_t(i)];
        for (const Box &box : part.boxes) {
            const QPointF p = at - QPointF(0, part.y) - box.at;
            if (p.y() < 0 || p.y() > box.height)
                continue;
            for (int l = 0; l < box.layout->lineCount(); ++l) {
                const QTextLine line = box.layout->lineAt(l);
                if (!line.naturalTextRect().contains(p))
                    continue;
                const int pos = line.xToCursor(p.x(), QTextLine::CursorOnCharacter);
                for (const auto &f : box.layout->formats())
                    if (f.format.isAnchor() && pos >= f.start && pos < f.start + f.length)
                        return f.format.anchorHref();
            }
        }
    }
    return {};
}

PageLayout::Spot PageLayout::endSpot() const
{
    for (int i = m_done; i-- > 0;)
        if (const auto &boxes = m_parts[size_t(i)]->boxes; !boxes.empty())
            return { i, int(boxes.size()) - 1, int(boxes.back().layout->text().size()) };
    return {};
}

std::pair<PageLayout::Spot, PageLayout::Spot> PageLayout::wordAt(Spot s) const
{
    if (!s.isValid())
        return { s, s };
    const QString text = m_parts[size_t(s.part)]->boxes[size_t(s.box)].layout->text();
    QTextBoundaryFinder words(QTextBoundaryFinder::Word, text);
    words.setPosition(s.offset);
    const int from = words.isAtBoundary() && s.offset < text.size() ? s.offset : int(qMax(0, words.toPreviousBoundary()));
    words.setPosition(from);
    const qsizetype to = words.toNextBoundary();
    return { { s.part, s.box, from }, { s.part, s.box, to < 0 ? int(text.size()) : int(to) } };
}

QString PageLayout::copyText(const Box &box, int from, int to)
{
    QString s = box.layout->text().sliced(from, to - from);
    for (int i = int(s.size()); i-- > 0 && !box.formulas.isEmpty();)
        if (const auto it = box.formulas.constFind(from + i); it != box.formulas.cend())
            s.replace(i, 1, *it);
    s.remove(kIsolate).remove(kEndIsolate).replace(QChar::LineSeparator, u'\n');
    return s;
}

QString PageLayout::text(Spot from, Spot to) const
{
    QString all;
    if (!from.isValid() || !(from < to))
        return all;
    int last = -1;
    bool lastInRow = false;
    for (int i = from.part; i <= to.part && i < m_done; ++i) {
        const Part &part = *m_parts[size_t(i)];
        for (int k = i == from.part ? from.box : 0; k < int(part.boxes.size()); ++k) {
            const Box &box = part.boxes[size_t(k)];
            const Spot here{ i, k, 0 };
            if (here > to)
                break;
            if (box.marker) {
                if (here > from && last >= 0) {
                    all += (last == i ? u"\n"_s : u"\n\n"_s) + copyText(box, 0, int(box.layout->text().size())) + u' ';
                    last = -1;
                }
                continue;
            }
            const int size = int(box.layout->text().size());
            const int a = i == from.part && k == from.box ? from.offset : 0, z = i == to.part && k == to.box ? to.offset : size;
            if (last >= 0)
                all += lastInRow ? u"\t"_s : last == i ? u"\n"_s : u"\n\n"_s;
            all += copyText(box, a, qMax(a, z));
            last = i;
            lastInRow = box.cell == 1;
        }
    }
    return all;
}

std::pair<PageLayout::Spot, PageLayout::Spot> PageLayout::find(const QString &text, Spot from, bool backward) const
{
    if (text.isEmpty() || !m_done)
        return {};
    std::vector<Spot> boxes;
    size_t start = 0;
    for (int i = 0; i < m_done; ++i)
        for (int k = 0; k < int(m_parts[size_t(i)]->boxes.size()); ++k) {
            if (m_parts[size_t(i)]->boxes[size_t(k)].marker)
                continue;
            if (from.isValid() && Spot{ i, k, 0 } <= from)
                start = boxes.size();
            boxes.push_back({ i, k, 0 });
        }
    const size_t n = boxes.size();
    for (size_t step = 0; step <= n && n; ++step) {
        const Spot s = boxes[(backward ? start + n * 2 - step : start + step) % n];
        const QString &all = m_parts[size_t(s.part)]->boxes[size_t(s.box)].layout->text();
        const bool here = step == 0 && from.isValid();
        qsizetype at;
        if (backward)
            at = here ? (from.offset ? all.lastIndexOf(text, from.offset - 1, Qt::CaseInsensitive) : -1) : all.lastIndexOf(text, -1, Qt::CaseInsensitive);
        else
            at = all.indexOf(text, here ? from.offset : 0, Qt::CaseInsensitive);
        if (at >= 0)
            return { { s.part, s.box, int(at) }, { s.part, s.box, int(at + text.size()) } };
    }
    return {};
}

QRectF PageLayout::rectOf(Spot s) const
{
    if (!s.isValid())
        return {};
    const Part &part = *m_parts[size_t(s.part)];
    const Box &box = part.boxes[size_t(s.box)];
    const QTextLine line = box.layout->lineForTextPosition(s.offset);
    return line.isValid() ? QRectF(box.at.x() + line.cursorToX(s.offset), part.y + box.at.y() + line.y(), 0, line.height()) : QRectF();
}
