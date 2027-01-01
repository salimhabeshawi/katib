#pragma once
#include <QList>
#include <QString>

// Small line-based lexer for fenced code. Shared by the editor and the preview.
namespace Code {
enum class Token { Keyword, String, Comment, Name, Number };
struct Span { int start, length; Token token; };

// Language id for a fence name such as "py"; 0 is plain text.
int languageId(const QString &name);
QString languageName(int id);

// `state` carries an open block comment or multi-line string to the next line.
// Start with 0. It always stays below StateCount.
constexpr int StateCount = 4;
QList<Span> lexLine(const QString &line, int language, int &state);

// Arabic in a line of code, where what comes after it would be drawn on the wrong side:
// the name in f("سالم", 3). The character after each stretch has to count as left to right.
struct Stretch { int start, end; };
QList<Stretch> arabicStretches(const QString &line, const QList<Span> &tokens);

// Set on a character's format to make it count as left to right. Needs the Qt built by
// tools/build-qt.sh; without it, code is drawn in the plain Unicode order.
constexpr int LeftToRightProperty = 0x100000 + 0x4b61; // QTextFormat::UserProperty + "Ka"
}
