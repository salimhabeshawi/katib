#include "data.h"
#include "editor.h"
#include "keys.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>

using namespace Qt::StringLiterals;

class TestVim : public QObject
{
    Q_OBJECT
private slots:
    void commands_data()
    {
        QTest::addColumn<QString>("start"); // | marks the cursor
        QTest::addColumn<QString>("keys");
        QTest::addColumn<QString>("result");
        const auto row = [](const char *n, const QString &a, const QString &b, const QString &c) { QTest::newRow(n) << a << b << c; };
        row("2dd", u"|a\nb\nc"_s, u"2dd"_s, u"|c"_s);
        row("d2d", u"|a\nb\nc"_s, u"d2d"_s, u"|c"_s);
        row("dd last", u"a\n|b"_s, u"dd"_s, u"|a"_s);
        row("dd only", u"|a"_s, u"dd"_s, u"|"_s);
        row("cc", u"a|a\nb"_s, u"ccx<Esc>"_s, u"|x\nb"_s);
        row("yyp last", u"a\n|b"_s, u"yyp"_s, u"a\nb\n|b"_s);
        row("yyP", u"a\n|b"_s, u"yyP"_s, u"a\n|b\nb"_s);
        row("1G", u"a\nb\n|c"_s, u"1G"_s, u"|a\nb\nc"_s);
        row("ee", u"|one two"_s, u"ee"_s, u"one tw|o"_s);
        row("cw keeps space", u"|one two"_s, u"cwx<Esc>"_s, u"|x two"_s);
        row("dd undo", u"|a\nb"_s, u"ddu"_s, u"|a\nb"_s);
        row("3x", u"|abc"_s, u"3x"_s, u"|"_s);
        row("block insert", u"|ab\ncd\nef"_s, u"<C-v>jjI- <Esc>"_s, u"|- ab\n- cd\n- ef"_s);
        row("V d", u"|a\nb\nc"_s, u"Vjd"_s, u"|c"_s);
        row("j on short", u"abc|\nd"_s, u"j"_s, u"abc\n|d"_s);
        row("jj leaves insert", u"|ab"_s, u"ixjjx"_s, u"|ab"_s);
        row("replace mode", u"|abc"_s, u"Rxy<Esc>"_s, u"x|yc"_s);
        // On an Arabic keyboard
        row("arabic dd", u"|a\nb"_s, u"يي"_s, u"|b"_s);
        row("arabic 2dd", u"|a\nb\nc"_s, u"٢يي"_s, u"|c"_s);
        row("arabic yyp", u"|a"_s, u"غغح"_s, u"a\n|a"_s);
        row("arabic insert", u"|ب"_s, u"هتت<Esc>"_s, u"ت|تب"_s);
        row("arabic find keeps the letter", u"|كتاب"_s, u"با"_s, u"كت|اب"_s);
        row("arabic replace", u"|كتاب"_s, u"قن"_s, u"|نتاب"_s);
        row("arabic word", u"|كتاب جديد"_s, u"يص"_s, u"|جديد"_s);
        // Together with Katib's own typing help
        row("o goes on with the list", u"|- one\n- two"_s, u"ox<Esc>"_s, u"- one\n- |x\n- two"_s);
        row("o goes on with an arabic list", u"|١. اول"_s, u"oب<Esc>"_s, u"١. اول\n٢. |ب"_s);
        row("repeat a typed list item", u"|- a"_s, u"A<CR>b<Esc>."_s, u"- a\n- b\n- |b"_s);
        row("pairs in a macro", u"|x\nx"_s, u"qacw(y<Esc>jq@a"_s, u"(y)\n(|y)"_s);
        row("emphasis object", u"a **bo|ld** b"_s, u"ci*x<Esc>"_s, u"a **|x** b"_s);
        row("one undo for a whole change", u"|one two"_s, u"cwthree<CR>four<Esc>u"_s, u"|one two"_s);
        row("one undo for a substitution", u"|a\na\na"_s, u":%s/a/b/<CR>u"_s, u"|a\na\na"_s);
        row("one undo for a macro step", u"|a b c"_s, u"xx3.u"_s, u"|b c"_s);
        row("arabic search", u"|هذا كتاب جديد"_s, u"/كتاب<CR>"_s, u"هذا |كتاب جديد"_s);
        row("arabic substitute", u"|كتاب كتاب"_s, u":s/كتاب/قلم/g<CR>"_s, u"|قلم قلم"_s);
        row("arabic numbers count up", u"|١٩"_s, u"<C-a>"_s, u"٢|٠"_s);
        row("ask before each one", u"|a a a"_s, u":s/a/b/gc<CR>yny"_s, u"b a |b"_s);
        row("ask, then all", u"|a a a"_s, u":s/a/b/gc<CR>na"_s, u"a b |b"_s);
        row("map", u"|a b"_s, u":nmap Q dw<CR>Q"_s, u"|b"_s);
        row("map in insert mode", u"|"_s, u":inoremap kk <lt>Esc><CR>iakkx"_s, u"|"_s);
        row("filter through a command", u"|b\na"_s, u":%!sort<CR>"_s, u"|a\nb"_s);
        row("filter arabic text", u"|نص عربي، é\nword"_s, u":1!sort<CR>"_s, u"|نص عربي، é\nword"_s); // systems sort it differently
        row("failing command keeps the text", u"|b\na"_s, u":%!false<CR>"_s, u"|b\na"_s);
        row("gq", u"|aa bb cc"_s, u":set tw=5<CR>gqq"_s, u"aa bb\n|cc"_s);
        row("unknown keys do nothing", u"|ab"_s, u"zq&"_s, u"|ab"_s);
        row("backspace does not edit", u"ab|c"_s, u"<BS><BS><CR>"_s, u"|abc"_s);
    }
    void commands()
    {
        QFETCH(QString, start); QFETCH(QString, keys); QFETCH(QString, result);
        const int at = int(start.indexOf(u'|'));
        Editor e;
        e.resize(900, 600);
        e.openText(start.remove(at, 1));
        QTextCursor c = e.textCursor();
        c.setPosition(at);
        e.setTextCursor(c);
        e.vim()->setEnabled(true);
        sendKeys(&e, keys);
        QString t = e.text();
        QCOMPARE(t.insert(e.textCursor().position(), u'|'), result);
    }
    // Results recorded from Neovim by vim_compare.py --save.
    void likeNeovim()
    {
        QFile f(testFolder() + QStringLiteral("/vim_cases.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonArray texts = all[u"texts"].toArray(), cases = all[u"cases"].toArray();
        QVERIFY(cases.size() > 1000);
        for (const QJsonValue &v : cases) {
            const QString text = texts[v[0].toInt()].toString(), keys = v[3].toString();
            Editor e;
            e.resize(1600, 1400);
            e.setDirection(Direction::Ltr);
            e.setSmartTyping(false);
            e.openText(text);
            QTextCursor c = e.textCursor();
            c.setPosition(e.document()->findBlockByNumber(v[1].toInt()).position() + v[2].toInt());
            e.setTextCursor(c);
            e.vim()->setEnabled(true);
            e.vim()->type(Vim::keysFromNotation(keys));
            e.vim()->finishPending();
            const auto where = [&](int line, int col) { return u"%1 at %2:%3 of %4 -> %5:%6"_s.arg(keys).arg(v[1].toInt()).arg(v[2].toInt()).arg(v[0].toInt()).arg(line).arg(col); };
            QCOMPARE(where(e.textCursor().blockNumber(), e.textCursor().positionInBlock()), where(v[5].toInt(), v[6].toInt()));
            QCOMPARE(keys + e.text(), keys + (v[4].isNull() ? text : v[4].toString()));
        }
    }
    void singleJIsTyped()
    {
        Editor e;
        e.vim()->setEnabled(true);
        sendKeys(&e, u"ij"_s);
        QTRY_COMPARE(e.text(), u"j"_s);
        sendKeys(&e, u"ja"_s);
        QCOMPARE(e.text(), u"jja"_s);
    }
    void lamAlefIsB()
    {
        Editor e;
        e.openText(u"one two"_s);
        QTextCursor c = e.textCursor();
        c.movePosition(QTextCursor::End);
        e.setTextCursor(c);
        e.vim()->setEnabled(true);
        QKeyEvent k(QEvent::KeyPress, 0, Qt::NoModifier, u"لا"_s);
        QApplication::sendEvent(&e, &k);
        QCOMPARE(e.textCursor().position(), 4);
    }
    void leftIsLeftInArabic()
    {
        Editor e;
        e.openText(u"كتاب"_s);
        e.vim()->setEnabled(true);
        sendKeys(&e, u"h"_s); // on, since the line starts at the right
        QCOMPARE(e.textCursor().position(), 1);
        sendKeys(&e, u"l"_s);
        QCOMPARE(e.textCursor().position(), 0);
    }
    void wordsFromAnInputMethodRepeat()
    {
        Editor e;
        e.vim()->setEnabled(true);
        sendKeys(&e, u"i"_s);
        QInputMethodEvent commit;
        commit.setCommitString(u"سلام "_s);
        QApplication::sendEvent(&e, &commit);
        sendKeys(&e, u"<Esc>A<Esc>u<C-r>"_s);
        QCOMPARE(e.text(), u"سلام "_s);
        sendKeys(&e, u"0iك<Esc>."_s);
        QCOMPARE(e.text(), u"ككسلام "_s);
    }
    void settingsFile()
    {
        QTemporaryDir d;
        QFile f(d.filePath(u"vimrc"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("\" mine\nset relativenumber ignorecase\nnnoremap <silent> gl $\nset nonsense\n");
        f.close();
        Editor e;
        e.openText(u"abc ABC"_s);
        e.vim()->setEnabled(true);
        QVERIFY(e.vim()->source(f.fileName()).endsWith(u"lines: 4"_s));
        QVERIFY(e.vim()->relativeNumbers());
        sendKeys(&e, u"gl"_s);
        QCOMPARE(e.textCursor().position(), 6);
    }
    void selectionAndMatches()
    {
        Editor e;
        e.resize(600, 400);
        e.openText(u"one two one"_s);
        e.vim()->setEnabled(true);
        sendKeys(&e, u"viw"_s);
        QCOMPARE(e.vim()->selection(), (QList<std::pair<int, int>>{ { 0, 3 } }));
        sendKeys(&e, u"<Esc>/one<CR>"_s);
        QCOMPARE(e.extraSelections().size(), 3); // the line and two matches
        sendKeys(&e, u":noh<CR>"_s);
        QCOMPARE(e.extraSelections().size(), 1);
    }
    void openingAFileResets()
    {
        Editor e;
        e.vim()->setEnabled(true);
        sendKeys(&e, u"i"_s);
        e.openText(u"x"_s);
        QCOMPARE(e.vim()->label(), u"NORMAL"_s);
    }
};
QTEST_MAIN(TestVim)
#include "test_vim.moc"
