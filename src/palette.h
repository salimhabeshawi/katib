#pragma once
#include <QFrame>
#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;

// The command palette. It also asks for short text, such as a file name.
class Palette : public QFrame
{
    Q_OBJECT
public:
    struct Item { QString text, hint; std::function<void()> run; QString also = {}; }; // `also` can be searched for too

    explicit Palette(QWidget *window);
    void choose(const QString &placeholder, QList<Item> items);
    // `accept` returns an error to show, or an empty string to close.
    void ask(const QString &label, const QString &value, std::function<QString(const QString &)> accept);
    void dismiss();

signals:
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void open();
    void place();
    void filter();
    void activate();

    QLineEdit *m_input;
    QListWidget *m_list;
    QLabel *m_label;
    QList<Item> m_items;
    std::function<QString(const QString &)> m_accept;
};
