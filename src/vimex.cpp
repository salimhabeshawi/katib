// The ":" commands.
#include "editor.h"
#include "vim.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>

static void startShell(QProcess &p, const QString &command)
{
#ifdef Q_OS_WIN
    p.setProgram(QStringLiteral("cmd.exe"));
    p.setNativeArguments(QStringLiteral("/d /s /c \"chcp 65001 > nul & ") + command + u'"'); // for UTF-8
    p.start();
#else
    p.start(QStringLiteral("sh"), { QStringLiteral("-c"), command });
#endif
}

using namespace Qt::StringLiterals;
using VimText::Lines;

// The commands of Windows take and give other line endings. Without them, some even take
// short text for UTF-16.
static QByteArray toShell(QString text)
{
#ifdef Q_OS_WIN
    text.replace(u'\n', QStringLiteral("\r\n"));
#endif
    return text.toUtf8();
}
static QString fromShell(const QByteArray &bytes)
{
    QString text = QString::fromUtf8(bytes);
#ifdef Q_OS_WIN
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
#endif
    return text;
}

static const QChar Esc(27), Return(u'\r');

// Splits "a/b/c" at a delimiter that has no backslash before it.
static QStringList splitAt(const QString &s, QChar delimiter, int most)
{
    QStringList out { QString() };
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == u'\\' && i + 1 < s.size()) {
            if (s[i + 1] != delimiter)
                out.last() += s[i];
            out.last() += s[++i];
        } else if (s[i] == delimiter && out.size() < most) {
            out << QString();
        } else {
            out.last() += s[i];
        }
    }
    return out;
}

std::optional<int> Vim::parseAddress(QString &s, int current)
{
    const Lines l = lines();
    std::optional<int> line;
    bool nearest = false;
    const auto take = [&](qsizetype n) { s.remove(0, n); };
    if (s.isEmpty())
        return {};
    const QChar c = s[0];
    if (c.isDigit()) {
        qsizetype i = 0;
        int n = 0;
        while (i < s.size() && s[i].isDigit())
            n = qMin(9999999, n * 10 + s[i++].digitValue());
        take(i);
        line = n - 1;
    } else if (c == u'.') {
        take(1);
        line = current;
    } else if (c == u'$') {
        take(1);
        line = l.count() - 1;
    } else if (c == u'\'' && s.size() > 1) {
        const auto at = mark(s[1]);
        if (!at) {
            fail(tr("Mark not set: %1").arg(s[1]));
            return {};
        }
        take(2);
        line = l.at(*at).line;
    } else if (c == u'/' || c == u'?') {
        const QStringList parts = splitAt(s.mid(1), c, 2);
        qsizetype i = 1;
        while (i < s.size() && s[i] != c)
            i += s[i] == u'\\' ? 2 : 1;
        take(qMin(i + 1, s.size()));
        const Pos keep = cursor();
        moveTo({ current, c == u'/' ? l.length(current) : 0 });
        const auto found = (parts[0].isEmpty() ? !m_pattern.isEmpty() : setPattern(parts[0])) ? search(m_c.position(), c == u'/', 1) : std::nullopt;
        moveTo(keep);
        if (!found) {
            m_failed = true;
            return {};
        }
        line = l.at(found->first).line;
        nearest = true;
    } else if (c != u'+' && c != u'-') {
        return {};
    }
    int at = line.value_or(current);
    while (!s.isEmpty() && (s[0] == u'+' || s[0] == u'-')) {
        const int sign = s[0] == u'+' ? 1 : -1;
        take(1);
        qsizetype i = 0;
        int n = 0;
        while (i < s.size() && s[i].isDigit())
            n = n * 10 + s[i++].digitValue();
        at += sign * (i ? n : 1);
        take(i);
    }
    return nearest ? qBound(-1, at, l.count() - 1) : at;
}

bool Vim::parseRange(QString &s, int *first, int *last, int *given)
{
    const Lines l = lines();
    const int here = cursor().line;
    *first = *last = here;
    *given = 0;
    if (s.startsWith(u'%')) {
        s.remove(0, 1);
        *first = 0;
        *last = l.count() - 1;
        *given = 2;
        return true;
    }
    int current = here;
    for (;;) {
        s = s.trimmed();
        const auto a = parseAddress(s, current);
        if (m_failed)
            return false;
        const bool comma = s.startsWith(u','), semicolon = s.startsWith(u';');
        if (a || comma || semicolon) {
            *first = *last;
            *last = a.value_or(current);
            ++*given;
        }
        if (!comma && !semicolon)
            break;
        if (semicolon)
            current = *last;
        s.remove(0, 1);
        if (s.trimmed().isEmpty() || (!s.trimmed()[0].isDigit() && !QStringView(u".$'/?+-").contains(s.trimmed()[0]))) { // "5," means "5,."
            *first = *last;
            *last = current;
            ++*given;
            break;
        }
    }
    if (*given == 1)
        *first = *last;
    *given = qMin(2, *given);
    if (*first > *last)
        std::swap(*first, *last);
    if (*last >= l.count() || *first < -1) {
        fail(tr("No such line"));
        return false;
    }
    return true;
}

