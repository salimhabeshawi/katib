// Feeds scrambled Markdown to the parser, the layout and every export, looking for crashes
// and for pages that lose or repeat something. Usage: fuzz_export FILE.md SECONDS [SEED]
#include "export.h"
#include "pagelayout.h"
#include "theme.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QFile f(app.arguments().value(1));
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    const QString source = QString::fromUtf8(f.readAll());
    const QStringList bits{ u"\n"_s, u"\n\n"_s, u"> "_s, u"- "_s, u"  "_s, u"١. "_s, u"9) "_s, u"```\n"_s, u"|"_s, u"|---|\n"_s, u"**"_s, u"~~"_s, u"=="_s, u"`"_s, u"[^1]"_s,
        u"[^1]: "_s, u"<div dir=rtl>"_s, u"</div>"_s, u"<b>"_s, u"<img src=sample.png>"_s, u"![a](sample.png)"_s, u"[x](y)"_s, u"# "_s, u"مرحبا"_s, u"\u064e"_s, u"&#x202e;"_s, u"😀"_s, u"\t"_s, u"***\n"_s };
    auto *random = new QRandomGenerator(app.arguments().value(3, u"1"_s).toUInt());
    PageLayout::loadFonts();
    PageLayout kept;
    PageLayout::Look look;
    look.theme = &Theme::paper();
    QElapsedTimer clock;
    clock.start();
    int n = 0, bad = 0;
    QString s;
    for (; clock.elapsed() < app.arguments().value(2).toInt() * 1000; ++n) {
        if (n % 12 == 0)
            s = source.mid(random->bounded(int(source.size())), random->bounded(1500));
        for (int k = random->bounded(6); k >= 0; --k) {
            const int at = random->bounded(int(s.size()) + 1);
            random->bounded(3) ? s.insert(at, bits[random->bounded(int(bits.size()))]) : s.remove(at, random->bounded(12));
        }
        QFile last(u"fuzz-last.md"_s); // what was being tried, if this stops
        if (last.open(QIODevice::WriteOnly))
            last.write(s.toUtf8());
        last.close();
        const Markdown::Block d = Markdown::parse(s, Direction(random->bounded(3)));
        kept.setDocument(d, look);
        kept.layOut();
        PageLayout fresh;
        fresh.setDocument(d, look);
        fresh.layOut();
        bool ok = kept.height() == fresh.height();
        const double page = 300 * PageLayout::UnitsPerPoint;
        const auto pages = fresh.pages(page);
        for (int i = 0; i < pages.size(); ++i)
            ok &= pages[i].bottom - pages[i].top <= page + 1 && (!i || pages[i].top >= pages[i - 1].bottom - 1);
        const auto spot = fresh.spotAt({ double(random->bounded(4000)), double(random->bounded(9000)) });
        fresh.wordAt(spot);
        fresh.rectOf(spot);
        fresh.text(spot, fresh.endSpot());
        fresh.lineAt(random->bounded(9000));
        if (n % 5 == 0)
            ok &= !Export::pdf(d, {}, {}, {}).isEmpty() && !Export::html(d, {}, {}, {}).isEmpty() && !Export::docx(d, {}, {}, {}).isEmpty();
        if (!ok) {
            QFile::copy(u"fuzz-last.md"_s, u"fuzz-bad-%1.md"_s.arg(n));
            ++bad;
        }
    }
    delete random;
    printf("%d documents, %d wrong\n", n, bad);
    return bad != 0;
}
