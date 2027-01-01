#pragma once
#include "markdown.h"

// Every function takes the document as Markdown::parse() returns it, reads images
// relative to `folder`, and returns the finished file. An empty result is a failure.
namespace Export {
QByteArray pdf(const Markdown::Block &document, const PageSetup &page, const QString &title, const QString &folder);
QByteArray html(const Markdown::Block &document, const PageSetup &page, const QString &title, const QString &folder);
QByteArray docx(const Markdown::Block &document, const PageSetup &page, const QString &title, const QString &folder);
}
