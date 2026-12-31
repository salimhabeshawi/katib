#include "vim.h"
#include "editor.h"
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QScrollBar>
#include <QUrl>

using namespace Qt::StringLiterals;
using VimText::Lines;

namespace {
constexpr QChar Esc(27), Return(u'\r'), Back(8), Tab(u'\t');
constexpr QChar Left(0xE001), Right(0xE002), Up(0xE003), Down(0xE004), Home(0xE005), End(0xE006),
    PageUp(0xE007), PageDown(0xE008), Delete(0xE009);
constexpr QChar ctrl(char c) { return QChar(c & 31); }

// Letters typed on an Arabic (101) layout, by the Latin letter on the same key.
// Punctuation that both layouts can type directly keeps its own meaning.
QChar toLatin(QChar c)
{
    static const QHash<QChar, QChar> map = [] {
        QHash<QChar, QChar> m;
        const std::pair<char16_t, char16_t> keys[] = {
            { u'ض', u'q' }, { u'ص', u'w' }, { u'ث', u'e' }, { u'ق', u'r' }, { u'ف', u't' }, { u'غ', u'y' },
            { u'ع', u'u' }, { u'ه', u'i' }, { u'خ', u'o' }, { u'ح', u'p' }, { u'ش', u'a' }, { u'س', u's' },
            { u'ي', u'd' }, { u'ب', u'f' }, { u'ل', u'g' }, { u'ا', u'h' }, { u'ت', u'j' }, { u'ن', u'k' },
            { u'م', u'l' }, { u'ئ', u'z' }, { u'ء', u'x' }, { u'ؤ', u'c' }, { u'ر', u'v' }, { u'ى', u'n' },
            { u'ة', u'm' }, { u'ظ', u'/' }, { u'ج', u'[' }, { u'د', u']' }, { u'ك', u';' }, { u'ط', u'\'' },
            { u'و', u',' }, { u'ز', u'.' }, { u'ذ', u'`' },
            // With Shift held
            { 0x064E, u'Q' }, { 0x064B, u'W' }, { 0x064F, u'E' }, { 0x064C, u'R' }, { 0x0625, u'Y' },
            { u'÷', u'I' }, { u'×', u'O' }, { u'؛', u'P' }, { 0x0650, u'A' }, { 0x064D, u'S' },
            { 0x0623, u'H' }, { 0x0640, u'J' }, { u'،', u'K' }, { 0x0652, u'X' }, { 0x0622, u'N' },
            { u'؟', u'?' }, { 0x0651, u'~' },
        };
        for (const auto &[a, l] : keys)
            m.insert(QChar(a), QChar(l));
        return m;
    }();
    if (c >= u'٠' && c <= u'٩')
        return QChar(u'0' + (c.unicode() - u'٠'));
    if (c >= u'۰' && c <= u'۹')
        return QChar(u'0' + (c.unicode() - u'۰'));
    return map.value(c, c);
}

bool isOperator(const QString &k)
{
    static const QStringList ops { u"d"_s, u"c"_s, u"y"_s, u"<"_s, u">"_s, u"!"_s, u"="_s, u"g~"_s, u"gu"_s, u"gU"_s, u"g?"_s, u"gq"_s, u"gw"_s };
    return ops.contains(k);
}

bool isMotion(const QString &k)
{
    static const QSet<QString> motions = [] {
        QSet<QString> s;
        for (QChar c : u"hjklwWbBeEG0^$|+-_{}()%HML;,nN*#/?fFtT'` "_s)
            s << QString(c);
        for (QChar c : { Return, Back, Left, Right, Up, Down, Home, End, ctrl('n'), ctrl('p'), ctrl('j') })
            s << QString(c);
        for (const char *g : { "gg", "ge", "gE", "gj", "gk", "g_", "g0", "g^", "g$", "gm", "gM", "go", "gn", "gN", "g*", "g#", "g'", "g`", "[[", "]]", "[]", "][", "[(", "[{", "])", "]}", "['", "]'", "[`", "]`" })
            s << QString::fromLatin1(g);
        return s;
    }();
    return motions.contains(k);
}
}

Vim::Vim(Editor *editor) : QObject(editor), m_editor(editor)
{
    m_c = QTextCursor(editor->document());
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { resolve(true); finish(); });
    m_maps[u'i'].insert(u"jj"_s, { QString(Esc), false });
    m_maps[u'n'].insert(u"Y"_s, { u"y$"_s, false }); // as in Neovim
    m_maps[u'n'].insert(u"&"_s, { u":&&\r"_s, false });
    connect(editor->document(), &QTextDocument::contentsChange, this, [this](int at, int removed, int added) {
        if (removed || added)
            m_changedAt = m_changedAt < 0 ? at : qMin(m_changedAt, at);
    });
}

QString Vim::label() const
{
    if (!m_enabled)
        return {};
    switch (m_visual) {
    case Visual::Char: return u"VISUAL"_s;
    case Visual::Line: return u"V-LINE"_s;
    case Visual::Block: return u"V-BLOCK"_s;
    case Visual::None: break;
    }
    return m_insert ? (m_replace ? u"REPLACE"_s : u"INSERT"_s) : u"NORMAL"_s;
}

QString Vim::pending() const
{
    if (!m_enabled)
        return {};
    QString out;
    if (!m_recording.isNull())
        out = u"@"_s + m_recording + u' ';
    for (QChar c : m_need == Need::Line ? QString() : m_keys)
        out += c.unicode() < 32 ? u"^"_s + QChar(c.unicode() + 64) : c.unicode() >= 0xE000 && c.unicode() < 0xE010 ? QString() : QString(c);
    return out.trimmed();
}

void Vim::reset()
{
    m_timer.stop();
    m_waiting.clear();
    m_keys.clear();
    m_need = Need::Key;
    m_visual = m_lastVisual = Visual::None;
    m_blockLines.clear();
    m_undoCursors.clear();
    m_marks.clear();
    m_jumps.clear();
    m_changes.clear();
    m_jumpAt = m_changeAt = 0;
    m_asking.reset();
    m_replace = m_once = m_joining = false;
    m_indented = -1;
    m_want = -1;
    m_matchRevision = -1;
    m_insert = !m_enabled;
    m_c = m_editor->textCursor();
    m_undoBase = m_editor->document()->availableUndoSteps();
    updateCursorShape();
    m_editor->updateHighlights();
    emit changed();
}

void Vim::setEnabled(bool on)
{
    finishPending();
    m_enabled = on;
    reset();
}

void Vim::updateCursorShape()
{
    // Commands are keys, not text, so an input method would only get in the way. The
    // letter to find or to replace with is text.
    const bool method = !isCommandMode() || m_need == Need::Literal;
    if (m_editor->testAttribute(Qt::WA_InputMethodEnabled) != method) {
        m_editor->setAttribute(Qt::WA_InputMethodEnabled, method);
        // On Wayland, Qt only looks at this when the focus changes, so repeat that step.
        if (m_editor->hasFocus() && QGuiApplication::focusObject() == m_editor)
            for (QObject *object : { static_cast<QObject *>(nullptr), static_cast<QObject *>(m_editor) })
                QMetaObject::invokeMethod(qGuiApp, "_q_updateFocusObject", Qt::DirectConnection, Q_ARG(QObject *, object));
    }
    const bool block = isCommandMode();
    if (m_editor->overwriteMode() != block)
        m_editor->setOverwriteMode(block);
    const int width = block ? qMax(8, m_editor->fontMetrics().averageCharWidth()) : 2;
    if (m_editor->cursorWidth() != width)
        m_editor->setCursorWidth(width);
}

// Keys

QString Vim::keysOf(const QKeyEvent *e) const
{
    const auto mods = e->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier | Qt::GroupSwitchModifier);
    if (mods == Qt::ControlModifier) {
        const int k = e->key();
        const QChar c = k > 0 && k < 0xffff ? toLatin(QChar(k).toLower()) : QChar();
        if (c == u'[')
            return QString(Esc);
        // The rest stay with the app: Ctrl+S, Ctrl+N, Ctrl+P, Ctrl+V in insert mode...
        const QStringView ours = m_insert ? QStringView(u"wuroctdeyahj") : QStringView(u"rvfbdueyoaxglchj]^");
        if (c.isNull() || !ours.contains(c))
            return {};
        if (m_insert && c == u'c' && m_editor->textCursor().hasSelection())
            return {};
        return QString(ctrl(c.toLatin1()));
    }
    if (mods != Qt::NoModifier)
        return {};
    switch (e->key()) {
    case Qt::Key_Escape: return QString(Esc);
    case Qt::Key_Return: case Qt::Key_Enter: return QString(Return);
    case Qt::Key_Backspace: return QString(Back);
    case Qt::Key_Delete: return QString(Delete);
    case Qt::Key_Tab: return QString(Tab);
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down:
    case Qt::Key_Home: case Qt::Key_End: case Qt::Key_PageUp: case Qt::Key_PageDown:
        break;
    default: {
        const QString t = e->text();
        if (t.isEmpty() || (!t[0].isPrint() && !t[0].isSurrogate()))
            return {};
        if (m_insert || m_need != Need::Key || m_asking)
            return t;
        // The key for "b" types lam-alef, two letters, on Arabic layouts. With Shift
        // the pairs carry a hamza or madda: G (لأ), T (لإ) and B (لآ).
        if (t.size() == 2 && t[0] == u'ل')
            return QString(t[1] == u'ا' ? u'b' : t[1] == u'أ' ? u'G' : t[1] == u'إ' ? u'T' : u'B');
        if (t == u"\uFEFB")
            return u"b"_s;
        return t.size() == 1 ? QString(toLatin(t[0])) : QString();
    }
    }
    if (m_insert || (e->modifiers() & Qt::ShiftModifier))
        return {}; // the editor moves the cursor
    switch (e->key()) {
    case Qt::Key_Left: return QString(Left);
    case Qt::Key_Right: return QString(Right);
    case Qt::Key_Up: return QString(Up);
    case Qt::Key_Down: return QString(Down);
    case Qt::Key_Home: return QString(Home);
    case Qt::Key_End: return QString(End);
    case Qt::Key_PageUp: return QString(PageUp);
    default: return QString(PageDown);
    }
}

bool Vim::wantsShortcut(const QKeyEvent *e) const
{
    return m_enabled && (e->modifiers() & Qt::ControlModifier) && !keysOf(e).isEmpty();
}

bool Vim::handleKey(QKeyEvent *event)
{
    if (!m_enabled)
        return false;
    if (event->key() >= Qt::Key_Shift && event->key() <= Qt::Key_ScrollLock)
        return false;
    const QString keys = keysOf(event);
    if (keys.isEmpty()) {
        finishPending();
        if (m_insert && event->key() >= Qt::Key_Home && event->key() <= Qt::Key_PageDown)
            breakInsert();
        // Nothing may edit the text in normal mode except commands.
        return !m_insert && (event->key() == Qt::Key_Backtab || event->key() == Qt::Key_Insert
                             || (!event->text().isEmpty() && event->text()[0].isPrint() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))));
    }
    if (m_insert && m_editor->textCursor().hasSelection() && keys[0] != Esc) {
        // Typing replaces a selection made with the mouse, as everywhere else.
        if (keys[0] == Back || keys[0] == Delete || keys[0].isPrint())
            return false;
    }
    m_c = m_editor->textCursor();
    m_steps = 0;
    for (QChar k : keys)
        typed(k);
    finish();
    return true;
}

void Vim::type(const QString &keys)
{
    m_c = m_editor->textCursor();
    m_steps = 0;
    for (QChar k : keys)
        typed(k);
    finish();
}

void Vim::commitText(const QString &text)
{
    m_c = m_editor->textCursor();
    m_steps = 0;
    if (!m_insert && m_need == Need::Key)
        return; // composed for a mode that has ended
    finishPending();
    if (!m_insert) {
        for (QChar c : text)
            process(c);
    } else {
        if (!m_recording.isNull())
            m_recorded += text;
        m_typed += text;
        begin(true);
        replace(m_c.position(), m_c.position(), text);
        end();
    }
    finish();
}

QString Vim::keysFromNotation(const QString &text)
{
    static const QRegularExpression re(u"<([^<> ]+)>"_s);
    static const QHash<QString, QChar> names {
        { u"esc"_s, Esc }, { u"cr"_s, Return }, { u"enter"_s, Return }, { u"return"_s, Return }, { u"bs"_s, Back }, { u"tab"_s, Tab },
        { u"space"_s, u' ' }, { u"lt"_s, u'<' }, { u"bar"_s, u'|' }, { u"bslash"_s, u'\\' }, { u"leader"_s, u'\\' }, { u"del"_s, Delete },
        { u"left"_s, Left }, { u"right"_s, Right }, { u"up"_s, Up }, { u"down"_s, Down }, { u"home"_s, Home }, { u"end"_s, End },
        { u"pageup"_s, PageUp }, { u"pagedown"_s, PageDown } };
    QString out;
    qsizetype from = 0;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1).toLower();
        QChar key = names.value(name);
        if (key.isNull() && name.size() == 3 && name.startsWith(u"c-"))
            key = ctrl(name[2].toLatin1());
        if (key.isNull())
            continue;
        out += QStringView(text).mid(from, m.capturedStart() - from);
        out += key;
        from = m.capturedEnd();
    }
    return out + QStringView(text).mid(from);
}

// Mappings: waits while the keys so far could still become a longer one.
void Vim::typed(QChar key)
{
    if (!m_recording.isNull())
        m_recorded += key;
    if (m_asking || (!m_insert && (m_need != Need::Key))) {
        process(key);
        return;
    }
    m_waiting += key;
    resolve(false);
}

