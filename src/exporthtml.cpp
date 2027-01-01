#include "codelexer.h"
#include "export.h"
#include "mathtext.h"
#include "pagelayout.h"
#include "theme.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

using namespace Qt::StringLiterals;
using Markdown::Block;

namespace {

class Writer
{
public:
    explicit Writer(const QString &folder) : m_folder(folder) {}
    QString out;

    void children(const Block &b, bool tight = false)
    {
        for (const Block &c : b.children)
            block(c, b.rtl, tight);
    }

private:
    // Text is only marked with a direction where it differs from what surrounds it.
    static QString dir(const Block &b, bool outer) { return b.rtl == outer ? QString() : b.rtl ? u" dir=\"rtl\""_s : u" dir=\"ltr\""_s; }
    static QString align(const Block &b)
    {
        static const QString names[] = { {}, u" style=\"text-align:left\""_s, u" style=\"text-align:center\""_s, u" style=\"text-align:right\""_s };
        return names[qBound(0, b.align, 3)];
    }

    // Pictures go into the file itself, so it can be sent to someone on its own.
    QString source(const QString &url) const
    {
        if (url.startsWith(u"data:") || (url.contains(u"://") && !url.startsWith(u"file://")))
            return url;
        const QString path = QDir(m_folder).absoluteFilePath(url.startsWith(u"file://") ? QUrl(url).toLocalFile() : QUrl::fromPercentEncoding(url.toUtf8()));
        static const QHash<QString, QString> types{ { u"png"_s, u"png"_s }, { u"jpg"_s, u"jpeg"_s }, { u"jpeg"_s, u"jpeg"_s }, { u"gif"_s, u"gif"_s },
            { u"webp"_s, u"webp"_s }, { u"svg"_s, u"svg+xml"_s }, { u"avif"_s, u"avif"_s }, { u"bmp"_s, u"bmp"_s } };
        const QString type = types.value(QFileInfo(path).suffix().toLower());
        QFile f(path);
        if (type.isEmpty() || !f.open(QIODevice::ReadOnly))
            return url;
        return u"data:image/"_s + type + u";base64,"_s + QString::fromLatin1(f.readAll().toBase64());
    }

    static QString size(const Markdown::Target &t)
    {
        QString s;
        if (t.width)
            s += t.width < 0 ? u"width:%1%;"_s.arg(-t.width * 100) : u"width:%1px;"_s.arg(t.width);
        if (t.height)
            s += u"height:%1px;"_s.arg(t.height);
        return s.isEmpty() ? s : u" style=\"%1\""_s.arg(s);
    }

    static QString safe(const QString &url) // a document cannot run scripts
    {
        const QString scheme = QUrl(url.trimmed()).scheme().toLower();
        return scheme == u"javascript" || scheme == u"vbscript" || scheme == u"data" ? QString() : url;
    }

    void text(const Block &b)
    {
        static constexpr std::pair<int, const char *> tags[] = { { Markdown::Bold, "strong" }, { Markdown::Italic, "em" }, { Markdown::Strike, "del" },
            { Markdown::Underline, "u" }, { Markdown::Marked, "mark" }, { Markdown::Super, "sup" }, { Markdown::Sub, "sub" }, { Markdown::Code, "code" } };
        int at = 0, link = -1;
        for (const Markdown::Run &r : b.runs) {
            const QString s = b.text.sliced(at, r.length);
            at += r.length;
            if (r.link != link) {
                if (link >= 0)
                    out += u"</a>"_s;
                link = r.link;
                if (link >= 0) {
                    const Markdown::Target &t = b.targets[link];
                    const bool isAddress = s.contains(u"://") || s.contains(u'@');
                    out += u"<a href=\""_s + safe(t.url).toHtmlEscaped() + u'"' + (t.title.isEmpty() ? QString() : u" title=\""_s + t.title.toHtmlEscaped() + u'"')
                        + (isAddress ? u" dir=\"ltr\">"_s : u">"_s);
                }
            }
            for (const auto &[style, tag] : tags)
                if (r.style & style)
                    out += u'<' + QLatin1StringView(tag) + (style == Markdown::Code ? u" dir=\"ltr\">"_s : u">"_s);
            if (r.style & Markdown::Math) {
                formulas = true;
                out += MathText::mathml(b.targets[r.image].url, r.style & Markdown::Display);
            } else if (r.image >= 0) {
                const Markdown::Target &t = b.targets[r.image];
                out += u"<img src=\""_s + source(t.url).toHtmlEscaped() + u"\" alt=\""_s + t.alt.toHtmlEscaped() + u'"'
                    + (t.title.isEmpty() ? QString() : u" title=\""_s + t.title.toHtmlEscaped() + u'"') + size(t) + u'>';
            } else {
                out += s.toHtmlEscaped().replace(QChar::LineSeparator, u"<br>\n"_s);
            }
            for (auto it = std::rbegin(tags); it != std::rend(tags); ++it)
                if (r.style & it->first)
                    out += u"</"_s + QLatin1StringView(it->second) + u'>';
        }
        if (link >= 0)
            out += u"</a>"_s;
    }

