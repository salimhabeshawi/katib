#include "preview.h"
#include "theme.h"
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>
#include <QUrl>

static constexpr int kTop = 44, kSide = 28;

Preview::Preview(QWidget *parent) : QAbstractScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    viewport()->setCursor(Qt::IBeamCursor);
    // A long document is set in short steps, so the window never waits for all of it.
    m_rest.setInterval(0);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if (m_layout.layOut(6))
            m_rest.stop();
        measure();
    });
    m_autoScroll.setInterval(30);
    connect(&m_autoScroll, &QTimer::timeout, this, [this] {
        const int y = viewport()->mapFromGlobal(QCursor::pos()).y();
        const int by = y < 0 ? y : qMax(0, y - viewport()->height());
        verticalScrollBar()->setValue(verticalScrollBar()->value() + by / 2);
        if (by)
            select(m_anchor, m_layout.spotAt(toLayout(viewport()->mapFromGlobal(QCursor::pos()))));
    });
}

double Preview::scale() const { return m_fontSize / 13. * logicalDpiY() / 72. / PageLayout::UnitsPerPoint; }
double Preview::left() const { return qMax(0., (viewport()->width() - m_layout.width() * scale()) / 2); }
QPointF Preview::toLayout(QPointF at) const { return QPointF(at.x() - left(), at.y() - kTop + verticalScrollBar()->value()) / scale(); }

void Preview::setText(const QString &source, Direction direction, const QString &folder)
{
    m_document = Markdown::parse(source, direction);
    m_folder = folder;
    m_anchor = m_cursor = {};
    reflow();
}

void Preview::setPage(const PageSetup &page)
{
    m_page = page;
    reflow();
}

void Preview::setFontSize(int points)
{
    if (m_fontSize == points)
        return;
    const double line = topLine();
    m_fontSize = points;
    reflow();
    scrollToLine(line);
}

void Preview::refreshTheme() { reflow(); }

// Sets the document again. Hidden previews wait until they are shown.
void Preview::reflow()
{
    m_dirty = !isVisible();
    if (m_dirty)
        return;
    PageLayout::loadFonts();
    PageLayout::Look look;
    const double points = scale() * PageLayout::UnitsPerPoint;
    look.width = qMin(m_page.textWidth(), qMax(120., (viewport()->width() - 2 * kSide) / points));
    look.pageHeight = m_page.textHeight();
    look.fontSize = m_page.fontSize;
    look.family = m_page.font;
    look.theme = &Theme::current();
    look.folder = m_folder;
    m_layout.setDocument(m_document, look);
    ensureLaidOut((verticalScrollBar()->value() + viewport()->height()) / scale());
    measure();
    if (!m_layout.isDone())
        m_rest.start();
    viewport()->update();
}

void Preview::ensureLaidOut(double y)
{
    m_layout.layOutTo(y);
    measure();
}

void Preview::measure()
{
    const double height = m_layout.height() * scale() + 2 * kTop;
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(40);
    verticalScrollBar()->setRange(0, qMax(0, int(height) - viewport()->height()));
}

void Preview::showEvent(QShowEvent *event)
{
    QAbstractScrollArea::showEvent(event);
    if (m_dirty)
        reflow();
}

void Preview::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    const double line = topLine();
    const double before = m_layout.width();
    reflow();
    if (m_layout.width() != before)
        scrollToLine(line);
}

double Preview::topLine() const { return m_layout.lineAt((verticalScrollBar()->value()) / scale()); }

void Preview::scrollToLine(double line)
{
    m_layout.layOutLine(int(line) + 1);
    const double y = m_layout.yOfLine(line);
    ensureLaidOut(y + viewport()->height() / scale());
    verticalScrollBar()->setValue(line <= 0 ? 0 : qRound(y * scale() + kTop - 12));
}

void Preview::showLine(int line)
{
    m_layout.layOutLine(line + 1);
    const double y = m_layout.yOfLine(line) * scale() + kTop;
    const int top = verticalScrollBar()->value(), height = viewport()->height();
    if (y >= top + 10 && y <= top + height - 60)
        return;
    ensureLaidOut((y + height) / scale());
    verticalScrollBar()->setValue(qRound(y - height / 3.));
}

bool Preview::scrollToAnchor(const QString &anchor)
{
    m_layout.layOut();
    measure();
    const double y = m_layout.yOfAnchor(anchor);
    if (y < 0)
        return false;
    verticalScrollBar()->setValue(qRound(y * scale() + kTop - 16));
    return true;
}

bool Preview::findText(const QString &text, bool backward)
{
    m_find = text;
    m_layout.layOut();
    measure();
    const PageLayout::Spot from = !m_anchor.isValid() ? m_layout.spotAt({ 0, verticalScrollBar()->value() / scale() })
        : backward ? qMin(m_anchor, m_cursor) : qMax(m_anchor, m_cursor);
    const auto [a, b] = m_layout.find(text, from, backward);
    if (!a.isValid())
        return false;
    select(a, b);
    const QRectF r = m_layout.rectOf(a);
    const double y = r.top() * scale() + kTop;
    const int top = verticalScrollBar()->value();
    if (y < top + 20 || y > top + viewport()->height() - 60)
        verticalScrollBar()->setValue(qRound(y - viewport()->height() / 3.));
    return true;
}

void Preview::select(PageLayout::Spot from, PageLayout::Spot to)
{
    m_anchor = from;
    m_cursor = to;
    viewport()->update();
}

