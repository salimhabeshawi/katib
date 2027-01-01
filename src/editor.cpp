#include "editor.h"
#include "codelexer.h"
#include "composer.h"
#include "editorlayout.h"
#include "marks.h"
#include "pagelayout.h"
#include "theme.h"
#include <QGuiApplication>
#include <QInputMethod>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>

static constexpr int kColumn = 820;   // widest the text column gets
static constexpr int kGutterGap = 14;

class Gutter : public QWidget
{
public:
    explicit Gutter(Editor *e) : QWidget(e), m_editor(e) {}
    void paintEvent(QPaintEvent *event) override { m_editor->paintGutter(event); }
private:
    Editor *m_editor;
};

Editor::Editor(QWidget *parent) : QPlainTextEdit(parent)
{
    auto *doc = new QTextDocument(this);
    m_layout = new EditorLayout(doc, viewport());
    doc->setDocumentLayout(m_layout);
    setDocument(doc);
    m_highlighter = new Highlighter(doc);
    m_gutter = new Gutter(this);
    m_vim = new Vim(this);

    setFrameShape(QFrame::NoFrame);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setCenterOnScroll(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setPlaceholderText(tr("Start writing…"));
    setFontSize(13);

    connect(this, &QPlainTextEdit::blockCountChanged, this, &Editor::placeGutter);
    connect(this, &QPlainTextEdit::updateRequest, m_gutter, [this](const QRect &r, int dy) {
        dy ? m_gutter->scroll(0, dy) : m_gutter->update(0, r.y(), m_gutter->width(), r.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &Editor::unjoinLetter);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] { m_layout->hold(textCursor().block()); });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &Editor::updateHighlights);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { if (m_vim->hasHighlight() || !m_vim->selection().isEmpty()) updateHighlights(); });
    updateHighlights();
}

QString Editor::text() const { return document()->toRawText().replace(QChar::ParagraphSeparator, u'\n'); }

void Editor::openText(const QString &text)
{
    if (m_composer)
        m_composer->cancel();
    m_joined = {};
    m_layout->release();
    setPlainText(text);
    m_layout->hold(textCursor().block());
    m_vim->reset();
    placeGutter();
}

void Editor::replaceText(const QString &text)
{
    const int position = textCursor().position(), scroll = verticalScrollBar()->value();
    QTextCursor c(document());
    c.select(QTextCursor::Document);
    c.insertText(text);
    c.setPosition(qMin(position, document()->characterCount() - 1));
    setTextCursor(c);
    verticalScrollBar()->setValue(scroll);
}

void Editor::setDirection(Direction d)
{
    m_layout->setDirection(d);
    placeGutter();
    viewport()->update();
}

Direction Editor::direction() const { return m_layout->direction(); }
bool Editor::isRightToLeft(int line) const { return m_layout->isRightToLeft(document()->findBlockByNumber(line)); }
bool Editor::isLineRightToLeft() const { return m_layout->isRightToLeft(textCursor().block()); }

void Editor::setFontSize(int points)
{
    PageLayout::loadFonts(); // so text looks the same on every computer
    QFont f(QStringList{ PageLayout::codeFamily(), PageLayout::defaultFamily(), QStringLiteral("Noto Sans Arabic"), QStringLiteral("Segoe UI") });
    f.setStyleHint(QFont::Monospace);
    f.setFeature("calt", 0); // it would join == and // into single signs
    f.setPointSize(points);
    setFont(f);
    refreshTheme();
    m_vim->updateCursorShape();
    m_gutterWidth = -1;
    placeGutter();
}

void Editor::refreshTheme()
{
    m_highlighter->setBaseFont(font());
    m_highlighter->rehighlight();
    updateHighlights();
    m_gutter->update();
}

void Editor::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange && m_gutter)
        placeGutter();
}

// Finding

bool Editor::findText(const QString &text, bool backward)
{
    m_find = text;
    return findNext(backward);
}

bool Editor::findNext(bool backward)
{
    if (m_find.isEmpty())
        return false;
    const auto flags = backward ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    QTextCursor from = textCursor();
    // Without a selection, step past a match that starts at the cursor.
    if (!backward && !from.hasSelection() && document()->find(m_find, from).selectionStart() == from.position())
        from.movePosition(QTextCursor::NextCharacter);
    QTextCursor hit = document()->find(m_find, from, flags);
    if (hit.isNull()) {
        QTextCursor edge(document());
        if (backward)
            edge.movePosition(QTextCursor::End);
        hit = document()->find(m_find, edge, flags);
    }
    if (hit.isNull())
        return false;
    if (m_vim->isCommandMode())
        hit.setPosition(hit.selectionStart());
    setTextCursor(hit);
    centerCursor();
    return true;
}

// Gutter

int Editor::gutterWidth() const
{
    int digits = 2;
    for (int n = blockCount(); n >= 100; n /= 10)
        ++digits;
    if (m_vim->isEnabled() && !m_vim->lineNumbers() && !m_vim->relativeNumbers())
        return kGutterGap;
    return 12 + fontMetrics().horizontalAdvance(u'9') * digits + kGutterGap;
}

