#include "arabish.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

namespace {
enum Where : uchar { Anywhere, First, Last, Inside };

// One way to read some Latin letters. The first for each spelling is the usual one.
struct Reading { const char *latin; const char16_t *arabic; float cost; Where where = Anywhere; };
constexpr Reading kReadings[] = {
    { "a", u"أ", 0, First }, { "a", u"ا", .3f, First }, { "a", u"ا", 0 }, { "a", u"", .4f, Inside }, { "a", u"ة", .1f, Last }, { "a", u"ى", .5f, Last },
    { "a", u"ع", 1.6f }, { "a", u"آ", 1, First }, { "a", u"أ", 1.2f }, { "a", u"اء", 1.2f, Last }, { "a", u"ه", 1.4f, Last }, { "a", u"", 1.1f, Last },
    { "aa", u"ا", 0 }, { "aa", u"آ", .3f, First }, { "aa", u"اء", .8f, Last }, { "aa", u"ع", 1 }, { "aa", u"عا", .7f }, { "aa", u"آ", .5f }, { "aa", u"أ", .8f, First },
    { "e", u"ي", .8f }, { "e", u"", .4f, Inside }, { "e", u"إ", .3f, First }, { "e", u"ا", .5f, First }, { "e", u"أ", .6f, First }, { "e", u"ة", .4f, Last }, { "e", u"ه", 1.2f, Last },
    { "e", u"ا", 1.4f }, { "e", u"ع", 1.8f }, { "e", u"ئ", 1.4f }, { "e", u"", 1.6f, Last }, { "ee", u"ي", 0 }, { "ei", u"ي", .2f }, { "ey", u"ي", .2f }, { "eh", u"ة", .2f, Last }, { "eh", u"ه", .5f },
    { "i", u"ي", .3f }, { "i", u"", .3f, Inside }, { "i", u"إ", .2f, First }, { "i", u"ا", .3f, First }, { "i", u"ع", 1.8f }, { "i", u"ئ", 1 }, { "i", u"", 1.4f, Last }, { "ii", u"ي", 0 }, { "ie", u"ي", .3f }, { "ie", u"ئ", .9f }, { "iy", u"ي", 0 }, { "iyy", u"ي", 0 },
    { "o", u"و", .2f }, { "o", u"", .5f, Inside }, { "o", u"أ", .3f, First }, { "o", u"ا", .6f, First }, { "o", u"ع", 1.8f }, { "o", u"ه", 1.4f, Last }, { "oo", u"و", 0 }, { "ou", u"و", 0 }, { "ou", u"", .7f, Inside }, { "oo", u"وا", .8f, Last },
    { "u", u"و", .2f }, { "u", u"", .5f, Inside }, { "u", u"أ", .3f, First }, { "u", u"ا", .5f, First }, { "u", u"ع", 1.8f }, { "u", u"ؤ", 1.2f }, { "u", u"", 1.6f, Last }, { "uu", u"و", 0 }, { "u", u"وا", 1, Last }, { "oua", u"وا", .2f },
    { "ai", u"ي", .1f }, { "ay", u"ي", 0 }, { "ai", u"اي", .5f }, { "ay", u"اي", .5f }, { "ai", u"ائ", .8f }, { "ae", u"ائ", .5f }, { "ae", u"اي", .9f }, { "ei", u"اي", 1 }, { "au", u"و", .2f }, { "aw", u"و", 0 }, { "aw", u"او", .5f }, { "ao", u"و", .5f }, { "aou", u"و", .3f }, { "ou", u"ؤ", 1 },
    { "ah", u"ة", 0, Last }, { "ah", u"اه", .5f }, { "ah", u"ه", .5f }, { "ah", u"ا", .8f, Last }, { "ah", u"اح", 1 }, { "at", u"ات", .1f, Last }, { "at", u"ة", 1, Last }, { "at", u"اة", .3f, Last }, { "aat", u"اة", .2f, Last }, { "ah", u"اة", .5f, Last }, { "et", u"ة", 1, Last },
    { "an", u"ا", .9f, Last }, { "an", u"اً", .9f, Last }, { "ya", u"يا", 0 }, { "ya", u"ية", .3f, Last }, { "iya", u"ية", 0, Last }, { "iyya", u"ية", 0, Last }, { "iyeh", u"ية", .1f, Last }, { "eya", u"ية", .1f, Last }, { "iyah", u"ية", 0, Last }, { "yy", u"ي", 0 },
    { "a2", u"أ", 0 }, { "a2", u"ا", .6f }, { "a2", u"اء", 0, Last }, { "a2", u"ائ", .3f }, { "2a", u"أ", 0 }, { "2a", u"آ", .5f }, { "2i", u"إ", 0, First }, { "2i", u"ئ", 0 }, { "2i", u"ئي", .3f }, { "2e", u"إ", 0, First }, { "2e", u"ئ", 0 }, { "2u", u"أ", 0, First }, { "2u", u"ؤ", 0 }, { "2o", u"أ", 0, First }, { "2o", u"ؤ", 0 }, { "2o", u"ؤو", .5f },
    { "2", u"ء", .3f }, { "2", u"أ", .2f }, { "2", u"ئ", .3f }, { "2", u"ؤ", .4f }, { "2", u"إ", .4f }, { "2", u"ق", 1 }, { "'", u"", .4f }, { "'", u"ء", .5f }, { "'", u"أ", .5f }, { "'", u"ئ", .5f }, { "'", u"ع", .5f },
    { "3a", u"ع", 0 }, { "3", u"ع", 0 }, { "3'", u"غ", 0 }, { "4", u"ذ", .6f }, { "5", u"خ", 0 }, { "6", u"ط", 0 }, { "6'", u"ظ", 0 }, { "7", u"ح", 0 }, { "7'", u"خ", 0 }, { "8", u"ق", .2f }, { "8", u"غ", .4f }, { "9", u"ص", .1f }, { "9", u"ق", .4f }, { "9'", u"ض", 0 },
    { "b", u"ب", 0 }, { "p", u"ب", .1f }, { "t", u"ت", 0 }, { "t", u"ط", .3f }, { "t", u"ث", 1.7f }, { "th", u"ث", 0 }, { "th", u"ذ", .4f }, { "th", u"ظ", .7f }, { "th", u"ته", .8f }, { "g", u"ج", .1f }, { "g", u"غ", .7f }, { "g", u"ق", .9f }, { "j", u"ج", 0 },
    { "h", u"ه", 0 }, { "h", u"ح", .1f }, { "h", u"ة", .5f, Last }, { "kh", u"خ", 0 }, { "ch", u"ش", .1f }, { "ch", u"تش", .3f }, { "ch", u"خ", 1.2f }, { "d", u"د", 0 }, { "d", u"ض", .4f }, { "d", u"ذ", .9f }, { "dh", u"ذ", 0 }, { "dh", u"ض", .3f }, { "dh", u"ظ", .4f },
    { "r", u"ر", 0 }, { "z", u"ز", 0 }, { "z", u"ذ", .5f }, { "z", u"ظ", .5f }, { "s", u"س", 0 }, { "s", u"ص", .3f }, { "s", u"ث", 1.2f }, { "sh", u"ش", 0 }, { "sh", u"سه", 1.5f }, { "gh", u"غ", 0 }, { "f", u"ف", 0 }, { "ph", u"ف", .1f }, { "v", u"ف", .1f },
    { "q", u"ق", 0 }, { "k", u"ك", 0 }, { "k", u"ق", .5f }, { "c", u"ك", .2f }, { "c", u"س", .4f }, { "x", u"كس", .1f }, { "l", u"ل", 0 }, { "m", u"م", 0 }, { "n", u"ن", 0 }, { "w", u"و", 0 }, { "w", u"ؤ", .9f }, { "y", u"ي", 0 }, { "y", u"ى", .9f, Last }, { "y", u"ئ", .9f },
    // Capitals for the heavy letters, as some people write them.
    { "D", u"ض", 0 }, { "D", u"د", .8f }, { "S", u"ص", 0 }, { "S", u"س", .6f }, { "T", u"ط", 0 }, { "T", u"ت", .7f }, { "H", u"ح", 0 }, { "H", u"ه", .7f }, { "Z", u"ظ", 0 }, { "Z", u"ز", .7f },
};

// Short words written joined to the next one.
struct Prefix { const char *latin; const char16_t *arabic; float cost; };
constexpr Prefix kPrefixes[] = {
    { "", u"", 0 }, { "al", u"ال", .7f }, { "el", u"ال", .7f }, { "il", u"ال", .8f }, { "l", u"ال", 1.6f }, { "wal", u"وال", 1.2f }, { "wel", u"وال", 1.2f }, { "wil", u"وال", 1.3f },
    { "bal", u"بال", 1.4f }, { "bel", u"بال", 1.3f }, { "bil", u"بال", 1.2f }, { "lil", u"لل", 1.2f }, { "lel", u"لل", 1.3f }, { "fal", u"فال", 1.6f }, { "kal", u"كال", 1.6f },
    { "wa", u"و", 1.5f }, { "we", u"و", 1.6f }, { "w", u"و", 1.6f }, { "bi", u"ب", 1.7f }, { "be", u"ب", 1.8f }, { "b", u"ب", 2 }, { "li", u"ل", 1.7f }, { "la", u"ل", 2 }, { "fa", u"ف", 1.8f }, { "sa", u"س", 1.8f }, { "ka", u"ك", 2.1f },
};
constexpr const char *kSunLetters[] = { "th", "dh", "sh", "t", "d", "r", "z", "s", "n", "6", "9", "T", "D", "S", "Z" };

// Set phrases, which are said as one word.
struct Phrase { const char *latin; const char16_t *arabic; };
constexpr Phrase kPhrases[] = {
    { "allah", u"الله" }, { "allahu", u"الله" }, { "lillah", u"لله" }, { "lilah", u"لله" }, { "bismillah", u"بسم الله" }, { "bismilah", u"بسم الله" },
    { "wallah", u"والله" }, { "walla", u"والله" }, { "wallahi", u"والله" }, { "billah", u"بالله" }, { "yallah", u"يلا" }, { "yalla", u"يلا" },
    { "inshallah", u"إن شاء الله" }, { "inshaallah", u"إن شاء الله" }, { "insha2allah", u"إن شاء الله" }, { "enshallah", u"إن شاء الله" },
    { "mashallah", u"ما شاء الله" }, { "mashaallah", u"ما شاء الله" }, { "alhamdulillah", u"الحمد لله" }, { "al7amdulillah", u"الحمد لله" }, { "elhamdulillah", u"الحمد لله" }, { "hamdulillah", u"الحمد لله" },
    { "subhanallah", u"سبحان الله" }, { "sub7anallah", u"سبحان الله" }, { "astaghfirullah", u"أستغفر الله" },
};

constexpr float kRarity = .35f; // how much being uncommon counts against a word

bool isVowel(char c) { return c && strchr("aeiou", c); }

// Letters that only differ in how heavy they sound; the rest of a word is lower case.
QByteArray normal(const QString &latin)
{
    QByteArray s = latin.toLatin1();
    const bool shouting = s.size() > 1 && s == s.toUpper();
    for (qsizetype i = 0; i < s.size(); ++i)
        if (shouting || i == 0 ? !strchr("DSTHZ", s[i]) || shouting : !strchr("DSTHZ", s[i]))
            s[i] = char(tolower(s[i]));
    return s.replace('-', "");
}
}

