#pragma once
#include "settings.h"
#include <QPlainTextDocumentLayout>
#include <QTextBlock>

// Lays out each paragraph in its own direction, keeps code left to right, and
// adds line spacing. QPlainTextDocumentLayout supports none of these.
class EditorLayout : public QPlainTextDocumentLayout
{
public:
    EditorLayout(QTextDocument *document, const QWidget *viewport) : QPlainTextDocumentLayout(document), m_viewport(viewport) {}
    void setDirection(Direction d);
    Direction direction() const { return m_direction; }
    bool isRightToLeft(const QTextBlock &block) const;

    // The line being edited. It keeps its direction, so that it does not jump from side to
    // side while words are typed, until another line is held.
    void hold(const QTextBlock &block);
    void refresh(QTextBlock block); // lay it out again
    void release() { m_held = {}; m_heldDirection = Direction::Auto; }

    QRectF blockBoundingRect(const QTextBlock &block) const override;

protected:
    void documentChanged(int from, int removed, int added) override;

private:
    void layOut(QTextBlock block) const;
    Direction ownDirection(const QTextBlock &block) const;
    void clearFollowing(const QTextBlock &block);
    const QWidget *m_viewport;
    QTextBlock m_held;
    Direction m_heldDirection = Direction::Auto;
    Direction m_direction = Direction::Auto;
};
