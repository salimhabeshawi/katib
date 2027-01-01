#include "data.h"
#include "arabish.h"
#include "composer.h"
#include "editor.h"
#include "keys.h"
#include "language.h"
#include "mainwindow.h"
#include "marks.h"
#include "spelling.h"
#include "theme.h"
#include <QDir>
#include <QFontDatabase>
#include <QMenu>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>

using namespace Qt::StringLiterals;

class TestLanguage : public QObject
{
    Q_OBJECT
    struct Page {
        QTemporaryDir folder;
        Editor e;
        Composer *composer = new Composer(&e, folder.path());
        Page()
        {
            e.resize(800, 500);
            e.setComposer(composer);
            composer->setOn(true);
            e.show();
        }
        QString typed(const QString &keys)
        {
            e.openText({});
            sendKeys(&e, keys);
            return e.text();
        }
    };
    static QStringList words(const QString &line)
    {
        QStringList all;
        for (const auto &w : Spelling::words(line))
            all << line.sliced(w.start, w.length) + u':' + QString::number(w.language);
        return all;
    }

private slots:
    void initTestCase() { Theme::apply(ThemeChoice::Light); }
    void wordsToCheck()
    {
        QCOMPARE(words(u"كتاب وLinux don't PDF PySide x2 `code` a"_s), (QStringList{ u"كتاب:0"_s, u"Linux:1"_s, u"don't:1"_s }));
        QCOMPARE(words(u"[نص](https://a.com/word) <b class=\"zz\">bold</b> me@site.com file_name notes.md ~/dir"_s), (QStringList{ u"نص:0"_s, u"bold:1"_s }));
        QCOMPARE(words(u"این کتاب خوب است"_s).first(), u"این:2"_s);
        QCOMPARE(words(u"یہ کتاب ہے"_s).last(), u"ہے:3"_s);
        QCOMPARE(words(u"שלום עולם"_s), QStringList());
        QCOMPARE(words(u"speed $abc + def$ costs $5"_s), (QStringList{ u"speed:1"_s, u"costs:1"_s }));
        QCOMPARE(words(u"[^1]: نص [a][ref] &nbsp;"_s), QStringList()); // definitions are left alone
    }
    void spelling_data()
    {
        QTest::addColumn<QString>("word");
        QTest::addColumn<int>("language");
        QTest::addColumn<bool>("right");
        const auto row = [](const QString &w, int l, bool r) { QTest::newRow(qPrintable(w)) << w << l << r; };
        for (const QString &w : { u"كتاب"_s, u"مكتوبة"_s, u"الْعِلْمُ"_s, u"وسيكتبون"_s, u"كـتاب"_s, u"والمدرسة"_s, u"فنتوقع"_s })
            row(w, Spelling::Arabic, true);
        for (const QString &w : { u"الكتابه"_s, u"إستعمال"_s, u"ذهبو"_s, u"المستخدمبن"_s })
            row(w, Spelling::Arabic, false);
        row(u"writer’s"_s, Spelling::English, true);
        row(u"recieve"_s, Spelling::English, false);
        row(u"می‌روم"_s, Spelling::Persian, true);
        row(u"کتابیں"_s, Spelling::Urdu, true);
    }
    void spelling()
    {
        static QTemporaryDir folder;
        static Spelling s(folder.path());
        QFETCH(QString, word);
        QFETCH(int, language);
        QFETCH(bool, right);
        QCOMPARE(s.checkNow(word, Spelling::Language(language)), right ? Spelling::Right : Spelling::Wrong);
    }
    void suggestionsAndOwnWords()
    {
        QTemporaryDir folder;
        Spelling s(folder.path());
        const auto best = [&](const QString &w, Spelling::Language l) {
            QStringList got;
            bool done = false;
            s.suggest(w, l, this, [&](const QStringList &all) { got = all; done = true; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 20000); }();
            return got;
        };
        QCOMPARE(best(u"الكتابه"_s, Spelling::Arabic).value(0), u"الكتابة"_s);
        QCOMPARE(best(u"ذهبو"_s, Spelling::Arabic).value(0), u"ذهبوا"_s);
        QCOMPARE(best(u"إستعمال"_s, Spelling::Arabic).value(0), u"استعمال"_s);
        QVERIFY(best(u"لاكن"_s, Spelling::Arabic).first(2).contains(u"لكن"_s));
        QCOMPARE(best(u"recieve"_s, Spelling::English).value(0), u"receive"_s);
        QCOMPARE(s.checkNow(u"كاتبيوم"_s, Spelling::Arabic), Spelling::Wrong);
        s.addWord(u"كاتبيوم"_s);
        QCOMPARE(s.check(u"كاتبيوم"_s, Spelling::Arabic), Spelling::Right);
        Spelling again(folder.path());
        QCOMPARE(again.check(u"كاتبيوم"_s, Spelling::Arabic), Spelling::Right);
    }
    void mistakesInTheEditor()
    {
        QTemporaryDir folder;
        Spelling s(folder.path());
        Editor e;
        e.resize(800, 500);
        e.setSpelling(&s);
        e.openText(u"نص سليم\n```\nrecieve\n```\nsome wrng text\nالكتابه هنا"_s);
        auto m = e.findMistake(false);
        QCOMPARE(m.word, u"wrng"_s);
        e.correct(m, u"wrong"_s);
        m = e.findMistake(false);
        QCOMPARE(m.word, u"الكتابه"_s);
        QCOMPARE(e.mistakeAt(m.start + 2).word, m.word);
        e.correct(m, u"الكتابة"_s);
        QVERIFY(!e.findMistake(false).isValid());
        QVERIFY(e.text().endsWith(u"some wrong text\nالكتابة هنا"_s));
        e.undo();
        QVERIFY(e.text().endsWith(u"الكتابه هنا"_s));
        e.vim()->setEnabled(true);
        e.openText(u"good wrng word"_s);
        connect(e.vim(), &Vim::spelling, &e, [&](const QString &k) { QCOMPARE(k, u"]s"_s); e.findMistake(false); });
        sendKeys(&e, u"]siX<Esc>"_s);
        QCOMPARE(e.text(), u"good Xwrng word"_s);
    }
    void underlineAppears()
    {
        QTemporaryDir folder;
        Spelling s(folder.path());
        Editor e;
        e.resize(600, 200);
        e.openText(u"recieve"_s);
        e.show();
        const QImage before = e.grab().toImage();
        QSignalSpy spy(&s, &Spelling::checked);
        e.setSpelling(&s);
        e.grab();
        QVERIFY(spy.wait(20000));
        QVERIFY(e.grab().toImage() != before);
    }