// The full name for each command and the shortest form Vim accepts.
static QString commandName(const QString &typed)
{
    static const std::pair<const char *, int> names[] = {
        { "substitute", 1 }, { "global", 1 }, { "vglobal", 1 }, { "delete", 1 }, { "yank", 1 }, { "put", 2 }, { "copy", 2 }, { "t", 1 },
        { "move", 1 }, { "join", 1 }, { "normal", 4 }, { "write", 1 }, { "wall", 2 }, { "wq", 2 }, { "wqall", 3 }, { "xit", 1 }, { "xall", 2 }, { "exit", 3 },
        { "quit", 1 }, { "qall", 2 }, { "edit", 1 }, { "enew", 3 }, { "new", 3 }, { "read", 1 }, { "saveas", 3 }, { "file", 1 }, { "mark", 2 }, { "k", 1 },
        { "undo", 1 }, { "redo", 3 }, { "registers", 3 }, { "display", 2 }, { "marks", 5 }, { "jumps", 2 }, { "history", 3 },
        { "nohlsearch", 3 }, { "set", 2 }, { "setlocal", 4 }, { "sort", 3 }, { "delmarks", 4 }, { "startinsert", 4 }, { "stopinsert", 5 },
        { "map", 3 }, { "noremap", 2 }, { "nmap", 2 }, { "nnoremap", 2 }, { "vmap", 2 }, { "vnoremap", 2 }, { "xmap", 2 }, { "xnoremap", 2 },
        { "imap", 2 }, { "inoremap", 3 }, { "omap", 2 }, { "onoremap", 3 },
        { "unmap", 3 }, { "nunmap", 3 }, { "vunmap", 2 }, { "xunmap", 2 }, { "iunmap", 2 }, { "ounmap", 2 },
        { "source", 2 }, { "print", 1 }, { "retab", 3 }, { "left", 2 }, { "help", 1 },
    };
    for (const auto &[name, shortest] : names) {
        const QString full = QString::fromLatin1(name);
        if (typed.size() >= shortest && full.startsWith(typed))
            return full;
    }
    return {};
}

bool Vim::runLine(QString s)
{
    m_failed = false;
    s = s.trimmed();
    while (s.startsWith(u':'))
        s = s.mid(1).trimmed();
    if (s.isEmpty() || s.startsWith(u'"'))
        return true;
    if (m_feeding == 0 || m_lastLine.isEmpty()) {
        m_lastLine = s;
        m_history[u':'].removeAll(s);
        m_history[u':'] << s;
    }
    int first, last, given;
    if (!parseRange(s, &first, &last, &given))
        return false;
    s = s.trimmed();
    if (s.isEmpty()) { // ":12"
        addJump();
        const int line = qBound(0, last, lines().count() - 1);
        moveTo(sameColumn(line));
        m_want = -1;
        return true;
    }
    qsizetype i = 0;
    if (s[0].isLetter()) {
        while (i < s.size() && s[i].unicode() < 128 && s[i].isLetter())
            ++i;
        // ":s", ":g" and ":k" may be followed directly by their argument.
        if (i > 1 && commandName(s.left(i)).isEmpty() && (s[0] == u's' || s[0] == u'k'))
            i = 1;
        if (s.startsWith(u"norm") && !s.startsWith(u"normal"))
            i = 4;
        if (s[0] == u's' && i > 1 && i <= 5 && QStringView(s).sliced(1, i - 1).toString().contains(QRegularExpression(u"^[&cegiInp#lr]+$"_s)) && commandName(s.left(i)).isEmpty())
            i = 1;
    } else {
        i = 1; // & ! < > = @ ~
        while (i < s.size() && (s[0] == u'<' || s[0] == u'>') && s[i] == s[0])
            ++i;
        if (s.startsWith(u"&&"))
            i = 2;
    }
    const QString typed = s.left(i);
    const QString name = typed[0].isLetter() ? commandName(typed) : typed;
    if (name.isEmpty()) {
        fail(tr("Not a command here: %1").arg(typed));
        return false;
    }
    bool force = false;
    if (name[0].isLetter() && i < s.size() && s[i] == u'!') {
        force = true;
        ++i;
    }
    QString argument = s.mid(i);
    if (name != u"substitute" && name != u"global" && name != u"vglobal" && name != u"normal")
        argument = argument.trimmed();
    else if (name == u"normal" && argument.startsWith(u' '))
        argument.remove(0, 1);
    // "|" starts another command, except for those that take it as text.
    static const QStringList whole { u"global"_s, u"vglobal"_s, u"normal"_s, u"!"_s, u"help"_s };
    QString next;
    if (!whole.contains(name)) {
        for (qsizetype k = 0; k < argument.size(); ++k) {
            if (argument[k] == u'\\')
                ++k;
            else if (argument[k] == u'|') {
                next = argument.mid(k + 1);
                argument.truncate(k);
                break;
            }
        }
        if (name.endsWith(u"map"))
            argument.replace(u"\\|"_s, u"|"_s);
    }
    const bool ok = runCommand(name, force, argument, first, last, given);
    if (!ok)
        m_failed = true;
    return ok && (next.isEmpty() || runLine(next));
}

