// Typing and opening times with a large document. Prints milliseconds.
#include "editor.h"
#include "export.h"
#include "keys.h"
#include "preview.h"
#include <QElapsedTimer>
#include <algorithm>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString part = QStringLiteral("## عنوان الفصل\n\nهذا نص **عربي** طويل مع كلمات English ورابط [هنا](https://example.com) "
                                        "ثم يستمر السطر حتى يلتف أكثر من مرة في عمود الكتابة.\n\n- [ ] مهمة أولى\n- `code`\n\n```python\ndef f(x):\n    return 'x'  # c\n```\n\n");
    QString text;
    while (text.toUtf8().size() < 1 << 20)
        text += part.repeated(200);
    Editor e;
    e.resize(1000, 800);
    e.show();
    app.processEvents();
    QElapsedTimer t;
    t.start();
    e.openText(text);
    app.processEvents();
    printf("open %lld KB: %.1f\n", static_cast<long long>(text.toUtf8().size() / 1024), t.nsecsElapsed() / 1e6);
    for (const char *where : { "start", "middle", "end" }) {
        QTextCursor c = e.textCursor();
        const int size = e.document()->characterCount() - 1;
        c.setPosition(where[0] == 's' ? 0 : where[0] == 'm' ? size / 2 : size);
        e.setTextCursor(c);
        app.processEvents();
        QList<double> times;
        for (int i = 0; i < 200; ++i) {
            t.start();
            sendKeys(&e, i % 20 == 19 ? QStringLiteral("<CR>") : i % 5 == 4 ? QStringLiteral(" ") : QStringLiteral("م"));
            app.processEvents(); // includes painting
            times << t.nsecsElapsed() / 1e6;
        }
        std::sort(times.begin(), times.end());
        printf("key at %s: median %.2f, 95%% %.2f, worst %.2f\n", where, times[100], times[190], times.last());
    }
    t.start();
    e.setFontSize(14);
    app.processEvents();
    printf("change text size: %.1f\n", t.nsecsElapsed() / 1e6);
    t.start();
    const QString copy = e.text();
    printf("read text for saving: %.1f\n", t.nsecsElapsed() / 1e6);

    Preview preview;
    preview.resize(800, 900);
    preview.show();
    app.processEvents();
    const auto time = [&](const char *what, auto run) {
        t.start();
        run();
        printf("%s: %.1f\n", what, t.nsecsElapsed() / 1e6);
    };
    time("parse", [&] { Markdown::parse(copy); });
    time("preview, first screen", [&] { preview.setText(copy, Direction::Auto, {}); preview.repaint(); });
    time("preview, all of it", [&] { preview.layout(); });
    QString edited = copy;
    edited.insert(edited.size() / 2, QStringLiteral("م"));
    time("preview after a key", [&] { preview.setText(edited, Direction::Auto, {}); preview.repaint(); });
    time("preview scroll", [&] { preview.scrollToLine(9000); preview.repaint(); });
    time("PDF", [&] { Export::pdf(Markdown::parse(copy), {}, {}, {}); });
}