    void arabish()
    {
        QTemporaryDir folder;
        Arabish a(folder.path());
        for (const auto &[latin, arabic] : { std::pair(u"mar7aba"_s, u"مرحبا"_s), { u"kitab"_s, u"كتاب"_s }, { u"KITAB"_s, u"كتاب"_s }, { u"ash-shams"_s, u"الشمس"_s }, { u"3arabi"_s, u"عربي"_s }, { u"inshallah"_s, u"إن شاء الله"_s } })
            QCOMPARE(a.candidates(latin).value(0), arabic);
        const QStringList some = a.candidates(u"salim"_s);
        QVERIFY(some.size() > 2);
        a.learn(u"salim"_s, some[2]);
        QCOMPARE(a.candidates(u"Salim"_s).value(0), some[2]);
        QCOMPARE(Arabish(folder.path()).candidates(u"salim"_s).value(0), some[2]); // also next time
        QCOMPARE(Arabish::literal(u"zuzuf"_s), u"زوزوف"_s);
    }
    void typingArabish()
    {
        Page p;
        QCOMPARE(p.typed(u"kitab jadeed, "_s), u"كتاب جديد، "_s);
        QCOMPARE(p.typed(u"mar7aba<CR>shukran."_s), u"مرحبا\nشكرا."_s);
        QCOMPARE(p.typed(u"# kitab<CR>- qalam 25 "_s), u"# كتاب\n- قلم 25 "_s);
        QCOMPARE(p.typed(u"`kitab` "_s), u"`kitab` "_s); // code
        QCOMPARE(p.typed(u"$kitab$ "_s), u"$kitab$ "_s); // formulas
        QCOMPARE(p.typed(u"$$<CR>kitab <CR>$$<CR>kitab "_s), u"$$\nkitab \n$$\nكتاب "_s);
        QCOMPARE(p.typed(u"[kitab](http://kitab"_s), u"[كتاب](http://kitab)"_s);
        QCOMPARE(p.typed(u"kitab<BS><BS> "_s), Arabish(p.folder.path()).candidates(u"kit"_s).value(0) + u' ');
        QCOMPARE(p.typed(u"kitab <BS><BS>"_s), QString()); // open again
        QVERIFY(p.composer->isComposing());
        sendKeys(&p.e, u" "_s);
        QCOMPARE(p.e.text(), u"كتاب "_s);
        QCOMPARE(p.typed(u"**kitab<Tab> qalam "_s), u"**كتاب** قلم "_s); // out of the pair, not the next choice
        QCOMPARE(p.typed(u"katib<Esc> "_s), u"katib "_s); // kept, and remembered
        QCOMPARE(p.typed(u"katib "_s), u"katib "_s);
        p.typed(u"kitab"_s);
        QCOMPARE(p.e.text(), QString()); // not there yet
        p.e.finishComposing();
        QCOMPARE(p.e.text(), u"كتاب"_s);
        p.e.undo();
        QCOMPARE(p.e.text(), QString());
        p.typed(u"hal"_s);
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        const QString second = p.composer->choices().value(1);
        QApplication::sendEvent(&p.e, &down);
        sendKeys(&p.e, u" hal "_s);
        QCOMPARE(p.e.text(), second + u' ' + second + u' ');
    }
    void arabishInVim()
    {
        Page p;
        p.e.vim()->setEnabled(true);
        QCOMPARE(p.typed(u"ikitab qalam<Esc>"_s), u"كتاب قلم"_s);
        sendKeys(&p.e, u"0x"_s); // commands are not words
        QCOMPARE(p.e.text(), u"تاب قلم"_s);
        sendKeys(&p.e, u"u"_s);
        sendKeys(&p.e, u"u"_s);
        QCOMPARE(p.e.text(), QString());
    }