bool Vim::runCommand(const QString &name, bool force, QString argument, int first, int last, int given)
{
    const Lines l = lines();
    first = qMax(0, first);
    const auto window = [&](const QString &command, const QString &arg) {
        QString error;
        outside([&] { emit fileCommand(command, arg, force, &error); });
        if (!error.isEmpty()) {
            fail(error);
            return false;
        }
        return true;
    };
    // [register] [count], as after :d and :y
    QChar reg;
    if (name == u"delete" || name == u"yank" || name == u"join" || name[0] == u'>' || name[0] == u'<') {
        if (!argument.isEmpty() && !argument[0].isDigit() && name != u"join") {
            reg = argument[0];
            argument = argument.mid(1).trimmed();
        }
        if (!argument.isEmpty()) {
            const int n = argument.toInt();
            if (n < 1) {
                fail(tr("Unexpected: %1").arg(argument));
                return false;
            }
            first = last;
            last = qMin(l.count() - 1, last + n - 1);
        }
    }
    if (name == u"substitute" || name == u"&" || name == u"&&" || name == u"~")
        return substitute(name == u"&&" ? u"&"_s + argument : argument, first, last, name != u"substitute");
    if (name == u"global" || name == u"vglobal") {
        if (!given) {
            first = 0;
            last = l.count() - 1;
        }
        return global(argument, name == u"vglobal" || force, first, last);
    }
    if (name == u"delete" || name == u"yank") {
        Command c;
        c.reg = reg;
        const Pos keep = cursor();
        moveTo({ first, 0 });
        apply(name == u"delete" ? u"d"_s : u"y"_s, { { first, 0 }, { last, 0 }, Type::Line }, c);
        const int line = cursor().line;
        moveTo(name == u"yank" ? keep : Pos { line, lines().firstText(line) });
        return true;
    }
    if (name == u"put") {
        Command c;
        c.reg = argument.isEmpty() ? QChar() : argument[0];
        Register r = get(c.reg);
        if (r.text.isEmpty() && r.type != Type::Line) {
            fail(tr("Nothing in that register"));
            return false;
        }
        const int at = force ? l.offset({ first, 0 }) : l.offset({ last, l.length(last) });
        replace(at, at, force ? r.text + u'\n' : u'\n' + r.text);
        const int end = (force ? first : last + 1) + int(r.text.count(u'\n'));
        moveTo({ end, lines().firstText(end) });
        return true;
    }
    if (name == u"copy" || name == u"t" || name == u"move") {
        QString rest = argument;
        const auto to = parseAddress(rest, cursor().line);
        if (!to || *to < -1 || *to >= l.count()) {
            fail(tr("No such line"));
            return false;
        }
        const QString text = l.between(l.offset({ first, 0 }), l.offset({ last, l.length(last) }));
        const int count = last - first + 1;
        if (name == u"move") {
            if (*to >= first && *to < last) {
                fail(tr("Cannot move lines into themselves"));
                return false;
            }
            if (*to == last || *to == first - 1) {
                moveTo(sameColumn(last));
                return true;
            }
        }
        const auto insertAfter = [&](int line) {
            const int at = line < 0 ? 0 : l.offset({ line, l.length(line) });
            replace(at, at, line < 0 ? text + u'\n' : u'\n' + text);
        };
        int end = *to + count;
        const auto cut = [&](int a, int b) {
            const int from = l.offset({ a, 0 }), until = l.offset({ b, l.length(b) });
            b + 1 < l.count() ? replace(from, until + 1, {}) : replace(qMax(0, from - 1), until, {});
        };
        if (name != u"move") {
            insertAfter(*to);
        } else if (*to > last) {
            insertAfter(*to);
            cut(first, last);
            end = *to;
        } else {
            cut(first, last);
            insertAfter(*to);
        }
        moveTo(sameColumn(end));
        return true;
    }
    if (name == u"join") {
        if (last == first)
            last = qMin(l.count() - 1, first + 1);
        moveTo({ first, 0 });
        join(first, last, !force);
        moveTo({ first, l.firstText(first) });
        return true;
    }
    if (name[0] == u'>' || name[0] == u'<') {
        shift(first, last, int(name.size()), name[0] == u'>');
        moveTo(name[0] == u'>' ? Pos { last, l.firstText(last) } : sameColumn(last));
        return true;
    }
    if (name == u"normal") {
        QTextCursor stop(m_editor->document());
        const int lastCount = last - first;
        for (int i = 0; i <= lastCount; ++i) {
            if (given) {
                const int line = first + i;
                if (line >= lines().count())
                    break;
                moveTo({ line, 0 });
            }
            m_want = -1;
            feed(argument, !force);
            m_failed = false;
            if (m_insert)
                leaveInsert();
            m_keys.clear();
            m_need = Need::Key;
            m_visual = Visual::None;
        }
        return true;
    }
    if (name == u"!") {
        if (argument.isEmpty())
            return true;
        if (given)
            return filter(first, last, argument);
        QProcess p;
        startShell(p, argument);
        p.waitForFinished(10000);
        emit listing(argument, fromShell(p.readAllStandardOutput() + p.readAllStandardError()).trimmed().split(u'\n'));
        return true;
    }
    if (name == u"read") {
        QString text;
        if (argument.startsWith(u'!')) {
            QProcess p;
            startShell(p, argument.mid(1));
            if (!p.waitForFinished(10000)) {
                p.kill();
                p.waitForFinished();
                fail(tr("The command did not finish"));
                return false;
            }
            text = fromShell(p.readAllStandardOutput());
        } else {
            QFile f(QDir(currentFile ? QFileInfo(currentFile()).path() : QString()).absoluteFilePath(argument));
            if (argument.isEmpty() || !f.open(QIODevice::ReadOnly)) {
                fail(tr("Could not read %1").arg(argument));
                return false;
            }
            text = QString::fromUtf8(f.readAll());
        }
        text.remove(u'\r');
        if (text.endsWith(u'\n'))
            text.chop(1);
        const int at = l.offset({ last, l.length(last) });
        replace(at, at, u'\n' + text);
        moveTo({ last + 1, l.firstText(last + 1) });
        return true;
    }
    if (name == u"sort") {
        static const QRegularExpression digits(u"-?[0-9]+"_s);
        const bool unique = argument.contains(u'u'), numeric = argument.contains(u'n'), ignore = argument.contains(u'i');
        if (!given) {
            first = 0;
            last = l.count() - 1;
        }
        QStringList rows;
        for (int i = first; i <= last; ++i)
            rows << l.text(i);
        const auto number = [&](const QString &s) {
            const auto m = digits.match(s);
            return m.hasMatch() ? m.captured().toDouble() : -1e300;
        };
        const auto less = [&](const QString &a, const QString &b) {
            return numeric ? number(a) < number(b) : ignore ? a.compare(b, Qt::CaseInsensitive) < 0 : a < b;
        };
        std::stable_sort(rows.begin(), rows.end(), [&](const QString &a, const QString &b) { return force ? less(b, a) : less(a, b); });
        if (unique)
            rows.erase(std::unique(rows.begin(), rows.end(), [&](const QString &a, const QString &b) { return !less(a, b) && !less(b, a); }), rows.end());
        replace(l.offset({ first, 0 }), l.offset({ last, l.length(last) }), rows.join(u'\n'));
        moveTo({ first, 0 });
        return true;
    }
    if (name == u"mark" || name == u"k") {
        if (argument.isEmpty())
            return false;
        setMark(argument[0], l.offset({ last, 0 }));
        return true;
    }
    if (name == u"delmarks") {
        if (force)
            m_marks.clear();
        for (QChar c : argument)
            m_marks.remove(c);
        return true;
    }
    if (name == u"undo" || name == u"redo") {
        outside([&] { undo(1, name == u"redo"); });
        return true;
    }
    if (name == u"nohlsearch") {
        m_highlight = false;
        return true;
    }
    if (name == u"startinsert") {
        if (force)
            moveTo({ cursor().line, l.length(cursor().line) });
        startInsert();
        return true;
    }
    if (name == u"stopinsert" || name == u"retab" || name == u"left")
        return true;
    if (name == u"set" || name == u"setlocal")
        return set(argument);
    if (name.endsWith(u"map")) {
        QString kind = name;
        const bool removeIt = kind.endsWith(u"unmap");
        const bool remap = !kind.contains(u"noremap");
        kind.remove(u"unmap"_s).remove(u"noremap"_s).remove(u"map"_s);
        if (kind.isEmpty() && name == u"noremap")
            kind.clear();
        const QString modes = kind.isEmpty() ? (force ? u"i"_s : u"nxo"_s) : kind == u"v" ? u"x"_s : kind;
        return map(modes, remap, removeIt, argument);
    }
    if (name == u"registers" || name == u"display") {
        QStringList rows;
        const auto show = [&](QChar c, QString text) {
            text.replace(u'\n', u"⏎"_s).replace(Esc, u"<Esc>"_s).replace(Return, u"<CR>"_s);
            if (!text.isEmpty() && (argument.isEmpty() || argument.contains(c)))
                rows << u"\"%1   %2"_s.arg(c).arg(text.left(200));
        };
        show(u'"', get(QChar()).text);
        QList<QChar> names = m_registers.keys();
        std::sort(names.begin(), names.end());
        for (QChar c : names)
            show(c, m_registers[c].text);
        for (QChar c : { u'+', u'.', u':', u'/', u'%' })
            show(c, get(c).text);
        emit listing(tr("Registers"), rows);
        return true;
    }
    if (name == u"marks") {
        QStringList rows;
        QList<QChar> names = m_marks.keys();
        std::sort(names.begin(), names.end());
        for (QChar c : names) {
            const Pos p = l.at(m_marks[c].position());
            rows << u"%1   %2:%3   %4"_s.arg(c).arg(p.line + 1).arg(p.col).arg(l.text(p.line).left(80));
        }
        emit listing(tr("Marks"), rows);
        return true;
    }
    if (name == u"jumps") {
        QStringList rows;
        for (const QTextCursor &j : m_jumps) {
            const Pos p = l.at(j.position());
            rows << u"%1:%2   %3"_s.arg(p.line + 1).arg(p.col).arg(l.text(p.line).left(80));
        }
        emit listing(tr("Jumps"), rows);
        return true;
    }
    if (name == u"history") {
        emit listing(tr("History"), m_history.value(u':'));
        return true;
    }
    if (name == u"print") {
        moveTo(sameColumn(last));
        return true;
    }
    if (name == u"source") {
        const QString error = source(argument);
        if (!error.isEmpty())
            fail(error);
        return error.isEmpty();
    }
    if (name == u"file") {
        emit message(currentFile ? currentFile() : QString(), false);
        return true;
    }
    if (name == u"help") {
        emit message(tr("Katib follows Neovim. Its own help has the details: nvim +help"), false);
        return true;
    }
    if (name == u"@") {
        moveTo({ last, 0 });
        runMacro(argument.isEmpty() ? u'@' : argument[0], 1);
        return true;
    }

    // Files belong to the window.
    const bool save = name == u"write" || name == u"wall" || name == u"wq" || name == u"wqall" || name == u"xit" || name == u"xall" || name == u"exit";
    const bool quit = name == u"quit" || name == u"qall" || (save && name != u"write" && name != u"wall");
    if (name == u"write" && !argument.isEmpty()) {
        if (given) {
            fail(tr("Katib writes whole files only"));
            return false;
        }
        return window(u"copy"_s, argument);
    }
    if (save && !window(u"w"_s, {}))
        return false;
    if (quit)
        return window(u"q"_s, {});
    if (save)
        return true;
    if (name == u"edit")
        return window(argument.isEmpty() ? u"reload"_s : argument == u"#" ? u"previous"_s : u"e"_s, argument);
    if (name == u"enew" || name == u"new")
        return window(u"new"_s, argument);
    if (name == u"saveas")
        return window(u"saveas"_s, argument);
    return false;
}

