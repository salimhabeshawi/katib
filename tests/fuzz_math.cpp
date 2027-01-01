// Sets scrambled formulas and writes them for HTML and Word, to find crashes and long waits.
// Usage: fuzz_math SECONDS [SEED]
#include "mathtext.h"
#include "pagelayout.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QRandomGenerator>
#include <QXmlStreamReader>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    PageLayout::loadFonts();
    const QStringList parts = QStringLiteral("\\frac { } { } \\sqrt [ ] ^ _ ' & \\\\ \\left ( \\right ) \\middle | \\begin{pmatrix} \\end{pmatrix} \\begin{cases} \\end{cases} \\begin{aligned} \\end{aligned} "
        "\\begin{array}{c|c} \\end{array} \\sum \\int \\lim \\limits \\hat \\widehat \\overline \\underbrace \\overbrace \\text{abc} \\text{نص} س ٢ x 12.5 + - = , \\alpha \\mathbb \\mathcal \\binom \\big \\Bigg \\not \\cancel "
        "\\boxed \\color{red} \\textcolor{blue} \\displaystyle \\overset \\xrightarrow \\substack \\operatorname{f} \\pmod \\hspace{1em} \\phantom \\tag{1} \\foo \\ ~ % $ # 😀 \\{ \\| \\. \u0001").split(u' ', Qt::SkipEmptyParts);
    const qint64 most = app.arguments().value(1, QStringLiteral("10")).toInt() * 1000;
    QRandomGenerator random(app.arguments().value(2, QStringLiteral("1")).toUInt());
    QImage image(400, 200, QImage::Format_RGB32);
    QElapsedTimer all, one;
    all.start();
    int n = 0, bad = 0;
    double slowest = 0;
    const auto check = [&](const QString &tex) {
        one.start();
        for (bool display : { true, false }) {
            const auto box = MathText::layOut(tex, 20, display, {});
            QPainter p(&image);
            box->paint(p, { 10, 100 }, Qt::black);
            if (!(box->width >= 0 && box->width < 1e7 && box->ascent > -1e6 && box->ascent < 1e7 && box->descent < 1e7))
                ++bad, printf("odd size: %s\n", qPrintable(tex));
        }
        const QString html = MathText::mathml(tex, true), word = QStringLiteral("<x xmlns:m='m' xmlns:w='w'>") + MathText::omml(tex) + QStringLiteral("</x>");
        for (const QString &s : { html, word }) {
            QXmlStreamReader xml(s);
            while (!xml.atEnd())
                xml.readNext();
            if (xml.hasError() && !tex.contains(QChar(1)))
                ++bad, printf("not XML (%s): %s\n", qPrintable(xml.errorString()), qPrintable(tex));
        }
        ++n;
        if (const double ms = one.nsecsElapsed() / 1e6; ms > slowest)
            slowest = ms;
    };
    for (const QString &s : { QStringLiteral("\\sqrt"), QStringLiteral("{"), QStringLiteral("x^"), QStringLiteral("\\left(a\\middle|"), QStringLiteral("\\frac{"), QStringLiteral("\\begin{matrix}a&"), QStringLiteral("&"), QStringLiteral("\\begin{matrix}&\\\\"), QStringLiteral("\\hat") })
        check(s.repeated(3000));
    check(QStringLiteral("\\begin{matrix}") + QStringLiteral("&").repeated(3000) + QStringLiteral("\\\\").repeated(3000));
    printf("long ones: slowest %.0f ms\n", slowest);
    slowest = 0;
    while (all.elapsed() < most) {
        QString tex;
        for (int k = random.bounded(1, 40); k > 0; --k)
            tex += parts[random.bounded(int(parts.size()))] + (random.bounded(3) ? QString() : QStringLiteral(" "));
        check(tex);
    }
    printf("%d formulas, %d wrong, slowest %.1f ms\n", n, bad, slowest);
    return bad ? 1 : 0;
}