struct Arabish::Search
{
    const QString &text;
    const QList<Entry> &words;
    QByteArray latin;
    QHash<QString, float> found;
    QString before; // the prefix in front of the word
    float worst = 9; // costs above this are not worth following
    int steps = 0;

    char16_t letter(qsizetype word, int at) const { return at < words[word].length ? text[words[word].start + at].unicode() : 0; }

    // Narrows the words lo..hi, alike up to `depth`, to those with c next.
    std::pair<qsizetype, qsizetype> narrow(qsizetype lo, qsizetype hi, int depth, char16_t c) const
    {
        const auto first = [&](char16_t than) {
            qsizetype a = lo, b = hi;
            while (a < b) {
                const qsizetype m = (a + b) / 2;
                letter(m, depth) < than ? a = m + 1 : b = m;
            }
            return a;
        };
        const qsizetype a = first(c);
        return { a, a < hi && letter(a, depth) == c ? first(char16_t(c + 1)) : a };
    }

    void walk(qsizetype at, qsizetype start, qsizetype lo, qsizetype hi, int depth, float cost)
    {
        if (cost > worst || ++steps > 60000)
            return;
        if (at == latin.size()) {
            if (words[lo].length == depth && depth) {
                const float total = cost + words[lo].rarity / 4.f * kRarity;
                const QString word = before + QStringView(text).sliced(words[lo].start, depth);
                found.insert(word, qMin(total, found.value(word, 1e9f)));
            }
            return;
        }
        for (const Reading &r : kReadings) {
            if (r.latin[0] != latin[at])
                continue;
            const qsizetype size = qsizetype(strlen(r.latin));
            if (latin.size() - at < size || memcmp(latin.constData() + at, r.latin, size_t(size)))
                continue;
            qsizetype next = at + size;
            const bool first = at == start, last = next == latin.size();
            if ((r.where == First && !first) || (r.where == Last && !last) || (r.where == Inside && (first || last)))
                continue;
            // A doubled consonant is one letter with a shadda.
            if (!isVowel(latin[at]) && latin[at] != '2' && latin.size() - next >= size && !memcmp(latin.constData() + next, r.latin, size_t(size)))
                follow(r, next + size, start, lo, hi, depth, cost);
            follow(r, next, start, lo, hi, depth, cost);
        }
    }
    void follow(const Reading &r, qsizetype next, qsizetype start, qsizetype lo, qsizetype hi, int depth, float cost)
    {
        for (const char16_t *c = r.arabic; *c; ++c) {
            std::tie(lo, hi) = narrow(lo, hi, depth++, *c);
            if (lo >= hi)
                return;
        }
        walk(next, start, lo, hi, depth, cost + r.cost);
    }