// Replacement text: & and \0 to \9, \r for a new line, \u \U \l \L \e \E for case.
QString Vim::expand(const QString &with, const QRegularExpressionMatch &m) const
{
    QString out;
    QChar once, mode;
    const auto add = [&](const QString &text) {
        for (QChar c : text) {
            if (!once.isNull())
                c = once == u'u' ? c.toUpper() : c.toLower();
            else if (!mode.isNull())
                c = mode == u'U' ? c.toUpper() : c.toLower();
            once = QChar();
            out += c;
        }
    };
    for (qsizetype i = 0; i < with.size(); ++i) {
        const QChar c = with[i];
        if (c == u'&') {
            add(m.captured(0));
        } else if (c == u'\\' && i + 1 < with.size()) {
            const QChar d = with[++i];
            if (d.isDigit())
                add(m.captured(d.digitValue()));
            else if (d == u'r')
                out += u'\n';
            else if (d == u't')
                out += u'\t';
            else if (d == u'n')
                out += QChar(0);
            else if (d == u'u' || d == u'l')
                once = d;
            else if (d == u'U' || d == u'L')
                mode = d;
            else if (d == u'e' || d == u'E')
                once = mode = QChar();
            else
                add(QString(d));
        } else if (c == Return) {
            out += u'\n';
        } else {
            add(QString(c));
        }
    }
    return out;
}