    void wrapped(const QString &tag, const QString &attributes, const Block &b)
    {
        out += u'<' + tag + attributes + u">\n"_s;
        children(b);
        out += u"</"_s + tag + u">\n"_s;
    }

    void block(const Block &b, bool outer, bool tight)
    {
        const QString d = dir(b, outer);
        switch (b.type) {
        case Block::Paragraph:
            if (tight && d.isEmpty() && !b.align) {
                text(b);
                out += u'\n';
                break;
            }
            out += u"<p"_s + d + align(b) + u'>';
            text(b);
            out += u"</p>\n"_s;
            break;
        case Block::Heading: {
            const QString tag = u'h' + QString::number(b.level);
            out += u'<' + tag + u" id=\""_s + b.info.toHtmlEscaped() + u'"' + d + align(b) + u'>';
            text(b);
            out += u"</"_s + tag + u">\n"_s;
            break;
        }
        case Block::CodeBlock:
            code(b);
            break;
        case Block::Quote:
            wrapped(u"blockquote"_s, d, b);
            break;
        case Block::Note: {
            static const QHash<QString, QString> arabic{ { u"note"_s, u"ملاحظة"_s }, { u"tip"_s, u"نصيحة"_s }, { u"important"_s, u"مهم"_s }, { u"warning"_s, u"تحذير"_s }, { u"caution"_s, u"تنبيه"_s } };
            const QString kind = b.info.toLower();
            out += u"<div class=\"note "_s + kind.toHtmlEscaped() + u'"' + d + u"><p class=\"label\">"_s
                + (b.rtl ? arabic.value(kind) : kind.left(1).toUpper() + kind.mid(1)).toHtmlEscaped() + u"</p>\n"_s;
            children(b);
            out += u"</div>\n"_s;
            break;
        }
        case Block::List: {
            const QString tag = b.ordered ? u"ol"_s : u"ul"_s;
            QString a = d;
            if (b.ordered && b.start != 1)
                a += u" start=\"%1\""_s.arg(b.start);
            if (b.ordered && b.digits)
                a += b.digits == 1 ? u" style=\"list-style-type:arabic-indic\""_s : u" style=\"list-style-type:persian\""_s;
            out += u'<' + tag + a + u">\n"_s;
            for (const Block &c : b.children) {
                out += u"<li"_s + (c.task ? u" class=\"task\""_s : QString()) + dir(c, b.rtl) + u'>';
                if (c.task)
                    out += c.checked ? u"<input type=\"checkbox\" disabled checked> "_s : u"<input type=\"checkbox\" disabled> "_s;
                children(c, !b.loose);
                if (out.endsWith(u'\n'))
                    out.chop(1);
                out += u"</li>\n"_s;
            }
            out += u"</"_s + tag + u">\n"_s;
            break;
        }
        case Block::Table: {
            out += u"<div class=\"table\"><table"_s + d + u">\n"_s;
            bool body = false;
            for (const Block &row : b.children) {
                if (!row.level && !body) {
                    out += u"<tbody>\n"_s;
                    body = true;
                } else if (row.level) {
                    out += u"<thead>\n"_s;
                }
                out += u"<tr>"_s;
                const QString tag = row.level ? u"th"_s : u"td"_s;
                for (const Block &cell : row.children) {
                    Block c = cell;
                    if (!c.align && c.rtl != b.rtl) // it stays on the table's side
                        c.align = b.rtl ? 3 : 1;
                    out += u'<' + tag + dir(c, b.rtl) + align(c) + u'>';
                    text(c);
                    out += u"</"_s + tag + u'>';
                }
                out += u"</tr>\n"_s;
                if (row.level)
                    out += u"</thead>\n"_s;
            }
            if (body)
                out += u"</tbody>\n"_s;
            out += u"</table></div>\n"_s;
            break;
        }
        case Block::Rule:
            out += u"<hr>\n"_s;
            break;
        case Block::Footnotes: {
            out += u"<section class=\"footnotes\""_s + d + u">\n<ol>\n"_s;
            for (const Block &f : b.children) {
                out += u"<li id=\"fn-%1\" value=\"%1\""_s.arg(f.level) + dir(f, b.rtl) + u'>';
                children(f, f.children.size() == 1);
                out += u"</li>\n"_s;
            }
            out += u"</ol>\n</section>\n"_s;
            break;
        }
        default:
            children(b);
        }
    }

