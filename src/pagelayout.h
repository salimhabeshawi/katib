#pragma once
#include "markdown.h"
#include "mathtext.h"
#include <QHash>
#include <QImage>
#include <QPainterPath>
#include <QTextLayout>
#include <memory>
#include <vector>

struct Theme;

// Sets a Markdown document in type. The preview and the PDF both use this, at the same
// width and sizes, so every line breaks in the same place in both.
//
// Everything is measured in units of 1/8 point, without rounding to screen pixels.
class PageLayout
{
public:
    static constexpr double UnitsPerPoint = 8;

    struct Look
    {
        double width = 482;      // of the text, in points
        double pageHeight = 728; // no image is taller than this
        double fontSize = 12;
        QString family;          // empty for the built-in font
        const Theme *theme = nullptr;
        QString folder;          // where relative image paths start
        bool operator==(const Look &) const = default;
    };
    struct Spot // a place in the text
    {
        int part = -1, box = 0, offset = 0;
        auto operator<=>(const Spot &) const = default;
        bool isValid() const { return part >= 0; }
    };
    struct Page
    {
        double top, bottom;               // the stretch of the document it shows
        double headTop = 0, headBottom = 0; // a table header repeated above it
    };

    static void loadFonts();
    static QString defaultFamily();
    static QString codeFamily();

    // Keeps whatever did not change. Work happens in layOut().
    void setDocument(const Markdown::Block &document, const Look &look);
    bool layOut(int milliseconds = -1); // true when all is done; -1 for no time limit
    void layOutTo(double y);
    void layOutLine(int line);
    bool isDone() const { return m_done == int(m_parts.size()); }

    double width() const { return m_look.width * UnitsPerPoint; }
    double height() const;
    const Markdown::Block &document() const { return m_document; }

    void paint(QPainter &p, double top, double bottom) const { paint(p, top, bottom, Spot(), Spot()); }
    void paint(QPainter &p, double top, double bottom, Spot from, Spot to) const;
    QList<Page> pages(double pageHeight) const;

    double yOfLine(double line) const;
    double lineAt(double y) const;
    double yOfAnchor(const QString &anchor) const; // -1 if there is none
    struct Heading { int level; QString text, anchor; double y; };
    QList<Heading> headings() const;

    Spot spotAt(QPointF at) const;
    QString linkAt(QPointF at) const;
    Spot endSpot() const;
    std::pair<Spot, Spot> wordAt(Spot s) const;
    QString text(Spot from, Spot to) const;
    std::pair<Spot, Spot> find(const QString &text, Spot from, bool backward) const;
    QRectF rectOf(Spot s) const;

    // The size of an image in points, as asked for in HTML, or else 96 pixels to an inch.
    static QSizeF imageSize(const QImage &image, const Markdown::Target &target, QSizeF room);
    static QImage loadImage(const QString &url, const QString &folder);

private:
    struct Box // one paragraph's worth of text
    {
        std::unique_ptr<QTextLayout> layout;
        QPointF at;
        double height = 0;
        bool marker = false;   // list numbers and bullets cannot be selected
        int cell = 0;          // 1 inside a table row, 2 for its last cell
        QHash<int, QString> formulas; // the LaTeX of the ones in the text, for copying
    };
    struct Shape
    {
        enum Kind { Fill, Frame, Tick } kind;
        QRectF rect;
        QColor color;
        double radius = 0;
    };
    struct Picture { QRectF rect; QImage image; };
    struct Formula { QPointF baseline; std::shared_ptr<const MathText::Box> box; double scale; QColor color; };
    struct Unit { double top, bottom; bool keep; int table; }; // keep: no page break after it
    struct Head { double top, bottom; };
    struct Anchor { QString name; double y; int level; QString text; };
    struct Part // one block of the document
    {
        std::vector<Box> boxes;
        std::vector<Shape> shapes;
        std::vector<Picture> pictures;
        std::vector<Formula> formulas;
        std::vector<Unit> units;
        std::vector<Head> heads;
        std::vector<Anchor> anchors;
        std::vector<std::pair<int, double>> lines; // source line and y; lines count from the block's first
        double before = 0, after = 0, height = 0, y = 0;
        bool done = false;
    };
    class Setter;

    void place(int part);
    int partAt(double y) const;
    static QString copyText(const Box &box, int from, int to);

    Markdown::Block m_document;
    Look m_look;
    std::vector<std::shared_ptr<Part>> m_parts;
    int m_done = 0;
};