bool Vim::substitute(QString argument, int first, int last, bool repeatLast)
{
    Substitution s;
    QString flags;
    const QChar d = argument.isEmpty() ? QChar() : argument[0];
    if (!repeatLast && !d.isNull() && !d.isLetterOrNumber() && !d.isSpace() && d != u'"' && d != u'|' && d != u'&') {
        const QStringList parts = splitAt(argument.mid(1), d, 3);
        QString pattern = parts[0];
        if (pattern.isEmpty())
            pattern = m_pattern;
        if (pattern.isEmpty()) {
            fail(tr("Nothing to search for yet"));
            return false;
        }
        if (!setPattern(pattern))
            return false;
        s.with = parts.value(1);
        if (s.with == u"~")
            s.with = m_lastSubstitution.with;
        flags = parts.value(2);
    } else {
        if (m_lastSubstitution.pattern.pattern().isEmpty()) {
            fail(tr("Nothing was replaced yet"));
            return false;
        }
        s.with = m_lastSubstitution.with;
        flags = argument;
        if (flags.startsWith(u'&')) {
            s.global = m_lastSubstitution.global;
            flags.remove(0, 1);
        }
        if (flags.contains(u'r'))
            flags.remove(u'r');
        else
            m_re = m_shown = m_lastSubstitution.pattern;
    }
    s.pattern = m_re;
    if (m_options.gdefault)
        s.global = !s.global;
    flags = flags.trimmed();
    qsizetype i = 0;
    for (; i < flags.size() && !flags[i].isDigit(); ++i) {
        switch (flags[i].unicode()) {
        case u'g': s.global = !s.global; break;
        case u'c': s.ask = true; break;
        case u'n': s.count = true; break;
        case u'e': s.quiet = true; break;
        case u'i': s.pattern.setPatternOptions(s.pattern.patternOptions() | QRegularExpression::CaseInsensitiveOption); break;
        case u'I': s.pattern.setPatternOptions(s.pattern.patternOptions() & ~QRegularExpression::CaseInsensitiveOption); break;
        case u'&': case u' ': case u'p': break;
        default:
            fail(tr("Unexpected: %1").arg(flags.mid(i)));
            return false;
        }
    }
    if (i < flags.size()) { // a count: that many lines from the last one
        first = last;
        last = qMin(lines().count() - 1, last + flags.mid(i).toInt() - 1);
    }
    m_lastSubstitution = s;
    s.line = first;
    s.last = last;
    s.at = lines().offset({ first, 0 });

    if (s.ask && !s.count) {
        m_asking = s;
        continueSubstitution(QChar());
        return true;
    }
    // From the last match to the first, so that earlier offsets stay right.
    const Lines l = lines();
    const int from = l.offset({ first, 0 }), to = l.offset({ last, l.length(last) });
    const QString text = l.all();
    struct Edit { int at, length; QString with; };
    QList<Edit> edits;
    int previous = -1, changed = 0, lastLine = first;
    for (auto it = s.pattern.globalMatch(text, from); it.hasNext();) {
        const auto m = it.next();
        if (m.capturedStart() > to)
            break;
        const int line = l.at(int(m.capturedStart())).line;
        if (line == previous && !s.global)
            continue;
        if (m.capturedLength() == 0 && !edits.isEmpty() && edits.last().length && edits.last().at + edits.last().length == m.capturedStart())
            continue; // an empty match right after the last one
        // Vim stops at the end of a line, so that "x*" does not match once more there.
        if (line == previous && m.capturedStart() == l.offset({ line, l.length(line) })
            && edits.last().at + qMax(1, edits.last().length) >= m.capturedStart())
            continue;
        if (line != previous)
            ++changed;
        previous = lastLine = line;
        edits << Edit { int(m.capturedStart()), int(m.capturedLength()), s.count ? QString() : expand(s.with, m) };
    }
    if (edits.isEmpty()) {
        if (!s.quiet)
            fail(tr("Pattern not found: %1").arg(m_pattern));
        return s.quiet;
    }
    if (s.count) {
        emit message(tr("Matches: %1, on lines: %2").arg(edits.size()).arg(changed), false);
        return true;
    }
    moveTo({ l.at(edits.first().at).line, 0 }); // where undo comes back to
    int extra = 0;
    for (const Edit &e : edits)
        extra += int(e.with.count(u'\n')) - int(QStringView(text).mid(e.at, e.length).count(u'\n'));
    // One edit is much faster than thousands when there are many matches.
    if (edits.size() > 50) {
        QString out;
        int at = edits.first().at;
        for (const Edit &e : edits) {
            out += QStringView(text).mid(at, e.at - at);
            out += e.with;
            at = e.at + e.length;
        }
        replace(edits.first().at, at, out);
    } else {
        for (auto e = edits.crbegin(); e != edits.crend(); ++e)
            replace(e->at, e->at + e->length, e->with);
    }
    addJump();
    const int line = qBound(0, lastLine + extra, lines().count() - 1);
    moveTo({ line, lines().firstText(line) });
    if (edits.size() > 2)
        emit message(tr("Replaced: %1, on lines: %2").arg(edits.size()).arg(changed), false);
    return true;
}

