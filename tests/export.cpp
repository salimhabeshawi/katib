// Exports a file without opening a window, or draws the preview.
// Usage: export FILE.md OUT.(pdf|html|docx|png) [WIDTH] [dark] [timing]
//        export FILE.md OUT-%1.png pages DPI
#include "export.h"
#include "pagelayout.h"
#include "preview.h"
#include "theme.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPainter>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 3)
        return 2;
    QFile in(a[1]);
    if (!in.open(QIODevice::ReadOnly))
        return 1;
    const QString text = QString::fromUtf8(in.readAll()), folder = QFileInfo(a[1]).absolutePath(), title = QFileInfo(a[1]).completeBaseName();
    QElapsedTimer clock;
    clock.start();
    const Markdown::Block document = Markdown::parse(text);
    const double parsed = double(clock.nsecsElapsed()) / 1e6;
    const PageSetup page;
    QByteArray out;
    if (a.value(3) == u"pages") { // the PDF's pages, drawn the way the preview draws
        PageLayout::loadFonts();
        PageLayout l;
        PageLayout::Look look{ page.textWidth(), page.textHeight(), double(page.fontSize), {}, &Theme::paper(), folder };
        l.setDocument(document, look);
        l.layOut();
        const double scale = a.value(4).toDouble() / 72 / PageLayout::UnitsPerPoint, margin = page.margin * 72 / 25.4 * PageLayout::UnitsPerPoint;
        int n = 0;
        for (const auto &one : l.pages(page.textHeight() * PageLayout::UnitsPerPoint)) {
            QImage image((page.size() * a.value(4).toDouble() / 72).toSize(), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter p(&image);
            p.scale(scale, scale);
            p.translate(margin, margin - one.headTop);
            if (one.headBottom > one.headTop)
                l.paint(p, one.headTop, one.headBottom);
            p.translate(0, one.headBottom - one.top);
            l.paint(p, one.top, one.bottom);
            p.end();
            image.save(a[2].arg(++n));
        }
        return 0;
    }
    if (a[2].endsWith(u".png")) {
        Theme::apply(a.contains(u"dark"_s) ? ThemeChoice::Dark : ThemeChoice::Light);
        Preview preview;
        preview.resize(a.value(3, u"900"_s).toInt(), 1000);
        preview.setText(text, Direction::Auto, folder);
        preview.show();
        const PageLayout &l = preview.layout();
        preview.resize(preview.width(), int(l.height() / l.width() * page.textWidth() * 96 / 72) + 100);
        QApplication::processEvents();
        return preview.grab().save(a[2]) ? 0 : 1;
    }
    out = a[2].endsWith(u".pdf") ? Export::pdf(document, page, title, folder) : a[2].endsWith(u".docx") ? Export::docx(document, page, title, folder)
                                                                                                          : Export::html(document, page, title, folder);
    if (a.contains(u"timing"_s))
        printf("parse %.1f ms, export %.1f ms\n", parsed, double(clock.nsecsElapsed()) / 1e6 - parsed);
    QFile f(a[2]);
    return !out.isEmpty() && f.open(QIODevice::WriteOnly) && f.write(out) == out.size() ? 0 : 1;
}
