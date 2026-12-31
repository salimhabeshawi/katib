#pragma once
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// Arabic typed with Latin letters: "mar7aba" or "marhaba" for مرحبا. Finds common words
// that could be spelled that way, and remembers what was chosen. Works offline.
class Arabish
{
public:
    explicit Arabish(const QString &folder); // where choices are remembered

    // Best first. The last one is spelled letter by letter, for names and rare words.
    QStringList candidates(const QString &latin, int most = 5);
    void learn(const QString &latin, const QString &arabic);
    bool prefers(const QString &latin, const QString &word) { load(); return m_learned.value(latin.toLower()).value(0) == word; }

    static bool isLetter(QChar c); // can be part of a word, digits such as 3 and 7 included
    static QString literal(const QString &latin);

private:
    struct Entry { qsizetype start; ushort length; uchar rarity; };
    struct Search;
    void load();

    QString m_file, m_text;
    QList<Entry> m_words; // in order of their letters
    QHash<QString, QStringList> m_learned; // latest first
};