// ":s///c" asks about each match.
void Vim::continueSubstitution(QChar answer)
{
    Substitution &s = *m_asking;
    const auto stop = [&] {
        m_asking.reset();
        m_visual = Visual::None;
        emit message(tr("Replaced: %1").arg(s.done), false);
    };
    const auto next = [&]() -> std::optional<QRegularExpressionMatch> {
        const Lines l = lines();
        const int end = l.offset({ qMin(s.last, l.count() - 1), l.length(qMin(s.last, l.count() - 1)) });
        const QString text = l.all();
        while (s.at <= end) {
            const auto m = s.pattern.match(text, s.at);
            if (!m.hasMatch() || m.capturedStart() > end)
                return {};
            const int line = l.at(int(m.capturedStart())).line;
            if (!s.global && line == s.lastLine) {
                s.at = l.offset({ line, l.length(line) }) + 1;
                continue;
            }
            return m;
        }
        return {};
    };
    auto m = next();
    if (!answer.isNull() && m) {
        const auto change = [&] {
            const QString with = expand(s.with, *m);
            const int before = lines().count();
            begin(true);
            m_joining = true;
            replace(int(m->capturedStart()), int(m->capturedEnd()), with);
            end();
            s.last += lines().count() - before;
            ++s.done;
            const int at = int(m->capturedStart() + with.size());
            s.lastLine = lines().at(at).line;
            s.at = at + (m->capturedLength() == 0 ? 1 : 0);
            m_c.setPosition(int(m->capturedStart()));
        };
        switch (answer.toLower().unicode()) {
        case u'y': change(); break;
        case u'l': change(); return stop();
        case u'a':
            while (m) {
                change();
                m = next();
            }
            return stop();
        case u'n':
            s.lastLine = lines().at(int(m->capturedStart())).line;
            s.at = int(m->capturedEnd()) + (m->capturedLength() == 0 ? 1 : 0);
            break;
        case u'q': case 27: case 3: return stop();
        default: return; // ask again
        }
        m = next();
    }
    if (!m)
        return stop();
    m_c.setPosition(int(m->capturedStart()));
    m_anchor = m_c;
    emit message(tr("Replace with \"%1\"? y yes, n no, a all, l last, q quit").arg(expand(s.with, *m)), false);
}