    void prefixed(const QString &prefix, qsizetype from, float cost)
    {
        if (latin.size() - from < (from ? 2 : 1))
            return;
        before = prefix;
        steps = 0;
        walk(from, from, 0, words.size(), 0, cost);
    }
};

Arabish::Arabish(const QString &folder) : m_file(folder + QStringLiteral("/arabish.txt")) {}

void Arabish::load()
{
    if (!m_words.isEmpty())
        return;
    QFile words(QStringLiteral(":/words/ar.txt"));
    if (words.open(QIODevice::ReadOnly))
        m_text = QString::fromUtf8(words.readAll());
    m_words.reserve(m_text.count(u'\n'));
    // Each line is a word and then one character for how rare it is.
    for (qsizetype start = 0, end; (end = m_text.indexOf(u'\n', start)) > start; start = end + 1)
        m_words.append({ start, ushort(end - start - 1), uchar(m_text[end - 1].unicode() - '0') });
    QFile learned(m_file);
    if (learned.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(learned.readAll()).split(u'\n'))
            if (const qsizetype tab = line.indexOf(u'\t'); tab > 0) {
                QStringList &all = m_learned[line.first(tab)];
                all.removeAll(line.sliced(tab + 1));
                all.prepend(line.sliced(tab + 1));
            }
}