void Editor::placeGutter()
{
    // Follows the first line that has text.
    QTextBlock first = document()->firstBlock();
    for (int i = 0; i < 50 && first.next().isValid() && first.text().trimmed().isEmpty(); ++i)
        first = first.next();
    const bool right = m_layout->direction() == Direction::Rtl
        || (m_layout->direction() == Direction::Auto && m_layout->isRightToLeft(first));
    const int gutter = gutterWidth();
    // Centre the column, and keep the gutter beside the text.
    const QRect r = contentsRect();
    const int bar = verticalScrollBar()->isVisible() ? verticalScrollBar()->width() : 0;
    const int side = qMax(8, (r.width() - bar - kColumn - gutter) / 2);
    const QMargins margins(right ? side : side + gutter, 0, right ? side + gutter : side, 0);
    if (margins != viewportMargins())
        setViewportMargins(margins);
    // With a right-to-left interface the scroll bar is on the left.
    const int left = r.left() + (layoutDirection() == Qt::RightToLeft ? bar : 0);
    m_gutter->setGeometry(right ? left + r.width() - bar - side - gutter : left + side, r.top(), gutter, r.height());
    m_gutterWidth = gutter;
    m_gutterRight = right;
    m_gutter->update();
}

void Editor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    placeGutter();
}

QString Editor::numberFor(int line, int current) const
{
    const bool on = !m_vim->isEnabled() || m_vim->lineNumbers();
    if (m_vim->isEnabled() && m_vim->relativeNumbers() && (line != current || !on))
        return QString::number(qAbs(line - current));
    return on ? QString::number(line + 1) : QString();
}

void Editor::paintGutter(QPaintEvent *event)
{
    QPainter p(m_gutter);
    const Theme &t = Theme::current();
    p.fillRect(event->rect(), t.page);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.8);
    p.setFont(f);
    const int current = textCursor().blockNumber();
    const int offset = viewport()->y() - m_gutter->y();
    qreal top = blockBoundingGeometry(firstVisibleBlock()).translated(contentOffset()).top() + offset;
    for (QTextBlock b = firstVisibleBlock(); b.isValid() && top <= event->rect().bottom(); b = b.next()) {
        const qreal height = blockBoundingRect(b).height();
        if (b.isVisible() && top + height >= event->rect().top() && b.layout()->lineCount()) {
            const QRectF line = b.layout()->lineAt(0).rect();
            const QRectF box(m_gutterRight ? kGutterGap : 0, top + line.top(), m_gutterWidth - kGutterGap, line.height());
            p.setPen(b.blockNumber() == current ? t.muted : t.faint);
            p.drawText(box, (m_gutterRight ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, numberFor(b.blockNumber(), current));
        }
        top += height;
    }
}

void Editor::updateHighlights()
{
    const Theme &t = Theme::current();
    QList<QTextEdit::ExtraSelection> all;
    QTextEdit::ExtraSelection s;
    s.format.setBackground(t.line);
    s.format.setProperty(QTextFormat::FullWidthSelection, true);
    s.cursor = textCursor();
    s.cursor.clearSelection();
    all << s;
    const auto add = [&](int from, int to, const QColor &colour) {
        QTextEdit::ExtraSelection e;
        e.format.setBackground(colour);
        e.cursor = QTextCursor(document());
        e.cursor.setPosition(from);
        e.cursor.setPosition(qMin(to, document()->characterCount() - 1), QTextCursor::KeepAnchor);
        all << e;
    };
    if (m_vim->isEnabled()) {
        if (m_vim->hasHighlight()) {
            const auto [top, bottom] = visibleLines();
            const VimText::Lines lines(document());
            const int from = lines.offset({ top, 0 });
            const QString text = lines.between(from, lines.offset({ bottom, lines.length(bottom) }));
            for (auto it = m_vim->highlighted().globalMatch(text); it.hasNext() && all.size() < 2000;) {
                const auto m = it.next();
                if (m.capturedLength())
                    add(from + int(m.capturedStart()), from + int(m.capturedEnd()), t.found);
            }
        }
        for (const auto &[from, to] : m_vim->selection())
            add(from, to, t.selection);
    }
    setExtraSelections(all);
    m_gutter->update();
}

// The first and last lines that can be seen in full, or nearly.
std::pair<int, int> Editor::visibleLines() const
{
    const QTextBlock first = firstVisibleBlock();
    if (!first.isValid())
        return { 0, 0 };
    int last = first.blockNumber();
    qreal y = contentOffset().y();
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        y += blockBoundingRect(b).height();
        if (y > viewport()->height())
            break;
        last = b.blockNumber();
    }
    return { first.blockNumber(), last };
}

// Scrolls so that the cursor is at the top (0), in the middle or at the bottom (1).
void Editor::scrollCursorTo(double where)
{
    if (where > 0 && where < 1)
        return centerCursor();
    const QTextBlock b = textCursor().block();
    int line = b.firstLineNumber() + b.layout()->lineForTextPosition(textCursor().positionInBlock()).lineNumber();
    verticalScrollBar()->setValue(line);
    if (where > 0)
        while (line > 0 && cursorRect().bottom() + cursorRect().height() < viewport()->height())
            verticalScrollBar()->setValue(--line);
}

