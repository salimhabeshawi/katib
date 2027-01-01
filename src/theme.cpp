#include "theme.h"
#include <QApplication>
#include <QPalette>
#include <QStyleHints>

static const Theme kDark{ true,
    0x16181c, 0x1b1d22, 0x24272d, 0x2b2f37, 0x1c1f24, 0x2a2d34,
    0xe6e3dd, 0x9a9fa8, 0x646a74, 0x8fb8e8, 0x34496a, 0x5a4a1e, 0xf08a8a,
    0x1e2126, 0xd9dce1, 0xe58fb0, 0xa9cf8f, 0x737a85, 0x86c5da, 0xd9b27c, 0xf2a65e };
static const Theme kLight{ false,
    0xfdfdfc, 0xf5f5f3, 0xebebe8, 0xe2e4e8, 0xf6f6f4, 0xe4e4e0,
    0x22252a, 0x686d75, 0xa0a4ab, 0x2563ad, 0xcfe0f7, 0xf9e5a8, 0xb3261e,
    0xf3f3f1, 0x2d3138, 0xa8326a, 0x3f7324, 0x858a92, 0x1c6f8a, 0x8d5a10, 0xc8500a };
static const Theme *g_theme = &kDark;

const Theme &Theme::current() { return *g_theme; }

const Theme &Theme::dark() { return kDark; }

const Theme &Theme::paper()
{
    static const Theme t = [] { Theme p = kLight; p.page = Qt::white; return p; }();
    return t;
}

bool Theme::apply(ThemeChoice choice)
{
    const bool dark = choice == ThemeChoice::Dark
        || (choice == ThemeChoice::System && qApp->styleHints()->colorScheme() != Qt::ColorScheme::Light);
    const Theme *before = g_theme;
    static bool first = true;
    g_theme = dark ? &kDark : &kLight;
    if (!first && before == g_theme)
        return false;
    first = false;
    const Theme &t = *g_theme;

    QPalette p;
    p.setColor(QPalette::Window, t.page);
    p.setColor(QPalette::Base, t.page);
    p.setColor(QPalette::AlternateBase, t.panel);
    p.setColor(QPalette::Button, t.panel);
    p.setColor(QPalette::ToolTipBase, t.panel);
    for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText, QPalette::HighlightedText })
        p.setColor(role, t.text);
    p.setColor(QPalette::PlaceholderText, t.faint);
    p.setColor(QPalette::Highlight, t.selection);
    p.setColor(QPalette::Link, t.accent);
    p.setColor(QPalette::Mid, t.border);
    p.setColor(QPalette::Dark, t.border);
    p.setColor(QPalette::Light, t.hover);
    for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
        p.setColor(QPalette::Disabled, role, t.faint);
    qApp->setPalette(p);

    QString css = QStringLiteral(R"(
QToolTip { background: @panel; color: @text; border: 1px solid @border; padding: 4px 6px; }
#sidebar, #statusline { background: @panel; }
#sidebar QTreeWidget { background: @panel; border: none; outline: 0; }
#sidebar QTreeWidget::branch:selected:!has-children { background: @panel; }
#sidebar QTreeWidget::item { padding: 5px 6px; border-radius: 6px; color: @muted; }
#sidebar QTreeWidget::item:hover { background: @hover; }
#sidebar QTreeWidget::item:selected { background: @selected; color: @text; }
#projectname { color: @text; font-weight: 600; }
QToolButton { background: transparent; color: @muted; border: none; border-radius: 6px; padding: 3px 8px; }
QToolButton:hover, QToolButton:focus { background: @hover; color: @text; }
#statusline QLabel { color: @muted; }
#statusline QLabel[error="true"] { color: @error; }
#banner { background: @selected; }
QPushButton { background: @panel; color: @text; border: 1px solid @border; border-radius: 6px; padding: 5px 12px; }
QPushButton:hover, QPushButton:focus { background: @hover; }
QMenu { background: @panel; color: @text; border: 1px solid @border; padding: 4px; }
QMenu::item { padding: 6px 18px; border-radius: 5px; }
QMenu::item:selected { background: @hover; }
#palette { background: @panel; border: 1px solid @border; border-radius: 12px; }
#palette QLineEdit { background: transparent; border: none; padding: 8px 10px; font-size: 15px; }
#palette QListWidget { background: transparent; border: none; outline: 0; }
#palette QListWidget::item { padding: 7px 10px; border-radius: 6px; }
#palette QListWidget::item:selected { background: @selected; color: @text; }
#palette QLabel { color: @muted; padding: 2px 10px 6px 10px; }
#vimline { background: transparent; border: none; padding: 0; color: @text; }
#empty { color: @muted; }
QSplitter::handle { background: @border; }
QScrollBar { background: transparent; border: none; width: 10px; height: 10px; margin: 0; }
QScrollBar::handle { background: @border; border-radius: 4px; min-height: 32px; min-width: 32px; margin: 1px; }
QScrollBar::handle:hover { background: @faint; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
)");
    // Longer names first, so "@selected" is not read as "@select" plus text.
    const std::pair<const char16_t *, QColor> vars[] = {
        { u"@selected", t.selected }, { u"@border", t.border }, { u"@panel", t.panel }, { u"@hover", t.hover },
        { u"@muted", t.muted }, { u"@faint", t.faint }, { u"@error", t.error }, { u"@text", t.text } };
    for (const auto &[k, c] : vars)
        css.replace(QString::fromUtf16(k), c.name());
    qApp->setStyleSheet(css);
    return true;
}
