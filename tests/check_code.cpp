// Checks that code with Arabic in it is drawn in order, in the preview and in the editor.
// Only true with the Qt from tools/build-qt.sh, which has no Qt Test, so this stands alone.
#include "editor.h"
#include "pagelayout.h"
#include "theme.h"
#include <QApplication>
#include <QTextBlock>
#include <QTextLayout>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    int bad = 0;
    // The edges of these must stand in this order from left to right. Where the direction
    // changes, a position has two edges, so those are left out.
    const QString code = u"print(greet(\"سالم\", 3))"_s;
    const QList<int> order{ int(code.indexOf(u'"')), int(code.indexOf(u'م')), int(code.indexOf(u',')), int(code.indexOf(u'3')), int(code.indexOf(u')')) };
    const auto check = [&](const char *what, QTextLayout *layout) {
        double last = -1;
        for (int i : order) {
            const QTextLine line = layout->lineAt(0);
            const double x = line.cursorToX(i);
            if (x < last - 0.1) {
                printf("%s: character %d is out of place (%.1f after %.1f)\n", what, i, x, last);
                ++bad;
                return;
            }
            last = x;
        }
        printf("%s: right\n", what);
    };
    for (const QString &language : { u"python"_s, QString() }) {
        const QString md = u"```"_s + language + u"\n"_s + code + u"\n```"_s;
        Editor e;
        e.resize(900, 600);
        e.openText(md);
        e.show();
        app.processEvents();
        QTextBlock b = e.document()->findBlockByNumber(1);
        check("editor", b.layout());
        QTextCursor c(b);
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertText(u" "_s);
        c.deletePreviousChar();
        e.grab();
        check("editor after typing", b.layout());
        PageLayout page;
        PageLayout::Look look;
        look.theme = &Theme::paper();
        page.setDocument(Markdown::parse(md), look);
        page.layOut();
        double last = -1;
        bool right = true;
        for (int i : order) {
            const double x = page.rectOf({ 0, 0, i }).x();
            right &= x >= last - 0.1;
            last = x;
        }
        printf("preview: %s\n", right ? "right" : "out of place");
        bad += !right;
    }
    return bad != 0;
}
