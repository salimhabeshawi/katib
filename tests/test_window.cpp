#include "editor.h"
#include "keys.h"
#include "mainwindow.h"
#include "preview.h"
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

using namespace Qt::StringLiterals;

static void put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

class TestWindow : public QObject
{
    Q_OBJECT
    struct Fixture {
        QTemporaryDir dir, config;
        std::unique_ptr<MainWindow> w;
        QString a, b;
        Fixture()
        {
            a = dir.filePath(u"a.md"_s);
            b = dir.filePath(u"b.md"_s);
            put(a, "one\n");
            put(b, "two\n");
            w = std::make_unique<MainWindow>(Settings(config.path()));
            w->openProject(dir.path());
            w->waitForScan();
        }
        void type(const QString &s) { sendKeys(w->editor(), s); }
    };
private slots:
    void previewAndBack()
    {
        Fixture f;
        QByteArray text;
        for (int i = 0; i < 200; ++i)
            text += "فقرة " + QByteArray::number(i) + "\n\n";
        put(f.a, text + "[ب](b.md#قسم)\n");
        QVERIFY(f.w->openFile(f.b));
        QVERIFY(f.w->openFile(f.a));
        f.w->resize(1000, 700);
        f.w->show();
        QVERIFY(!f.w->isPreviewing());
        f.w->togglePreview();
        QVERIFY(f.w->isPreviewing());
        QCOMPARE(f.w->preview()->topLine(), 0.);
        QVERIFY(f.w->preview()->findText(u"فقرة 150"_s));
        QCOMPARE(f.w->preview()->selectedText(), u"فقرة 150"_s);
        const double line = f.w->preview()->topLine();
        QVERIFY2(line > 270 && line < 300, qPrintable(QString::number(line)));
        f.w->togglePreview(); // editing goes on where reading stopped
        QVERIFY(qAbs(f.w->editor()->textCursor().blockNumber() - line) <= 1);
        // Links to other files keep reading.
        f.w->togglePreview();
        put(f.b, "# أول\n\n## قسم\n");
        emit f.w->preview()->linkActivated(u"b.md#%D9%82%D8%B3%D9%85"_s);
        QCOMPARE(f.w->currentFile(), f.b);
        QVERIFY(f.w->isPreviewing());
        sendKeys(f.w->preview(), u"<Esc>"_s);
        QVERIFY(!f.w->isPreviewing());
    }
    void livePreviewWindow()
    {
        Fixture f;
        f.w->show();
        f.w->togglePreviewWindow();
        QVERIFY(f.w->previewWindow());
        f.type(u"# مرحبا"_s);
        QTRY_VERIFY(f.w->previewWindow()->layout().document().children.value(0).type == Markdown::Block::Heading);
        f.w->togglePreviewWindow();
        QTRY_VERIFY(!f.w->previewWindow());
    }
    void exports()
    {
        Fixture f;
        for (const QString type : { u"pdf"_s, u"docx"_s, u"html"_s }) {
            const QString path = f.dir.filePath(u"out."_s + type);
            QVERIFY(f.w->exportTo(path));
            QVERIFY(get(path).startsWith(type == u"pdf" ? "%PDF" : type == u"docx" ? "PK" : "<!DOCTYPE"));
        }
        QVERIFY(!f.w->exportTo(f.dir.filePath(u"missing/out.pdf"_s)));
    }
    void opensAndAutosaves()
    {
        Fixture f;
        QCOMPARE(f.w->currentFile(), f.a);
        QCOMPARE(f.w->tree()->topLevelItemCount(), 2);
        f.type(u"x"_s);
        QCOMPARE(get(f.a), QByteArray("one\n"));
        QTRY_COMPARE(get(f.a), QByteArray("xone\n"));
    }
    void switchingSaves()
    {
        Fixture f;
        f.type(u"x"_s);
        QVERIFY(f.w->openFile(f.b));
        QCOMPARE(get(f.a), QByteArray("xone\n"));
        QCOMPARE(f.w->editor()->text(), u"two\n"_s);
        QCOMPARE(get(f.b), QByteArray("two\n"));
        f.w->editor()->undo(); // must not bring back the other file's text
        QCOMPARE(f.w->editor()->text(), u"two\n"_s);
    }
    void reloadsOutsideChange()
    {
        Fixture f;
        put(f.a, "changed\n");
        QTRY_COMPARE(f.w->editor()->text(), u"changed\n"_s);
        QVERIFY(f.w->banner()->isHidden());
    }
    void conflict_data()
    {
        QTest::addColumn<int>("button");
        QTest::addColumn<QByteArray>("result");
        QTest::newRow("mine") << 0 << QByteArray("xone\n");
        QTest::newRow("theirs") << 1 << QByteArray("theirs\n");
    }
    void conflict()
    {
        QFETCH(int, button);
        QFETCH(QByteArray, result);
        Fixture f;
        f.type(u"x"_s);
        put(f.a, "theirs\n");
        QVERIFY(!f.w->saveNow());
        QVERIFY(!f.w->banner()->isHidden());
        QCOMPARE(get(f.a), QByteArray("theirs\n"));  // nothing lost on either side
        QVERIFY(!f.w->openFile(f.b));
        f.type(u"y"_s);
        QTest::qWait(500);
        QCOMPARE(get(f.a), QByteArray("theirs\n"));
        f.type(u"<BS>"_s);
        f.w->bannerButton(button)->click();
        QCOMPARE(get(f.a), result);
        QCOMPARE(f.w->editor()->text().toUtf8(), result);
        QVERIFY(f.w->banner()->isHidden());
        QVERIFY(f.w->saveNow());
    }
    void deletedOutside()
    {
        Fixture f;
        QFile::remove(f.a);
        f.w->checkDisk();
        QVERIFY(!f.w->banner()->isHidden());
        QCOMPARE(f.w->editor()->text(), u"one\n"_s);
        f.w->bannerButton(0)->click();
        QCOMPARE(get(f.a), QByteArray("one\n"));
    }
    void createRenameDelete()
    {
        Fixture f;
        QVERIFY(!f.w->createFile(u"a.md"_s).isEmpty());
        QVERIFY(!f.w->createFile(u"../up"_s).isEmpty());
        QCOMPARE(f.w->createFile(u"sub/new"_s), QString());
        const QString made = f.dir.filePath(u"sub/new.md"_s);
        QCOMPARE(f.w->currentFile(), made);
        f.type(u"نص"_s);
        QVERIFY(!f.w->renameFile(made, u"b"_s).isEmpty());
        QCOMPARE(f.w->renameFile(made, u"كتاب"_s), QString());
        QCOMPARE(get(f.dir.filePath(u"كتاب.md"_s)), "نص"_ba);
        QVERIFY(!QFile::exists(made));
        f.w->waitForScan();
        QCOMPARE(f.w->tree()->topLevelItemCount(), 3);
        QVERIFY(f.w->deleteFile(f.w->currentFile()));
        QVERIFY(f.w->currentFile().isEmpty());
        QVERIFY(!QFile::exists(f.dir.filePath(u"كتاب.md"_s)));
    }
    void deleteKeyInEditorKeepsTheFile()
    {
        Fixture f;
        f.w->show();
        QVERIFY(QTest::qWaitForWindowExposed(f.w.get()));
        f.w->activateWindow();
        f.w->editor()->setFocus();
        QTest::keyClick(f.w->editor(), Qt::Key_Delete);
        QCOMPARE(f.w->editor()->text(), u"ne\n"_s);
        QVERIFY(QFile::exists(f.a));
    }
    void unfinishedLetterStaysInItsFile()
    {
        Fixture f;
        QInputMethodEvent composing(u"ም"_s, {});
        QApplication::sendEvent(f.w->editor(), &composing);
        QVERIFY(f.w->openFile(f.b));
        QCOMPARE(get(f.a), "ምone\n"_ba);
        QCOMPARE(f.w->editor()->text(), u"two\n"_s);
        QApplication::sendEvent(f.w->editor(), &composing);
        f.w->close();
        QCOMPARE(get(f.b), "ምtwo\n"_ba);
    }
    void vimCommandLine()
    {
        Fixture f;
        put(f.a, "one\ntwo كتاب\n");
        f.w->show();
        QVERIFY(QTest::qWaitForWindowExposed(f.w.get()));
        QTRY_COMPARE(f.w->editor()->text(), u"one\ntwo كتاب\n"_s);
        f.w->editor()->vim()->setEnabled(true);
        f.w->editor()->setFocus();
        auto *line = f.w->findChild<QLineEdit *>(u"vimline"_s);
        const auto run = [&](const QString &opening, const QString &text) {
            f.type(opening);
            QVERIFY(line->isVisible());
            QTRY_VERIFY(line->hasFocus());
            sendKeys(line, text + u"<CR>"_s);
            QVERIFY(!line->isVisible());
            QVERIFY(f.w->editor()->hasFocus());
        };
        run(u"/"_s, u"كتاب"_s);
        QCOMPARE(f.w->editor()->textCursor().position(), 8);
        run(u":"_s, u"%s/o/0/g"_s);
        run(u":"_s, u"w"_s);
        QCOMPARE(get(f.a), QByteArray("0ne\ntw0 كتاب\n"));
        run(u":"_s, u"e b.md"_s);
        QCOMPARE(f.w->currentFile(), f.b);
        run(u":"_s, u"e #"_s);
        QCOMPARE(f.w->currentFile(), f.a);
        run(u":"_s, u"w b.md"_s); // exists: must not be replaced
        QCOMPARE(get(f.b), QByteArray("two\n"));
        run(u":"_s, u"w c.md"_s);
        QCOMPARE(get(f.dir.filePath(u"c.md"_s)), QByteArray("0ne\ntw0 كتاب\n"));
        // Escape closes the line and does nothing; the history brings a line back.
        f.type(u":"_s);
        sendKeys(line, u"d<Esc>"_s);
        QVERIFY(!line->isVisible());
        QCOMPARE(f.w->editor()->text(), u"0ne\ntw0 كتاب\n"_s);
        f.type(u":"_s);
        QTest::keyClick(line, Qt::Key_Up);
        QCOMPARE(line->text(), u"w c.md"_s);
        sendKeys(line, u"<Esc>"_s);
        run(u":"_s, u"q"_s);
        QTRY_VERIFY(!f.w->isVisible());
    }
    void vimKeysBeforeShortcuts()
    {
        Fixture f;
        f.w->show();
        QVERIFY(QTest::qWaitForWindowExposed(f.w.get()));
        Editor *e = f.w->editor();
        e->vim()->setEnabled(true);
        e->setFocus();
        QTRY_VERIFY(e->hasFocus());
        const auto ctrl = [&](Qt::Key key) { QTest::keyClick(e, key, Qt::ControlModifier); };
        f.type(u"x"_s);
        ctrl(Qt::Key_B); // a page up, not bold
        ctrl(Qt::Key_F);
        QVERIFY(e->hasFocus());
        QCOMPARE(e->text(), u"ne\n"_s);
        f.type(u"u"_s);
        ctrl(Qt::Key_R);
        QCOMPARE(e->text(), u"ne\n"_s);
        ctrl(Qt::Key_V);
        QCOMPARE(e->vim()->label(), u"V-BLOCK"_s);
        f.type(u"<Esc>"_s);
        ctrl(Qt::Key_S); // still the window's
        QCOMPARE(get(f.a), QByteArray("ne\n"));
    }
    void closingSaves()
    {
        Fixture f;
        f.w->show();
        f.type(u"x"_s);
        QVERIFY(f.w->close());
        QCOMPARE(get(f.a), QByteArray("xone\n"));
        Settings s(f.config.path());
        s.load();
        MainWindow again(s);
        again.restoreSession();
        QCOMPARE(again.currentFile(), f.a);
    }
};

int main(int argc, char **argv)
{
    // Keeps the tests out of the real trash and settings.
    QTemporaryDir home;
    qputenv("XDG_DATA_HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.path().toUtf8());
    QApplication app(argc, argv);
    TestWindow t;
    return QTest::qExec(&t, argc, argv);
}
#include "test_window.moc"