    void code(const Block &b)
    {
        static const char *names[] = { "k", "s", "c", "n", "m" };
        out += u"<pre dir=\"ltr\"><code"_s + (b.info.isEmpty() ? QString() : u" class=\"language-"_s + b.info.toHtmlEscaped() + u'"') + u'>';
        const int language = Code::languageId(b.info);
        int state = 0;
        const QStringList lines = (b.text.endsWith(u'\n') ? b.text.chopped(1) : b.text).split(u'\n');
        for (const QString &line : lines) {
            int at = 0;
            const QList<Code::Span> tokens = language ? Code::lexLine(line, language, state) : QList<Code::Span>();
            const QList<Code::Stretch> arabic = Code::arabicStretches(line, tokens);
            const auto part = [&](int from, int to) {
                for (const Code::Stretch &s : arabic) {
                    if (s.start < from || s.end > to)
                        continue;
                    out += line.sliced(from, s.start - from).toHtmlEscaped() + u"<bdi>"_s + line.sliced(s.start, s.end - s.start).toHtmlEscaped() + u"</bdi>"_s;
                    from = s.end;
                }
                out += line.sliced(from, to - from).toHtmlEscaped();
            };
            for (const Code::Span &s : tokens) {
                part(at, s.start);
                out += u"<span class=\""_s + QLatin1StringView(names[int(s.token)]) + u"\">"_s;
                at = s.start + s.length;
                part(s.start, at);
                out += u"</span>"_s;
            }
            part(at, int(line.size()));
            out += u'\n';
        }
        out += u"</code></pre>\n"_s;
    }

    QString m_folder;

public:
    bool formulas = false;
};

QString colours(const Theme &t)
{
    const std::pair<const char *, QColor> all[] = { { "page", t.page }, { "panel", t.panel }, { "border", t.border }, { "text", t.text }, { "muted", t.muted },
        { "accent", t.accent }, { "found", t.found }, { "error", t.error }, { "code", t.code }, { "code-text", t.codeText }, { "k", t.keyword }, { "s", t.string },
        { "c", t.comment }, { "n", t.name }, { "m", t.number } };
    QString s;
    for (const auto &[name, colour] : all)
        s += u"--"_s + QLatin1StringView(name) + u':' + colour.name() + u';';
    return s;
}

}