void Vim::resolve(bool timeout)
{
    m_timer.stop();
    while (!m_waiting.isEmpty()) {
        const QChar mode = m_insert ? u'i' : m_visual != Visual::None ? u'x' : u'n';
        Command c;
        Need need;
        const bool afterOperator = mode == u'n' && !m_keys.isEmpty() && parse(m_keys + u'i', &c, &need) == Parsed::More && !c.op.isEmpty();
        const auto &maps = m_maps[afterOperator ? QChar(u'o') : mode];
        const bool usable = m_insert || m_keys.isEmpty() || afterOperator || m_keys.back().isDigit() || m_keys.startsWith(u'"');
        QString best;
        bool longer = false;
        if (usable && m_need == Need::Key)
            for (auto it = maps.begin(); it != maps.end(); ++it) {
                if (m_waiting.startsWith(it.key()) && it.key().size() > best.size())
                    best = it.key();
                else if (it.key().size() > m_waiting.size() && it.key().startsWith(m_waiting))
                    longer = true;
            }
        if (longer && !timeout) {
            m_timer.start(m_insert ? 260 : 1000);
            return;
        }
        if (best.isEmpty()) {
            const QChar first = m_waiting[0];
            m_waiting.remove(0, 1);
            process(first);
        } else {
            const Mapping m = maps[best];
            m_waiting.remove(0, best.size());
            feed(m.to, m.remap);
        }
    }
}

void Vim::finishPending()
{
    if (m_waiting.isEmpty())
        return;
    resolve(true);
    finish();
}

void Vim::feed(const QString &keys, bool remap)
{
    if (m_feeding > 100)
        return fail(u"Mapping or macro calls itself too often"_s);
    ++m_feeding;
    m_failed = false;
    for (QChar k : keys) {
        if (m_failed)
            break;
        if (++m_steps > 200000) {
            fail(u"Stopped: the macro does not end"_s);
            break;
        }
        const bool wait = m_asking || (!m_insert && m_need != Need::Key);
        if (remap && !wait) {
            m_waiting += k;
            resolve(true);
        } else {
            process(k);
        }
    }
    --m_feeding;
}

void Vim::process(QChar key)
{
    if (m_asking)
        continueSubstitution(key);
    else if (m_insert)
        insertKey(key);
    else
        commandKey(key);
}

void Vim::fail(const QString &why)
{
    m_failed = true;
    if (!why.isEmpty())
        emit message(why, true);
}

void Vim::finish()
{
    if (m_feeding)
        return;
    const QTextCursor now = m_editor->textCursor();
    if (now.position() != m_c.position() || now.hasSelection())
        m_editor->setTextCursor(m_c);
    m_editor->ensureCursorVisible();
    updateCursorShape();
    m_editor->updateHighlights();
    emit changed();
}

void Vim::commandKey(QChar key)
{
    if (key == Esc || key == ctrl('c')) {
        const bool idle = m_keys.isEmpty();
        m_keys.clear();
        m_need = Need::Key;
        if (idle && m_visual != Visual::None) {
            if (key == ctrl('c')) { // copying is what the rest of the desktop means by it
                const Range r = visualRange();
                store(u'+', { read(r), r.type }, false);
            }
            endVisual();
        } else if (idle && m_feeding == 0 && !m_once) {
            m_failed = true; // ends a macro, like Vim's beep
        }
        if (m_once && idle) {
            m_once = false;
            startInsert();
        }
        return;
    }
    if (m_need == Need::Line && key == Back) {
        const qsizetype start = m_keys.indexOf(QRegularExpression(u"[:/?!]"_s));
        if (m_keys.size() <= start + 1) {
            m_keys.clear();
            m_need = Need::Key;
        } else {
            m_keys.chop(1);
        }
        return;
    }
    m_keys += key;
    if (m_need == Need::Line && key != Return)
        return;
    Command c;
    Need need = Need::Key;
    switch (parse(m_keys, &c, &need)) {
    case Parsed::Bad:
        m_keys.clear();
        m_need = Need::Key;
        fail();
        break;
    case Parsed::More: {
        const bool opens = need == Need::Line && m_need != Need::Line;
        m_need = need;
        if (opens && c.key == u":") {
            if (m_visual != Visual::None)
                m_keys = u":'<,'>"_s;
            else if (c.count)
                m_keys = c.count == 1 ? u":."_s : u":.,.+%1"_s.arg(c.count - 1);
            if (m_visual != Visual::None) { // the marks the command line will use
                const Range r = visualRange();
                setMark(u'<', lines().offset(r.start));
                setMark(u'>', lines().offset({ r.end.line, qMin(r.end.col, lines().length(r.end.line)) }));
            }
        }
        if (opens && m_hasLine && !m_feeding)
            emit lineOpened(c.key.back(), c.key == u":" ? m_keys.mid(1) : QString());
        break;
    }
    case Parsed::Done:
        m_keys.clear();
        m_need = Need::Key;
        // h and l go left and right on the screen, as in Vim's 'rightleft' mode.
        if (c.key.size() == 1 && QStringView(u"hl\uE001\uE002").contains(c.key) && m_editor->isRightToLeft(cursor().line))
            c.key = c.key == u"h" ? u"l"_s : c.key == u"l" ? u"h"_s : c.key == QString(Left) ? QString(Right) : QString(Left);
        execute(c);
        break;
    }
}

void Vim::lineEdited(const QString &text)
{
    if (m_need != Need::Line || m_keys.isEmpty() || !m_options.incremental)
        return;
    const QChar kind = m_keys[m_keys.size() - 1];
    if (kind != u'/' && kind != u'?')
        return;
    QString error;
    const QRegularExpression re = VimText::pattern(text, m_options.ignoreCase, m_options.smartCase, &error);
    m_shown = error.isEmpty() ? re : QRegularExpression();
    m_highlight = !text.isEmpty() && error.isEmpty();
    m_editor->updateHighlights();
    if (!m_highlight)
        return;
    // Show the first match without moving the cursor for good.
    const int at = m_c.position();
    int best = -1;
    for (const auto &[start, length] : matches(re)) {
        if (kind == u'/' ? start > at && best < 0 : start < at)
            best = start;
    }
    QTextCursor look(m_c);
    if (best >= 0)
        look.setPosition(best);
    m_editor->setTextCursor(look);
    m_editor->ensureCursorVisible();
}

void Vim::lineFinished(const QString &text)
{
    if (m_need != Need::Line)
        return;
    m_editor->setTextCursor(m_c);
    if (!m_recording.isNull())
        m_recorded += text + Return;
    const qsizetype start = m_keys.indexOf(QRegularExpression(u"[:/?!]"_s));
    m_keys = m_keys.left(start + 1) + text;
    m_steps = 0;
    commandKey(Return);
    finish();
}

void Vim::lineCancelled()
{
    if (m_need != Need::Line)
        return;
    m_editor->setTextCursor(m_c);
    m_keys.clear();
    m_need = Need::Key;
    m_shown = m_re;
    if (m_visual != Visual::None)
        endVisual();
    finish();
}

QString Vim::history(QChar kind, int back) const
{
    const QStringList h = m_history.value(kind == u'?' ? QChar(u'/') : kind);
    return back >= 1 && back <= h.size() ? h[h.size() - back] : QString();
}

// Grammar: ["register] [count] command, or [count] operator [count] [v|V|^V] movement.
Vim::Parsed Vim::parse(const QString &s, Command *c, Need *need) const
{
    qsizetype i = 0;
    const bool visual = m_visual != Visual::None;
    const auto more = [&](Need n) { *need = n; return Parsed::More; };
    const auto number = [&](int *into) {
        int n = 0;
        bool any = false;
        while (i < s.size() && s[i] >= u'0' && s[i] <= u'9' && (any || s[i] != u'0')) {
            n = qMin(9999999, n * 10 + s[i++].digitValue());
            any = true;
        }
        if (any)
            *into = *into ? qMin(9999999, *into * n) : n;
    };
    // Reads one key, or two after g z Z [ ], and what must follow it.
    const auto key = [&]() -> Parsed {
        if (i >= s.size())
            return more(Need::Key);
        const QChar k = s[i++];
        c->key = k;
        if (QStringView(u"gzZ[]").contains(k)) {
            if (i >= s.size())
                return more(Need::Key);
            c->key += s[i++];
        }
        const QString &name = c->key;
        if (name == u":" || name == u"/" || name == u"?") {
            const qsizetype to = s.indexOf(Return, i);
            if (to < 0)
                return more(Need::Line);
            c->arg = s.mid(i, to - i);
            i = to + 1;
            return Parsed::Done;
        }
        const bool literal = name == u"f" || name == u"F" || name == u"t" || name == u"T" || name == u"r" || name == u"gr";
        const bool letter = name == u"'" || name == u"`" || name == u"m" || name == u"@" || (name == u"q" && m_recording.isNull() && !visual)
            || (name == u"q" && m_recording.isNull()) || name == u"g'" || name == u"g`";
        if (literal || letter) {
            if (i >= s.size())
                return more(literal ? Need::Literal : Need::Key);
            c->arg = s[i++];
            if (c->arg[0].isHighSurrogate()) {
                if (i >= s.size())
                    return more(Need::Literal);
                c->arg += s[i++];
            }
        }
        return Parsed::Done;
    };
    for (;;) {
        number(&c->count);
        if (i < s.size() && s[i] == u'"') {
            if (i + 1 >= s.size())
                return more(Need::Key);
            c->reg = s[i + 1];
            i += 2;
            continue;
        }
        break;
    }
    const auto object = [&]() -> Parsed {
        c->key = s[i++];
        if (i >= s.size())
            return more(Need::Key);
        c->arg = s[i++];
        return Parsed::Done;
    };
    if (visual && i < s.size() && (s[i] == u'i' || s[i] == u'a'))
        return object();
    if (const Parsed p = key(); p != Parsed::Done)
        return p;
    if (visual || !isOperator(c->key))
        return Parsed::Done;

    c->op = std::exchange(c->key, {});
    for (;;) {
        number(&c->count);
        if (i < s.size() && (s[i] == u'v' || s[i] == u'V' || s[i] == ctrl('v'))) {
            c->force = s[i++];
            continue;
        }
        break;
    }
    if (i >= s.size())
        return more(Need::Key);
    if (s[i] == u'i' || s[i] == u'a')
        return object();
    const QStringView rest = QStringView(s).sliced(i);
    if (rest == c->op || (c->op.size() == 2 && rest == c->op.right(1))) {
        c->key = u"line"_s;
        return Parsed::Done;
    }
    const Parsed p = key();
    if (p == Parsed::Done && !isMotion(c->key))
        return Parsed::Bad;
    return p;
}

// Undo: everything between begin() and the matching end() is one step. With `join` it
// is added to the step before, so that a command and the text typed after it are undone
// together.
void Vim::begin(bool join)
{
    if (m_depth++)
        return;
    m_changedAt = -1;
    QTextDocument *doc = m_editor->document();
    QTextCursor c(doc);
    if (join && m_joining && doc->availableUndoSteps() != m_undoBase) {
        c.joinPreviousEditBlock();
        return;
    }
    if (!(join && m_joining))
        m_undoBase = doc->availableUndoSteps();
    m_before = cursor();
    c.beginEditBlock();
}

void Vim::end()
{
    if (--m_depth)
        return;
    QTextDocument *doc = m_editor->document();
    const int changed = std::exchange(m_changedAt, -1);
    QTextCursor(doc).endEditBlock();
    if (doc->availableUndoSteps() != m_undoBase) {
        m_undoCursors[m_undoBase] = m_before;
        if (m_changedAt >= 0 || changed >= 0) {
            QTextCursor mark(doc);
            mark.setPosition(qMin(m_changedAt >= 0 ? m_changedAt : changed, doc->characterCount() - 1));
            if (m_changes.isEmpty() || lines().at(m_changes.last().position()).line != lines().at(mark.position()).line)
                m_changes << mark;
            else
                m_changes.last() = mark;
            m_changeAt = int(m_changes.size());
        }
    }
    m_changedAt = -1;
}

void Vim::outside(const std::function<void()> &work)
{
    const int depth = std::exchange(m_depth, 0);
    if (depth)
        QTextCursor(m_editor->document()).endEditBlock();
    work();
    if (depth) {
        m_undoBase = m_editor->document()->availableUndoSteps();
        m_before = cursor();
        m_joining = true;
        QTextCursor(m_editor->document()).beginEditBlock();
    }
    m_depth = depth;
}

void Vim::undo(int count, bool redo)
{
    QTextDocument *doc = m_editor->document();
    while (count--) {
        if (redo ? !doc->isRedoAvailable() : !doc->isUndoAvailable()) {
            emit message(redo ? tr("Already at the newest change") : tr("Already at the oldest change"), false);
            break;
        }
        const int before = doc->availableUndoSteps();
        m_changedAt = -1;
        redo ? doc->redo() : doc->undo();
        const int base = redo ? before : doc->availableUndoSteps();
        const Lines l = lines();
        const Pos changed = l.at(qMax(0, qMin(m_changedAt, doc->characterCount() - 1)));
        const Pos saved = m_undoCursors.value(base, changed);
        // Deleting the last line changed the end of the line before it, and "o" the line after.
        const bool near = saved.line == changed.line || saved.line + 1 == changed.line || (!redo && saved.line == changed.line + 1 && changed.col == l.length(changed.line));
        if (near && saved.line < l.count())
            moveTo({ saved.line, qMin(saved.col, l.lastCol(saved.line)) });
        else
            moveTo(sameColumn(changed.line));
        m_changedAt = -1;
    }
    m_joining = false;
}

// Running commands