void Editor::refreshNumbers()
{
    placeGutter();
    m_gutter->update();
}

bool Editor::event(QEvent *event)
{
    // Vim's Ctrl keys come before the window's shortcuts.
    if (event->type() == QEvent::ShortcutOverride && m_vim && m_vim->wantsShortcut(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    return QPlainTextEdit::event(event);
}

void Editor::mouseReleaseEvent(QMouseEvent *event)
{
    QPlainTextEdit::mouseReleaseEvent(event);
    if (m_vim->isEnabled() && event->button() == Qt::LeftButton)
        m_vim->mouseSelected();
}

// Keys

void Editor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        if (event->angleDelta().y())
            emit zoomRequested(event->angleDelta().y() > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void Editor::keyPressEvent(QKeyEvent *event)
{
    if (event->key() >= Qt::Key_Shift && event->key() <= Qt::Key_ScrollLock) {
        handleKey(event);
        return;
    }
    unjoinLetter();
    const int revision = document()->revision();
    handleKey(event);
    if (document()->revision() != revision && event->text().size() == 1 && event->text()[0].isLetter())
        joinLetter();
}

void Editor::handleKey(QKeyEvent *event)
{
    if (m_composer && !m_vim->isCommandMode() && m_composer->handleKey(event)) {
        event->accept();
        return;
    }
    if (m_vim->handleKey(event)) {
        event->accept();
        return;
    }
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    const bool typing = mods == Qt::NoModifier || mods == Qt::ShiftModifier;
    if (typing && m_smart && !m_vim->isCommandMode()) {
        const QString key = event->text();
        bool done = false;
        if (event->key() == Qt::Key_Backspace && mods == Qt::NoModifier)
            done = backspaceEmptyItem();
        else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && mods == Qt::NoModifier)
            done = !textCursor().hasSelection() && (splitBrackets() || splitFence() || newLine());
        else if (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab)
            done = tab(event->key() == Qt::Key_Backtab || mods == Qt::ShiftModifier);
        else if (key.size() == 1)
            done = typePair(key) || typeMarker(key[0]);
        if (done) {
            ensureCursorVisible();
            event->accept();
            return;
        }
    }
    // Left and Right go where they point, also in mixed text. For anything else,
    // visual movement picks the wrong end of right-to-left lines.
    const bool sideways = event->key() == Qt::Key_Left || event->key() == Qt::Key_Right;
    document()->setDefaultCursorMoveStyle(sideways ? Qt::VisualMoveStyle : Qt::LogicalMoveStyle);
    QPlainTextEdit::keyPressEvent(event);
    document()->setDefaultCursorMoveStyle(Qt::LogicalMoveStyle);
}

void Editor::finishComposing()
{
    unjoinLetter();
    if (m_composer && m_composer->isComposing()) {
        m_composer->finish();
        return;
    }
    const QString composing = textCursor().block().layout()->preeditAreaText();
    if (composing.isEmpty())
        return;
    // Asking the input method to commit can take effect too late, after the file was
    // saved or another one opened. So drop its copy and insert the text here.
    QGuiApplication::inputMethod()->reset();
    QInputMethodEvent event;
    event.setCommitString(composing);
    QPlainTextEdit::inputMethodEvent(&event);
}

QVariant Editor::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImEnabled && !testAttribute(Qt::WA_InputMethodEnabled))
        return false;
    return QPlainTextEdit::inputMethodQuery(query);
}

// Input methods such as fcitx and IBus deliver text here, not as key presses.
void Editor::inputMethodEvent(QInputMethodEvent *event)
{
    unjoinLetter();
    const QString text = event->commitString();
    const bool one = text.size() == 1 && text[0].isPrint();
    if (!m_vim->isCommandMode() && (text.isEmpty() || event->replacementLength() || !(one || m_vim->isEnabled()))) {
        if (!text.isEmpty() || !event->preeditString().isEmpty())
            m_vim->finishPending();
        QPlainTextEdit::inputMethodEvent(event);
        return;
    }
    // Treat text like typed text, so that pairs, lists and Vim commands work.
    QInputMethodEvent clear;
    QPlainTextEdit::inputMethodEvent(&clear);
    if (one) {
        QKeyEvent key(QEvent::KeyPress, 0, Qt::NoModifier, text);
        keyPressEvent(&key);
    } else if (!text.isEmpty()) {
        m_vim->commitText(text);
    }
    if (!event->preeditString().isEmpty() && !m_vim->isCommandMode()) { // the next word has already begun
        QInputMethodEvent rest(event->preeditString(), event->attributes());
        QPlainTextEdit::inputMethodEvent(&rest);
    }
    event->accept();
}

static const QRegularExpression &quotePattern()
{
    static const QRegularExpression re(QStringLiteral("^\\s*(?:>\\s?)+"));
    return re;
}