    void marks()
    {
        QVERIFY(Marks::contains(u"كِتاب"_s));
        QVERIFY(!Marks::contains(u"كتاب آ é"_s));
        Editor e;
        e.openText(u"بِسْمِ اللَّهِ\nשָׁלוֹם e\u0301 آ أ"_s);
        QCOMPARE(Marks::remove(e.document(), 0, e.document()->characterCount() - 1), 9);
        QCOMPARE(e.text(), u"بسم الله\nשלום e\u0301 آ أ"_s);
        e.undo();
        QCOMPARE(e.text(), u"بِسْمِ اللَّهِ\nשָׁלוֹם e\u0301 آ أ"_s);
        e.resize(500, 200);
        e.show();
        e.setColourMarks(false);
        const QImage plain = e.grab().toImage();
        e.setColourMarks(true);
        QVERIFY(e.grab().toImage() != plain);
        if (QFontDatabase::families(QFontDatabase::Hebrew).isEmpty())
            QSKIP("No font has Hebrew letters here");
        e.openText(u"שָׁלוֹם"_s); // whatever font this falls back to
        const QImage coloured = e.grab().toImage();
        e.setColourMarks(false);
        QVERIFY(e.grab().toImage() != coloured);
    }
    void joinedLetters()
    {
        Editor e;
        e.setJoinWhileTyping(true);
        const auto joined = [&] { return e.textCursor().block().layout()->preeditAreaText() == QString(QChar(0x200D)); };
        sendKeys(&e, u"السلام ع"_s);
        QVERIFY(joined());
        QCOMPARE(e.text(), u"السلام ع"_s);
        sendKeys(&e, u" "_s);
        QVERIFY(!joined());
        sendKeys(&e, u"د"_s); // never joins the next letter
        QVERIFY(!joined());
        sendKeys(&e, u"ب"_s);
        QVERIFY(joined());
        QKeyEvent left(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
        QApplication::sendEvent(&e, &left);
        QVERIFY(!e.document()->firstBlock().layout()->preeditAreaText().size());
        e.moveCursor(QTextCursor::End);
        sendKeys(&e, u"ب"_s);
        e.finishComposing();
        QCOMPARE(e.text(), u"السلام ع دبب"_s);
        sendKeys(&e, u"<BS><BS>"_s);
        QCOMPARE(e.text(), u"السلام ع د"_s);
    }

    void everythingIsTranslated()
    {
        static const QRegularExpression call(u"(?:\\btr|QT_TR_NOOP)\\(\"((?:[^\"\\\\]|\\\\.)*)\""_s);
        const QDir src(testFolder() + QStringLiteral("/../src"));
        int n = 0;
        QStringList missing;
        for (const QString &name : src.entryList({ u"*.cpp"_s })) {
            if (name.startsWith(u"vim")) // Vim's messages are Vim's
                continue;
            QFile f(src.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            for (auto it = call.globalMatch(QString::fromUtf8(f.readAll())); it.hasNext(); ++n) {
                const QString text = it.next().captured(1);
                const QString arabic = Language::arabic(text);
                if (arabic.isEmpty() || arabic.count(u'%') != text.count(u'%'))
                    missing << text;
            }
        }
        QVERIFY(n > 90);
        QCOMPARE(missing, QStringList());
    }
    void changingTheLanguage()
    {
        QTemporaryDir folder;
        {
            MainWindow w{ Settings(folder.path()) };
            const auto run = [&](const QString &name) {
                for (QAction *a : w.actions())
                    if (a->data().toString() == name)
                        return a->trigger();
                QFAIL("no such command");
            };
            run(u"Language: Arabic (العربية)"_s);
            QCOMPARE(w.layoutDirection(), Qt::RightToLeft);
            QStringList names;
            for (QAction *a : w.actions())
                names << a->text();
            QVERIFY(names.contains(u"ملف جديد"_s));
            run(u"Language: English"_s);
            QCOMPARE(w.layoutDirection(), Qt::LeftToRight);
            run(u"Language: Arabic (العربية)"_s);
        }
        Settings s(folder.path());
        s.load();
        QCOMPARE(s.language, u"ar"_s);
        Language::apply(u"en"_s);
    }
};

QTEST_MAIN(TestLanguage)
#include "test_language.moc"
