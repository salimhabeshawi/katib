#pragma once
#include <QSyntaxHighlighter>

class QTextBlock;

// Styles Markdown while it is being written.
class Highlighter : public QSyntaxHighlighter
{
public:
    explicit Highlighter(QTextDocument *document);
    void setBaseFont(const QFont &font); // also picks up theme changes; does not rehighlight

    static bool isFence(const QString &line);
    static bool isCode(const QTextBlock &block);        // fence lines included
    static bool isInsideFence(const QTextBlock &block); // between the fence lines
    static int codeLanguage(const QTextBlock &block);

protected:
    void highlightBlock(const QString &text) override;

private:
    // Block state while a fence is open. Holds the fence's character and length (it
    // only closes with a matching one), the language, and the lexer state.
    static constexpr int Open = 1 << 20;
    static constexpr int Math = 1 << 18; // between lines of $$, which count as code too
    static int pack(bool tilde, int length, int language, int lexer);
    static int languageOf(int state) { return (state >> 2) & 0xff; }

    void style(int start, int length, const QTextCharFormat &f);
    void formula(int start, int length);
    void inlineStyles(const QString &text, int from);

    QTextCharFormat m_syntax, m_quote, m_code, m_codeSpan, m_strong, m_emphasis, m_strike, m_marked, m_link, m_url;
    QTextCharFormat m_heading[6], m_token[5];
};