static const QRegularExpression &itemPattern()
{
    // 1 indent, 2 bullet, 3 number, 4 number suffix, 5 space, 6 task box
    static const QRegularExpression re(QStringLiteral("^(\\s*)(?:([-+*])|([0-9]{1,9}|[٠-٩]{1,9}|[۰-۹]{1,9})([.)]))(\\s+)(\\[[ xX]\\]\\s+)?"));
    return re;
}

bool Editor::backspaceEmptyItem()
{
    QTextCursor c = textCursor();
    if (c.hasSelection() || !c.atBlockEnd() || Highlighter::isInsideFence(c.block()))
        return false;
    const QString line = c.block().text();
    const auto m = itemPattern().match(line);
    if (!m.hasMatch() || m.capturedLength() != line.size())
        return false;
    c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    setTextCursor(c);
    return true;
}

void Editor::insertPair(const QString &open, const QString &close)
{
    QTextCursor c = textCursor();
    c.beginEditBlock();
    if (c.hasSelection()) {
        const int start = c.selectionStart(), end = c.selectionEnd();
        c.setPosition(end);
        c.insertText(close);
        c.setPosition(start);
        c.insertText(open);
        c.setPosition(start + int(open.size()));
        c.setPosition(end + int(open.size()), QTextCursor::KeepAnchor); // so markers can be stacked
    } else {
        c.insertText(open + close);
        c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, int(close.size()));
    }
    c.endEditBlock();
    setTextCursor(c);
}

bool Editor::typePair(const QString &key)
{
    static const QString open = QStringLiteral("([{«\"'"), close = QStringLiteral(")]}»\"'");
    const QChar k = key[0];
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    const QChar next = at < line.size() ? line[at] : QChar(), before = at > 0 ? line[at - 1] : QChar();

    if (!c.hasSelection() && close.contains(k) && next == k) { // step over
        c.movePosition(QTextCursor::NextCharacter);
        setTextCursor(c);
        return true;
    }
    const qsizetype i = open.indexOf(k);
    if (i < 0)
        return false;
    if (!c.hasSelection()) {
        if (before == u'\\')
            return false;
        // Keeps don't and closing quotes after a word natural.
        const bool symmetric = open[i] == close[i];
        if (symmetric && (before.isLetterOrNumber() || before.isMark() || next.isLetterOrNumber()))
            return false;
        if (!symmetric && next.isLetterOrNumber())
            return false;
    }
    insertPair(k, close[i]);
    return true;
}

// Length of the marker run in `text` that is still waiting for its closer, or 0.
static int openMarker(const QString &text, QChar marker)
{
    int open = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == u'\\') {
            ++i;
        } else if (text[i] == marker) {
            int run = 1;
            while (i + 1 < text.size() && text[i + 1] == marker)
                ++run, ++i;
            open = open == run ? 0 : open ? open : run;
        }
    }
    return open;
}

bool Editor::typeMarker(QChar marker)
{
    // A * at the start of a line may have been a bullet. What follows shows that it is not.
    if (QTextCursor c = textCursor(); !c.hasSelection() && c.atBlockEnd() && !marker.isSpace() && c.block().text().trimmed() == u"*" && c.block().text().endsWith(u'*') && !Highlighter::isInsideFence(c.block())) {
        c.insertText(marker == u'*' ? QStringLiteral("***") : marker + QStringLiteral("*"));
        c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, marker == u'*' ? 2 : 1);
        setTextCursor(c);
        return true;
    }
    if (!QStringView(u"*_~`").contains(marker))
        return false;
    QTextCursor c = textCursor();
    if (Highlighter::isInsideFence(c.block()) && !Highlighter::isFence(c.block().text()))
        return false;
    if (c.hasSelection()) {
        if (c.selectedText().contains(QChar::ParagraphSeparator))
            return false;
        insertPair(marker, marker);
        return true;
    }
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    if (marker == u'_' && ((at > 0 && line[at - 1].isLetterOrNumber()) || (at < line.size() && line[at].isLetterOrNumber())))
        return false;
    if (at > 0 && line[at - 1] == u'\\')
        return false;
    // "* " at the start of a line is a list, not emphasis.
    if (marker == u'*' && at == line.size() && line.trimmed().isEmpty())
        return false;

    int left = 0, right = 0;
    while (at - left > 0 && line[at - left - 1] == marker)
        ++left;
    while (at + right < line.size() && line[at + right] == marker)
        ++right;
    const int open = openMarker(line.left(at - left), marker);
    if (right > 0 && (left != right || open == left + right)) { // inside a closer: step over it
        c.movePosition(QTextCursor::NextCharacter);
        setTextCursor(c);
        return true;
    }
    // The end of emphasis whose start was typed on its own.
    if (!left && !right && at > 0 && !line[at - 1].isSpace() && open)
        return false;
    const int most = marker == u'`' || marker == u'*' ? 3 : 2;
    if (left == right && left < most) {
        insertPair(marker, marker);
        return true;
    }
    return false;
}

static QString indentOf(const QString &line)
{
    qsizetype i = 0;
    while (i < line.size() && line[i].isSpace())
        ++i;
    return line.left(i);
}

static QString indentUnit(const QString &indent) { return indent.contains(u'\t') ? QStringLiteral("\t") : QStringLiteral("    "); }