void Vim::execute(Command c)
{
    m_failed = false;
    if (c.key == u"u" && c.op.isEmpty() && m_visual == Visual::None)
        return undo(c.n(), false);
    if (c.key == QString(ctrl('r')))
        return undo(c.n(), true);
    if (c.key == u"." && m_visual == Visual::None)
        return repeat(c.count);
    if (c.key == u"@")
        return runMacro(c.arg[0], c.n());

    m_joining = false;
    begin();
    m_joining = true;
    const int want = m_want;
    const Pos before = cursor();
    m_column = want >= 0 ? want : Lines::screenCol(lines().text(before.line), before.col);
    if (m_visual != Visual::None) {
        visualCommand(c);
    } else if (!c.op.isEmpty()) {
        operate(c);
    } else if (isMotion(c.key)) {
        if (auto m = motion(c, false)) {
            if (m->jump)
                addJump();
            moveTo(m->to);
            m_want = m->want;
        } else {
            m_want = want;
            fail();
        }
    } else {
        simple(c);
    }
    if (!m_insert && m_visual == Visual::None) {
        const Pos p = cursor();
        if (p.col >= lines().length(p.line))
            moveTo({ p.line, lines().lastCol(p.line) });
        else if (VimText::joinsPrevious(m_editor->document()->characterAt(m_c.position())) && p.col > 0)
            moveTo({ p.line, Lines::previous(lines().text(p.line), p.col + 1) });
    }
    if (cursor() != before && m_want == want && !(isMotion(c.key) && c.op.isEmpty()))
        m_want = -1;
    end();
    if (m_once && !m_insert && m_visual == Visual::None) {
        m_once = false;
        startInsert();
    }
}

void Vim::repeat(int count)
{
    if (!m_last.valid)
        return fail();
    Change change = m_last;
    if (count) {
        change.command.count = count;
        m_last.command.count = count;
    }
    if (change.command.reg >= u'1' && change.command.reg <= u'8') // "1p... walks through the numbered ones
        change.command.reg = m_last.command.reg = QChar(change.command.reg.unicode() + 1);
    m_repeating = true;
    m_column = Lines::screenCol(lines().text(cursor().line), cursor().col);
    m_joining = false;
    begin();
    m_joining = true;
    if (change.visual != Visual::None) {
        m_visual = change.visual;
        m_anchor = m_c;
        const Lines l = lines();
        Pos p = cursor();
        const int line = qMin(p.line + change.lines, l.count() - 1);
        if (change.visual == Visual::Block) {
            const int left = Lines::screenCol(l.text(p.line), p.col);
            moveTo({ line, qMin(Lines::colAt(l.text(line), left + change.columns), l.lastCol(line)) });
            // A short last line must not make the block narrower.
            if (Lines::screenCol(l.text(line), l.length(line)) <= left + change.columns)
                m_want = left + change.columns;
        } else {
            const QString row = l.text(line);
            const int col = change.columns + (change.lines ? 0 : Lines::screenCol(row, p.col));
            moveTo({ line, change.toEnd ? l.length(line) : Lines::colAt(row, col) });
        }
        if (change.toEnd)
            m_want = kEnd;
        visualCommand(change.command);
    } else if (!change.command.op.isEmpty()) {
        operate(change.command);
    } else {
        simple(change.command);
    }
    if (m_insert && !m_failed) {
        ++m_feeding;
        for (QChar k : change.typed)
            insertKey(k);
        leaveInsert();
        --m_feeding;
    }
    const Pos p = cursor();
    if (!m_insert && p.col >= lines().length(p.line))
        moveTo({ p.line, lines().lastCol(p.line) });
    m_repeating = false;
    m_want = -1;
    end();
}

void Vim::runMacro(QChar name, int count)
{
    if (name == u'@')
        name = m_lastMacro;
    if (name.isNull())
        return fail();
    m_lastMacro = name;
    QString keys = name == u':' ? u":"_s + m_lastLine + Return : get(name).text;
    keys.replace(u'\n', Return);
    if (keys.isEmpty())
        return fail();
    while (count-- && !m_failed)
        feed(keys, true);
}

static bool repeatable(const QString &k)
{
    static const QStringList keys { u"x"_s, u"X"_s, u"D"_s, u"C"_s, u"s"_s, u"S"_s, u"i"_s, u"a"_s, u"I"_s, u"A"_s, u"o"_s, u"O"_s, u"p"_s, u"P"_s, u"gp"_s, u"gP"_s,
        u"J"_s, u"gJ"_s, u"~"_s, u"r"_s, u"R"_s, u"gi"_s, u"gI"_s, u"]p"_s, u"[p"_s, QString(ctrl('a')), QString(ctrl('x')), QString(Delete) };
    return keys.contains(k);
}

void Vim::simple(const Command &c)
{
    const Lines l = lines();
    const Pos p = cursor();
    const int n = c.n();
    const QString &k = c.key;
    if (!m_repeating && repeatable(k)) {
        m_last = Change();
        m_last.command = c;
        m_last.valid = true;
    }
    const auto as = [&](const QString &op, const QString &key) {
        Command d = c;
        d.op = op;
        d.key = key;
        operate(d);
    };
    const auto insertAt = [&](Pos at) {
        moveTo(at);
        startInsert(n);
    };
    const QString text = l.text(p.line);
    const auto last = [&] { return qMin(l.count() - 1, p.line + n - 1); };

    if (k == u"x" || k == QString(Delete) || k == u"X") {
        const int to = k == u"X" ? 0 : int(text.size());
        if (text.isEmpty() && k != u"X")
            return; // not an error, so that a macro goes on
        if (k == u"X" && p.col == 0)
            return fail();
        int a = p.col, b = p.col;
        for (int i = 0; i < n && (k == u"X" ? a > to : b < to); ++i)
            k == u"X" ? a = Lines::previous(text, a) : b = Lines::next(text, b);
        apply(u"d"_s, { { p.line, a }, { p.line, b } }, c);
    } else if (k == u"s") {
        int b = p.col;
        for (int i = 0; i < n; ++i)
            b = Lines::next(text, b);
        apply(u"c"_s, { p, { p.line, b } }, c);
    } else if (k == u"S") {
        as(u"c"_s, u"line"_s);
    } else if (k == u"D") {
        as(u"d"_s, u"$"_s);
    } else if (k == u"C") {
        as(u"c"_s, u"$"_s);
    } else if (k == u"i") {
        insertAt(p);
    } else if (k == u"a") {
        insertAt({ p.line, Lines::next(text, p.col) });
    } else if (k == u"A") {
        insertAt({ p.line, int(text.size()) });
    } else if (k == u"I") {
        int i = 0;
        while (i < text.size() && (text[i] == u' ' || text[i] == u'\t'))
            ++i;
        insertAt({ p.line, i });
    } else if (k == u"gI") {
        insertAt({ p.line, 0 });
    } else if (k == u"gi") {
        if (const auto at = mark(u'^'))
            m_c.setPosition(*at);
        startInsert(n);
    } else if (k == u"o" || k == u"O") {
        const bool below = k == u"o";
        QString prefix = m_editor->smartTyping() ? m_editor->continuation(p.line, below) : indentOf(p.line);
        const int at = l.offset({ p.line, below ? int(text.size()) : 0 });
        replace(at, at, below ? u'\n' + prefix : prefix + u'\n');
        const Pos to { below ? p.line + 1 : p.line, int(prefix.size()) };
        moveTo(to);
        startInsert(n);
        m_indented = prefix.trimmed().isEmpty() && !prefix.isEmpty() ? to.line : -1;
    } else if (k == u"R" || k == u"gR") {
        startInsert(n);
        m_replace = true;
        m_replaced.clear();
    } else if (k == u"r" || k == u"gr") {
        replaceChars(c);
    } else if (k == u"~") {
        if (text.isEmpty())
            return fail();
        int b = p.col;
        for (int i = 0; i < n; ++i)
            b = Lines::next(text, b);
        changeCase(l.offset(p), l.offset({ p.line, b }), u"g~"_s);
        moveTo({ p.line, b });
    } else if (k == u"J" || k == u"gJ") {
        if (p.line == l.count() - 1)
            return fail();
        join(p.line, qMin(p.line + qMax(2, c.count), l.count()) - 1, k == u"J");
    } else if (k == u"p" || k == u"P" || k == u"gp" || k == u"gP" || k == u"]p" || k == u"[p") {
        put(c, k.endsWith(u'p') && k != u"[p", k.startsWith(u'g'));
    } else if (k == QString(ctrl('a')) || k == QString(ctrl('x'))) {
        addNumber(p.line, p.col, k == QString(ctrl('a')) ? n : -n);
    } else if (k == u"v" || k == u"V" || k == QString(ctrl('v'))) {
        setVisual(k == u"v" ? Visual::Char : k == u"V" ? Visual::Line : Visual::Block);
        if (c.count > 1)
            moveTo(k == u"V" ? Pos { last(), p.col } : Pos { p.line, qMin(p.col + n - 1, l.lastCol(p.line)) });
    } else if (k == u"gv") {
        if (m_lastVisual == Visual::None)
            return fail();
        m_anchor = m_lastAnchor;
        m_c = m_lastCursor;
        m_visual = m_lastVisual;
        m_want = m_lastToEnd ? kEnd : -1;
    } else if (k == u"m") {
        const QChar name = c.arg[0];
        if (name.isLetter() && name.unicode() < 128) {
            if (name.isUpper())
                m_fileMarks[name] = { currentFile ? currentFile() : QString(), m_c.position() };
            setMark(name, m_c.position());
        } else if (QStringView(u"'`<>[]").contains(name)) {
            if (name == u'\'' || name == u'`')
                addJump();
            else
                setMark(name, m_c.position());
        } else {
            fail();
        }
    } else if (k == u"q") {
        if (!m_recording.isNull()) {
            m_recorded.chop(1); // the q that ends it
            const QChar into = std::exchange(m_recording, QChar());
            Register r { m_recorded, Type::Char };
            if (into.isUpper())
                r.text = get(into.toLower()).text + r.text;
            m_registers[into.toLower()] = r;
        } else {
            if (!(c.arg[0].isLetterOrNumber() && c.arg[0].unicode() < 128) && c.arg != u"\"")
                return fail();
            m_recording = c.arg[0];
            m_recorded.clear();
        }
    } else if (k == u":") {
        runLine(c.arg);
    } else if (k == u"ZZ" || k == u"ZQ") {
        runLine(k == u"ZZ" ? u"x"_s : u"q!"_s);
    } else if (k == QString(ctrl('o')) || k == QString(Tab)) {
        const bool older = k != QString(Tab);
        if (older && m_jumpAt == m_jumps.size()) {
            QTextCursor here = m_c;
            const int line = p.line;
            m_jumps.removeIf([&](const QTextCursor &j) { return l.at(j.position()).line == line; });
            m_jumps << here;
            m_jumpAt = int(m_jumps.size()) - 1;
        }
        const int to = m_jumpAt + (older ? -n : n);
        if (to < 0 || to >= m_jumps.size())
            return fail();
        m_jumpAt = to;
        m_c.setPosition(m_jumps[to].position());
    } else if (k == u"g;" || k == u"g,") {
        const int to = m_changeAt + (k == u"g;" ? -n : n);
        if (to < 0 || to >= m_changes.size())
            return fail(m_changes.isEmpty() ? tr("No changes yet") : k == u"g;" ? tr("At the first change") : tr("At the last change"));
        m_changeAt = to;
        m_c.setPosition(m_changes[to].position());
    } else if (k == u"ga") {
        if (p.col < text.size())
            emit message(u"<%1>  U+%2"_s.arg(text[p.col]).arg(int(text[p.col].unicode()), 4, 16, QLatin1Char('0')), false);
    } else if (k == QString(ctrl('g')) || (k == u"g" + QString(ctrl('g')))) {
        emit message(tr("Line %1 of %2, column %3").arg(p.line + 1).arg(l.count()).arg(p.col + 1), false);
    } else if (k == QString(ctrl('l'))) {
        m_highlight = false;
    } else if (k == u"g&") {
        runLine(u"%s//~/&"_s);
    } else if (k == u"gx" || k == u"gf") {
        openLink(k == u"gf");
    } else if (k == u"]s" || k == u"[s" || k == u"z=" || k == u"zg") {
        m_editor->setTextCursor(m_c);
        emit spelling(k);
        m_c = m_editor->textCursor();
    } else if (k == u"zz" || k == u"z." || k == u"zt" || k == u"z\r" || k == u"zb" || k == u"z-") {
        if (c.count)
            moveTo({ qMin(n, l.count()) - 1, p.col });
        if (k == u"z." || k == u"z\r" || k == u"z-")
            moveTo({ cursor().line, l.firstText(cursor().line) });
        m_editor->setTextCursor(m_c);
        m_editor->scrollCursorTo(k == u"zz" || k == u"z." ? 0.5 : k == u"zt" || k == u"z\r" ? 0 : 1);
    } else if (k.size() == 1) {
        const QChar key = k[0];
        const bool down = key == ctrl('e') || key == ctrl('d') || key == ctrl('f') || key == PageDown;
        const auto [top, bottom] = m_editor->visibleLines();
        const int page = qMax(1, bottom - top + 1);
        if (key == ctrl('e') || key == ctrl('y')) {
            m_editor->verticalScrollBar()->setValue(m_editor->verticalScrollBar()->value() + (down ? n : -n));
            const auto [first, final] = m_editor->visibleLines();
            if (p.line < first || p.line > final)
                moveTo({ qBound(first, p.line, final), qMin(p.col, l.lastCol(qBound(first, p.line, final))) });
        } else if (key == ctrl('d') || key == ctrl('u') || key == ctrl('f') || key == ctrl('b') || key == PageDown || key == PageUp) {
            const bool half = key == ctrl('d') || key == ctrl('u');
            const int by = half ? (c.count ? n : qMax(1, page / 2)) : n * qMax(1, page - 2);
            if (down ? p.line == l.count() - 1 : p.line == 0)
                return fail();
            const int line = qBound(0, p.line + (down ? by : -by), l.count() - 1);
            m_editor->verticalScrollBar()->setValue(m_editor->verticalScrollBar()->value() + (down ? by : -by));
            if (m_want < 0)
                m_want = Lines::screenCol(text, p.col);
            const QString there = l.text(line);
            const int keep = m_want;
            moveTo({ line, keep >= kEnd ? l.lastCol(line) : qMin(Lines::colAt(there, keep), l.lastCol(line)) });
        } else {
            fail();
        }
    } else {
        fail();
    }
}

