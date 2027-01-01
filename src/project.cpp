#include "project.h"
#include <QDir>
#include <QDirIterator>
#include <algorithm>

namespace Project {

bool isMarkdown(const QString &path)
{
    const QString s = path.toLower();
    return s.endsWith(u".md") || s.endsWith(u".markdown");
}

static void scan(const QString &dir, QStringList &out, int depth)
{
    // Hidden entries are excluded by default; linked folders are not followed, so
    // a link back to a parent cannot loop.
    const auto entries = QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &e : entries) {
        if (e.fileName().startsWith(u'.'))
            continue;
        if (e.isDir()) {
            if (!e.isSymLink() && depth < 32)
                scan(e.filePath(), out, depth + 1);
        } else if (isMarkdown(e.fileName())) {
            out << e.filePath();
        }
    }
}

QStringList listFiles(const QString &root)
{
    QStringList out;
    scan(QDir(root).absolutePath(), out, 0);
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        const int c = a.compare(b, Qt::CaseInsensitive);
        return c ? c < 0 : a < b;
    });
    return out;
}

QString fileNameWithSuffix(QString name)
{
    name = name.trimmed();
    return name.isEmpty() || isMarkdown(name) ? name : name + QStringLiteral(".md");
}

QString resolve(const QString &root, const QString &name)
{
    const QString file = fileNameWithSuffix(name);
    if (file.isEmpty() || QDir::isAbsolutePath(file))
        return {};
    const QString base = QDir::cleanPath(root);
    const QString path = QDir::cleanPath(base + u'/' + file);
    const QString prefix = base.endsWith(u'/') ? base : base + u'/';
    return path.startsWith(prefix) ? path : QString();
}

}