QStringList Arabish::candidates(const QString &latin, int most)
{
    load();
    const QByteArray s = normal(latin);
    if (s.isEmpty() || m_words.isEmpty())
        return {};
    Search search{ m_text, m_words, s, {}, {} };
    for (const Prefix &p : kPrefixes)
        if (s.startsWith(p.latin))
            search.prefixed(QString::fromUtf16(p.arabic), qsizetype(strlen(p.latin)), p.cost);
    // As it is said: ashams and ash-shams for الشمس.
    if (const qsizetype skip = s.startsWith("wa") ? 1 : 0; s.size() > 4 && isVowel(s[skip]))
        for (const char *sun : kSunLetters) {
            const QByteArray twice = QByteArray(sun) + sun;
            if (s.sliced(skip + 1).startsWith(twice))
                search.prefixed(skip ? QStringLiteral("وال") : QStringLiteral("ال"), skip + 1 + qsizetype(strlen(sun)), .2f);
        }

    QList<std::pair<float, QString>> order;
    for (auto it = search.found.cbegin(); it != search.found.cend(); ++it)
        order.append({ it.value(), it.key() });
    std::sort(order.begin(), order.end());
    QStringList all = m_learned.value(latin.toLower());
    for (const Phrase &p : kPhrases)
        if (const QString phrase = QString::fromUtf16(p.arabic); s == p.latin && !all.contains(phrase))
            all.append(phrase);
    for (const auto &[cost, word] : order) {
        if (all.size() >= most - 1)
            break;
        if (!all.contains(word))
            all.append(word);
    }
    const QString spelled = literal(latin);
    if (!spelled.isEmpty() && !all.contains(spelled))
        all.append(spelled);
    return all.first(qMin(all.size(), most));
}

QString Arabish::literal(const QString &latin)
{
    const QByteArray s = normal(latin);
    QString out;
    for (qsizetype i = 0; i < s.size();) {
        // The longest spelling, in its usual reading.
        const Reading *best = nullptr;
        for (const Reading &r : kReadings) {
            const qsizetype size = qsizetype(strlen(r.latin));
            const bool first = i == 0, last = i + size == s.size();
            if (s.size() - i < size || memcmp(s.constData() + i, r.latin, size_t(size)) || !*r.arabic || r.cost > .8f)
                continue;
            if ((r.where == First && !first) || (r.where == Last && !last) || (r.where == Inside && (first || last)))
                continue;
            if (r.where == Last && size == 1)
                continue;
            if (!best || size > qsizetype(strlen(best->latin)))
                best = &r;
        }
        if (!best) {
            ++i;
            continue;
        }
        out += QString::fromUtf16(best->arabic);
        const qsizetype size = qsizetype(strlen(best->latin));
        i += size;
        if (!isVowel(best->latin[0]) && s.size() - i >= size && !memcmp(s.constData() + i, best->latin, size_t(size)))
            i += size;
    }
    return out;
}

void Arabish::learn(const QString &latin, const QString &arabic)
{
    load();
    const QString key = latin.toLower();
    QStringList &all = m_learned[key];
    if (!all.isEmpty() && all.first() == arabic)
        return;
    all.removeAll(arabic);
    all.prepend(arabic);
    QDir().mkpath(QFileInfo(m_file).path());
    QFile f(m_file);
    if (f.open(QIODevice::Append))
        f.write((key + u'\t' + arabic + u'\n').toUtf8());
}

bool Arabish::isLetter(QChar c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'2' && c <= u'9' ) || c == u'\'';
}