// Movements

std::optional<Vim::Motion> Vim::motion(const Command &c, bool op)
{
    const Lines l = lines();
    const Pos from = cursor();
    const QString text = l.text(from.line);
    const int n = c.n(), lastLine = l.count() - 1;
    const QString &k = c.key;
    const QChar key = k.size() == 1 ? k[0] : QChar();
    const bool visual = m_visual != Visual::None;
    Motion m;
    m.to = from;
    const auto toLine = [&](int line, bool firstText = true) {
        m.linewise = true;
        m.to = { line, firstText ? l.firstText(line) : qMin(from.col, l.lastCol(line)) };
        return m;
    };
    // Up and down keep the column they started from.
    const auto vertical = [&](int by) -> std::optional<Motion> {
        const int line = qBound(0, from.line + by, lastLine); // as far as it goes
        if (line == from.line && by)
            return {};
        m.want = m_want >= 0 ? m_want : Lines::screenCol(text, from.col);
        m.linewise = true;
        const QString there = l.text(line);
        const int limit = visual ? int(there.size()) : l.lastCol(line); // a selection may reach the line break
        m.to = { line, m.want >= kEnd ? limit : qMin(Lines::colAt(there, m.want), limit) };
        return m;
    };

    if (key == u'h' || key == Left || key == Back) {
        if (from.col == 0 && !(key == Back && from.line > 0))
            return op ? std::optional(m) : std::nullopt;
        for (int i = 0; i < n; ++i) {
            if (m.to.col > 0)
                m.to.col = Lines::previous(l.text(m.to.line), m.to.col);
            else if (key == Back && m.to.line > 0)
                m.to = { m.to.line - 1, op ? l.length(m.to.line - 1) : l.lastCol(m.to.line - 1) };
        }
        return m;
    }
    if (key == u'l' || key == Right || key == u' ') {
        const int end = op || visual ? int(text.size()) : l.lastCol(from.line);
        if (from.col >= end && !(key == u' ' && from.line < lastLine) && !(op && !text.isEmpty()))
            return {};
        for (int i = 0; i < n; ++i) {
            const int stop = op || visual ? l.length(m.to.line) : l.lastCol(m.to.line);
            if (m.to.col < stop)
                m.to.col = Lines::next(l.text(m.to.line), m.to.col);
            else if (key == u' ' && m.to.line < lastLine)
                m.to = { m.to.line + 1, 0 };
        }
        return m;
    }
    if (key == u'j' || key == Down || key == ctrl('n') || key == ctrl('j'))
        return vertical(n);
    if (key == u'k' || key == Up || key == ctrl('p'))
        return vertical(-n);
    if (k == u"gj" || k == u"gk") {
        QTextCursor t(m_c);
        if (!t.movePosition(k == u"gj" ? QTextCursor::Down : QTextCursor::Up, QTextCursor::MoveAnchor, n))
            return {};
        m.to = l.at(t.position());
        return m;
    }
    if (key == u'+' || key == Return || key == u'-') {
        const int line = from.line + (key == u'-' ? -n : n);
        return line < 0 || line > lastLine ? std::nullopt : std::optional(toLine(line));
    }
    if (key == u'_')
        return from.line + n - 1 > lastLine ? std::nullopt : std::optional(toLine(from.line + n - 1));
    if (key == u'0' || key == Home) {
        m.to.col = 0;
        return m;
    }
    if (key == u'^') {
        m.to.col = l.firstText(from.line);
        return m;
    }
    if (key == u'$' || key == End) {
        const int line = from.line + n - 1;
        if (line > lastLine)
            return {};
        m.to = { line, visual ? l.length(line) : l.lastCol(line) };
        m.inclusive = l.length(line) > 0;
        m.want = kEnd;
        return m;
    }
    if (k == u"g_") {
        const int line = qMin(lastLine, from.line + n - 1);
        const QString t = l.text(line);
        int i = int(t.size());
        while (i > 0 && VimText::charClass(t[i - 1], false) == 0)
            --i;
        m.to = { line, Lines::previous(t, i) };
        m.inclusive = true;
        return m;
    }
    if (k == u"g0" || k == u"g^" || k == u"g$" || k == u"gm") {
        QTextCursor t(m_c);
        t.movePosition(k == u"g$" ? QTextCursor::EndOfLine : QTextCursor::StartOfLine);
        m.to = l.at(t.position());
        if (k == u"g$") {
            if (m.to.col == text.size() || m.to.col > from.col)
                m.to.col = m.to.col == text.size() ? l.lastCol(from.line) : Lines::previous(text, m.to.col);
            m.inclusive = true;
        } else if (k == u"gm") {
            QTextCursor e(m_c);
            e.movePosition(QTextCursor::EndOfLine);
            m.to.col = qMin((m.to.col + l.at(e.position()).col) / 2, l.lastCol(from.line));
        } else if (k == u"g^") {
            while (m.to.col < text.size() && VimText::charClass(text[m.to.col], false) == 0)
                ++m.to.col;
        }
        return m;
    }
    if (k == u"gM") {
        m.to.col = qMin(int(text.size() * (c.count ? qMin(100, n) : 50) / 100), l.lastCol(from.line));
        return m;
    }
    if (k == u"go") {
        m.to = l.at(qMin(n - 1, m_editor->document()->characterCount() - 1));
        m.jump = true;
        return m;
    }
    if (key == u'|') {
        m.to.col = qMin(Lines::colAt(text, n - 1), l.lastCol(from.line));
        m.want = n - 1;
        return m;
    }
    if (key == u'G' || k == u"gg") {
        m.jump = true;
        const int line = c.count ? qMin(n - 1, lastLine) : key == u'G' ? lastLine : 0;
        // Like Neovim, these keep the column.
        m.want = m_want >= 0 ? m_want : Lines::screenCol(text, from.col);
        m.linewise = true;
        return vertical(line - from.line);
    }
    if (key == u'%') {
        m.jump = true;
        if (c.count) {
            if (n > 100)
                return {};
            return vertical(qMin(lastLine, (n * l.count() + 99) / 100 - 1) - from.line);
        }
        m.inclusive = true;
        return l.match(m.to) ? std::optional(m) : std::nullopt;
    }
    if (key == u'w' || key == u'W') {
        const bool moved = l.nextWord(m.to, n, key == u'W', op);
        if (!moved && !op && m.to == from)
            return {};
        if (m.to > from && m.to.col > 0 && m.to.col >= l.length(m.to.line) && !visual) {
            m.to.col = Lines::previous(l.text(m.to.line), m.to.col);
            m.inclusive = op;
        }
        return m;
    }
    if (key == u'b' || key == u'B')
        return l.previousWord(m.to, n, key == u'B') ? std::optional(m) : std::nullopt;
    if (key == u'e' || key == u'E') {
        m.inclusive = true;
        if (!l.wordEnd(m.to, n, key == u'E') && !op && m.to == from)
            return {};
        m.to.col = qMin(m.to.col, l.lastCol(m.to.line));
        return m;
    }
    if (k == u"ge" || k == u"gE") {
        m.inclusive = true;
        return l.previousWordEnd(m.to, n, k == u"gE") ? std::optional(m) : std::nullopt;
    }
    if (key == u'(' || key == u')') {
        m.jump = true;
        if (!l.sentence(m.to, n, key == u')')) {
            if (!op)
                return {};
            m.to = key == u')' ? Pos { lastLine, l.length(lastLine) } : Pos {};
        }
        if (!op && !visual)
            m.to.col = qMin(m.to.col, l.lastCol(m.to.line));
        return m;
    }
    if (key == u'{' || key == u'}') {
        m.jump = true;
        bool past;
        if (!l.paragraph(m.to, n, key == u'}', &past))
            return {};
        m.inclusive = past;
        return m;
    }
    if (k == u"[[" || k == u"]]" || k == u"[]" || k == u"][") {
        m.jump = true;
        m.linewise = op;
        if (!l.section(m.to, n, k.startsWith(u']')))
            return {};
        if (op && k.startsWith(u']') && !text.isEmpty()) // up to the heading, not with it
            m.linewise = false;
        return m;
    }
    if (k == u"[(" || k == u"[{" || k == u"])" || k == u"]}") {
        m.jump = true;
        m.inclusive = true;
        return l.unmatched(m.to, k[1], n) ? std::optional(m) : std::nullopt;
    }
    if (key == u'H' || key == u'M' || key == u'L') {
        m.jump = true;
        const auto [top, bottom] = m_editor->visibleLines();
        const int line = key == u'H' ? qMin(top + n - 1, bottom) : key == u'L' ? qMax(bottom - n + 1, top) : (top + bottom) / 2;
        const Motion to = toLine(line);
        return Motion { to.to, true, false, true };
    }
    if (key == u'f' || key == u'F' || key == u't' || key == u'T' || key == u';' || key == u',') {
        Command f = c;
        if (key == u';' || key == u',') {
            if (m_lastFind.key.isEmpty())
                return {};
            f = m_lastFind;
            if (key == u',')
                f.key = f.key[0].isUpper() ? f.key.toLower() : f.key.toUpper();
        } else {
            m_lastFind = c;
        }
        const bool forward = f.key[0].isLower(), till = f.key.toLower() == u"t";
        m.inclusive = forward;
        Pos start = from;
        if (till && (key == u';' || key == u',') && n == 1) { // do not stay in front of the same letter
            Pos next = from;
            next.col = forward ? Lines::next(text, from.col) : Lines::previous(text, from.col);
            if (text.mid(next.col, f.arg.size()) == f.arg)
                start = next;
        }
        m.to = start;
        return l.find(m.to, f.arg, n, forward, till) ? std::optional(m) : std::nullopt;
    }
    if (key == u'/' || key == u'?')
        return searchMotion(c.arg, key == u'/', n);
    if (key == u'n' || key == u'N') {
        if (m_pattern.isEmpty()) {
            emit message(tr("Nothing to search for yet"), true);
            return {};
        }
        const bool forward = m_forward;
        auto found = searchMotion((forward ? u"/"_s : u"?"_s) + m_lastOffset, forward == (key == u'n'), n);
        m_forward = forward;
        return found;
    }
    if (key == u'*' || key == u'#' || k == u"g*" || k == u"g#") {
        int a = from.col;
        while (a < text.size() && !VimText::isKeyword(text[a]))
            ++a;
        const bool letters = a < text.size();
        if (!letters) // no word from here on: the signs under the cursor
            a = from.col;
        const auto part = [&](int i) { return letters ? VimText::isKeyword(text[i]) : VimText::charClass(text[i], false) == 1; };
        if (a >= text.size() || !part(a))
            return {};
        while (a > 0 && part(a - 1))
            --a;
        int b = a;
        while (b < text.size() && part(b))
            ++b;
        const QString word = letters ? text.mid(a, b - a) : u"\\V"_s + text.mid(a, b - a).replace(u'\\', u"\\\\"_s);
        const bool forward = k.endsWith(u'*');
        const QString p = k.size() == 2 || !letters ? word : u"\\<"_s + word + u"\\>"_s;
        const int here = m_c.position();
        moveTo({ from.line, a }); // the search must not find this same word
        m_history[u'/'] << p;
        auto found = setPattern(p) ? search(m_c.position(), forward, n) : std::nullopt;
        m_c.setPosition(here);
        m_forward = forward;
        m_lastOffset.clear();
        if (!found)
            return {};
        m.to = l.at(found->first);
        m.jump = true;
        return m;
    }
    if (k == u"gn" || k == u"gN") {
        if (m_re.pattern().isEmpty())
            return {};
        // The match under the cursor counts too.
        const int at = m_c.position();
        std::optional<std::pair<int, int>> hit;
        for (const auto &match : matches(m_re)) {
            if (k == u"gn" ? match.first + match.second > at : match.first <= at) {
                hit = match;
                if (k == u"gn")
                    break;
            }
        }
        if (!hit)
            return {};
        m_anchor = m_c;
        m_anchor.setPosition(hit->first);
        m.to = l.at(hit->first + qMax(1, hit->second) - 1);
        m.inclusive = true;
        return m;
    }
    if (key == u'\'' || key == u'`' || k == u"g'" || k == u"g`" || k == u"['" || k == u"]'" || k == u"[`" || k == u"]`") {
        if (k.startsWith(u'[') || k.startsWith(u']')) { // the next or previous lower-case mark
            int best = -1;
            const int at = m_c.position();
            for (auto it = m_marks.cbegin(); it != m_marks.cend(); ++it) {
                const int p = it.value().position();
                if (it.key().isLower() && (k[0] == u']' ? p > at && (best < 0 || p < best) : p < at && p > best))
                    best = p;
            }
            if (best < 0)
                return {};
            m.to = l.at(best);
        } else {
            const auto at = mark(c.arg[0]);
            if (!at) {
                emit message(tr("Mark not set: %1").arg(c.arg), true);
                return {};
            }
            m.to = lines().at(*at);
        }
        if (k.endsWith(u'\''))
            m = toLine(m.to.line);
        m.jump = k.size() == 1;
        return m;
    }
    return {};
}

// Operators

