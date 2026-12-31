#pragma once
#include "vimtext.h"
#include <QHash>
#include <QMap>
#include <QObject>
#include <QTextCursor>
#include <QTimer>
#include <functional>

class Editor;
class QKeyEvent;

// Modal editing that follows Vim. Keys are collected until they form a command, which
// is then run. Counts, registers, ".", macros and mappings all go through that path.
// Inside, a key is one QChar: control characters as Vim has them, and a few private
// ones for the arrow keys.
class Vim : public QObject
{
    Q_OBJECT
public:
    explicit Vim(Editor *editor);
    void setEnabled(bool on);
    bool isEnabled() const { return m_enabled; }
    bool isCommandMode() const { return m_enabled && !m_insert; }
    QString label() const;   // the mode; empty when off
    QString pending() const; // the unfinished command, or the macro being recorded

    bool handleKey(QKeyEvent *event);
    bool wantsShortcut(const QKeyEvent *event) const; // the key is ours, not a menu shortcut
    void commitText(const QString &text); // from an input method
    void type(const QString &keys);       // as if typed
    static QString keysFromNotation(const QString &text); // "<Esc>" and the like
    void updateCursorShape();
    void finishPending();
    void reset(); // another document was opened
    void mouseSelected();

    // The ":" and "/" line. A window shows it; without one, keys go straight in.
    void setHasCommandLine(bool yes) { m_hasLine = yes; }
    void lineEdited(const QString &text); // search as you type
    void lineFinished(const QString &text);
    void lineCancelled();
    QString history(QChar kind, int back) const;
    QString registerText(QChar name) const;

    // For drawing: offsets of the selection, and what to mark as a search result.
    QList<std::pair<int, int>> selection() const;
    QRegularExpression highlighted() const { return m_highlight ? m_shown : QRegularExpression(QStringLiteral("(?!)")); }
    bool hasHighlight() const { return m_highlight && !m_shown.pattern().isEmpty(); }
    bool lineNumbers() const { return m_options.number; }
    bool relativeNumbers() const { return m_options.relative; }

    QString source(const QString &path); // runs a file of ":" commands; returns an error
    std::function<QString()> currentFile;

signals:
    void changed();
    void message(const QString &text, bool error);
    void lineOpened(QChar kind, const QString &text);
    void spelling(const QString &key); // ]s [s z= zg
    void listing(const QString &title, const QStringList &rows);
    // Saving, opening and closing belong to the window.
    void fileCommand(const QString &name, const QString &argument, bool force, QString *error);

private:
    using Pos = VimText::Pos;
    enum class Visual { None, Char, Line, Block };
    enum class Type { Char, Line, Block };
    enum class Need { Key, Literal, Line };
    enum class Parsed { Done, More, Bad };
    static constexpr int kEnd = 1 << 30; // the column "$" asks for

    struct Command {
        QChar reg;
        int count = 0; // 0: none given
        QString op;
        QChar force;   // v, V or Ctrl+V between operator and movement
        QString key, arg;
        int n() const { return qMax(1, count); }
    };
    struct Motion {
        Pos to;
        bool linewise = false, inclusive = false, jump = false;
        int want = -1;
    };
    struct Range {
        Pos start, end; // end is not included, except for its line
        Type type = Type::Char;
        int left = 0, right = 0; // screen columns of a block
        bool toEnd = false;      // a block made with $
    };
    struct Register { QString text; Type type = Type::Char; };
    struct Change { // for "."
        Command command;
        QString typed;
        Visual visual = Visual::None;
        int lines = 0, columns = 0;
        bool toEnd = false;
        bool valid = false;
    };
    struct Mapping { QString to; bool remap; };
    struct Options {
        bool ignoreCase = false, smartCase = false, highlight = true, incremental = true, wrapScan = true;
        bool number = true, relative = false, clipboard = false, gdefault = false;
        int shiftWidth = 4, textWidth = 79;
    };
    struct Substitution {
        QRegularExpression pattern;
        QString with;
        bool global = false, ask = false, count = false, quiet = false;
        int at = 0, line = 0, last = 0, done = 0, lines = 0, lastLine = -1;
    };

    // Keys (vim.cpp)
    QString keysOf(const QKeyEvent *event) const;
    void typed(QChar key);
    void resolve(bool timeout);
    void process(QChar key);
    void feed(const QString &keys, bool remap = false);
    void commandKey(QChar key);
    void insertKey(QChar key);
    Parsed parse(const QString &keys, Command *command, Need *need) const;
    void fail(const QString &why = {});
    void begin(bool join = false);
    void end();
    void outside(const std::function<void()> &work); // not as part of the open undo step
    void finish(); // shows the result of a key press

