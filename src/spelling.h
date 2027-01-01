#pragma once
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <functional>
#include <memory>

class Hunspell;

// Spellcheck for the five languages Katib knows. Dictionaries are part of the program and
// are read on another thread the first time a language is met, so typing never waits.
class Spelling : public QObject
{
    Q_OBJECT
public:
    enum Language { Arabic, English, Persian, Urdu, Languages };
    enum State { Unknown, Right, Wrong };
    struct Word { int start, length; Language language; };

    explicit Spelling(const QString &folder, QObject *parent = nullptr); // where the user's own words are kept
    ~Spelling() override;

    // The words to check in a line of Markdown: not code, addresses or tags.
    static QList<Word> words(const QString &line);
    static QString plain(const QString &word); // without vowel marks

    // Unknown until the other thread has looked; checked() follows.
    State check(const QString &word, Language language);
    State checkNow(const QString &word, Language language); // waits
    void suggest(const QString &word, Language language, QObject *context, std::function<void(const QStringList &)> done);
    void addWord(const QString &word); // to the user's own
    void skipWord(const QString &word); // until the program closes

signals:
    void checked();

private:
    using Key = std::pair<QString, int>;
    void post();
    bool look(const QString &word, Language language); // only on the other thread
    QStringList likelyArabic(const QString &word);
    Hunspell *dictionary(Language language);

    QString m_file;
    QSet<QString> m_own;
    QHash<Key, State> m_known;
    QList<Key> m_waiting;
    bool m_busy = false;
    struct Loaded;
    std::unique_ptr<Loaded> m_loaded; // belongs to the other thread
    std::atomic<bool> m_closing = false;
    QThreadPool m_pool; // last: its destructor waits
};
