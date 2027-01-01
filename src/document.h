#pragma once
#include <QByteArray>
#include <QString>

// One text file on disk. Keeps its line endings and byte-order mark, saves
// atomically, and notices when another program has changed the file.
class DocumentFile
{
public:
    bool load(const QString &path, QString *error);
    bool save(const QString &text, QString *error);
    bool changedOnDisk() const;  // content differs from what we last read or wrote
    bool exists() const;
    void acceptDiskVersion();    // the next save may replace what is on disk now
    void setPath(const QString &path) { m_path = path; } // after a rename
    void clear() { *this = DocumentFile(); }

    QString path() const { return m_path; }
    QString text() const { return m_text; } // last loaded or saved, "\n" line endings

private:
    QByteArray encode(const QString &text) const;
    QString m_path, m_text;
    QByteArray m_hash;
    bool m_crlf = false, m_bom = false;
};
