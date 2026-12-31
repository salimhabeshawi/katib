#pragma once
#include <QString>
#include <QStringList>

// Markdown files inside a project folder.
namespace Project {
bool isMarkdown(const QString &path);
QStringList listFiles(const QString &root); // absolute paths, hidden folders skipped
QString fileNameWithSuffix(QString name);   // trims, adds .md when there is no Markdown suffix
// Resolves a user-typed name inside root. Empty if it would escape the project.
QString resolve(const QString &root, const QString &name);
}
