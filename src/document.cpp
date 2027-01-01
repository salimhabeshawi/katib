#include "document.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QStringDecoder>

static QByteArray hashOf(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha1);
}

static QString tr(const char *s) { return QCoreApplication::translate("DocumentFile", s); }

bool DocumentFile::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = f.errorString();
        return false;
    }
    const QByteArray raw = f.readAll();
    if (f.error() != QFile::NoError) {
        *error = f.errorString();
        return false;
    }
    QByteArrayView body = raw;
    const bool bom = body.startsWith("\xEF\xBB\xBF");
    if (bom)
        body = body.sliced(3);
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decode(body);
    // Saving wrongly decoded text would destroy the original bytes.
    if (decode.hasError() || body.contains('\0')) {
        *error = tr("This file is not UTF-8 text.");
        return false;
    }
    m_crlf = text.contains(QStringLiteral("\r\n"));
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n');
    m_bom = bom;
    m_path = path;
    m_text = text;
    m_hash = hashOf(raw);
    return true;
}

QByteArray DocumentFile::encode(const QString &text) const
{
    QString t = text;
    if (m_crlf)
        t.replace(u'\n', QStringLiteral("\r\n"));
    return (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + t.toUtf8();
}

bool DocumentFile::save(const QString &text, QString *error)
{
    const QByteArray data = encode(text);
    QSaveFile f(m_path);
    // Some folders let you edit files but not create new ones beside them.
    f.setDirectWriteFallback(true);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        *error = f.errorString();
        return false;
    }
    m_text = text;
    m_hash = hashOf(data);
    return true;
}

bool DocumentFile::exists() const { return QFile::exists(m_path); }

bool DocumentFile::changedOnDisk() const
{
    QFile f(m_path);
    return f.open(QIODevice::ReadOnly) && hashOf(f.readAll()) != m_hash;
}

void DocumentFile::acceptDiskVersion()
{
    QFile f(m_path);
    if (f.open(QIODevice::ReadOnly))
        m_hash = hashOf(f.readAll());
}
