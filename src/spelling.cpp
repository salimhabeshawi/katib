#include "spelling.h"
#include "filemgr.hxx"
#include "hunspell.hxx"
#include <numeric>
#include <functional>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QResource>
#include <QSaveFile>
#include <QSemaphore>

static constexpr const char *kNames[] = { "ar", "en", "fa", "ur" };

struct Spelling::Loaded
{
    struct One { QByteArray affixes, words; std::unique_ptr<Hunspell> hunspell; };
    One all[Languages];
};

Spelling::Spelling(const QString &folder, QObject *parent)
    : QObject(parent), m_file(folder + QStringLiteral("/dictionary.txt")), m_loaded(std::make_unique<Loaded>())
{
    m_pool.setMaxThreadCount(1);
    QFile f(m_file);
    if (f.open(QIODevice::ReadOnly))
        for (const QString &w : QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts))
            m_own.insert(plain(w.trimmed()));
}

Spelling::~Spelling()
{
    m_closing = true;
    m_pool.clear();
    m_pool.waitForDone();
}

QString Spelling::plain(const QString &word)
{
    QString s = word;
    s.removeIf([](QChar c) { return (c.isMark() && c.script() != QChar::Script_Latin) || c == u'\u0640'; });
    return s.replace(u'’', u'\'');
}

// The language of the Arabic-script words of a line, from letters that only some have.
static Spelling::Language arabicScript(const QString &line)
{
    int arabic = 0, persian = 0, urdu = 0;
    for (QChar c : line) {
        switch (c.unicode()) {
        case 0x629: case 0x643: case 0x649: case 0x64a: case 0x623: case 0x625: ++arabic; break; // ة ك ى ي أ إ
        case 0x679: case 0x688: case 0x691: case 0x6ba: case 0x6be: case 0x6c1: case 0x6c3: case 0x6d2: ++urdu; break; // ٹ ڈ ڑ ں ھ ہ ۃ ے
        case 0x67e: case 0x686: case 0x698: case 0x6a9: case 0x6af: case 0x6cc: ++persian; break; // پ چ ژ ک گ ی
        default: break;
        }
    }
    if (arabic >= persian + urdu)
        return Spelling::Arabic;
    return urdu ? Spelling::Urdu : Spelling::Persian;
}

QList<Spelling::Word> Spelling::words(const QString &line)
{
    static const QRegularExpression others(QStringLiteral(
        "(`+)(?!`).*?(?<!`)\\1(?!`)|(?<![\\\\$])\\$\\$?(?![\\s$])[^$]*?(?<![\\s\\\\])\\$\\$?(?![0-9$])|\\]\\([^)]*\\)|\\]\\[[^\\]]*\\]|^\\s*\\[[^\\]]+\\]:.*$|\\[[\\^!][^\\]]*\\]|(?:https?://|www\\.)\\S+|</?[A-Za-z][^>]*>|&\\w+;|[^\\s<>()\\[\\]]+@[^\\s<>()\\[\\]]+|[^\\s<>()\\[\\]]*[\\\\/_#]\\w[^\\s<>()\\[\\]]*|\\b[\\w-]+(?:\\.[A-Za-z]\\w*)+\\b"));
    QString text = line;
    for (auto it = others.globalMatch(line); it.hasNext();) {
        const auto m = it.next();
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i)
            text[i] = u'`';
    }
    enum Kind { None, Latin, ArabicScript, HebrewScript, Digit, Other };
    const auto kind = [](QChar c) {
        if (c.isLetter() || c == u'\u0640') {
            switch (c.script()) {
            case QChar::Script_Latin: return Latin;
            case QChar::Script_Arabic: return ArabicScript;
            case QChar::Script_Hebrew: return HebrewScript;
            default: return c == u'\u0640' ? ArabicScript : Other;
            }
        }
        return c.isDigit() ? Digit : None;
    };
    QList<Word> all;
    Language script = Languages;
    for (int i = 0; i < text.size();) {
        const Kind k = kind(text[i]);
        if (k == None) {
            ++i;
            continue;
        }
        const int start = i;
        bool ok = k != Digit && k != Other && k != HebrewScript; // there is no dictionary for Hebrew
        int letters = 0, capitals = 0;
        for (; i < text.size(); ++i) {
            const QChar c = text[i];
            const Kind here = kind(c);
            if (here == Digit || here == Other)
                ok = false;
            if (here == k) {
                ++letters;
                capitals += c.isUpper() && i > start;
                ok = ok && (k != Latin || c.unicode() < 0x80); // é and such: some other language
            } else if (here == None && !c.isMark() && c != u'\u200c') {
                const bool joins = k == Latin && (c == u'\'' || c == u'’');
                if (!joins || i + 1 >= text.size() || kind(text[i + 1]) != k)
                    break;
            } else if (here == Latin || here == ArabicScript || here == HebrewScript) {
                break; // as in وLinux
            }
        }
        // Names such as PySide and PDF are not words.
        if (!ok || letters < 2 || capitals)
            continue;
        if (k == ArabicScript && script == Languages)
            script = arabicScript(line);
        all.append({ start, i - start, k == Latin ? English : script });
    }
    return all;
}

Hunspell *Spelling::dictionary(Language language)
{
    Loaded::One &d = m_loaded->all[language];
    if (!d.hunspell) {
        const auto read = [&](const char *suffix) {
            return QResource(QStringLiteral(":/dictionaries/") + QLatin1StringView(kNames[language]) + QLatin1StringView(suffix)).uncompressedData();
        };
        d.affixes = read(".aff");
        d.words = read(".dic");
        const std::string_view affixes(d.affixes.constData(), size_t(d.affixes.size())), words(d.words.constData(), size_t(d.words.size()));
        d.hunspell = std::make_unique<Hunspell>(FileMgr::name(&affixes).c_str(), FileMgr::name(&words).c_str());
        d.affixes.clear(); // Hunspell has its own copy
        d.words.clear();
    }
    return d.hunspell.get();
}

