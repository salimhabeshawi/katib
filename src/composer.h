#pragma once
#include "arabish.h"
#include <QWidget>

class Editor;
class QKeyEvent;

// Types Arabic from Latin letters in the editor. The word being typed is shown in Arabic
// with other choices below it; a space or punctuation puts it in the text.
class Composer : public QWidget // the list of choices
{
    Q_OBJECT
public:
    Composer(Editor *editor, const QString &folder);
    void setOn(bool on);
    bool isOn() const { return m_on; }
    bool isComposing() const { return !m_latin.isEmpty(); }
    QStringList choices() const { return m_choices; }

    bool handleKey(QKeyEvent *event); // true if it was used up
    void finish(); // put the word in the text
    void cancel(); // forget it, for another document

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    bool canStart(QChar c) const;
    void update();
    void place();
    int rowHeight() const;

    Editor *m_editor;
    Arabish m_arabish;
    bool m_on = false;
    QString m_latin;
    QStringList m_choices;
    int m_choice = 0;
    struct { QString latin, arabic; int end = -1; } m_last; // Backspace after a word reopens it
};
