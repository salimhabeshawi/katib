#pragma once
#include "highlighter.h"
#include "settings.h"
#include "spelling.h"
#include "vim.h"
#include <QCache>
#include <QPlainTextEdit>

class Composer;
class EditorLayout;

class Editor : public QPlainTextEdit
{
    Q_OBJECT
public:
    explicit Editor(QWidget *parent = nullptr);

    QString text() const;             // exact text; toPlainText() alters special spaces
    void openText(const QString &text); // clears undo history
    void replaceText(const QString &text); // keeps undo history and roughly the position

    void setDirection(Direction d);
    Direction direction() const;
    bool isLineRightToLeft() const; // the current line
    bool isRightToLeft(int line) const;

    void setFontSize(int points);
    int fontSize() const { return font().pointSize(); }
    void refreshTheme();
    void finishComposing(); // keeps text an input method is still composing
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

    Vim *vim() const { return m_vim; }
    bool findText(const QString &text, bool backward = false); // wraps around
    bool findNext(bool backward);

    // Help with writing. The spelling object may be null and belongs to the caller.
    struct Mistake { int start = -1, length = 0; QString word; Spelling::Language language = Spelling::Arabic; bool isValid() const { return start >= 0; } };
    void setSpelling(Spelling *spelling);
    Mistake mistakeAt(int position) const;
    Mistake findMistake(bool backward); // the next one; also puts the cursor there
    void correct(const Mistake &mistake, const QString &with);
    void setComposer(Composer *composer) { m_composer = composer; }
    void showComposing(const QString &text); // a word that is not in the text yet
    void insertComposed(const QString &text);
    bool isBeforeCloser() const { return pairEnd() >= 0; }
    void setColourMarks(bool on);
    void setJoinWhileTyping(bool on); // show the letter just typed as if more will follow

    // For Vim, which types through the same helpers as the keyboard.
    void typeKey(QChar key);
    QString continuation(int line, bool below) const; // the start of a new line beside this one
    bool smartTyping() const { return m_smart; }
    void setSmartTyping(bool on) { m_smart = on; }
    std::pair<int, int> visibleLines() const;
    void scrollCursorTo(double where);
    void updateHighlights();
    void refreshNumbers();

    int gutterWidth() const;
    void paintGutter(QPaintEvent *event);

signals:
    void zoomRequested(int steps);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool event(QEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    bool backspaceEmptyItem();
    bool typePair(const QString &key);
    bool typeMarker(QChar marker);
    bool splitBrackets();
    bool splitFence();
    bool newLine();
    int pairEnd() const; // where the pair that closes at the cursor ends, in the line; or -1
    bool tab(bool back);
    void moveItem(const QTextBlock &first, const QTextBlock &last, const QString &indent, const QString &marker);
    QString nextPrefix(const QTextBlock &block, const QString &line) const;
    QString numberFor(int line, int current) const;
    void insertPair(const QString &open, const QString &close);
    void placeGutter();
    void handleKey(QKeyEvent *event);
    QList<Spelling::Word> wordsOf(const QTextBlock &block) const;
    void joinLetter();
    void unjoinLetter();

    Highlighter *m_highlighter;
    EditorLayout *m_layout;
    Vim *m_vim = nullptr;
    Composer *m_composer = nullptr;
    Spelling *m_spelling = nullptr;
    mutable QCache<QString, QList<Spelling::Word>> m_wordCache{ 1000 };
    bool m_colourMarks = true, m_join = false;
    QTextBlock m_joined; // where a letter is shown joined
    bool m_smart = true;
    QWidget *m_gutter;
    QString m_find;
    int m_gutterWidth = -1;
    bool m_gutterRight = false;
};
