// Runs Vim keys from a JSON file and prints the results. See vim_compare.py.
#include "editor.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QFile f(app.arguments().at(1));
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        Editor e;
        e.resize(1600, 1400);
        e.setDirection(Direction::Ltr);
        e.setSmartTyping(false);
        e.openText(v[u"text"].toString());
        QTextCursor c = e.textCursor();
        c.setPosition(e.document()->findBlockByNumber(v[u"line"].toInt()).position() + v[u"col"].toInt());
        e.setTextCursor(c);
        e.vim()->setEnabled(true);
        e.vim()->type(Vim::keysFromNotation(v[u"keys"].toString()));
        e.vim()->finishPending();
        const QTextCursor now = e.textCursor();
        const QJsonObject out{ { QStringLiteral("text"), e.text() }, { QStringLiteral("line"), now.blockNumber() },
                                { QStringLiteral("col"), now.positionInBlock() }, { QStringLiteral("reg"), e.vim()->registerText(u'"') } };
        printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
        fflush(stdout);
    }
}
