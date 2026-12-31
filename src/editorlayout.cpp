#include "editorlayout.h"
#include "highlighter.h"
#include "markdown.h"
#include <QGuiApplication>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QWidget>

// Distance between lines, relative to the height of the Latin font. Arabic fonts are
// much taller, so without this Arabic and English lines would be spaced differently.
static constexpr qreal kPitch = 1.7;
// Paragraphs laid out here have this tab width. The base class sometimes lays one
// out by itself, and this is how that is noticed and corrected.
static constexpr qreal kTabStop = 32.5;

// The same answer as the preview gives, from one line of Markdown.
static Direction lineDirection(const QString &text)
{
    if (Markdown::firstStrong(text) == Direction::Auto)
        return Direction::Auto;
    // The x of a ticked task is not text.
    static const QRegularExpression task(QStringLiteral("^\\s*(?:[-+*]|\\d{1,9}[.)])\\s+\\[[xX]\\]\\s"));
    const auto m = task.match(text);
    QString rest = m.hasMatch() ? text.sliced(m.capturedLength()) : text;
    // Code, addresses and tags only count when there is nothing else.
    static const QRegularExpression others(QStringLiteral("(`+)(?!`).*?(?<!`)\\1(?!`)|(?<![\\\\$])\\$\\$?(?![\\s$])[^$]*?(?<![\\s\\\\])\\$\\$?(?![0-9$])|\\]\\([^)]*\\)|\\[\\^[^\\]]*\\]|(?:https?://|www\\.)\\S+|</?[A-Za-z][^>]*>|\\S+@\\S+"));
    if (rest.contains(others)) {
        QString words = rest;
        if (const Direction d = Markdown::textDirection(words.replace(others, QStringLiteral(" "))); d != Direction::Auto)
            return d;
    }
    return Markdown::textDirection(rest);
}

Direction EditorLayout::ownDirection(const QTextBlock &block) const
{
    if (block == m_held && m_heldDirection != Direction::Auto)
        return m_heldDirection;
    const Direction d = lineDirection(block.text());
    return d != Direction::Auto ? d : lineDirection(block.layout()->preeditAreaText()); // text an input method is still composing
}

void EditorLayout::hold(const QTextBlock &block)
{
    if (block == m_held)
        return;
    const QTextBlock old = m_held;
    const Direction before = m_heldDirection;
    m_held = block;
    m_heldDirection = lineDirection(block.text());
    if (m_direction != Direction::Auto || !old.isValid() || before == Direction::Auto || lineDirection(old.text()) == before)
        return;
    // The line being left turns around now.
    old.layout()->clearLayout();
    clearFollowing(old);
    requestUpdate();
}

void EditorLayout::refresh(QTextBlock block)
{
    block.layout()->clearLayout();
    requestUpdate();
}

// Lines without letters take their direction from the text above them.
void EditorLayout::clearFollowing(const QTextBlock &block)
{
    int limit = 50;
    for (QTextBlock b = block.next(); b.isValid() && limit-- && lineDirection(b.text()) == Direction::Auto; b = b.next())
        b.layout()->clearLayout();
}

void EditorLayout::setDirection(Direction d)
{
    m_direction = d;
    for (QTextBlock b = document()->firstBlock(); b.isValid(); b = b.next())
        b.layout()->clearLayout();
    requestUpdate();
}

bool EditorLayout::isRightToLeft(const QTextBlock &block) const
{
    if (Highlighter::isCode(block))
        return false;
    if (m_direction != Direction::Auto)
        return m_direction == Direction::Rtl;
    // A line with no letters yet, such as a new list item, follows the text above it.
    int limit = 50;
    for (QTextBlock b = block; b.isValid() && limit--; b = b.previous()) {
        if (b != block && Highlighter::isCode(b))
            continue;
        if (const Direction d = ownDirection(b); d != Direction::Auto)
            return d == Direction::Rtl;
    }
    return QGuiApplication::layoutDirection() == Qt::RightToLeft;
}

void EditorLayout::layOut(QTextBlock block) const
{
    const bool rtl = isRightToLeft(block);
    QTextLayout *tl = block.layout();
    QTextOption option = document()->defaultTextOption();
    option.setTextDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    option.setAlignment((rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute);
    option.setTabStopDistance(kTabStop);
    tl->setTextOption(option);

    const qreal margin = document()->documentMargin();
    const qreal width = qMax(1, m_viewport->width()) - 2 * margin;
    const qreal pitch = QFontMetricsF(document()->defaultFont()).height() * kPitch;
    qreal y = 0;
    tl->beginLayout();
    for (QTextLine line = tl->createLine(); line.isValid(); line = tl->createLine()) {
        line.setLeadingIncluded(true);
        line.setLineWidth(width);
        y += qMax(line.height() * 0.1, pitch - line.height());
        line.setPosition({ margin, y });
        y += line.height();
    }
    tl->endLayout();

    const int before = document()->lineCount();
    block.setLineCount(block.isVisible() ? tl->lineCount() : 0);
    if (document()->lineCount() != before)
        emit const_cast<EditorLayout *>(this)->documentSizeChanged(documentSize());
}

QRectF EditorLayout::blockBoundingRect(const QTextBlock &block) const
{
    if (block.isValid() && (!block.layout()->lineCount() || block.layout()->textOption().tabStopDistance() != kTabStop))
        layOut(block);
    return QPlainTextDocumentLayout::blockBoundingRect(block);
}

void EditorLayout::documentChanged(int from, int removed, int added)
{
    // A line keeps its direction while it is being written, unless it is emptied.
    if (!m_held.isValid() || m_heldDirection == Direction::Auto || Markdown::firstStrong(m_held.text()) == Direction::Auto)
        m_heldDirection = m_held.isValid() ? lineDirection(m_held.text()) : Direction::Auto;
    QPlainTextDocumentLayout::documentChanged(from, removed, added);
    const QTextBlock last = document()->findBlock(qMax(0, from + qMax(0, added - 1)));
    for (QTextBlock b = document()->findBlock(from); b.isValid(); b = b.next()) {
        b.layout()->clearLayout();
        if (b == last)
            break;
    }
    if (m_direction != Direction::Auto)
        return;
    clearFollowing(last);
}