bool Vim::global(QString argument, bool inverted, int first, int last)
{
    if (argument.isEmpty())
        return false;
    const QChar d = argument[0];
    const QStringList parts = splitAt(argument.mid(1), d, 2);
    QString pattern = parts[0].isEmpty() ? m_pattern : parts[0];
    // The command keeps its backslashes, so take it from the original text.
    qsizetype i = 1;
    while (i < argument.size() && argument[i] != d)
        i += argument[i] == u'\\' ? 2 : 1;
    QString command = argument.mid(i + 1).trimmed();
    if (command.isEmpty())
        command = u"p"_s;
    if (pattern.isEmpty() || !setPattern(pattern))
        return false;
    if (command.startsWith(u"g/") || command.startsWith(u"v/")) {
        fail(tr(":global cannot run :global"));
        return false;
    }
    const QRegularExpression re = m_re;
    const Lines l = lines();
    QList<QTextCursor> marked;
    QList<bool> filled;
    for (int line = first; line <= last; ++line) {
        if (re.match(l.text(line)).hasMatch() == inverted)
            continue;
        QTextCursor c(m_editor->document());
        c.setPosition(l.offset({ line, 0 }));
        c.setPosition(l.offset({ line, l.length(line) }), QTextCursor::KeepAnchor);
        marked << c;
        filled << c.hasSelection();
    }
    if (marked.isEmpty()) {
        fail(tr("Pattern not found: %1").arg(pattern));
        return false;
    }
    addJump();
    // Deleting a line leaves its mark on the next one, which must not be run twice.
    if (static const QRegularExpression removes(u"^d(e(l(e(te?)?)?)?)?(\\s+[a-zA-Z_])?$"_s); removes.match(command).hasMatch()) {
        const QChar reg = command.contains(u' ') ? command.back() : QChar();
        Register all { QString(), Type::Line };
        QStringList rows;
        for (auto c = marked.rbegin(); c != marked.rend(); ++c) {
            const int line = l.at(c->anchor()).line;
            rows.prepend(l.text(line));
            const int from = l.offset({ line, 0 }), to = l.offset({ line, l.length(line) });
            line + 1 < l.count() ? replace(from, to + 1, {}) : replace(qMax(0, from - 1), to, {});
            c->setPosition(qMin(from, m_editor->document()->characterCount() - 1));
        }
        all.text = reg.isUpper() ? rows.join(u'\n') : rows.last();
        store(reg, all, true, true);
        const int line = qMin(l.at(marked.last().position()).line, l.count() - 1);
        moveTo({ line, lines().firstText(line) });
        return true;
    }
    ++m_feeding;
    const QList<QTextCursor> &all = marked;
    for (qsizetype i = 0; i < all.size(); ++i) {
        const QTextCursor &c = all[i];
        // Lines that an earlier command removed or joined to another are gone.
        if (l.at(c.anchor()).col > 0 || (i > 0 && !c.hasSelection() && filled[i]))
            continue;
        moveTo({ l.at(c.anchor()).line, 0 });
        runLine(command);
        m_failed = false;
    }
    --m_feeding;
    setPattern(pattern);
    return true;
}