bool Spelling::look(const QString &word, Language language)
{
    Hunspell *d = dictionary(language);
    if (d->spell(word.toStdString()))
        return true;
    if (language == Arabic && word.size() > 3 && (word[0] == u'و' || word[0] == u'ف')) // "and" is written joined
        return d->spell(word.sliced(1).toStdString());
    if (language == Persian && word.contains(u'\u200c')) { // parts joined without a gap
        const QStringList parts = word.split(u'\u200c', Qt::SkipEmptyParts);
        return std::all_of(parts.begin(), parts.end(), [&](const QString &p) { return d->spell(p.toStdString()); });
    }
    return false;
}

Spelling::State Spelling::check(const QString &word, Language language)
{
    const QString w = plain(word);
    if (m_own.contains(w))
        return Right;
    const auto it = m_known.constFind({ w, language });
    if (it != m_known.cend())
        return *it;
    if (m_known.size() > 200000)
        m_known.clear();
    m_known.insert({ w, language }, Unknown);
    m_waiting.append({ w, language });
    post();
    return Unknown;
}

void Spelling::post()
{
    if (m_busy || m_waiting.isEmpty())
        return;
    m_busy = true;
    // Later, so that all the words of a screen go together.
    QMetaObject::invokeMethod(this, [this] {
        m_pool.start([this, batch = std::exchange(m_waiting, {})] {
            QList<State> states;
            for (const Key &k : batch) {
                if (m_closing)
                    return;
                states.append(look(k.first, Language(k.second)) ? Right : Wrong);
            }
            QMetaObject::invokeMethod(this, [this, batch, states] {
                for (qsizetype i = 0; i < batch.size(); ++i)
                    m_known.insert(batch[i], states[i]);
                m_busy = false;
                emit checked();
                post();
            }, Qt::QueuedConnection);
        });
    }, Qt::QueuedConnection);
}

Spelling::State Spelling::checkNow(const QString &word, Language language)
{
    const QString w = plain(word);
    if (m_own.contains(w))
        return Right;
    if (const State s = m_known.value({ w, language }); s != Unknown)
        return s;
    QSemaphore done;
    State s = Unknown;
    m_pool.start([&] {
        s = look(w, language) ? Right : Wrong;
        done.release();
    }, 1);
    done.acquire();
    m_known.insert({ w, language }, s);
    return s;
}

// The mistakes people make most: hamzas, ى and ي, ة and ه, the silent ا after و, and a
// long vowel written for a short one. Hunspell finds these too, but far down its list.
QStringList Spelling::likelyArabic(const QString &word)
{
    QStringList all;
    const auto add = [&](const QString &s) {
        if (s != word && s.size() > 1 && !all.contains(s) && look(s, Arabic))
            all << s;
    };
    static const QList<QString> alike{ QStringLiteral("اأإآ"), QStringLiteral("ىي"), QStringLiteral("ةه"), QStringLiteral("ؤوئء") };
    QStringList forms{ word };
    // From the end, where most of these are, and not the ا of ال.
    for (qsizetype i = word.size() - 1; i >= (word.startsWith(u"ال") ? 1 : 0); --i)
        for (const QString &group : alike) {
            // Letters inside a word are only rarely ى or ة.
            if (!group.contains(word[i]) || ((word[i] == u'ي' || word[i] == u'ه') && i + 1 < word.size()))
                continue;
            for (qsizetype k = 0, n = forms.size(); k < n && forms.size() < 64; ++k)
                for (QChar c : group)
                    if (c != word[i]) {
                        QString s = forms[k];
                        s[i] = c;
                        forms << s;
                    }
        }
    const auto changes = [&](const QString &s) { return std::inner_product(s.begin(), s.end(), word.begin(), 0, std::plus<>(), std::not_equal_to<>()); };
    std::stable_sort(forms.begin(), forms.end(), [&](const QString &a, const QString &b) { return changes(a) < changes(b); });
    for (const QString &s : std::as_const(forms))
        add(s);
    if (word.endsWith(u'و'))
        add(word + u'ا');
    if (word.endsWith(u"وا"))
        add(word.chopped(1));
    for (qsizetype i = 1; i + 1 < word.size(); ++i)
        if (QStringView(u"اوي").contains(word[i]))
            add(QString(word).remove(i, 1));
    return all;
}

void Spelling::suggest(const QString &word, Language language, QObject *context, std::function<void(const QStringList &)> done)
{
    m_pool.start([this, w = plain(word), language, guard = QPointer<QObject>(context), done = std::move(done)] {
        QStringList all;
        if (language == Arabic)
            all = likelyArabic(w);
        for (const std::string &s : dictionary(language)->suggest(w.toStdString()))
            if (const QString one = QString::fromStdString(s); !all.contains(one))
                all << one;
        QMetaObject::invokeMethod(this, [guard, done, all] {
            if (guard)
                done(all);
        }, Qt::QueuedConnection);
    }, 1);
}

void Spelling::addWord(const QString &word)
{
    const QString w = plain(word);
    if (m_own.contains(w))
        return;
    m_own.insert(w);
    QDir().mkpath(QFileInfo(m_file).path());
    QByteArray all;
    if (QFile old(m_file); old.open(QIODevice::ReadOnly))
        all = old.readAll();
    if (!all.isEmpty() && !all.endsWith('\n'))
        all += '\n';
    QSaveFile f(m_file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(all + w.toUtf8() + '\n');
        f.commit();
    }
    emit checked();
}

void Spelling::skipWord(const QString &word)
{
    m_own.insert(plain(word));
    emit checked();
}
