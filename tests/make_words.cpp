// Makes third_party/words/ar.txt from a list of "word count" lines, commonest first:
// https://github.com/hermitdave/FrequencyWords, content/2018/ar/ar_full.txt
// Usage: make_words LIST > ar.txt
#include "spelling.h"
#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QTemporaryDir>
#include <cmath>

using namespace Qt::StringLiterals;

static QString bare(QString s) // without the differences people leave out when they type
{
    for (QChar &c : s)
        c = QStringView(u"أإآ").contains(c) ? QChar(u'ا') : c == u'ى' ? QChar(u'ي') : c == u'ة' ? QChar(u'ه') : c;
    return s;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    Spelling spelling(folder.path());
    QFile f(app.arguments().value(1));
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    static const QStringList never{ u"نيك"_s, u"كس"_s, u"زب"_s, u"طيز"_s, u"شرموطة"_s, u"قحبة"_s, u"عاهرة"_s, u"العاهرة"_s, u"عاهر"_s, u"مضاجعة"_s, u"زبي"_s, u"كسي"_s, u"كسك"_s, u"طيزك"_s };
    QMap<QString, double> words;
    QHash<QString, QString> common; // the commonest right spelling of each bare one
    QHash<QString, double> wrong;
    for (int n = 0; n < 220000 && !f.atEnd(); ++n) {
        const QStringList line = QString::fromUtf8(f.readLine()).split(u' ');
        const QString word = Spelling::plain(line.value(0));
        const bool letters = std::all_of(word.begin(), word.end(), [](QChar c) { return c >= u'\u0621' && c <= u'\u064a'; });
        if (word.isEmpty() || !letters || (word.size() == 1 && word != u"و") || never.contains(word))
            continue;
        const double count = line.value(1).toDouble();
        if (spelling.checkNow(word, Spelling::Arabic) == Spelling::Right) {
            words[word] += count;
            if (!common.contains(bare(word)))
                common.insert(bare(word), word);
        } else {
            wrong[bare(word)] += count;
        }
    }
    for (auto it = wrong.cbegin(); it != wrong.cend(); ++it)
        if (common.contains(it.key()))
            words[common[it.key()]] += it.value();
    // How rare each is, in quarters of a power of e, as one character from '0' up.
    for (auto it = words.cbegin(); it != words.cend(); ++it)
        printf("%s%c\n", qPrintable(it.key()), char('0' + qBound(0, int(std::log(4e6 / it.value()) * 4), 76)));
}