void Vim::operate(const Command &c)
{
    const Lines l = lines();
    const Pos from = cursor();
    if (!m_repeating && c.op != u"y") {
        m_last = Change();
        m_last.command = c;
        m_last.valid = true;
    }
    Range r;
    bool exclusive = false, block = false;
    if (c.key == u"line") {
        const int last = from.line + c.n() - 1;
        if ((last >= l.count() && from.line == l.count() - 1) || (c.op == u"d" && l.count() == 1 && l.length(0) == 0))
            return fail();
        r = { { from.line, from.col }, { qMin(last, l.count() - 1), 0 }, Type::Line };
    } else if ((c.key == u"i" || c.key == u"a") && !c.arg.isEmpty()) {
        const auto span = l.object(c.arg[0], c.key == u"a", c.n(), from, from);
        if (!span)
            return fail();
        r.start = span->start;
        if (span->empty) {
            if (c.op != u"c") {
                if (c.op == u"d")
                    moveTo(span->start);
                return;
            }
            moveTo(span->start);
            startInsert();
            return;
        }
        r.end = { span->end.line, Lines::next(l.text(span->end.line), span->end.col) };
        r.type = span->linewise ? Type::Line : Type::Char;
        if (r.end.col >= l.length(r.end.line) && c.arg == u"s" && r.end.line + 1 < l.count()) {
            // A sentence that ends its line, and began it, is the whole line.
            r.end.col = l.length(r.end.line);
            if (r.start.col <= l.firstText(r.start.line)) {
                r.type = Type::Line;
                if (c.op == u"d")
                    m_column = l.firstText(r.end.line + 1);
            }
        }
        if (r.type == Type::Char && r.start == r.end) { // a word on an empty line
            if (c.op == u"c" || c.op == u"d" || c.op == u"y")
                store(c.reg, { QString(), Type::Char }, c.op != u"y", false);
            if (c.op == u"c")
                startInsert();
            return;
        }
        if (span->linewise)
            r.start.col = 0;
    } else {
        Command d = c;
        // "cw" changes the word and leaves the blanks after it.
        const bool changeWord = c.op == u"c" && (c.key == u"w" || c.key == u"W") && from.col < l.length(from.line)
            && VimText::charClass(l.text(from.line)[from.col], false) != 0;
        std::optional<Motion> m;
        if (changeWord) {
            Motion e;
            e.to = from;
            e.inclusive = true;
            l.wordEnd(e.to, c.n(), c.key == u"W", true);
            e.to.col = qMin(e.to.col, l.lastCol(e.to.line));
            m = e;
        } else {
            m = motion(d, true);
        }
        if (!m)
            return fail();
        if (c.key == u"gn" || c.key == u"gN")
            r.start = l.at(m_anchor.position());
        else
            r.start = from;
        Pos to = m->to;
        if (to < r.start)
            std::swap(r.start, to);
        const bool backward = m->to < from;
        bool inclusive = m->inclusive && !(backward && c.key != u"%" && c.key != u"ge" && c.key != u"gE" && !c.key.startsWith(u"[") && c.key != u"gn" && c.key != u"gN");
        r.type = m->linewise ? Type::Line : Type::Char;
        if (c.force == u'V') {
            r.type = Type::Line;
        } else if (c.force == u'v') {
            inclusive = r.type == Type::Line ? false : !inclusive;
            r.type = Type::Char;
        } else if (c.force == ctrl('v')) {
            block = true;
            r.type = Type::Block;
            const int a = Lines::screenCol(l.text(r.start.line), r.start.col), b = Lines::screenCol(l.text(to.line), to.col);
            r.left = qMin(a, b);
            r.right = qMax(a, b) - (inclusive ? 0 : 1);
        }
        exclusive = !inclusive && r.type == Type::Char;
        // An exclusive movement to the start of a line stops at the end of the line
        // before it, and takes whole lines when it began at the start of its text.
        if (exclusive && c.key != QString(Back) && to.col == 0 && to.line > r.start.line) {
            --to.line;
            const QString s = l.text(r.start.line);
            const bool atIndent = QStringView(s).left(r.start.col).trimmed().isEmpty();
            to.col = l.length(to.line);
            if (atIndent && !block) {
                r.type = Type::Line;
                m_column = to.line + 1 < l.count() ? l.firstText(to.line + 1) : 0;
            }
        } else if (inclusive && to.col < l.length(to.line)) {
            to.col = Lines::next(l.text(to.line), to.col);
        }
        r.end = to;
    }
    // Deleting text that spans lines and leaves nothing else on them takes the lines.
    if (c.op == u"d" && r.type == Type::Char && c.force.isNull() && r.end.line > r.start.line && !block
        && QStringView(l.text(r.start.line)).left(r.start.col).trimmed().isEmpty()
        && QStringView(l.text(r.end.line)).sliced(qMin(r.end.col, l.length(r.end.line))).trimmed().isEmpty())
        r.type = Type::Line;
    apply(c.op, r, c);
}

// The document has no line break after its last line, so taking whole lines from the
// end takes the break before them.
static std::pair<int, int> wholeLines(const Lines &l, int first, int last)
{
    const int from = l.offset({ first, 0 }), to = l.offset({ last, l.length(last) });
    if (last + 1 < l.count())
        return { from, to + 1 };
    return { first > 0 ? from - 1 : from, to };
}

void Vim::apply(const QString &op, Range r, const Command &c)
{
    const Lines l = lines();
    const int first = r.start.line, last = r.end.line;
    const Pos from = cursor();
    const bool many = r.type == Type::Line || last > first;

    const bool nothing = r.type == Type::Char && r.start == r.end && op != u"y"; // the registers stay
    if ((op == u"y" || op == u"d" || op == u"c") && !nothing) {
        static const QStringList numbered { u"%"_s, u"("_s, u")"_s, u"`"_s, u"/"_s, u"?"_s, u"n"_s, u"N"_s, u"{"_s, u"}"_s };
        store(c.reg, { read(r), r.type }, op != u"y", many || numbered.contains(c.key));
    }
    setMark(u'[', l.offset({ first, r.type == Type::Line ? 0 : qMin(r.start.col, l.length(first)) }));
    setMark(u']', l.offset({ last, r.type == Type::Line ? l.length(last) : qMin(qMax(0, r.end.col - 1), l.length(last)) }));

    if (op != u"y" && r.type == Type::Char)
        moveTo(r.start);
    if (c.key == u"$")
        m_column = kEnd;

    if (op == u"y") {
        if (r.type == Type::Block)
            moveTo({ first, qMin(Lines::colAt(l.text(first), r.left), l.lastCol(first)) });
        else if (r.type == Type::Line)
            moveTo({ first, m_visual != Visual::None || first < from.line || c.key == u"i" || c.key == u"a" ? qMin(r.start.col, l.lastCol(first)) : from.col });
        else
            moveTo(r.start);
        if (many && last - first >= 2)
            emit message(tr("%1 lines yanked").arg(last - first + 1), false);
    } else if (op == u"d") {
        if (r.type == Type::Line) {
            const auto [a, b] = wholeLines(l, first, last);
            replace(a, b, {});
            const int line = qMin(first, lines().count() - 1);
            moveTo(sameColumn(line));
            if (last - first >= 2)
                emit message(tr("%1 fewer lines").arg(last - first + 1), false);
        } else {
            remove(r);
        }
    } else if (op == u"c") {
        if (r.type == Type::Line) {
            const QString indent = indentOf(first);
            replace(l.offset({ first, int(indent.size()) }), l.offset({ last, l.length(last) }), {});
            moveTo({ first, int(indent.size()) });
            startInsert();
            m_indented = indent.isEmpty() ? -1 : first;
        } else if (r.type == Type::Block) {
            remove(r);
            m_blockLines.clear();
            for (int line = first + 1; line <= last; ++line)
                m_blockLines << line;
            m_blockCol = r.left;
            m_blockAppend = false;
            moveTo({ first, Lines::colAt(lines().text(first), r.left) });
            startInsert();
        } else {
            remove(r);
            startInsert();
        }
    } else if (op == u"<" || op == u">") {
        shift(first, last, m_visual != Visual::None ? c.n() : 1, op == u">");
    } else if (op == u"gq" || op == u"gw") {
        QTextCursor here(m_c);
        format(first, last);
        if (op == u"gw")
            m_c = here;
    } else if (op == u"!") {
        m_keys = u":"_s + (first == from.line && last == first ? u".!"_s : u"%1,%2!"_s.arg(first + 1).arg(last + 1));
        m_need = Need::Line;
        if (m_hasLine && !m_feeding)
            emit lineOpened(u':', m_keys.mid(1));
    } else if (op == u"=") {
        fail(tr("Katib has no automatic indenting for ="));
    } else { // case and rot13
        if (r.type == Type::Block) {
            for (int line = first; line <= last; ++line) {
                const QString s = l.text(line);
                changeCase(l.offset({ line, Lines::colAt(s, r.left) }), l.offset({ line, r.toEnd ? int(s.size()) : Lines::colAt(s, r.right + 1) }), op);
            }
            moveTo({ first, Lines::colAt(l.text(first), r.left) });
        } else {
            const bool line = r.type == Type::Line;
            changeCase(l.offset(line ? Pos { first, 0 } : r.start), l.offset(line ? Pos { last, l.length(last) } : r.end), op);
            moveTo(m_visual == Visual::Line ? Pos { first, 0 } : line && c.key == u"line" ? Pos { first, qMin(from.col, l.firstText(first)) } : r.start);
        }
    }
}

QString Vim::read(const Range &r) const
{
    const Lines l = lines();
    if (r.type == Type::Line)
        return l.between(l.offset({ r.start.line, 0 }), l.offset({ r.end.line, l.length(r.end.line) }));
    if (r.type == Type::Char)
        return l.between(l.offset(r.start), l.offset(r.end));
    QStringList out;
    for (int line = r.start.line; line <= r.end.line; ++line) {
        const QString s = l.text(line);
        const int a = Lines::colAt(s, r.left), b = r.toEnd ? int(s.size()) : Lines::colAt(s, r.right + 1);
        out << s.mid(a, b - a);
    }
    return out.join(u'\n');
}

void Vim::remove(const Range &r)
{
    const Lines l = lines();
    if (r.type != Type::Block) {
        replace(l.offset(r.start), l.offset(r.end), {});
        moveTo(r.start);
        return;
    }
    for (int line = r.start.line; line <= r.end.line; ++line) {
        const QString s = l.text(line);
        const int a = Lines::colAt(s, r.left), b = r.toEnd ? int(s.size()) : Lines::colAt(s, r.right + 1);
        replace(l.offset({ line, a }), l.offset({ line, b }), {});
    }
    moveTo({ r.start.line, qMin(Lines::colAt(l.text(r.start.line), r.left), l.length(r.start.line)) });
}

// As with Neovim's 'nostartofline'.
Vim::Pos Vim::sameColumn(int line) const
{
    const Lines l = lines();
    return { line, m_column >= kEnd ? l.lastCol(line) : qMin(Lines::colAt(l.text(line), m_column), l.lastCol(line)) };
}

// Undo comes back to where the cursor was at the first change.
void Vim::rememberCursor()
{
    if (m_changedAt < 0 && m_editor->document()->availableUndoSteps() == m_undoBase)
        m_before = cursor();
}

void Vim::replace(int from, int to, const QString &text)
{
    if (from == to && text.isEmpty())
        return;
    rememberCursor();
    QTextCursor c(m_editor->document());
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    c.insertText(text);
    if (m_changedAt < 0 || from < m_changedAt)
        m_changedAt = from;
}

QString Vim::indentOf(int line) const
{
    const QString s = lines().text(line);
    int i = 0;
    while (i < s.size() && (s[i] == u' ' || s[i] == u'\t'))
        ++i;
    return s.left(i);
}

void Vim::changeCase(int from, int to, const QString &op)
{
    const QString s = lines().between(from, to);
    QString out;
    for (QChar ch : s) {
        if (op == u"gu") {
            out += ch.toLower();
        } else if (op == u"gU") {
            out += ch.toUpper();
        } else if (op == u"g?") {
            const char16_t u = ch.unicode(), base = u >= u'a' && u <= u'z' ? u'a' : u >= u'A' && u <= u'Z' ? u'A' : 0;
            out += base ? QChar(base + (u - base + 13) % 26) : ch;
        } else {
            out += ch.isUpper() ? ch.toLower() : ch.toUpper();
        }
    }
    if (out != s)
        replace(from, to, out);
}

void Vim::shift(int first, int last, int amount, bool right)
{
    const Lines l = lines();
    for (int line = first; line <= last; ++line) {
        const QString indent = indentOf(line);
        if (right && l.blank(line))
            continue;
        const int now = Lines::screenCol(indent, int(indent.size())), by = amount * m_options.shiftWidth;
        replace(l.offset({ line, 0 }), l.offset({ line, int(indent.size()) }), QString(qMax(0, right ? now + by : now - by), u' '));
    }
    moveTo(sameColumn(first));
}

void Vim::join(int first, int last, bool space)
{
    const Lines l = lines();
    Pos to = cursor();
    for (int i = first; i < last && first + 1 < l.count(); ++i) {
        const QString a = l.text(first), b = l.text(first + 1);
        int skip = 0;
        QString with;
        // Joining list items or quoted lines drops the later markers, as Vim does.
        static const QRegularExpression marker(u"^\\s*(?:[-*+](?=\\s)|>)"_s);
        if (const auto m = marker.match(b); m.hasMatch() && marker.match(a).hasMatch())
            skip = int(m.capturedLength());
        if (space) {
            while (skip < b.size() && (b[skip] == u' ' || b[skip] == u'\t'))
                ++skip;
            if (skip < b.size() && b[skip] != u')' && !a.isEmpty() && a.back() != u'\t' && a.back() != u' ')
                with = u" "_s;
        }
        to = { first, int(a.size()) };
        replace(l.offset(to), l.offset({ first + 1, skip }), with);
        if (space && with.isEmpty() && !a.isEmpty() && skip >= b.size())
            to.col = int(a.size()); // joined with an empty line
    }
    moveTo({ to.line, qMin(to.col, l.length(to.line)) });
}

void Vim::replaceChars(const Command &c)
{
    const Lines l = lines();
    const Pos p = cursor();
    const QString text = l.text(p.line);
    int b = p.col, n = 0;
    while (n < c.n() && b < text.size()) {
        b = Lines::next(text, b);
        ++n;
    }
    if (n < c.n() || c.arg[0] == Esc)
        return fail();
    if (c.arg[0] == Return) {
        int e = b;
        while (e < text.size() && text[e] == u' ')
            ++e;
        const QString indent = e < text.size() ? indentOf(p.line).left(p.col) : QString();
        replace(l.offset(p), l.offset({ p.line, e }), u'\n' + indent);
        moveTo({ p.line + 1, l.firstText(p.line + 1) });
        return;
    }
    replace(l.offset(p), l.offset({ p.line, b }), c.arg.repeated(n));
    moveTo({ p.line, p.col + int(c.arg.size()) * (n - 1) });
}

