#include "composer.h"
#include "editor.h"
#include "highlighter.h"
#include "markdown.h"
#include "pagelayout.h"
#include "theme.h"
#include <QKeyEvent>
#include <QPainter>
#include <QTextBlock>

Composer::Composer(Editor *editor, const QString &folder) : QWidget(editor), m_editor(editor), m_arabish(folder)
{
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::ArrowCursor);
    hide();
}

void Composer::setOn(bool on)
{
    finish();
    m_on = on;
    m_last = {};
}

// Not in code, addresses and tags, nor in the middle of a Latin word.
bool Composer::canStart(QChar c) const
{
    if (!c.isLetterOrNumber() || m_editor->isReadOnly())
        return false;
    const QTextCursor cursor = m_editor->textCursor();
    const QTextBlock block = cursor.block();
    if (Highlighter::isCode(block) || Highlighter::isFence(block.text()))
        return false;
    const QString before = block.text().first(qMin(cursor.selectionStart(), cursor.position()) >= block.position() ? qMin(cursor.selectionStart(), cursor.position()) - block.position() : 0);
    if (!before.isEmpty()) {
        const QChar last = before.back();
        if ((last.unicode() < 0x80 && last.isLetterOrNumber()) || QStringView(u"/\\@<&_").contains(last))
            return false;
    }
    if (before.count(u'`') % 2 || before.count(u'$') % 2)
        return false;
    const qsizetype link = before.lastIndexOf(u"](");
    if ((link >= 0 && before.indexOf(u')', link) < 0) || before.contains(u"://") || (before.lastIndexOf(u'<') > before.lastIndexOf(u'>') && before.back() != u' '))
        return false;
    return true;
}

bool Composer::handleKey(QKeyEvent *event)
{
    const int key = event->key();
    if (!m_on || (key >= Qt::Key_Shift && key <= Qt::Key_ScrollLock) || key == Qt::Key_AltGr)
        return false;
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    const bool plain = mods == Qt::NoModifier || mods == Qt::ShiftModifier;
    if (isComposing() && plain) {
        const int n = int(m_choices.size());
        switch (key) {
        case Qt::Key_Tab:
            if (m_editor->isBeforeCloser()) { // Tab leaves the pair instead
                finish();
                return false;
            }
            [[fallthrough]];
        case Qt::Key_Down:
            m_choice = (m_choice + 1) % n;
            place();
            return true;
        case Qt::Key_Up: case Qt::Key_Backtab:
            m_choice = (m_choice + n - 1) % n;
            place();
            return true;
        case Qt::Key_Backspace:
            m_latin.chop(1);
            update();
            return true;
        case Qt::Key_Escape:
            if (m_editor->vim()->isEnabled())
                break;
            m_choice = n - 1; // leave it as it was typed
            finish();
            return true;
        default:
            break;
        }
    } else if (key == Qt::Key_Backspace && plain && m_last.end >= 0) {
        QTextCursor c = m_editor->textCursor();
        if (!c.hasSelection() && c.position() > m_last.end)
            return false; // deletes what follows the word first
        const auto last = std::exchange(m_last, {});
        if (!c.hasSelection() && c.position() == last.end) {
            c.setPosition(last.end - int(last.arabic.size()), QTextCursor::KeepAnchor);
            if (c.selectedText() == last.arabic) {
                c.removeSelectedText();
                m_editor->setTextCursor(c);
                m_latin = last.latin;
                update();
                return true;
            }
        }
        return false;
    }
    const QString text = event->text();
    if (!plain || text.size() != 1 || !text[0].isPrint()) {
        finish();
        return false;
    }
    const QChar c = text[0];
    static const QString joins = QStringLiteral("al el il as es is ash esh ad ed ar er at et an en az ez wal wel bil bel lil");
    const bool extends = c == u'\'' ? isComposing() && QStringView(u"3679").contains(m_latin.back())
        : c == u'-' ? isComposing() && joins.split(u' ').contains(m_latin.toLower())
        : Arabish::isLetter(c);
    if (extends && (isComposing() || canStart(c))) {
        m_latin += c;
        m_last = {};
        update();
        return true;
    }
    finish();
    // The Arabic forms of , ; and ? after Arabic.
    const qsizetype sign = QStringView(u",;?").indexOf(c);
    const QTextCursor cursor = m_editor->textCursor();
    if (sign >= 0 && !Highlighter::isCode(cursor.block())) {
        const QString before = cursor.block().text().first(cursor.positionInBlock());
        if (!before.isEmpty() && Markdown::firstStrong(before.last(1)) == Direction::Rtl) {
            m_editor->insertComposed(QChar(QStringView(u"،؛؟")[sign]));
            return true;
        }
    }
    return false;
}

