// How often transliteration finds the word that was meant.
// Usage: check_arabish PAIRS, with lines of "latin arabic". Prints the misses.
#include "arabish.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    Arabish arabish(folder.path());
    QFile f(app.arguments().value(1));
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    QElapsedTimer clock;
    clock.start();
    arabish.candidates(QStringLiteral("a"));
    printf("first word %.1f ms\n", clock.nsecsElapsed() / 1e6);
    int n = 0, first = 0, any = 0;
    double slowest = 0, total = 0;
    while (!f.atEnd()) {
        const QStringList pair = QString::fromUtf8(f.readLine()).simplified().split(u' ');
        if (pair.size() != 2)
            continue;
        clock.start();
        const QStringList all = arabish.candidates(pair[0]);
        const double ms = clock.nsecsElapsed() / 1e6;
        slowest = qMax(slowest, ms);
        total += ms;
        ++n;
        first += all.value(0) == pair[1];
        any += all.contains(pair[1]);
        if (all.value(0) != pair[1])
            printf("%-14s %s %s: %s\n", qPrintable(pair[0]), all.contains(pair[1]) ? "later " : "ABSENT", qPrintable(pair[1]), qPrintable(all.join(u' ')));
    }
    printf("%d words: first %.0f%%, among the choices %.0f%%; %.2f ms each, slowest %.2f\n", n, 100. * first / n, 100. * any / n, total / n, slowest);
}