// Ctrl+A and Ctrl+X, in Latin, Arabic-Indic or Persian digits.
void Vim::addNumber(int line, int col, int by, int end)
{
    static const QRegularExpression re(u"0[xX][0-9a-fA-F]+|0[bB][01]+|-?(?:[0-9]+|[٠-٩]+|[۰-۹]+)"_s);
    const Lines l = lines();
    const QString s = l.text(line);
    for (auto it = re.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        if (m.capturedEnd() <= col)
            continue;
        if (end >= 0 && m.capturedStart() >= end)
            break;
        const QString digits = m.captured();
        const qsizetype start = m.capturedStart();
        QString out;
        if (digits.startsWith(u"0x"_s, Qt::CaseInsensitive) || digits.startsWith(u"0b"_s, Qt::CaseInsensitive)) {
            const int base = digits[1].toLower() == u'x' ? 16 : 2;
            out = digits.left(2) + QString::number(digits.mid(2).toULongLong(nullptr, base) + by, base).rightJustified(digits.size() - 2, u'0');
        } else {
            const bool negative = digits.startsWith(u'-');
            const QString only = negative ? digits.mid(1) : digits;
            const char16_t zero = only[0] >= u'۰' ? u'۰' : only[0] >= u'٠' ? u'٠' : u'0';
            qlonglong n = 0;
            for (QChar d : only)
                n = n * 10 + (d.unicode() - zero);
            n = (negative ? -n : n) + by;
            out = QString::number(qAbs(n));
            if (only.size() > 1 && only[0].unicode() == zero) // keep leading zeros
                out = out.rightJustified(only.size(), u'0');
            for (QChar &d : out)
                d = QChar(zero + (d.unicode() - u'0'));
            if (n < 0)
                out.prepend(u'-');
        }
        replace(l.offset({ line, int(start) }), l.offset({ line, int(m.capturedEnd()) }), out);
        moveTo({ line, int(start + out.size()) - 1 });
        return;
    }
    if (end < 0)
        fail();
}

// gq: fills paragraphs up to the text width. List items and quotes keep their shape.
void Vim::format(int first, int last)
{
    static const QRegularExpression item(u"^(\\s*)((?:>\\s?)*)((?:[-*+]|[0-9٠-٩۰-۹]+[.)])\\s+)?"_s);
    static const QRegularExpression fixed(u"^\\s*(?:#{1,6}\\s|```|~~~|\\|)"_s);
    const Lines l = lines();
    QStringList out;
    QString words, lead, hang;
    bool open = false, fence = false;
    const auto flush = [&] {
        if (!open)
            return;
        QString line = lead;
        bool any = false;
        for (const QString &w : words.split(QRegularExpression(u"\\s+"_s), Qt::SkipEmptyParts)) {
            const QString longer = any ? line + u' ' + w : line + w;
            if (any && Lines::screenCol(longer, int(longer.size())) > m_options.textWidth) {
                out << line;
                line = hang + w;
            } else {
                line = longer;
            }
            any = true;
        }
        out << line;
        words.clear();
        open = false;
    };
    for (int i = first; i <= last; ++i) {
        const QString s = l.text(i);
        const bool marks = s.trimmed().startsWith(u"```") || s.trimmed().startsWith(u"~~~");
        if (marks)
            fence = !fence;
        const auto m = item.match(s);
        const QString rest = s.mid(m.capturedLength());
        if (fence || marks || fixed.match(s).hasMatch() || rest.trimmed().isEmpty()) {
            flush();
            out << s;
            continue;
        }
        const QString prefix = m.captured(1) + m.captured(2);
        if (open && (m.capturedLength(3) || m.captured(2) != QStringView(hang).mid(m.capturedLength(1), m.capturedLength(2))))
            flush();
        if (!open) {
            lead = prefix + m.captured(3);
            hang = prefix + QString(m.capturedLength(3), u' ');
            open = true;
        }
        words += u' ' + rest;
    }
    flush();
    const QString text = out.join(u'\n'), old = l.between(l.offset({ first, 0 }), l.offset({ last, l.length(last) }));
    if (text != old)
        replace(l.offset({ first, 0 }), l.offset({ last, l.length(last) }), text);
    const int line = first + int(out.size()) - 1;
    moveTo({ line, l.firstText(line) });
}

void Vim::openLink(bool file)
{
    const Pos p = cursor();
    const QString s = lines().text(p.line);
    static const QRegularExpression link(u"\\[[^\\]]*\\]\\(<?([^)>\\s]+)[^)]*\\)|<?(https?://[^\\s>)]+)>?|([^\\s()\\[\\]<>\"']+)"_s);
    for (auto it = link.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        if (p.col < m.capturedStart() || p.col >= m.capturedEnd())
            continue;
        const QString target = m.captured(1) + m.captured(2) + m.captured(3);
        const QUrl url(target);
        if (!file && (url.scheme() == u"http" || url.scheme() == u"https" || url.scheme() == u"mailto")) {
            QDesktopServices::openUrl(url);
            return;
        }
        if (file) {
            QString error;
            outside([&] { emit fileCommand(u"e"_s, target, false, &error); });
            if (!error.isEmpty())
                fail(error);
            return;
        }
    }
    fail(file ? tr("No file name here") : tr("No link here"));
}

// Registers

void Vim::store(QChar name, const Register &r, bool deleted, bool manyLines)
{
    if (name == u'_')
        return;
    const bool plain = name.isNull() || name == u'"';
    if (name == u'+' || name == u'*' || (plain && m_options.clipboard)) {
        m_clip = r;
        QGuiApplication::clipboard()->setText(r.text + (r.type == Type::Line ? u"\n"_s : QString()));
    } else if (name.isLetterOrNumber()) {
        Register to = r;
        if (name.isUpper()) {
            const Register old = m_registers.value(name.toLower());
            const bool line = old.type == Type::Line || r.type == Type::Line;
            if (!old.text.isEmpty())
                to = { old.text + (line ? u"\n"_s : QString()) + r.text, line ? Type::Line : old.type };
        }
        m_registers[name.toLower()] = to;
        m_unnamed = to;
    }
    if (deleted) {
        if (manyLines) {
            for (char16_t i = u'9'; i > u'1'; --i)
                if (m_registers.contains(QChar(i - 1)))
                    m_registers[QChar(i)] = m_registers.value(QChar(i - 1));
            m_registers[u'1'] = r;
        } else if (plain) {
            m_registers[u'-'] = r;
        }
    } else if (plain) {
        m_registers[u'0'] = r;
    }
    if (!name.isLetterOrNumber())
        m_unnamed = r;
}

Vim::Register Vim::get(QChar name) const
{
    if (name == u'+' || name == u'*' || ((name.isNull() || name == u'"') && m_options.clipboard)) {
        QString text = QGuiApplication::clipboard()->text();
        text.replace(u"\r\n"_s, u"\n"_s);
        if (text == m_clip.text + (m_clip.type == Type::Line ? u"\n"_s : QString()))
            return m_clip; // still what was yanked here, so the kind of selection is known
        const bool line = text.endsWith(u'\n');
        if (line)
            text.chop(1);
        return { text, line ? Type::Line : Type::Char };
    }
    if (name.isNull() || name == u'"')
        return m_unnamed;
    if (name == u'/')
        return { m_pattern };
    if (name == u':')
        return { m_lastLine };
    if (name == u'.')
        return { m_lastTyped };
    if (name == u'%')
        return { currentFile ? currentFile() : QString() };
    return m_registers.value(name.toLower());
}

QString Vim::registerText(QChar name) const { return get(name).text; }

void Vim::put(const Command &c, bool after, bool stayAfter)
{
    const Register r = get(c.reg);
    if (r.text.isEmpty() && r.type != Type::Line)
        return fail(tr("Nothing in that register"));
    const Lines l = lines();
    const Pos p = cursor();
    const int n = c.n();
    if (r.type == Type::Line) {
        QString text = (r.text + u'\n').repeated(n).chopped(1);
        if (c.key == u"]p" || c.key == u"[p") { // take over the indent here
            QStringList rows = text.split(u'\n');
            const QString old = rows[0].left(rows[0].size() - QStringView(rows[0]).trimmed().size()), now = indentOf(p.line);
            for (QString &row : rows)
                if (row.startsWith(old))
                    row = now + row.mid(old.size());
            text = rows.join(u'\n');
        }
        const int count = int(text.count(u'\n')) + 1;
        const int at = l.offset({ p.line, after ? l.length(p.line) : 0 });
        replace(at, at, after ? u'\n' + text : text + u'\n');
        const int first = p.line + (after ? 1 : 0);
        setMark(u'[', l.offset({ first, 0 }));
        setMark(u']', l.offset({ first + count - 1, 0 }));
        if (!stayAfter) {
            moveTo({ first, l.firstText(first) });
        } else if (first + count < l.count()) {
            moveTo({ first + count, 0 });
        } else {
            moveTo({ first + count - 1, 0 });
        }
        return;
    }
    const QString line = l.text(p.line);
    const int col = after ? Lines::next(line, p.col) : p.col;
    if (r.type == Type::Char) {
        const QString text = r.text.repeated(n);
        const int at = l.offset({ p.line, col });
        replace(at, at, text);
        setMark(u'[', at);
        setMark(u']', at + int(text.size()) - 1);
        if (stayAfter)
            m_c.setPosition(at + int(text.size()));
        else if (text.contains(u'\n'))
            m_c.setPosition(at);
        else
            moveTo({ p.line, Lines::previous(l.text(p.line), col + int(text.size())) });
        return;
    }
    // A block goes in beside the cursor, one row per line.
    const QStringList rows = r.text.split(u'\n');
    int width = 0;
    for (const QString &row : rows)
        width = qMax(width, Lines::screenCol(row, int(row.size())));
    const int screen = Lines::screenCol(line, col);
    for (int i = 0; i < rows.size(); ++i) {
        const int target = p.line + i;
        if (target >= l.count()) {
            const int end = m_editor->document()->characterCount() - 1;
            replace(end, end, u"\n"_s);
        }
        const QString s = l.text(target);
        const int here = Lines::colAt(s, screen), have = Lines::screenCol(s, here);
        const QString padded = rows[i] + QString(width - Lines::screenCol(rows[i], int(rows[i].size())), u' ');
        QString text = (padded.repeated(n - 1)) + (here < s.size() ? padded : rows[i]);
        if (have < screen)
            text.prepend(QString(screen - have, u' '));
        replace(l.offset({ target, here }), l.offset({ target, here }), text);
    }
    if (stayAfter)
        moveTo({ p.line + int(rows.size()) - 1, Lines::colAt(l.text(p.line + int(rows.size()) - 1), screen + width * n) });
    else
        moveTo({ p.line, col });
}

// Marks and jumps

void Vim::setMark(QChar name, int offset)
{
    QTextCursor c(m_editor->document());
    c.setPosition(qBound(0, offset, m_editor->document()->characterCount() - 1));
    m_marks[name] = c;
}

std::optional<int> Vim::mark(QChar name)
{
    if (name == u'\'' || name == u'`')
        return m_marks.contains(u'\'') ? m_marks[u'\''].position() : 0;
    if (name == u'.')
        return m_changes.isEmpty() ? std::nullopt : std::optional(m_changes.last().position());
    if (name.isUpper()) {
        const auto it = m_fileMarks.constFind(name);
        if (it == m_fileMarks.cend())
            return {};
        const auto [file, at] = *it;
        if (currentFile && currentFile() != file) {
            QString error;
            outside([&] { emit fileCommand(u"e"_s, file, false, &error); });
            if (!error.isEmpty())
                return {};
            m_c = m_editor->textCursor();
            return qMin(at, m_editor->document()->characterCount() - 1);
        }
        return m_marks.contains(name) ? m_marks[name].position() : qMin(at, m_editor->document()->characterCount() - 1);
    }
    if (!m_marks.contains(name))
        return {};
    return m_marks[name].position();
}

void Vim::addJump()
{
    const Lines l = lines();
    const int line = cursor().line;
    m_jumps.removeIf([&](const QTextCursor &j) { return l.at(j.position()).line == line; });
    m_jumps << m_c;
    if (m_jumps.size() > 100)
        m_jumps.removeFirst();
    m_jumpAt = int(m_jumps.size());
    m_marks[u'\''] = m_c;
}

// Searching

bool Vim::setPattern(const QString &text)
{
    QString error;
    const QRegularExpression re = VimText::pattern(text, m_options.ignoreCase, m_options.smartCase, &error);
    if (!error.isEmpty()) {
        fail(error);
        return false;
    }
    m_pattern = text;
    m_re = m_shown = re;
    m_highlight = m_options.highlight;
    return true;
}

const QList<std::pair<int, int>> &Vim::matches(const QRegularExpression &re)
{
    const int revision = m_editor->document()->revision();
    // Inside a command the revision does not change with each edit.
    if (m_depth == 0 && m_matchRevision == revision && m_matchPattern == re.pattern() && m_matchOptions == re.patternOptions())
        return m_matches;
    m_matches.clear();
    const QString text = lines().all();
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        // A match on the line break itself only counts on an empty line, as in Vim.
        if (m.capturedLength() == 0 && m.capturedStart() == text.size() && !text.isEmpty() && !text.endsWith(u'\n'))
            continue;
        m_matches << std::pair(int(m.capturedStart()), int(m.capturedLength()));
    }
    m_matchRevision = m_depth ? -1 : revision;
    m_matchPattern = re.pattern();
    m_matchOptions = re.patternOptions();
    return m_matches;
}