    // Commands
    void execute(Command c);
    void simple(const Command &c);
    void visualCommand(Command c);
    void operate(const Command &c);
    void apply(const QString &op, Range r, const Command &c);
    std::optional<Motion> motion(const Command &c, bool forOperator);
    void repeat(int count);
    void put(const Command &c, bool after, bool stayAfter);
    void join(int first, int last, bool space);
    void shift(int first, int last, int amount, bool right);
    void addNumber(int line, int col, int by, int end = -1);
    void format(int first, int last);
    void changeCase(int from, int to, const QString &op);
    void replaceChars(const Command &c);
    void runMacro(QChar name, int count);
    void openLink(bool file);
    void undo(int count, bool redo);

    void startInsert(int count = 1);
    void leaveInsert();
    void breakInsert(); // the cursor was moved: a new change starts
    void setVisual(Visual v);
    void endVisual();
    Range visualRange() const;

    // Text and registers
    VimText::Lines lines() const { return VimText::Lines(m_c.document()); }
    Pos cursor() const { return lines().at(m_c.position()); }
    Pos sameColumn(int line) const; // where commands on whole lines leave the cursor
    void moveTo(Pos p) { m_c.setPosition(lines().offset(p)); }
    void rememberCursor();
    void replace(int from, int to, const QString &text);
    QString indentOf(int line) const;
    QString read(const Range &r) const;
    void remove(const Range &r);
    Register get(QChar name) const;
    void store(QChar name, const Register &r, bool deleted, bool manyLines = false);
    void setMark(QChar name, int offset);
    std::optional<int> mark(QChar name);
    void addJump();

    // Searching
    bool setPattern(const QString &text);
    std::optional<std::pair<int, int>> search(int from, bool forward, int count, bool atCursor = false);
    std::optional<Motion> searchMotion(const QString &argument, bool forward, int count);
    const QList<std::pair<int, int>> &matches(const QRegularExpression &re);

    // ":" commands (vimex.cpp)
    bool runLine(QString text);
    bool parseRange(QString &text, int *first, int *last, int *given);
    std::optional<int> parseAddress(QString &text, int current);
    bool runCommand(const QString &name, bool force, QString argument, int first, int last, int given);
    bool substitute(QString argument, int first, int last, bool repeatLast);
    void continueSubstitution(QChar answer);
    QString expand(const QString &with, const QRegularExpressionMatch &m) const;
    bool global(QString argument, bool inverted, int first, int last);
    bool set(const QString &argument);
    bool map(const QString &modes, bool remap, bool removeIt, const QString &argument);
    bool filter(int first, int last, const QString &command);

    Editor *m_editor;
    QTextCursor m_c;
    bool m_enabled = false, m_insert = true, m_replace = false, m_failed = false;
    bool m_hasLine = false, m_once = false; // once: after Ctrl+O in insert mode
    QString m_keys;                          // the command so far
    Need m_need = Need::Key;
    int m_feeding = 0, m_steps = 0, m_depth = 0;

    QString m_waiting;                       // keys that may become a mapping
    QTimer m_timer;
    QHash<QChar, QMap<QString, Mapping>> m_maps; // by mode: n x o i

    Visual m_visual = Visual::None, m_lastVisual = Visual::None;
    QTextCursor m_anchor, m_lastAnchor, m_lastCursor;
    bool m_lastToEnd = false;
    int m_want = -1, m_column = 0, m_blockStart = -1;

    Change m_last;
    bool m_repeating = false;
    QString m_typed, m_lastTyped;
    QStringList m_replaced;
    QTextCursor m_insertStart;
    int m_insertCount = 1;
    int m_indented = -1;                     // line whose indent was added for the user
    QList<int> m_blockLines;
    int m_blockCol = 0;
    bool m_blockAppend = false;
    int m_undoBase = 0;
    Pos m_before;
    bool m_joining = false;
    QMap<int, Pos> m_undoCursors;
    int m_changedAt = -1;

    QHash<QChar, Register> m_registers;
    Register m_unnamed;
    mutable Register m_clip;
    QChar m_recording, m_lastMacro;
    QString m_recorded;
    QHash<QChar, QTextCursor> m_marks;
    QHash<QChar, std::pair<QString, int>> m_fileMarks;
    QList<QTextCursor> m_jumps, m_changes;
    int m_jumpAt = 0, m_changeAt = 0;

    Command m_lastFind;
    QString m_pattern, m_lastOffset;
    bool m_forward = true, m_highlight = false;
    QRegularExpression m_re, m_shown;
    QString m_matchPattern;
    int m_matchRevision = -1;
    QRegularExpression::PatternOptions m_matchOptions;
    QList<std::pair<int, int>> m_matches;
    QHash<QChar, QStringList> m_history;
    QString m_lastLine;
    std::optional<Substitution> m_asking;
    Substitution m_lastSubstitution;
    Options m_options;
};
