#pragma once
#include <QColor>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <memory>

class QPainter;
class QTextLayout;

// Formulas in LaTeX's notation: set in type for the preview and the PDF, and written as
// MathML for HTML and as an equation Word can edit.
namespace MathText {

struct Box // a formula ready to be drawn; the baseline is at y = 0
{
    struct Glyph { quint32 id; QPointF at; double size; QColor color; };
    struct Rule { QRectF rect; QColor color; };
    struct Words { std::shared_ptr<QTextLayout> layout; QPointF at; QColor color; };
    double width = 0, ascent = 0, descent = 0;
    QList<Glyph> glyphs;
    QList<Rule> rules;
    QList<Words> words;

    void paint(QPainter &p, QPointF baseline, const QColor &color) const;
};

// `display` is for a formula on a line of its own. Words in it use the font family given.
std::shared_ptr<const Box> layOut(const QString &tex, double size, bool display, const QString &family);
QString mathml(const QString &tex, bool display);
QString omml(const QString &tex);
QStringList problems(const QString &tex); // commands that are not known
}