std::optional<std::pair<int, int>> Vim::search(int from, bool forward, int count, bool atCursor)
{
    const auto &all = matches(m_re);
    if (all.isEmpty()) {
        emit message(tr("Pattern not found: %1").arg(m_pattern), true);
        return {};
    }
    const int size = int(all.size());
    int i;
    bool wrapped = false;
    if (forward) {
        i = 0;
        while (i < size && (atCursor ? all[i].first < from : all[i].first <= from))
            ++i;
        i += count - 1;
        wrapped = i >= size;
    } else {
        i = size - 1;
        while (i >= 0 && all[i].first >= from)
            --i;
        i -= count - 1;
        wrapped = i < 0;
    }
    if (wrapped) {
        if (!m_options.wrapScan) {
            emit message(tr("No more matches"), true);
            return {};
        }
        i = ((i % size) + size) % size;
        emit message(forward ? tr("Search continued from the top") : tr("Search continued from the bottom"), false);
    }
    return all[i];
}

// The argument is "pattern", or "pattern/offset" as in /word/e+1.
std::optional<Vim::Motion> Vim::searchMotion(const QString &argument, bool forward, int count)
{
    const QChar delimiter = argument.startsWith(u'?') || (!argument.startsWith(u'/') && !forward) ? u'?' : u'/';
    qsizetype cut = 0;
    for (; cut < argument.size() && argument[cut] != delimiter; ++cut)
        if (argument[cut] == u'\\')
            ++cut;
    QString text = argument.left(cut);
    const QString offset = cut < argument.size() ? argument.mid(cut + 1) : QString();
    if (!text.isEmpty()) {
        text.replace(u"\\"_s + delimiter, QString(delimiter));
        m_history[u'/'].removeAll(text);
        m_history[u'/'] << text;
        if (!setPattern(text))
            return {};
        m_lastOffset = offset;
    } else if (m_pattern.isEmpty()) {
        return {};
    } else {
        if (cut < argument.size())
            m_lastOffset = offset;
        if (!setPattern(m_pattern))
            return {};
    }
    m_forward = forward;

    static const QRegularExpression parts(u"^([esb]?)([+-]?\\d*)$"_s);
    const auto m = parts.match(m_lastOffset);
    const QString kind = m.captured(1), number = m.captured(2);
    int by = number == u"+" ? 1 : number == u"-" ? -1 : number.toInt();
    int from = m_c.position();
    if (kind == u"e" && forward) // the match this offset came from is behind the cursor
        from -= by;
    const auto found = search(from, forward, count);
    if (!found)
        return {};
    const Lines l = lines();
    Motion out;
    out.jump = true;
    if (kind.isEmpty() && !number.isEmpty()) {
        const int line = qBound(0, l.at(found->first).line + by, l.count() - 1);
        out.linewise = true;
        out.to = { line, l.firstText(line) };
        return out;
    }
    int at = found->first;
    if (kind == u"e") {
        at += qMax(1, found->second) - 1;
        out.inclusive = true;
    }
    out.to = l.at(qBound(0, at + by, m_editor->document()->characterCount() - 1));
    return out;
}

// Visual mode

void Vim::setVisual(Visual v)
{
    if (m_visual == Visual::None)
        m_anchor = m_c;
    m_visual = v;
}

void Vim::endVisual()
{
    if (m_visual == Visual::None)
        return;
    m_lastVisual = m_visual;
    m_lastAnchor = m_anchor;
    m_lastCursor = m_c;
    m_lastToEnd = m_want >= kEnd;
    const Lines l = lines();
    Pos a = l.at(m_anchor.position()), b = cursor();
    if (b < a)
        std::swap(a, b);
    setMark(u'<', l.offset(m_visual == Visual::Line ? Pos { a.line, 0 } : a));
    setMark(u'>', l.offset(m_visual == Visual::Line ? Pos { b.line, l.length(b.line) } : b));
    m_visual = Visual::None;
    const Pos p = cursor();
    if (p.col >= l.length(p.line))
        moveTo({ p.line, l.lastCol(p.line) });
}

Vim::Range Vim::visualRange() const
{
    const Lines l = lines();
    Range r;
    r.start = l.at(m_anchor.position());
    r.end = cursor();
    if (m_visual == Visual::Block) {
        const QString a = l.text(r.start.line), b = l.text(r.end.line);
        const int a1 = Lines::screenCol(a, r.start.col), b1 = Lines::screenCol(b, r.end.col);
        const int a2 = Lines::screenCol(a, Lines::next(a, r.start.col)) - 1, b2 = Lines::screenCol(b, Lines::next(b, r.end.col)) - 1;
        r.type = Type::Block;
        r.left = qMin(a1, b1);
        r.right = qMax(qMax(a1, b1), qMax(a2, b2));
        r.toEnd = m_want >= kEnd;
        if (!r.toEnd && m_repeating && m_want > r.right)
            r.right = m_want;
        if (r.end.line < r.start.line)
            std::swap(r.start.line, r.end.line);
        r.start.col = Lines::colAt(l.text(r.start.line), r.left);
        r.end.col = Lines::colAt(l.text(r.end.line), r.right + 1);
        return r;
    }
    if (r.end < r.start)
        std::swap(r.start, r.end);
    if (m_visual == Visual::Line) {
        r.type = Type::Line;
        return r;
    }
    if (r.end.col >= l.length(r.end.line)) // on the line break, which is included
        r.end = r.end.line + 1 < l.count() ? Pos { r.end.line + 1, 0 } : Pos { r.end.line, l.length(r.end.line) };
    else
        r.end.col = Lines::next(l.text(r.end.line), r.end.col);
    return r;
}

QList<std::pair<int, int>> Vim::selection() const
{
    if (m_visual == Visual::None)
        return {};
    const Lines l = lines();
    const Range r = visualRange();
    if (r.type == Type::Char)
        return { { l.offset(r.start), l.offset(r.end) } };
    if (r.type == Type::Line)
        return { { l.offset({ r.start.line, 0 }), l.offset({ r.end.line, l.length(r.end.line) }) } };
    QList<std::pair<int, int>> out;
    const auto [top, bottom] = m_editor->visibleLines();
    for (int line = qMax(top, r.start.line); line <= qMin(bottom, r.end.line); ++line) {
        const QString s = l.text(line);
        out << std::pair(l.offset({ line, Lines::colAt(s, r.left) }), l.offset({ line, r.toEnd ? int(s.size()) : Lines::colAt(s, r.right + 1) }));
    }
    return out;
}

void Vim::mouseSelected()
{
    const QTextCursor c = m_editor->textCursor();
    m_keys.clear();
    m_need = Need::Key;
    m_want = -1;
    m_c = c;
    m_c.setPosition(c.position());
    if (m_insert) {
        breakInsert();
        return;
    }
    m_visual = Visual::None;
    if (c.hasSelection()) {
        m_visual = Visual::Char;
        m_anchor = m_c;
        if (c.position() > c.anchor()) {
            m_anchor.setPosition(c.anchor());
            m_c.setPosition(c.position() - 1);
        } else {
            m_anchor.setPosition(c.anchor() - 1);
        }
    } else {
        const Pos p = cursor();
        if (p.col >= lines().length(p.line))
            moveTo({ p.line, lines().lastCol(p.line) });
    }
    finish();
}

void Vim::visualCommand(Command c)
{
    const Lines l = lines();
    const QString &k = c.key;
    const Pos p = cursor();
    const Range r = visualRange();
    const bool block = m_visual == Visual::Block;

    if ((k == u"i" || k == u"a") && !c.arg.isEmpty()) {
        const Pos anchor = l.at(m_anchor.position());
        const auto span = l.object(c.arg[0], k == u"a", c.n(), qMin(anchor, p), qMax(anchor, p));
        if (!span || span->empty)
            return fail();
        m_anchor.setPosition(l.offset(span->start));
        moveTo(span->end);
        if (span->linewise)
            m_visual = Visual::Line;
        else if (m_visual == Visual::Line)
            m_visual = Visual::Char;
        m_want = -1;
        return;
    }
    if (k == u"*" || k == u"#") { // search for the selected text
        const bool forward = k == u"*";
        const QString text = read(r).replace(u'\\', u"\\\\"_s).replace(u'\n', u"\\n"_s);
        endVisual();
        moveTo(r.start);
        m_want = -1;
        m_history[u'/'] << u"\\V"_s + text;
        const auto found = setPattern(m_history[u'/'].last()) ? search(m_c.position(), forward, c.n()) : std::nullopt;
        m_forward = forward;
        m_lastOffset.clear();
        if (!found)
            return fail();
        addJump();
        m_c.setPosition(found->first);
        return;
    }
    if (isMotion(k)) {
        const auto m = motion(c, false);
        if (!m)
            return fail();
        if (k == u"gn" || k == u"gN") {
            const int hit = m_anchor.position();
            if (l.offset(r.start) != l.offset(p) || hit > m_c.position())
                m_anchor.setPosition(qMin(hit, l.offset(r.start)));
        }
        moveTo(m->to);
        m_want = m->want;
        return;
    }
    if (k == u"v" || k == u"V" || k == QString(ctrl('v'))) {
        const Visual v = k == u"v" ? Visual::Char : k == u"V" ? Visual::Line : Visual::Block;
        v == m_visual ? endVisual() : setVisual(v);
        return;
    }
    if (k == u"o" || (k == u"O" && !block)) {
        const int at = m_anchor.position();
        m_anchor.setPosition(m_c.position());
        m_c.setPosition(at);
        m_want = -1;
        return;
    }
    if (k == u"O") { // the other corner on the same line
        const Pos a = l.at(m_anchor.position());
        m_anchor.setPosition(l.offset({ a.line, qMin(p.col, l.lastCol(a.line)) }));
        moveTo({ p.line, qMin(a.col, l.lastCol(p.line)) });
        m_want = -1;
        return;
    }
    if (k == u"gv") {
        if (m_lastVisual == Visual::None)
            return fail();
        std::swap(m_anchor, m_lastAnchor);
        std::swap(m_c, m_lastCursor);
        std::swap(m_visual, m_lastVisual);
        return;
    }
    if (k == u":") {
        endVisual();
        runLine(c.arg);
        return;
    }
    if (k == u"m" || k == u"q" || k.startsWith(u'z') || QString(k[0]).contains(QRegularExpression(u"[\\x02\\x04\\x05\\x06\\x15\\x19]"_s))
        || k[0] == PageUp || k[0] == PageDown || k == u"gx" || k == u"ga")
        return simple(c);

    if (!m_repeating && k != u"y" && k != u"Y") {
        m_last = Change();
        m_last.command = c;
        m_last.valid = true;
        m_last.visual = m_visual;
        m_last.lines = r.end.line - r.start.line;
        m_last.toEnd = m_want >= kEnd;
        const Pos a = qMin(l.at(m_anchor.position()), p), b = qMax(l.at(m_anchor.position()), p);
        m_last.lines = b.line - a.line;
        const QString row = l.text(b.line);
        m_last.columns = block ? r.right - r.left : Lines::screenCol(row, b.col) - (a.line == b.line ? Lines::screenCol(row, a.col) : 0);
    }
    // Commands on a selection run after it is gone, but some still need to know of it.
    const auto run = [&](const QString &op, Range range) {
        const Visual was = m_visual;
        endVisual();
        m_visual = was;
        range.toEnd = r.toEnd;
        apply(op, range, c);
        m_visual = Visual::None;
        m_want = -1;
    };
    const auto wholeLinesOf = [](Range range) {
        range.type = Type::Line;
        range.start.col = 0;
        return range;
    };
    // The end of a character range may be the start of the next line.
    const auto lastLine = [&] { return qMax(l.at(m_anchor.position()).line, p.line); };
    Range full = wholeLinesOf(r);
    full.end.line = lastLine();

    if (k == u"d" || k == u"x" || k == QString(Delete)) {
        run(u"d"_s, r);
    } else if (k == u"y") {
        run(u"y"_s, r);
    } else if (k == u"c" || k == u"s") {
        run(u"c"_s, r);
    } else if (k == u"X" || k == u"D") {
        Range cut = r;
        cut.toEnd = true;
        if (block && k == u"D") {
            endVisual();
            store(c.reg, { read(cut), Type::Block }, true, cut.end.line > cut.start.line);
            remove(cut);
            m_want = -1;
        } else {
            run(u"d"_s, full);
        }
    } else if (k == u"Y") {
        run(u"y"_s, block ? r : full);
    } else if (k == u"C" || k == u"S" || k == u"R") {
        if (block && k == u"C") {
            Range cut = r;
            cut.toEnd = true;
            endVisual();
            m_visual = Visual::Block;
            apply(u"c"_s, cut, c);
            m_visual = Visual::None;
        } else {
            run(u"c"_s, full);
        }
    } else if (k == u"~" || k == u"u" || k == u"U" || k == u"g~" || k == u"gu" || k == u"gU" || k == u"g?") {
        run(k == u"~" ? u"g~"_s : k == u"u" ? u"gu"_s : k == u"U" ? u"gU"_s : k, r);
    } else if (k == u"<" || k == u">") {
        if (block) { // a block moves its text, not the indent
            endVisual();
            for (int line = r.start.line; line <= r.end.line; ++line) {
                const QString s = l.text(line);
                const int at = Lines::colAt(s, r.left);
                if (at >= s.size())
                    continue;
                int blanks = at;
                while (blanks < s.size() && s[blanks] == u' ')
                    ++blanks;
                const int by = c.n() * m_options.shiftWidth;
                if (k == u">")
                    replace(l.offset({ line, at }), l.offset({ line, at }), QString(by, u' '));
                else
                    replace(l.offset({ line, at }), l.offset({ line, qMin(blanks, at + by) }), {});
            }
            moveTo({ r.start.line, qMin(Lines::colAt(l.text(r.start.line), r.left), l.lastCol(r.start.line)) });
            m_want = -1;
        } else {
            run(k, full);
        }
    } else if (k == u"gq" || k == u"gw" || k == u"=" || k == u"!") {
        run(k, full);
    } else if (k == u"J" || k == u"gJ") {
        endVisual();
        const int last = full.end.line > full.start.line ? full.end.line : full.start.line + 1;
        if (last >= l.count()) {
            moveTo(r.type == Type::Line ? full.start : r.start);
            return fail();
        }
        join(full.start.line, last, k == u"J");
    } else if (k == u"r") {
        endVisual();
        if (c.arg[0] == Esc)
            return;
        for (int line = r.start.line; line <= (block ? r.end.line : full.end.line); ++line) {
            const QString s = l.text(line);
            int a = 0, b = int(s.size());
            if (block) {
                a = Lines::colAt(s, r.left);
                b = r.toEnd ? b : Lines::colAt(s, r.right + 1);
            } else if (r.type == Type::Char) {
                if (line == r.start.line) a = r.start.col;
                if (line == r.end.line) b = r.end.col;
            }
            int n = 0;
            for (int i = a; i < b; i = Lines::next(s, i))
                ++n;
            replace(l.offset({ line, a }), l.offset({ line, b }), c.arg.repeated(n));
        }
        moveTo(r.type == Type::Line ? Pos { r.start.line, 0 } : r.start);
    } else if (k == u"p" || k == u"P") {
        const Register r2 = get(c.reg);
        const Register old { read(r), r.type };
        endVisual();
        if (r.type == Type::Line) {
            // Replace the lines in place; an empty line is left for text that is not whole lines.
            replace(l.offset({ r.start.line, 0 }), l.offset({ r.end.line, l.length(r.end.line) }), {});
            if (r2.type == Type::Line) {
                const QString text = (r2.text + u'\n').repeated(c.n()).chopped(1);
                replace(l.offset({ r.start.line, 0 }), l.offset({ r.start.line, 0 }), text);
                moveTo({ r.start.line, l.firstText(r.start.line) });
            } else {
                moveTo({ r.start.line, 0 });
                Command d = c;
                const Register keep = m_unnamed;
                m_unnamed = r2;
                d.reg = QChar();
                const bool clip = std::exchange(m_options.clipboard, false);
                put(d, false, false);
                m_options.clipboard = clip;
                m_unnamed = keep;
                moveTo({ r.start.line, l.firstText(r.start.line) });
            }
        } else {
            remove(r);
            const Register keep = m_unnamed;
            const bool clip = std::exchange(m_options.clipboard, false);
            m_unnamed = r2;
            Command d = c;
            d.reg = QChar();
            if (r2.type == Type::Line) { // whole lines between the two halves
                const int at = m_c.position();
                replace(at, at, u"\n"_s);
                m_c.setPosition(at);
                put(d, true, false);
            } else if (!r2.text.isEmpty()) {
                if (block && r2.type == Type::Char && !r2.text.contains(u'\n')) {
                    for (int line = r.start.line; line <= r.end.line; ++line) {
                        const int at = l.offset({ line, qMin(Lines::colAt(l.text(line), r.left), l.length(line)) });
                        replace(at, at, r2.text.repeated(c.n()));
                    }
                    moveTo({ r.start.line, qMin(r.start.col + int(r2.text.size()) * c.n() - 1, l.lastCol(r.start.line)) });
                } else {
                    put(d, false, false);
                }
            }
            m_options.clipboard = clip;
            m_unnamed = keep;
        }
        if (k == u"p")
            store(QChar(), old, true, old.type == Type::Line || old.text.contains(u'\n'));
        m_want = -1;
    } else if (k == u"I" || k == u"A") {
        endVisual();
        if (block) {
            m_blockLines.clear();
            for (int line = r.start.line + 1; line <= r.end.line; ++line)
                m_blockLines << line;
            const QString s = l.text(r.start.line);
            m_blockAppend = k == u"A";
            m_blockCol = k == u"I" ? r.left : r.toEnd ? kEnd : r.right + 1;
            int at = m_blockCol == kEnd ? int(s.size()) : Lines::colAt(s, m_blockCol);
            if (m_blockAppend && m_blockCol != kEnd) { // reach the column on a short line
                const int have = Lines::screenCol(s, int(s.size()));
                if (have < m_blockCol) {
                    replace(l.offset({ r.start.line, int(s.size()) }), l.offset({ r.start.line, int(s.size()) }), QString(m_blockCol - have, u' '));
                    at = l.length(r.start.line);
                }
            }
            m_blockStart = l.offset({ r.start.line, qMin(Lines::colAt(s, r.left), at) });
            moveTo({ r.start.line, at });
        } else if (k == u"I") {
            moveTo({ r.start.line, 0 });
        } else {
            const Pos e = qMax(l.at(m_lastAnchor.position()), p);
            moveTo(r.type == Type::Line ? Pos { full.end.line, l.length(full.end.line) } : Pos { e.line, Lines::next(l.text(e.line), e.col) });
        }
        m_want = -1;
        startInsert();
    } else if (k == QString(ctrl('a')) || k == QString(ctrl('x')) || k == u"g" + QString(ctrl('a')) || k == u"g" + QString(ctrl('x'))) {
        endVisual();
        const bool up = k.endsWith(ctrl('a')), growing = k.size() == 2;
        int step = c.n();
        for (int line = r.start.line; line <= (block ? r.end.line : full.end.line); ++line) {
            const QString s = l.text(line);
            const int from = block ? Lines::colAt(s, r.left) : r.type == Type::Char && line == r.start.line ? r.start.col : 0;
            const int to = block ? (r.toEnd ? int(s.size()) : Lines::colAt(s, r.right + 1)) : r.type == Type::Char && line == r.end.line ? r.end.col : int(s.size());
            addNumber(line, from, up ? step : -step, to);
            if (growing && l.text(line) != s)
                step += c.n();
        }
        moveTo(r.type == Type::Line ? Pos { r.start.line, 0 } : r.start);
    } else if (k == QString(ctrl('g')) || k == QString(ctrl('l'))) {
        return;
    } else {
        fail();
    }
}