void Composer::update()
{
    m_choice = 0;
    m_choices.clear();
    if (!m_latin.isEmpty()) {
        if (std::any_of(m_latin.begin(), m_latin.end(), [](QChar c) { return c.isLetter(); }) || m_latin.contains(u'\''))
            m_choices = m_arabish.candidates(m_latin);
        m_choices.removeAll(m_latin);
        // The Latin word itself comes last, unless it was chosen the last time.
        if (m_arabish.prefers(m_latin, m_latin))
            m_choices.prepend(m_latin);
        else
            m_choices.append(m_latin);
    }
    place();
}

void Composer::place()
{
    if (m_choices.isEmpty()) {
        m_editor->showComposing({});
        hide();
        return;
    }
    m_editor->showComposing(m_choices[m_choice]);
    int width = 90;
    const QFontMetrics fm(font());
    for (const QString &s : std::as_const(m_choices))
        width = qMax(width, fm.horizontalAdvance(s) + 32);
    resize(width, int(m_choices.size()) * rowHeight() + 10);
    const QRect r = m_editor->cursorRect().translated(m_editor->viewport()->pos());
    const int x = m_editor->isLineRightToLeft() ? r.right() - width + 12 : r.left() - 12;
    const bool above = r.bottom() + 6 + height() > m_editor->height() && r.top() - 6 - height() >= 0;
    move(qBound(4, x, qMax(4, m_editor->width() - width - 4)), above ? r.top() - 6 - height() : r.bottom() + 6);
    setVisible(m_choices.size() > 1);
    raise();
    QWidget::update();
}

void Composer::finish()
{
    if (!isComposing())
        return;
    const QString latin = std::exchange(m_latin, {}), word = m_choices.value(m_choice, latin);
    if (m_choice > 0)
        m_arabish.learn(latin, word);
    m_choices.clear();
    place();
    m_editor->insertComposed(word);
    m_last = { latin, word, m_editor->textCursor().position() };
}

void Composer::cancel()
{
    m_latin.clear();
    m_choices.clear();
    m_last = {};
    hide();
}

int Composer::rowHeight() const { return QFontMetrics(font()).height() + 8; }

void Composer::paintEvent(QPaintEvent *)
{
    const Theme &t = Theme::current();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(t.border);
    p.setBrush(t.panel);
    p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8);
    for (int i = 0; i < m_choices.size(); ++i) {
        const QRect row(5, 5 + i * rowHeight(), width() - 10, rowHeight());
        if (i == m_choice) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.selected);
            p.drawRoundedRect(row, 5, 5);
        }
        const bool rtl = Markdown::firstStrong(m_choices[i]) == Direction::Rtl;
        p.setPen(rtl || i == m_choice ? t.text : t.muted);
        p.drawText(row.adjusted(10, 0, -10, 0), (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute | Qt::AlignVCenter, m_choices[i]);
    }
}

void Composer::mousePressEvent(QMouseEvent *event)
{
    const int row = (int(event->position().y()) - 5) / rowHeight();
    if (row >= 0 && row < m_choices.size()) {
        m_choice = row;
        finish();
    }
}