QString Preview::selectedText() const { return m_layout.text(qMin(m_anchor, m_cursor), qMax(m_anchor, m_cursor)); }

void Preview::copy() const
{
    if (const QString s = selectedText(); !s.isEmpty())
        QApplication::clipboard()->setText(s);
}

void Preview::selectAll()
{
    m_layout.layOut();
    measure();
    select({ 0, 0, 0 }, m_layout.endSpot());
}

void Preview::paintEvent(QPaintEvent *event)
{
    QPainter p(viewport());
    p.fillRect(event->rect(), Theme::current().page);
    const double top = (event->rect().top() + verticalScrollBar()->value() - kTop) / scale();
    const double bottom = (event->rect().bottom() + 1 + verticalScrollBar()->value() - kTop) / scale();
    if (bottom > 0 && !m_layout.isDone())
        m_layout.layOutTo(bottom);
    p.translate(left(), kTop - verticalScrollBar()->value());
    p.scale(scale(), scale());
    const double more = m_page.fontSize * PageLayout::UnitsPerPoint; // whole lines at the edges
    m_layout.paint(p, top - more, bottom + more, qMin(m_anchor, m_cursor), qMax(m_anchor, m_cursor));
}

void Preview::keyPressEvent(QKeyEvent *e)
{
    QScrollBar *bar = verticalScrollBar();
    const auto by = [bar](int pixels) { bar->setValue(bar->value() + pixels); };
    const int page = viewport()->height() - 60;
    const bool plain = !(e->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier)), ctrl = e->modifiers() == Qt::ControlModifier;
    if (e->matches(QKeySequence::Copy))
        return copy();
    if (e->matches(QKeySequence::SelectAll))
        return selectAll();
    if (m_vimKeys && plain && !e->text().isEmpty()) {
        switch (e->text()[0].unicode()) {
        case 'j': return by(60);
        case 'k': return by(-60);
        case 'g': return bar->setValue(0);
        case 'G': m_layout.layOut(); measure(); return bar->setValue(bar->maximum());
        case 'n': return void(findNext(false));
        case 'N': return void(findNext(true));
        case 'i': return emit editRequested();
        case 'y': return copy();
        }
    }
    if (m_vimKeys && ctrl) {
        switch (e->key()) {
        case Qt::Key_D: return by(page / 2);
        case Qt::Key_U: return by(-page / 2);
        }
    }
    switch (e->key()) {
    case Qt::Key_Escape:
        if (m_anchor != m_cursor)
            return select({}, {});
        return emit editRequested();
    case Qt::Key_Space: return by(e->modifiers() & Qt::ShiftModifier ? -page : page);
    case Qt::Key_PageDown: return by(page);
    case Qt::Key_PageUp: return by(-page);
    case Qt::Key_Down: return by(60);
    case Qt::Key_Up: return by(-60);
    case Qt::Key_Home: return bar->setValue(0);
    case Qt::Key_End:
        m_layout.layOut();
        measure();
        return bar->setValue(bar->maximum());
    }
    QAbstractScrollArea::keyPressEvent(e);
}

void Preview::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_pressed = e->pos();
    m_selecting = true;
    const PageLayout::Spot s = m_layout.spotAt(toLayout(e->position()));
    select(e->modifiers() & Qt::ShiftModifier && m_anchor.isValid() ? m_anchor : s, s);
    m_autoScroll.start();
}

void Preview::mouseMoveEvent(QMouseEvent *e)
{
    if (m_selecting)
        return select(m_anchor, m_layout.spotAt(toLayout(e->position())));
    viewport()->setCursor(m_layout.linkAt(toLayout(e->position())).isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
}

void Preview::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_selecting = false;
    m_autoScroll.stop();
    if ((e->pos() - m_pressed).manhattanLength() >= QApplication::startDragDistance())
        return;
    if (const QString url = m_layout.linkAt(toLayout(e->position())); !url.isEmpty())
        emit linkActivated(url);
}

void Preview::mouseDoubleClickEvent(QMouseEvent *e)
{
    const auto [a, b] = m_layout.wordAt(m_layout.spotAt(toLayout(e->position())));
    select(a, b);
}

void Preview::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu menu(this);
    const QString link = m_layout.linkAt(toLayout(viewport()->mapFromGlobal(e->globalPos())));
    if (!link.isEmpty() && !link.startsWith(u'#'))
        menu.addAction(tr("Copy link"), this, [link] { QApplication::clipboard()->setText(link); });
    menu.addAction(tr("Copy"), this, &Preview::copy)->setEnabled(m_anchor != m_cursor);
    menu.addAction(tr("Select all"), this, &Preview::selectAll);
    menu.addSeparator();
    menu.addAction(tr("Edit"), this, &Preview::editRequested);
    menu.exec(e->globalPos());
}

void Preview::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        if (e->angleDelta().y())
            emit zoomRequested(e->angleDelta().y() > 0 ? 1 : -1);
        return;
    }
    QAbstractScrollArea::wheelEvent(e);
}

bool Preview::event(QEvent *e)
{
    // Keys of Vim's that are also shortcuts of the window.
    if (e->type() == QEvent::ShortcutOverride && m_vimKeys) {
        const auto *key = static_cast<QKeyEvent *>(e);
        if (key->modifiers() == Qt::ControlModifier && (key->key() == Qt::Key_D || key->key() == Qt::Key_U))
            e->accept();
    }
    return QAbstractScrollArea::event(e);
}