bool Editor::splitBrackets()
{
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    if (at <= 0 || at >= line.size())
        return false;
    const qsizetype i = QStringView(u"([{").indexOf(line[at - 1]);
    if (i < 0 || line[at] != QStringView(u")]}")[i])
        return false;
    // In prose, "()" is just an empty pair, as in a link being typed.
    if (!Highlighter::isInsideFence(c.block()))
        return false;
    const QString indent = indentOf(line), inner = indent + indentUnit(indent);
    const int start = c.position();
    c.insertText(u'\n' + inner + u'\n' + indent);
    c.setPosition(start + 1 + int(inner.size()));
    setTextCursor(c);
    return true;
}

bool Editor::splitFence()
{
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    if (line.trimmed() != u"``````" || c.positionInBlock() != line.indexOf(u'`') + 3)
        return false;
    const QString indent = indentOf(line);
    const int start = c.position();
    c.insertText(u'\n' + indent + u'\n' + indent);
    c.setPosition(start + 1 + int(indent.size()));
    setTextCursor(c);
    return true;
}

// Adds one to a number written in Latin, Arabic-Indic or Persian digits.
static QString nextNumber(const QString &digits)
{
    const char16_t first = digits[0].unicode();
    const char16_t zero = first >= u'۰' ? u'۰' : first >= u'٠' ? u'٠' : u'0';
    qint64 n = 0;
    for (QChar d : digits)
        n = n * 10 + (d.unicode() - zero);
    QString out = QString::number(n + 1);
    for (QChar &d : out)
        d = QChar(zero + (d.unicode() - u'0'));
    return out;
}

// What the line after `line` should start with; `line` ends where it is broken.
QString Editor::nextPrefix(const QTextBlock &block, const QString &line) const
{
    if (Highlighter::isInsideFence(block)) {
        QString prefix = indentOf(line);
        const QString t = line.trimmed();
        const QString language = Code::languageName(Highlighter::codeLanguage(block));
        if (!t.isEmpty()
            && (t.endsWith(u'{') || t.endsWith(u'[') || t.endsWith(u'(')
                || (t.endsWith(u':') && (language == u"python" || language == u"yaml"))))
            prefix += indentUnit(prefix);
        return prefix;
    }
    if (const auto m = itemPattern().match(line); m.hasMatch())
        return m.captured(1) + (m.capturedLength(3) ? nextNumber(m.captured(3)) + m.captured(4) : m.captured(2)) + m.captured(5)
            + (m.capturedLength(6) ? QStringLiteral("[ ] ") : QString());
    if (const auto q = quotePattern().match(line); q.hasMatch())
        return q.captured() + (q.captured().endsWith(u' ') ? QString() : QStringLiteral(" "));
    return indentOf(line);
}

QString Editor::continuation(int line, bool below) const
{
    const QTextBlock b = document()->findBlockByNumber(line);
    return below ? nextPrefix(b, b.text()) : indentOf(b.text());
}

// Lists

static int columnsOf(QStringView space)
{
    int n = 0;
    for (QChar c : space)
        n = c == u'\t' ? (n / 4 + 1) * 4 : n + 1;
    return n;
}

namespace {
struct Item // a line that starts a list item
{
    QTextBlock block;
    QRegularExpressionMatch match;
    int column = 0, content = 0; // where its marker is, and where its text has to be for lists inside it
    explicit operator bool() const { return block.isValid(); }
    QString indent() const { return match.captured(1); }
};
}

static Item itemAt(const QTextBlock &b)
{
    if (!b.isValid() || Highlighter::isCode(b))
        return {};
    const auto m = itemPattern().match(b.text());
    if (!m.hasMatch())
        return {};
    const int column = columnsOf(m.captured(1)), marker = int(m.capturedLength(2) + m.capturedLength(3) + m.capturedLength(4));
    return { b, m, column, column + marker + (m.capturedLength(5) > 4 ? 1 : int(m.capturedLength(5))) };
}

// The nearest item above in the same list that is not further in than `most`.
static Item itemAbove(const QTextBlock &block, int most)
{
    for (QTextBlock b = block.previous(); b.isValid(); b = b.previous()) {
        if (const Item i = itemAt(b)) {
            if (i.column <= most)
                return i;
        } else if (!b.text().isEmpty() && !b.text()[0].isSpace()) {
            break; // ordinary text: another list
        }
    }
    return {};
}

static QString markerAfter(const Item &i)
{
    return i.match.capturedLength(3) ? nextNumber(i.match.captured(3)) + i.match.captured(4) : i.match.captured(2);
}