bool Vim::set(const QString &argument)
{
    const std::pair<QStringList, bool *> flags[] = {
        { { u"ignorecase"_s, u"ic"_s }, &m_options.ignoreCase }, { { u"smartcase"_s, u"scs"_s }, &m_options.smartCase },
        { { u"hlsearch"_s, u"hls"_s }, &m_options.highlight }, { { u"incsearch"_s, u"is"_s }, &m_options.incremental },
        { { u"wrapscan"_s, u"ws"_s }, &m_options.wrapScan }, { { u"number"_s, u"nu"_s }, &m_options.number },
        { { u"relativenumber"_s, u"rnu"_s }, &m_options.relative }, { { u"gdefault"_s, u"gd"_s }, &m_options.gdefault } };
    for (const QString &word : argument.split(u' ', Qt::SkipEmptyParts)) {
        static const QRegularExpression value(u"^(\\w+)(\\+|-)?=(.*)$"_s);
        if (const auto m = value.match(word); m.hasMatch()) {
            const QString name = m.captured(1);
            const int n = m.captured(3).toInt();
            if (name == u"clipboard" || name == u"cb")
                m_options.clipboard = m.captured(2) != u"-" && m.captured(3).contains(u"unnamed");
            else if ((name == u"shiftwidth" || name == u"sw") && n > 0 && n <= 40)
                m_options.shiftWidth = n;
            else if ((name == u"textwidth" || name == u"tw") && n >= 0)
                m_options.textWidth = n ? n : 79;
            else {
                fail(tr("Katib has no setting %1").arg(name));
                return false;
            }
            continue;
        }
        QString name = word;
        const bool ask = name.endsWith(u'?'), flip = name.endsWith(u'!');
        if (ask || flip)
            name.chop(1);
        bool found = false;
        for (const auto &[names, flag] : flags) {
            const bool off = name.startsWith(u"no") && names.contains(name.mid(2));
            if (!off && !names.contains(name))
                continue;
            found = true;
            if (ask)
                emit message((*flag ? QString() : u"no"_s) + names[0], false);
            else
                *flag = flip ? !*flag : !off;
        }
        if (!found) {
            fail(tr("Katib has no setting %1").arg(name));
            return false;
        }
    }
    m_highlight = m_highlight && m_options.highlight;
    m_editor->refreshNumbers();
    return true;
}

bool Vim::map(const QString &modes, bool remap, bool removeIt, const QString &argument)
{
    static const QRegularExpression silent(u"^(?:<(?:silent|buffer|expr|nowait|unique)>\\s*)+"_s, QRegularExpression::CaseInsensitiveOption);
    QString rest = argument;
    rest.remove(silent);
    const qsizetype space = rest.indexOf(u' ');
    const QString from = keysFromNotation(space < 0 ? rest : rest.left(space));
    const QString to = space < 0 ? QString() : rest.mid(space).trimmed();
    if (from.isEmpty())
        return false;
    for (QChar mode : modes) {
        if (removeIt)
            m_maps[mode].remove(from);
        else if (!to.isEmpty())
            m_maps[mode].insert(from, { to.compare(u"<nop>"_s, Qt::CaseInsensitive) == 0 ? QString() : keysFromNotation(to), remap });
    }
    return true;
}

bool Vim::filter(int first, int last, const QString &command)
{
    const Lines l = lines();
    const int from = l.offset({ first, 0 }), to = l.offset({ last, l.length(last) });
    QProcess p;
    startShell(p, command);
    p.write(toShell(l.between(from, to) + u'\n'));
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) {
        p.kill();
        p.waitForFinished();
        fail(tr("The command did not finish"));
        return false;
    }
    if (p.exitCode() != 0) { // keep the text rather than replace it with an error
        fail(fromShell(p.readAllStandardError()).trimmed());
        return false;
    }
    QString text = fromShell(p.readAllStandardOutput());
    if (text.endsWith(u'\n'))
        text.chop(1);
    replace(from, to, text);
    moveTo({ first, lines().firstText(first) });
    return true;
}

QString Vim::source(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return f.errorString();
    int number = 0;
    QStringList errors;
    m_c = m_editor->textCursor();
    const QStringList rows = QString::fromUtf8(f.readAll()).split(u'\n');
    ++m_feeding;
    for (const QString &row : rows) {
        ++number;
        if (!runLine(row))
            errors << QString::number(number);
        m_failed = false;
    }
    --m_feeding;
    return errors.isEmpty() ? QString() : tr("Not understood in %1, lines: %2").arg(path, errors.join(u", "_s));
}
