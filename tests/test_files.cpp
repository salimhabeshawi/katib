#include "document.h"
#include "project.h"
#include "settings.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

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

class TestFiles : public QObject
{
    Q_OBJECT
private slots:
    void roundTrip_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("plain") << QByteArray("a\nb\n");
        QTest::newRow("no final newline") << QByteArray("a\nb");
        QTest::newRow("crlf") << QByteArray("a\r\nb\r\n");
        QTest::newRow("bom") << QByteArray("\xEF\xBB\xBF" "a\n");
        QTest::newRow("arabic") << QByteArray("مَرْحَبًا\u00A0\u200C\n");
        QTest::newRow("empty") << QByteArray();
    }
    void roundTrip()
    {
        QFETCH(QByteArray, data);
        QTemporaryDir dir;
        const QString path = dir.filePath(u"x.md"_s);
        put(path, data);
        DocumentFile f;
        QString error;
        QVERIFY(f.load(path, &error));
        QVERIFY(!f.text().contains(u'\r'));
        const QString text = f.text();
        QVERIFY(f.save(text + u"z\n"_s, &error));
        QVERIFY(f.save(text, &error));
        QCOMPARE(get(path), data);
        QVERIFY(!f.changedOnDisk());
    }
    void refusesOtherEncodings()
    {
        QTemporaryDir dir;
        put(dir.filePath(u"x.md"_s), QByteArray("\xC7\xE1\xD3\xE1\xC7\xE3")); // windows-1256
        DocumentFile f;
        QString error;
        QVERIFY(!f.load(dir.filePath(u"x.md"_s), &error));
        QVERIFY(!error.isEmpty());
    }
    void noticesChanges()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"x.md"_s);
        put(path, "one");
        DocumentFile f;
        QString error;
        QVERIFY(f.load(path, &error));
        put(path, "two");
        QVERIFY(f.changedOnDisk());
        QFile::remove(path);
        QVERIFY(!f.exists());
    }
    void failedSaveKeepsTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"x.md"_s);
        put(path, "one");
        DocumentFile f;
        QString error;
        QVERIFY(f.load(path, &error));
        QFile::setPermissions(path, QFile::ReadOwner);
        QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner);
        if (QFile probe(dir.filePath(u"probe"_s)); probe.open(QIODevice::WriteOnly))
            QSKIP("Everything can be written here, as for root and on Windows");
        const bool saved = f.save(u"two"_s, &error);
        QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(!saved);
        QVERIFY(!error.isEmpty());
        QCOMPARE(get(path), QByteArray("one"));
    }
    void project()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(u"sub/.hidden"_s);
        for (const char *n : { "b.md", "a.markdown", "c.txt", "sub/d.md", "sub/.hidden/e.md" })
            put(dir.filePath(QString::fromLatin1(n)), "");
        const QStringList files = Project::listFiles(dir.path());
        QVERIFY(files.contains(dir.filePath(u"sub/d.md"_s)));
        QVERIFY(files.contains(dir.filePath(u"b.md"_s)));
        QVERIFY(!files.join(u' ').contains(u".hidden"_s));
        QVERIFY(!files.join(u' ').contains(u"c.txt"_s));
        QCOMPARE(Project::resolve(dir.path(), u" ملاحظة "_s), dir.filePath(u"ملاحظة.md"_s));
        QVERIFY(Project::resolve(dir.path(), u"../x"_s).isEmpty());
        QVERIFY(Project::resolve(dir.path(), u"/etc/x"_s).isEmpty() || Project::resolve(dir.path(), u"/etc/x"_s).startsWith(dir.path()));
        QVERIFY(Project::resolve(dir.path(), u"  "_s).isEmpty());
    }
    void settings()
    {
        QTemporaryDir dir;
        const QByteArray legacy = "{\"last_project\": \"/p\", \"last_file\": \"/p/a.md\", \"sidebar_visible\": false}";
        put(dir.filePath(u"settings.json"_s), legacy);
        Settings a(dir.path());
        a.load();
        QCOMPARE(a.lastProject, u"/p"_s);
        QVERIFY(!a.sidebarVisible);
        a.vimMode = true;
        a.theme = ThemeChoice::Dark;
        a.setDirection(u"/p/a.md"_s, Direction::Rtl);
        a.moveFile(u"/p/a.md"_s, u"/p/b.md"_s);
        QVERIFY(a.save());
        Settings b(dir.path());
        b.load();
        QVERIFY(b.vimMode);
        QVERIFY(b.theme == ThemeChoice::Dark);
        QVERIFY(b.directionFor(u"/p/b.md"_s) == Direction::Rtl);
        QVERIFY(b.directionFor(u"/p/a.md"_s) == Direction::Auto);
        QCOMPARE(get(dir.filePath(u"settings.json"_s)), legacy);
    }
    void damagedSettingsAreIgnored()
    {
        QTemporaryDir dir;
        put(dir.filePath(u"native.json"_s), "{oops");
        Settings a(dir.path());
        a.load();
        QCOMPARE(a.fontSize, 13);
    }
};
QTEST_GUILESS_MAIN(TestFiles)
#include "test_files.moc"