// Gives the item in `first` another indent and marker. What is in it, and the lines up to
// `last`, move along.
void Editor::moveItem(const QTextBlock &first, const QTextBlock &last, const QString &indent, const QString &marker)
{
    const Item item = itemAt(first);
    const int by = columnsOf(indent) + int(marker.size()) - (item.content - int(qMin(qsizetype(4), item.match.capturedLength(5))));
    QTextCursor c(document());
    c.beginEditBlock();
    bool selected = last != first;
    for (QTextBlock b = first.next(); b.isValid(); b = b.next()) {
        const QString line = b.text(), space = indentOf(line);
        if (!selected && (space.size() == line.size() || columnsOf(space) < item.content))
            break;
        selected = selected && b != last;
        if (space.size() == line.size())
            continue;
        c.setPosition(b.position());
        if (by > 0) {
            c.insertText(indent.contains(u'\t') ? QStringLiteral("\t") : QString(by, u' '));
        } else {
            qsizetype n = 0;
            while (n < space.size() && columnsOf(QStringView(space).first(n)) < -by)
                ++n;
            c.setPosition(b.position() + int(n), QTextCursor::KeepAnchor);
            c.removeSelectedText();
        }
    }
    c.setPosition(first.position());
    c.setPosition(first.position() + int(item.match.capturedStart(5)), QTextCursor::KeepAnchor);
    c.insertText(indent + marker);
    c.endEditBlock();
}

int Editor::pairEnd() const
{
    const QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    if (c.hasSelection() || at >= line.size() || Highlighter::isCode(c.block()))
        return -1;
    const qsizetype prefix = itemPattern().match(line).capturedLength(); // its * and [ ] are not pairs
    if (at < prefix)
        return -1;
    const QChar k = line[at];
    const QString before = line.sliced(prefix, at - prefix);
    if (QStringView(u"*_~`").contains(k)) {
        int left = 0, right = 1;
        while (left < before.size() && before[before.size() - 1 - left] == k)
            ++left;
        while (at + right < line.size() && line[at + right] == k)
            ++right;
        if (k == u'`' && left + right >= 3)
            return -1;
        if (left) { // nothing in it yet, or in the middle of the marker that opens it
            const bool opens = at + right < line.size() && !line[at + right].isSpace() && !line[at + right].isPunct();
            return left == right && !opens ? at + right : -1;
        }
        return openMarker(before, k) ? at + right : -1;
    }
    const qsizetype i = QStringView(u")]}»\"'").indexOf(k);
    if (i < 0)
        return -1;
    const QChar open = u"([{«\"'"[i];
    int depth = 0;
    for (qsizetype n = 0; n < before.size(); ++n) {
        if (before[n] == u'\\')
            ++n;
        else if (open == k) // as in don't, one inside a word is no quotation mark
            depth ^= before[n] == k && !(n && n + 1 < before.size() && before[n - 1].isLetterOrNumber() && before[n + 1].isLetterOrNumber());
        else
            depth = before[n] == open ? depth + 1 : before[n] == k ? qMax(0, depth - 1) : depth;
    }
    if (!depth)
        return -1;
    return at + (k == u']' && at + 1 < line.size() && line[at + 1] == u'(' ? 2 : 1); // on to the address of a link
}

// Tab leaves a pair, or puts a list item in a list of its own under the one above it.
// Shift+Tab takes it out again.
bool Editor::tab(bool back)
{
    QTextCursor c = textCursor();
    if (const int end = back ? -1 : pairEnd(); end >= 0) {
        c.setPosition(c.block().position() + end);
        setTextCursor(c);
        return true;
    }
    const QTextBlock first = document()->findBlock(c.selectionStart());
    QTextBlock last = document()->findBlock(c.selectionEnd());
    if (last != first && c.selectionEnd() == last.position())
        last = last.previous();
    const Item item = itemAt(first);
    if (!item)
        return false;
    if (back) {
        if (const Item outer = itemAbove(first, item.column - 1))
            moveItem(first, last, outer.indent(), markerAfter(outer));
        else if (item.column)
            moveItem(first, last, {}, first.text().sliced(item.match.capturedLength(1), item.match.capturedStart(5) - item.match.capturedLength(1)));
        return true;
    }
    const Item outer = itemAbove(first, item.column);
    if (!outer || item.column >= outer.content)
        return true; // there is nothing it could go under
    // It joins the list that is already there, if any.
    Item sibling;
    for (QTextBlock b = outer.block.next(); b != first; b = b.next())
        if (const Item i = itemAt(b); i && (!sibling || i.column <= sibling.column))
            sibling = i;
    if (sibling) {
        moveItem(first, last, sibling.indent(), markerAfter(sibling));
        return true;
    }
    const QString indent = outer.indent() + (outer.indent().contains(u'\t') ? QStringLiteral("\t") : QString(outer.content - outer.column, u' '));
    QString marker = item.match.captured(2);
    if (const QString digits = item.match.captured(3); !digits.isEmpty())
        marker = QChar(digits[0].unicode() - digits[0].digitValue() + 1) + item.match.captured(4);
    moveItem(first, last, indent, marker);
    return true;
}

bool Editor::newLine()
{
    QTextCursor c = textCursor();
    const QTextBlock block = c.block();
    const QString line = block.text().left(c.positionInBlock());
    const auto item = itemPattern().match(line), quote = quotePattern().match(line);
    if (!Highlighter::isInsideFence(block) && !line.isEmpty() && c.atBlockEnd()
        && (item.capturedLength() == line.size() || quote.capturedLength() == line.size())) {
        // Enter on an empty item goes back to the list around it, or else ends the list.
        if (const Item now = itemAt(block), outer = now ? itemAbove(block, now.column - 1) : Item(); outer) {
            c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
            c.insertText(nextPrefix(outer.block, outer.block.text()));
            setTextCursor(c);
            return true;
        }
        c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    } else {
        c.insertText(u'\n' + nextPrefix(block, line));
    }
    setTextCursor(c);
    return true;
}

