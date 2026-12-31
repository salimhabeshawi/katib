#include "marks.h"
#include <QGlyphRun>
#include <QPainter>
#include <QRawFont>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>

namespace Marks {

bool isMark(QChar c)
{
    const ushort u = c.unicode();
    return (u >= 0x64b && u <= 0x65f && u != 0x653 && u != 0x654 && u != 0x655) || u == 0x670 || (u >= 0x610 && u <= 0x61a)
        || (u >= 0x6d6 && u <= 0x6ed && c.isMark()) || (u >= 0x591 && u <= 0x5c7 && c.isMark());
}

bool contains(const QString &text) { return std::any_of(text.begin(), text.end(), isMark); }

void draw(QPainter &p, const QTextBlock &block, QPointF at, const QColor &colour)
{
    const QTextLayout &layout = *block.layout();
    // Some fonts draw the dots of letters as glyphs without a width, just like marks.
    // Those are still there when the text is shaped without its marks.
    QString bare = block.text();
    bare.removeIf(isMark);
    QTextLayout plain(bare, layout.font());
    plain.setFormats({});
    plain.beginLayout();
    plain.createLine();
    plain.endLayout();
    QSet<std::pair<QString, quint32>> letters;
    for (const QGlyphRun &r : plain.glyphRuns())
        for (quint32 g : r.glyphIndexes())
            letters.insert({ r.rawFont().familyName(), g });

    // The editor's layouts forget their glyphs after painting. This brings them back.
    for (int i = 0; i < layout.lineCount(); ++i)
        layout.lineAt(i).cursorToX(layout.lineAt(i).textStart());

    // Fonts with letters of one width often give the marks that width too.
    QString own;
    for (QChar c : block.text())
        if (isMark(c) && !own.contains(c))
            own += c;

    p.save();
    p.setPen(colour);
    // The layout of a block does not know how long its text is.
    const int length = block.length() + int(layout.preeditAreaText().size());
    for (const QGlyphRun &r : layout.glyphRuns(0, length, QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions)) {
        const auto glyphs = r.glyphIndexes();
        const auto positions = r.positions();
        const auto advances = r.rawFont().advancesForGlyphIndexes(glyphs);
        const auto known = r.rawFont().glyphIndexesForString(own);
        QList<quint32> g;
        QList<QPointF> at2;
        for (qsizetype i = 0; i < glyphs.size(); ++i)
            if (glyphs[i] && (qFuzzyIsNull(advances[i].x()) || known.contains(glyphs[i])) && !letters.contains({ r.rawFont().familyName(), glyphs[i] })) {
                g.append(glyphs[i]);
                at2.append(positions[i]);
            }
        if (g.isEmpty())
            continue;
        QGlyphRun marks;
        marks.setRawFont(r.rawFont());
        marks.setGlyphIndexes(g);
        marks.setPositions(at2);
        p.drawGlyphRun(at, marks);
    }
    p.restore();
}

int remove(QTextDocument *document, int from, int to)
{
    int removed = 0;
    QTextCursor c(document);
    c.beginEditBlock();
    for (int end = to; end > from;) { // backwards, so that positions stay right
        if (!isMark(document->characterAt(end - 1))) {
            --end;
            continue;
        }
        int start = end - 1;
        while (start > from && isMark(document->characterAt(start - 1)))
            --start;
        c.setPosition(start);
        c.setPosition(end, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        removed += end - start;
        end = start;
    }
    c.endEditBlock();
    return removed;
}

}
