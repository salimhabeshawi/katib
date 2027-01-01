#include "editor.h"
#include "editorlayout.h"
#include "keys.h"
#include <QTest>
#include <QTextBlock>
#include <QTextLayout>

using namespace Qt::StringLiterals;

class TestEditor : public QObject
{
    Q_OBJECT
    static QString type(const QString &start, const QString &keys, int at = -1)
    {
        Editor e;
        e.resize(900, 600);
        e.openText(start);
        QTextCursor c = e.textCursor();
        at < 0 ? void(c.movePosition(QTextCursor::End)) : c.setPosition(at);
        e.setTextCursor(c);
        sendKeys(&e, keys);
        QString t = e.text();
        return t.insert(e.textCursor().position(), u'|');
    }
private slots:
    void typing_data()
    {
        QTest::addColumn<QString>("start");
        QTest::addColumn<QString>("keys");
        QTest::addColumn<QString>("result");
        const auto row = [](const char *n, const QString &a, const QString &b, const QString &c) { QTest::newRow(n) << a << b << c; };
        row("bullet", u"- one"_s, u"<CR>two"_s, u"- one\n- two|"_s);
        row("bullet typed", u""_s, u"- one<CR>two"_s, u"- one\n- two|"_s);
        row("star bullet", u""_s, u"* one"_s, u"* one|"_s);
        row("ordered", u"9. x"_s, u"<CR>"_s, u"9. x\n10. |"_s);
        row("arabic digits", u"٩. نص"_s, u"<CR>"_s, u"٩. نص\n١٠. |"_s);
        row("persian digits", u"۱. متن"_s, u"<CR>"_s, u"۱. متن\n۲. |"_s);
        row("checklist", u"- [x] done"_s, u"<CR>"_s, u"- [x] done\n- [ ] |"_s);
        row("end list", u"- a\n- "_s, u"<CR>"_s, u"- a\n|"_s);
        row("backspace marker", u"- a\n- "_s, u"<BS>"_s, u"- a\n|"_s);
        row("backspace nested", u"  - "_s, u"<BS>"_s, u"|"_s);
        row("quote", u"> سطر"_s, u"<CR>"_s, u"> سطر\n> |"_s);
        row("end quote", u"> a\n> "_s, u"<CR>"_s, u"> a\n|"_s);
        row("bold", u""_s, u"**عريض** x"_s, u"**عريض** x|"_s);
        row("bold later", u"a "_s, u"**b** c"_s, u"a **b** c|"_s);
        row("italic at start", u""_s, u"*it* x"_s, u"*it* x|"_s);
        row("italic later", u"a "_s, u"*b* c"_s, u"a *b* c|"_s);
        row("strike", u""_s, u"~~s~~"_s, u"~~s~~|"_s);
        row("code", u""_s, u"`x`"_s, u"`x`|"_s);
        row("fence", u""_s, u"```<CR>x"_s, u"```\nx|\n```"_s);
        row("snake case", u""_s, u"a_b_c"_s, u"a_b_c|"_s);
        row("apostrophe", u""_s, u"don't \"q\""_s, u"don't \"q\"|"_s);
        row("guillemets", u"قال "_s, u"«نعم»"_s, u"قال «نعم»|"_s);
        row("link", u""_s, u"[a](b)"_s, u"[a](b)|"_s);
        row("escaped", u""_s, u"\\*a"_s, u"\\*a|"_s);
        row("python indent", u"```python\ndef f():"_s, u"<CR>"_s, u"```python\ndef f():\n    |"_s);
        // Lists in lists
        row("sub list", u"- a"_s, u"<CR><Tab>b"_s, u"- a\n  - b|"_s);
        row("sub list and back", u""_s, u"- a<CR><Tab>b<CR>c<CR><CR>d<CR><CR>e"_s, u"- a\n  - b\n  - c\n- d\ne|"_s);
        row("three deep", u""_s, u"- a<CR><Tab>b<CR><Tab>c<CR><CR>d<CR><CR>e"_s, u"- a\n  - b\n    - c\n  - d\n- e|"_s);
        row("two sub lists", u""_s, u"- a<CR><Tab>b<CR><CR>c<CR><Tab>d"_s, u"- a\n  - b\n- c\n  - d|"_s);
        row("numbers", u""_s, u"1. a<CR><Tab>b<CR>c<CR><CR>d"_s, u"1. a\n   1. b\n   2. c\n2. d|"_s);
        row("arabic numbers", u""_s, u"٩. a<CR>b<CR><Tab>c<CR><CR>"_s, u"٩. a\n١٠. b\n    ١. c\n١١. |"_s);
        row("bullets under numbers", u"1. a\n   - b\n2. "_s, u"<Tab>c<CR><CR>"_s, u"1. a\n   - b\n   - c\n2. |"_s);
        row("tasks", u"- [x] a"_s, u"<CR><Tab>b<CR><CR>"_s, u"- [x] a\n  - [ ] b\n- [ ] |"_s);
        row("not deeper than one", u"- a\n- b"_s, u"<Tab><Tab><Tab>"_s, u"- a\n  - b|"_s);
        row("first item stays", u"- a"_s, u"<Tab>"_s, u"- a|"_s);
        row("back", u"- a\n  - b"_s, u"<S-Tab><S-Tab>"_s, u"- a\n- b|"_s);
        row("own indent is kept", u"- a\n    - b\n- c"_s, u"<Tab>"_s, u"- a\n    - b\n    - c|"_s);
        row("tabs are kept", u"- a\n\t- b\n\t- c"_s, u"<Tab>"_s, u"- a\n\t- b\n\t\t- c|"_s);
        row("loose list", u"- a\n\n- b"_s, u"<Tab>"_s, u"- a\n\n  - b|"_s);
        row("another list", u"- a\n\ntext\n\n- b"_s, u"<Tab>"_s, u"- a\n\ntext\n\n- b|"_s);
        // Out of pairs
        row("tab bold", u""_s, u"**b<Tab> x"_s, u"**b** x|"_s);
        row("star at start", u""_s, u"*i"_s, u"*i|*"_s);
        row("stars at start", u""_s, u"**"_s, u"**|**"_s);
        row("three stars", u""_s, u"***"_s, u"***|***"_s);
        row("tab italic", u""_s, u"*b<Tab> x"_s, u"*b* x|"_s);
        row("tab bold italic", u""_s, u"***b<Tab> x"_s, u"***b*** x|"_s);
        row("tab underscores", u""_s, u"__b<Tab> _c<Tab> x"_s, u"__b__ _c_ x|"_s);
        row("tab strike", u""_s, u"~~b<Tab> x"_s, u"~~b~~ x|"_s);
        row("tab code", u""_s, u"`b<Tab> x"_s, u"`b` x|"_s);
        row("tab brackets", u""_s, u"(a [b {c<Tab><Tab><Tab> x"_s, u"(a [b {c}]) x|"_s);
        row("tab quotes", u""_s, u"\"don't<Tab> «نعم<Tab> x"_s, u"\"don't\" «نعم» x|"_s);
        row("tab nested", u""_s, u"**a \"b<Tab><Tab> x"_s, u"**a \"b\"** x|"_s);
        row("tab link", u""_s, u"[a<Tab>(b<Tab> x"_s, u"[a](b) x|"_s);
        row("tab empty pair", u""_s, u"**<Tab>x"_s, u"****x|"_s);
        row("tab in item", u"- a\n- "_s, u"**b<Tab> c"_s, u"- a\n- **b** c|"_s);
        row("tab in star item", u"* a"_s, u"<CR>**b<Tab> c"_s, u"* a\n* **b** c|"_s);
        row("tab in code block", u"```\nf(x)"_s, u"<Tab>"_s, u"```\nf(x)\t|"_s);
        row("tab fence", u""_s, u"```<Tab>"_s, u"```\t|```"_s);
        row("tab elsewhere", u"a"_s, u"<Tab>"_s, u"a\t|"_s);
        row("plain", u"نص"_s, u"<CR>آخر"_s, u"نص\nآخر|"_s);
    }
    void typing()
    {
        QFETCH(QString, start); QFETCH(QString, keys); QFETCH(QString, result);
        QCOMPARE(type(start, keys), result);
    }
    void tabInTheMiddle()
    {
        QCOMPARE(type(u"a **b** c"_s, u"<Tab>"_s, 2), u"a \t|**b** c"_s); // before a pair that opens
        QCOMPARE(type(u"* a *b*"_s, u"<Tab>"_s, 4), u"* a |*b*"_s); // the first star is a bullet
        QCOMPARE(type(u"- a\n- b\n  - c\n    text\n- d"_s, u"<Tab>"_s, 7), u"- a\n  - b|\n    - c\n      text\n- d"_s); // with what is in it
        QCOMPARE(type(u"- a\n  - b\n    - c"_s, u"<S-Tab>"_s, 9), u"- a\n- b|\n  - c"_s);
        Editor e;
        e.openText(u"- a\n- b\n- c\n- d"_s);
        QTextCursor c = e.textCursor();
        c.setPosition(5);
        c.setPosition(11, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        sendKeys(&e, u"<Tab>"_s);
        QCOMPARE(e.text(), u"- a\n  - b\n  - c\n- d"_s);
        sendKeys(&e, u"<S-Tab>"_s);
        QCOMPARE(e.text(), u"- a\n- b\n- c\n- d"_s);
        e.undo(); // each is one step
        QCOMPARE(e.text(), u"- a\n  - b\n  - c\n- d"_s);
        e.vim()->setEnabled(true);
        e.openText({});
        sendKeys(&e, u"i- a<CR><Tab>**b<Tab> c<CR><CR>d<Esc>"_s);
        QCOMPARE(e.text(), u"- a\n  - **b** c\n- d"_s);
    }
    void wrapSelection()
    {
        Editor e;
        e.openText(u"كلمة هنا"_s);
        QTextCursor c = e.textCursor();
        c.setPosition(4, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        sendKeys(&e, u"**"_s);
        QCOMPARE(e.text(), u"**كلمة** هنا"_s);
        QCOMPARE(e.textCursor().selectedText(), u"كلمة"_s);
        e.undo(); e.undo();
        QCOMPARE(e.text(), u"كلمة هنا"_s);
    }
    void textIsExact() // no-break space, ZWNJ, line separator
    {
        const QString s = u"a\u00A0b\u200Cc\u2028d\n\u200Fe\n"_s;
        Editor e;
        e.openText(s);
        QCOMPARE(e.text(), s);
    }
    void lineDirection()
    {
        Editor e;
        e.resize(900, 600);
        e.openText(u"مرحبا\nhello\n# عنوان\n- [ ] مهمة\n\n---\n```\nكود\n```"_s);
        auto *l = static_cast<EditorLayout *>(e.document()->documentLayout());
        const auto rtl = [&](int n) { return l->isRightToLeft(e.document()->findBlockByNumber(n)); };
        QVERIFY(rtl(0)); QVERIFY(!rtl(1)); QVERIFY(rtl(2)); QVERIFY(rtl(3));
        QVERIFY(rtl(4)); QVERIFY(rtl(5)); // follow the line above
        QVERIFY(!rtl(7));                  // code
        QTextCursor c(e.document());
        c.insertText(u"- [x] مهمة\n"_s); // the x is not a letter
        QVERIFY(rtl(0));
        c.setPosition(0);
        c.setPosition(11, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        e.setDirection(Direction::Rtl);
        QVERIFY(rtl(1)); QVERIFY(!rtl(7));
        e.setDirection(Direction::Ltr);
        QVERIFY(!rtl(0));
    }
    void directionStaysWhileTyping()
    {
        Editor e;
        e.resize(900, 600);
        e.openText(u"first\n\n---\nلا"_s);
        auto *l = static_cast<EditorLayout *>(e.document()->documentLayout());
        const auto rtl = [&](int n) { return l->isRightToLeft(e.document()->findBlockByNumber(n)); };
        const auto go = [&](int n) { e.setTextCursor(QTextCursor(e.document()->findBlockByNumber(n))); };
        go(1);
        sendKeys(&e, u"Markdown لغة بسيطة جدا"_s);
        QVERIFY(!rtl(1)); QVERIFY(!rtl(2)); // it does not jump while being written
        go(0);
        QVERIFY(rtl(1)); QVERIFY(rtl(2)); // but turns around after
        QVERIFY(l->blockBoundingRect(e.document()->findBlockByNumber(1)).height() > 0);
        QCOMPARE(e.document()->findBlockByNumber(1).layout()->textOption().textDirection(), Qt::RightToLeft);
        go(1);
        QVERIFY(rtl(1));
        QTextCursor c = e.textCursor();
        c.select(QTextCursor::LineUnderCursor);
        c.removeSelectedText();
        sendKeys(&e, u"new"_s); // an emptied line starts afresh
        QVERIFY(!rtl(1));
        e.openText(u"Qt مكتبة رسومية\n[موقع](https://a.com/b c) `x y z w`\nThe word كتاب means"_s);
        QVERIFY(rtl(0)); QVERIFY(rtl(1)); QVERIFY(!rtl(2));
    }
    void arrowsFollowTheScreen()
    {
        Editor e;
        e.resize(900, 600);
        e.openText(u"مرحبا hello"_s);
        QTest::keyClick(&e, Qt::Key_Left);
        QCOMPARE(e.textCursor().position(), 1);
        const int x = e.cursorRect().center().x();
        QTest::keyClick(&e, Qt::Key_Right);
        QVERIFY(e.cursorRect().center().x() > x);
    }
    void wrappedLinesStayInside()
    {
        Editor e;
        e.resize(500, 600);
        e.show();
        e.openText(u"كلمة طويلة في السطر "_s.repeated(30) + u"\nword "_s.repeated(60));
        QVERIFY(QTest::qWaitForWindowExposed(&e));
        for (QTextBlock b = e.document()->begin(); b.isValid(); b = b.next()) {
            QVERIFY(b.layout()->lineCount() > 1 || b.length() < 20);
            for (int i = 0; i < b.layout()->lineCount(); ++i)
                QVERIFY(b.layout()->lineAt(i).naturalTextRect().right() <= e.viewport()->width());
        }
    }
    static void commit(QWidget *w, const QString &text, const QString &preedit = {})
    {
        QInputMethodEvent e(preedit, {});
        e.setCommitString(text);
        QApplication::sendEvent(w, &e);
    }
    void inputMethod() // fcitx and IBus
    {
        Editor e;
        e.resize(900, 600);
        for (QChar c : u"- [نص] **عريض** «نعم»"_s)
            commit(&e, c);
        QCOMPARE(e.text(), u"- [نص] **عريض** «نعم»"_s);
        sendKeys(&e, u"<CR>"_s);
        commit(&e, {}, u"سل"_s); // still composing: shown, not in the text
        QCOMPARE(e.text(), u"- [نص] **عريض** «نعم»\n- "_s);
        commit(&e, u"سلام"_s);
        commit(&e, u" "_s, u"ع"_s);
        commit(&e, u"عليكم"_s);
        QCOMPARE(e.text(), u"- [نص] **عريض** «نعم»\n- سلام عليكم"_s);
    }
    void inputMethodAndVim()
    {
        Editor e;
        e.openText(u"كتاب جديد"_s);
        e.vim()->setEnabled(true);
        QVERIFY(!e.inputMethodQuery(Qt::ImEnabled).toBool()); // commands are plain keys
        sendKeys(&e, u"f"_s);
        QVERIFY(e.inputMethodQuery(Qt::ImEnabled).toBool());
        commit(&e, u"ج"_s);
        QCOMPARE(e.textCursor().position(), 5);
        QVERIFY(!e.inputMethodQuery(Qt::ImEnabled).toBool());
        sendKeys(&e, u"i"_s);
        QVERIFY(e.inputMethodQuery(Qt::ImEnabled).toBool());
        commit(&e, u"س"_s);
        QCOMPARE(e.text(), u"كتاب سجديد"_s);
        sendKeys(&e, u"<Esc>"_s);
        commit(&e, u"يي"_s); // must not become text
        QCOMPARE(e.text(), u"كتاب سجديد"_s);
    }
    void composingArabicIsRightToLeft()
    {
        Editor e;
        e.resize(900, 600);
        e.show();
        commit(&e, {}, u"س"_s);
        QApplication::processEvents();
        QVERIFY(e.document()->firstBlock().layout()->textOption().textDirection() == Qt::RightToLeft);
    }
    void findWraps()
    {
        Editor e;
        e.openText(u"one two one"_s);
        QVERIFY(e.findText(u"one"_s));
        const int first = e.textCursor().selectionStart();
        QVERIFY(e.findNext(false));
        QVERIFY(e.textCursor().selectionStart() != first);
        QVERIFY(e.findNext(false));
        QCOMPARE(e.textCursor().selectionStart(), first);
        QVERIFY(!e.findText(u"zzz"_s));
    }
};
QTEST_MAIN(TestEditor)
#include "test_editor.moc"