// Types a character, Return, Backspace, Delete or Tab at the cursor.
void Editor::typeKey(QChar key)
{
    if (m_smart) {
        if (key == QChar(8) ? backspaceEmptyItem()
            : key == u'\t' ? tab(false)
            : key == u'\r' ? !textCursor().hasSelection() && (splitBrackets() || splitFence() || newLine())
            : key.isPrint() && (typePair(key) || typeMarker(key)))
            return;
    }
    QTextCursor c = textCursor();
    if (key == QChar(8))
        c.deletePreviousChar();
    else if (key == QChar(0xE009))
        c.deleteChar();
    else
        c.insertText(key == u'\r' ? QStringLiteral("\n") : QString(key));
    setTextCursor(c);
}

// Help with writing

void Editor::setSpelling(Spelling *spelling)
{
    if (m_spelling)
        m_spelling->disconnect(this);
    m_spelling = spelling;
    if (m_spelling)
        connect(m_spelling, &Spelling::checked, viewport(), qOverload<>(&QWidget::update));
    viewport()->update();
}

void Editor::setColourMarks(bool on)
{
    m_colourMarks = on;
    viewport()->update();
}

QList<Spelling::Word> Editor::wordsOf(const QTextBlock &block) const
{
    const QString text = block.text();
    if (text.isEmpty() || Highlighter::isCode(block))
        return {};
    if (block.blockNumber() < 40 && document()->firstBlock().text() == u"---") { // settings at the top
        QTextBlock b = document()->firstBlock().next();
        while (b.isValid() && b.blockNumber() < 40 && b.text() != u"---" && b.text() != u"...")
            b = b.next();
        if (b.isValid() && b.blockNumber() < 40 && block.blockNumber() <= b.blockNumber())
            return {};
    }
    if (const auto *known = m_wordCache.object(text))
        return *known;
    const QList<Spelling::Word> words = Spelling::words(text);
    m_wordCache.insert(text, new QList(words));
    return words;
}

Editor::Mistake Editor::mistakeAt(int position) const
{
    const QTextBlock b = document()->findBlock(position);
    if (!m_spelling || !b.isValid())
        return {};
    const int at = position - b.position();
    for (const Spelling::Word &w : wordsOf(b)) {
        const QString word = b.text().sliced(w.start, w.length);
        if (at >= w.start && at <= w.start + w.length && m_spelling->checkNow(word, w.language) == Spelling::Wrong)
            return { b.position() + w.start, w.length, word, w.language };
    }
    return {};
}

Editor::Mistake Editor::findMistake(bool backward)
{
    if (!m_spelling)
        return {};
    finishComposing();
    const int from = textCursor().selectionStart();
    QTextBlock b = document()->findBlock(from);
    for (int n = 0; n <= blockCount(); ++n) {
        QList<Spelling::Word> words = wordsOf(b);
        if (backward)
            std::reverse(words.begin(), words.end());
        for (const Spelling::Word &w : std::as_const(words)) {
            const int at = b.position() + w.start;
            if (n == 0 && (backward ? at >= from : at <= from && (at < from || textCursor().hasSelection() || m_vim->isEnabled())))
                continue;
            const QString word = b.text().sliced(w.start, w.length);
            if (m_spelling->checkNow(word, w.language) != Spelling::Wrong)
                continue;
            QTextCursor c(document());
            c.setPosition(at);
            if (!m_vim->isCommandMode())
                c.setPosition(at + w.length, QTextCursor::KeepAnchor);
            setTextCursor(c);
            ensureCursorVisible();
            return { at, w.length, word, w.language };
        }
        b = backward ? b.previous() : b.next();
        if (!b.isValid())
            b = backward ? document()->lastBlock() : document()->firstBlock();
    }
    return {};
}

void Editor::correct(const Mistake &mistake, const QString &with)
{
    QTextCursor c(document());
    if (mistake.start + mistake.length >= document()->characterCount())
        return;
    c.setPosition(mistake.start);
    c.setPosition(mistake.start + mistake.length, QTextCursor::KeepAnchor);
    if (c.selectedText() != mistake.word) // the text has changed since
        return;
    c.insertText(with);
    setTextCursor(c);
}