QByteArray Export::html(const Block &document, const PageSetup &page, const QString &title, const QString &folder)
{
    Writer w(folder);
    w.children(document);
    QString css = uR"(
*{box-sizing:border-box}
body{margin:0 auto;max-width:42em;padding:3em 1.4em 5em;background:var(--page);color:var(--text);font:1rem/1.75 @fontIBM Plex Sans Arabic","Vazirmatn","Noto Sans Arabic","Segoe UI",system-ui,sans-serif;overflow-wrap:anywhere}
h1,h2,h3,h4,h5,h6{line-height:1.45;margin:1.5em 0 .5em}
h1{font-size:1.9em}h2{font-size:1.5em}h3{font-size:1.25em}h4{font-size:1.1em}h5{font-size:1em}h6{font-size:.92em;color:var(--muted)}
body>:first-child{margin-top:0}
p,ul,ol,pre,blockquote,.table,.note{margin:.85em 0}
ul,ol{padding:0;padding-inline-start:1.7em}
li{margin:.2em 0}li[dir]{margin-inline:1.7em -1.7em}li::marker{color:var(--muted)}li>ul,li>ol{margin:.2em 0}
a{color:var(--accent);text-decoration:none}a:hover{text-decoration:underline}
img{max-width:100%;height:auto;vertical-align:middle}
code{font:.87em/1.6 "JetBrains Mono","Cascadia Mono",Consolas,ui-monospace,monospace;background:var(--code);color:var(--code-text);border-radius:.3em;padding:.12em .3em;font-variant-ligatures:none}
pre{background:var(--code);border-radius:.5em;padding:.75em .95em;text-align:left;white-space:pre-wrap}
pre code{background:none;padding:0}
.k{color:var(--k)}.s{color:var(--s)}.c{color:var(--c)}.n{color:var(--n)}.m{color:var(--m)}
blockquote,.note{border-inline-start:.2em solid var(--border);padding-inline-start:.95em;margin-inline:0}
blockquote{color:var(--muted)}
.label{font-weight:700;margin:0}.label+p{margin-top:0}
.note{border-color:var(--accent)}.note .label{color:var(--accent)}
.tip{border-color:var(--s)}.tip .label{color:var(--s)}
.important{border-color:var(--k)}.important .label{color:var(--k)}
.warning{border-color:var(--m)}.warning .label{color:var(--m)}
.caution{border-color:var(--error)}.caution .label{color:var(--error)}
.table{overflow-x:auto}table{border-collapse:collapse;width:100%}
th,td{border-bottom:1px solid var(--border);padding:.4em .65em;text-align:start;vertical-align:top;overflow-wrap:break-word}th{background:var(--panel)}
hr{border:0;border-top:1px solid var(--border);margin:1.6em 0}
mark{background:var(--found);color:inherit}
.task{list-style:none}.task input{margin:0;margin-inline:-1.45em .5em;vertical-align:middle}
.footnotes{margin-top:2em;border-top:1px solid var(--border);font-size:.88em;color:var(--muted)}
sup,sub{line-height:0}
math{font-family:"Katib Math","STIX Two Math","Cambria Math","Latin Modern Math",math;font-size:1.08em}math[display=block]{overflow-x:auto;overflow-y:hidden;padding:.2em 0}mtext{font-family:"IBM Plex Sans Arabic","Noto Sans Arabic","Segoe UI",system-ui,sans-serif}
@media print{body{max-width:none;padding:0}pre,tr,img{break-inside:avoid}h1,h2,h3,h4,h5,h6{break-after:avoid}}
)"_s;
    css.replace(u"@font"_s, page.font.isEmpty() ? u"\""_s : u'"' + QString(page.font).remove(u'"').remove(u'<') + u"\",\""_s);
    if (w.formulas) // few computers have a font for them
        if (QFile f(u":/fonts/STIXTwoMath.ttf"_s); f.open(QIODevice::ReadOnly))
            css += u"@font-face{font-family:\"Katib Math\";src:url(data:font/ttf;base64,"_s + QString::fromLatin1(f.readAll().toBase64()) + u")}\n"_s;
    Theme dark = Theme::dark();
    const QString html = u"<!DOCTYPE html>\n<html lang=\"%1\" dir=\"%2\">\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
        "<title>"_s.arg(document.rtl ? u"ar"_s : u"en"_s, document.rtl ? u"rtl"_s : u"ltr"_s)
        + title.toHtmlEscaped() + u"</title>\n<style>\n:root{color-scheme:light dark;"_s + colours(Theme::paper()) + u"}\n@media (prefers-color-scheme:dark){:root{"_s
        + colours(dark) + u"}}"_s + css + u"</style>\n</head>\n<body>\n"_s + w.out + u"</body>\n</html>\n"_s;
    return html.toUtf8();
}
