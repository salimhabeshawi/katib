#pragma once
#include "pagelayout.h"
#include <QAbstractScrollArea>
#include <QTimer>

// Shows a document the way it will be exported.
class Preview : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit Preview(QWidget *parent = nullptr);

    void setText(const QString &source, Direction direction, const QString &folder);
    void setPage(const PageSetup &page);
    void setFontSize(int points); // the editor's; 13 shows the document at its real size
    void refreshTheme();

    double topLine() const;
    void scrollToLine(double line);  // puts it at the top
    void showLine(int line);         // scrolls only if it is out of sight
    bool scrollToAnchor(const QString &anchor);
    bool findText(const QString &text, bool backward = false);
    bool findNext(bool backward) { return findText(m_find, backward); }
    QString selectedText() const;
    void copy() const;
    void selectAll();
    void setVimKeys(bool on) { m_vimKeys = on; }
    const PageLayout &layout() { m_layout.layOut(); return m_layout; }

signals:
    void linkActivated(const QString &url);
    void editRequested();
    void zoomRequested(int steps);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private:
    double scale() const;  // screen pixels for each layout unit
    double left() const;   // of the text, in pixels
    QPointF toLayout(QPointF at) const;
    void reflow();
    void measure();
    void select(PageLayout::Spot from, PageLayout::Spot to);
    void ensureLaidOut(double y);

    PageLayout m_layout;
    Markdown::Block m_document;
    QString m_folder, m_find;
    PageSetup m_page;
    int m_fontSize = 13;
    PageLayout::Spot m_anchor, m_cursor;
    QPoint m_pressed;
    bool m_dirty = false, m_selecting = false, m_vimKeys = false;
    QTimer m_rest, m_autoScroll;
};