void Editor::paintEvent(QPaintEvent *event)
{
    QPlainTextEdit::paintEvent(event);
    if (!m_spelling && !m_colourMarks)
        return;
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(event->rect());
    const Theme &t = Theme::current();
    const QTextCursor cursor = textCursor();
    QPointF at = contentOffset();
    for (QTextBlock b = firstVisibleBlock(); b.isValid() && at.y() <= event->rect().bottom(); b = b.next()) {
        const double height = blockBoundingRect(b).height();
        if (b.isVisible() && at.y() + height >= event->rect().top()) {
            if (m_colourMarks && Marks::contains(b.text()))
                Marks::draw(p, b, at, t.mark);
            if (m_spelling) {
                const QString text = b.text();
                for (const Spelling::Word &w : wordsOf(b)) {
                    const int end = w.start + w.length;
                    // Not the word that is still being typed.
                    if (hasFocus() && !m_vim->isCommandMode() && cursor.block() == b && cursor.positionInBlock() == end)
                        continue;
                    if (m_spelling->check(text.sliced(w.start, w.length), w.language) != Spelling::Wrong)
                        continue;
                    const int preedit = b.layout()->preeditAreaText().size(), before = b.layout()->preeditAreaPosition();
                    const int shift = preedit && before <= w.start ? preedit : 0;
                    for (int i = 0; i < b.layout()->lineCount(); ++i) {
                        const QTextLine line = b.layout()->lineAt(i);
                        const int from = qMax(w.start + shift, line.textStart()), to = qMin(end + shift, line.textStart() + line.textLength());
                        if (from >= to)
                            continue;
                        const double x1 = line.cursorToX(from), x2 = line.cursorToX(to), y = at.y() + line.y() + line.ascent() + line.descent() * .55;
                        QPolygonF wave;
                        const double step = 2;
                        int k = 0;
                        for (double x = qMin(x1, x2); x <= qMax(x1, x2); x += step, ++k)
                            wave << QPointF(at.x() + x, y + (k % 2 ? 1 : -1));
                        p.setPen(QPen(t.error, 1.1));
                        p.drawPolyline(wave);
                    }
                }
            }
        }
        at.ry() += height;
    }
}

void Editor::contextMenuEvent(QContextMenuEvent *event)
{
    finishComposing();
    const QTextCursor clicked = cursorForPosition(event->reason() == QContextMenuEvent::Mouse ? event->pos() : cursorRect().center());
    QMenu *menu = createStandardContextMenu(event->pos());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (const Mistake m = mistakeAt(clicked.position()); m.isValid()) {
        QAction *first = menu->actions().value(0);
        auto *wait = new QAction(tr("Looking for suggestions…"), menu);
        wait->setEnabled(false);
        menu->insertAction(first, wait);
        m_spelling->suggest(m.word, m.language, menu, [this, menu, wait, m](const QStringList &all) {
            for (const QString &s : all.first(qMin(6, int(all.size())))) {
                auto *a = new QAction(s, menu);
                connect(a, &QAction::triggered, this, [this, m, s] { correct(m, s); });
                menu->insertAction(wait, a);
            }
            if (all.isEmpty())
                wait->setText(tr("No suggestions"));
            else
                menu->removeAction(wait);
        });
        auto *add = new QAction(tr("Add to dictionary"), menu);
        connect(add, &QAction::triggered, this, [this, m] { if (m_spelling) m_spelling->addWord(m.word); });
        menu->insertAction(first, add);
        menu->insertSeparator(first);
    }
    menu->popup(event->globalPos());
}

void Editor::showComposing(const QString &text)
{
    QTextCharFormat f;
    f.setFontUnderline(true);
    QInputMethodEvent event(text, { { QInputMethodEvent::TextFormat, 0, int(text.size()), f }, { QInputMethodEvent::Cursor, int(text.size()), 1, {} } });
    QPlainTextEdit::inputMethodEvent(&event);
}

void Editor::insertComposed(const QString &text)
{
    if (m_vim->isEnabled()) {
        m_vim->commitText(text);
    } else {
        QTextCursor c = textCursor();
        c.insertText(text);
        setTextCursor(c);
    }
    ensureCursorVisible();
}

void Editor::mousePressEvent(QMouseEvent *event)
{
    finishComposing();
    QPlainTextEdit::mousePressEvent(event);
}

void Editor::focusOutEvent(QFocusEvent *event)
{
    if (event->reason() != Qt::PopupFocusReason)
        finishComposing();
    QPlainTextEdit::focusOutEvent(event);
}

void Editor::setJoinWhileTyping(bool on)
{
    m_join = on;
    unjoinLetter();
}

// Shows the letter before the cursor in the form it has when another follows. Only the
// layout knows; nothing is added to the text.
void Editor::joinLetter()
{
    const QTextCursor c = textCursor();
    QTextLayout *layout = c.block().layout();
    if (!m_join || m_vim->isCommandMode() || c.hasSelection() || c.atBlockStart() || !layout->preeditAreaText().isEmpty() || Highlighter::isCode(c.block()))
        return;
    const QString text = c.block().text();
    const int at = c.positionInBlock();
    if (text[at - 1].joiningType() != QChar::Joining_Dual || (at < text.size() && text[at].isLetter()))
        return;
    layout->setPreeditArea(at, QString(QChar(0x200D)));
    m_joined = c.block();
    m_layout->refresh(m_joined);
}

void Editor::unjoinLetter()
{
    if (!m_joined.isValid())
        return;
    const QTextBlock b = std::exchange(m_joined, {});
    if (b.layout()->preeditAreaText() != QString(QChar(0x200D)))
        return;
    b.layout()->setPreeditArea(-1, {});
    m_layout->refresh(b);
}
