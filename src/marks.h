#pragma once
#include <QColor>
#include <QPointF>
#include <QString>

class QPainter;
class QTextDocument;
class QTextBlock;

// Vowel marks: Arabic tashkil and Hebrew nikkud.
namespace Marks {
bool isMark(QChar c);
bool contains(const QString &text);

// Draws the marks of a laid-out block again in a colour of their own, over the first drawing.
void draw(QPainter &p, const QTextBlock &block, QPointF at, const QColor &colour);

// Takes them out of part of a document, as one step for undo. Returns how many.
int remove(QTextDocument *document, int from, int to);
}