// Insert mode

void Vim::startInsert(int count)
{
    m_insert = true;
    m_replace = false;
    m_insertCount = count;
    m_typed.clear();
    m_indented = -1;
    m_visual = Visual::None;
    m_want = -1;
    m_insertStart = m_c;
    m_insertStart.setKeepPositionOnInsert(true);
}

void Vim::breakInsert()
{
    m_typed.clear();
    m_insertCount = 1;
    m_blockLines.clear();
    m_joining = false;
    m_indented = -1;
    m_replaced.clear();
    QTimer::singleShot(0, this, [this] { // once the cursor has arrived
        m_insertStart = m_editor->textCursor();
        m_insertStart.setKeepPositionOnInsert(true);
    });
}

void Vim::insertKey(QChar key)
{
    if (key == Esc || key == ctrl('c'))
        return leaveInsert();
    if (key == ctrl('o')) {
        m_once = true;
        m_insert = false;
        m_joining = false;
        return;
    }
    if (m_typed.endsWith(ctrl('r'))) { // Ctrl+R and a register
        m_typed.chop(1);
        const QString text = get(toLatin(key)).text + (get(toLatin(key)).type == Type::Line ? u"\n"_s : QString());
        begin(true);
        replace(m_c.position(), m_c.position(), text);
        end();
        m_typed += text;
        return;
    }
    if (key == ctrl('r')) {
        m_typed += key;
        return;
    }
    if (key == ctrl('a')) {
        for (QChar k : QString(m_lastTyped))
            insertKey(k);
        return;
    }
    const Lines l = lines();
    const Pos p = cursor();
    const QString text = l.text(p.line);
    begin(true);
    const int indented = std::exchange(m_indented, -1);
    if (key == ctrl('w') || key == ctrl('u')) {
        const Pos start = l.at(m_insertStart.position());
        int to = 0;
        if (p.col == 0) {
            if (p.line > 0)
                replace(m_c.position() - 1, m_c.position(), {});
        } else {
            if (key == ctrl('w')) {
                to = p.col;
                while (to > 0 && VimText::charClass(text[to - 1], false) == 0)
                    --to;
                if (to > 0) {
                    const int cls = VimText::charClass(text[to - 1], false);
                    while (to > 0 && VimText::charClass(text[to - 1], false) == cls)
                        --to;
                }
            }
            if (start.line == p.line && start.col < p.col && to < start.col)
                to = start.col; // first only what was typed now
            replace(l.offset({ p.line, to }), m_c.position(), {});
        }
        m_typed += key;
    } else if (key == ctrl('t') || key == ctrl('d')) {
        const int from = int(indentOf(p.line).size());
        const QTextCursor keep = m_c;
        const int now = Lines::screenCol(text.left(from), from), w = m_options.shiftWidth;
        const int to = key == ctrl('t') ? (now / w + 1) * w : qMax(0, (now - 1) / w * w);
        replace(l.offset({ p.line, 0 }), l.offset({ p.line, from }), QString(to, u' '));
        moveTo({ p.line, qMax(0, p.col + to - from) });
        m_typed += key;
    } else if (key == ctrl('e') || key == ctrl('y')) {
        const int other = p.line + (key == ctrl('e') ? 1 : -1);
        if (other >= 0 && other < l.count()) {
            const QString s = l.text(other);
            const int at = Lines::colAt(s, Lines::screenCol(text, p.col));
            if (at < s.size()) {
                const QString c = s.mid(at, Lines::next(s, at) - at);
                replace(m_c.position(), m_c.position(), c);
                m_typed += c;
            }
        }
    } else if (m_replace && key == Back) {
        if (!m_replaced.isEmpty()) {
            replace(m_c.position() - 1, m_c.position(), m_replaced.takeLast());
            moveTo({ p.line, p.col - 1 });
        } else if (p.col > 0) {
            moveTo({ p.line, p.col - 1 });
        }
        if (!m_typed.isEmpty())
            m_typed.chop(1);
    } else if (m_replace && key != Return && key != Delete) {
        const int next = Lines::next(text, p.col);
        m_replaced << text.mid(p.col, next - p.col);
        replace(m_c.position(), l.offset({ p.line, next }), key);
        m_typed += key;
    } else {
        // Ctrl+H and Ctrl+J are Backspace and Return.
        const QChar k = key == ctrl('j') ? Return : key;
        if (k == Return && !m_editor->smartTyping()) {
            const QString indent = indentOf(p.line).left(p.col);
            int skip = p.col;
            while (!indent.isEmpty() && skip < text.size() && text[skip] == u' ')
                ++skip;
            if (indented == p.line && text.trimmed().isEmpty())
                replace(l.offset({ p.line, 0 }), l.offset({ p.line, int(text.size()) }), u'\n' + indent);
            else
                replace(m_c.position(), l.offset({ p.line, skip }), u'\n' + indent);
            m_indented = indent.isEmpty() ? -1 : p.line + 1;
        } else {
            rememberCursor();
            m_editor->setTextCursor(m_c);
            m_editor->typeKey(k);
            m_c = m_editor->textCursor();
            if (k == Return && cursor().col > 0 && lines().text(cursor().line).trimmed().isEmpty())
                m_indented = cursor().line;
        }
        m_typed += k;
    }
    end();
}

void Vim::leaveInsert()
{
    if (m_typed.endsWith(ctrl('r')))
        m_typed.chop(1);
    const QString typed = m_typed;
    if (!m_repeating) {
        m_last.typed = typed;
        m_lastTyped = typed;
    }
    // 3ix: the text again
    if (m_insertCount > 1 && !typed.isEmpty()) {
        const int again = std::exchange(m_insertCount, 1) - 1;
        const QString key = m_last.command.key;
        const bool opened = m_last.command.op.isEmpty() && (key == u"o" || key == u"O");
        ++m_feeding;
        for (int i = 0; i < again; ++i) {
            if (opened) {
                begin(true);
                const Pos p = cursor();
                const int at = lines().offset({ p.line, lines().length(p.line) });
                replace(at, at, u'\n' + indentOf(p.line));
                m_c.setPosition(at + 1 + int(indentOf(p.line + 1).size()));
                end();
            }
            for (QChar k : typed)
                insertKey(k);
        }
        --m_feeding;
    }
    begin(true);
    if (!m_blockLines.isEmpty()) {
        const QList<int> targets = std::exchange(m_blockLines, {});
        const int from = m_insertStart.position(), to = m_c.position();
        const QString text = to > from ? lines().between(from, to) : QString();
        if (!text.isEmpty() && !text.contains(u'\n')) {
            for (int line : targets) {
                const Lines l = lines();
                const QString s = l.text(line);
                const int have = Lines::screenCol(s, int(s.size()));
                int at = m_blockCol == kEnd ? int(s.size()) : Lines::colAt(s, m_blockCol);
                QString insert = text;
                if (m_blockCol != kEnd && have <= m_blockCol && at >= s.size()) {
                    if (m_blockAppend)
                        insert.prepend(QString(m_blockCol - have, u' '));
                    else if (have < m_blockCol)
                        continue; // the line does not reach the block
                }
                replace(l.offset({ line, at }), l.offset({ line, at }), insert);
            }
        }
        m_c.setPosition(qMin(to, from + 1));
    }
    if (m_blockAppend && m_blockStart >= 0)
        m_c.setPosition(qMin(m_c.position(), m_blockStart + 1));
    m_blockStart = -1;
    m_blockAppend = false;
    // An indent nobody used is not left behind.
    const Pos p = cursor();
    if (m_indented == p.line && lines().text(p.line).trimmed().isEmpty() && lines().length(p.line)) {
        const int from = lines().offset({ p.line, 0 });
        replace(from, from + lines().length(p.line), {});
    }
    end();
    m_indented = -1;
    setMark(u'^', m_c.position());
    m_insert = m_replace = false;
    m_replaced.clear();
    m_joining = false;
    const Pos q = cursor();
    if (q.col > 0)
        moveTo({ q.line, Lines::previous(lines().text(q.line), q.col) });
}
