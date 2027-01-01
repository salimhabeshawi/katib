#include "palette.h"
#include "theme.h"
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

static constexpr int kMostRows = 200;
static constexpr int kHint = Qt::UserRole + 1;

// Draws the shortcut at the far side of the row.
class RowDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::paint(p, option, index);
        p->setPen(Theme::current().muted);
        const bool rtl = option.direction == Qt::RightToLeft;
        p->drawText(option.rect.adjusted(12, 0, -12, 0), (rtl ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignAbsolute | Qt::AlignVCenter,
                    index.data(kHint).toString());
    }
};

Palette::Palette(QWidget *window) : QFrame(window)
{
    setObjectName(QStringLiteral("palette"));
    m_input = new QLineEdit;
    m_list = new QListWidget;
    m_label = new QLabel;
    m_label->setWordWrap(true);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(true);
    m_list->setItemDelegate(new RowDelegate(m_list));
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(8, 8, 8, 8);
    box->setSpacing(4);
    box->addWidget(m_input);
    box->addWidget(m_label);
    box->addWidget(m_list);
    hide();

    connect(m_input, &QLineEdit::textChanged, this, [this] { m_accept ? m_label->setVisible(!m_label->text().isEmpty()) : filter(); });
    connect(m_list, &QListWidget::itemClicked, this, [this] { activate(); });
    m_input->installEventFilter(this);
    window->installEventFilter(this);
}

void Palette::choose(const QString &placeholder, QList<Item> items)
{
    m_accept = nullptr;
    m_items = std::move(items);
    m_input->setPlaceholderText(placeholder);
    m_input->clear();
    m_label->hide();
    m_list->show();
    filter();
    open();
}

void Palette::ask(const QString &label, const QString &value, std::function<QString(const QString &)> accept)
{
    m_accept = std::move(accept);
    m_items.clear();
    m_list->hide();
    m_label->setText(label);
    m_label->show();
    m_input->setPlaceholderText({});
    m_input->setText(value);
    const qsizetype dot = value.lastIndexOf(u'.'); // the suffix rarely changes
    m_input->setSelection(0, int(dot > 0 ? dot : value.size()));
    open();
}

void Palette::open()
{
    place();
    show();
    raise();
    m_input->setFocus();
}

void Palette::dismiss()
{
    if (isHidden())
        return;
    hide();
    m_accept = nullptr;
    emit closed();
}

void Palette::place()
{
    const int width = qMin(560, parentWidget()->width() - 32);
    m_list->ensurePolished();
    m_input->ensurePolished();
    int height = m_input->sizeHint().height() + 24;
    if (m_accept)
        height += m_label->heightForWidth(width - 36) + 12;
    else if (m_list->count())
        height += qMin(m_list->count(), 10) * m_list->sizeHintForRow(0) + 2 * m_list->frameWidth();
    setGeometry((parentWidget()->width() - width) / 2, qMin(90, parentWidget()->height() / 8), width, height);
}

void Palette::filter()
{
    const QStringList words = m_input->text().split(u' ', Qt::SkipEmptyParts);
    m_list->clear();
    for (int i = 0; i < m_items.size() && m_list->count() < kMostRows; ++i) {
        const Item &item = m_items[i];
        bool match = true;
        for (const QString &w : words)
            match = match && (item.text.contains(w, Qt::CaseInsensitive) || item.also.contains(w, Qt::CaseInsensitive));
        if (!match)
            continue;
        auto *row = new QListWidgetItem(item.text, m_list);
        row->setData(kHint, item.hint);
        row->setData(Qt::UserRole, i);
    }
    m_list->setCurrentRow(0);
    place();
}

void Palette::activate()
{
    if (m_accept) {
        const auto accept = m_accept;
        const QString error = accept(m_input->text());
        if (error.isEmpty()) {
            dismiss();
        } else {
            m_label->setText(error);
            m_label->show();
            place();
        }
        return;
    }
    const QListWidgetItem *row = m_list->currentItem();
    if (!row)
        return;
    const auto run = m_items[row->data(Qt::UserRole).toInt()].run;
    dismiss();
    run(); // may open the palette again
}

bool Palette::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
        place();
    if (watched != m_input)
        return false;
    if (event->type() == QEvent::FocusOut && isVisible() && static_cast<QFocusEvent *>(event)->reason() == Qt::MouseFocusReason)
        dismiss();
    if (event->type() != QEvent::KeyPress)
        return false;
    switch (static_cast<QKeyEvent *>(event)->key()) {
    case Qt::Key_Escape: dismiss(); return true;
    case Qt::Key_Return: case Qt::Key_Enter: activate(); return true;
    case Qt::Key_Down: m_list->setCurrentRow(qMin(m_list->count() - 1, m_list->currentRow() + 1)); return true;
    case Qt::Key_Up: m_list->setCurrentRow(qMax(0, m_list->currentRow() - 1)); return true;
    default: return false;
    }
}
