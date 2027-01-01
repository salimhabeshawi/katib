#include "mainwindow.h"
#include "composer.h"
#include "editor.h"
#include "export.h"
#include "language.h"
#include "marks.h"
#include "pagelayout.h"
#include "palette.h"
#include "preview.h"
#include "project.h"
#include "spelling.h"
#include "theme.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleHints>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

static QString absolute(const QString &path) { return QDir::cleanPath(QFileInfo(path).absoluteFilePath()); }

MainWindow::MainWindow(const Settings &settings, QWidget *parent) : QMainWindow(parent), m_settings(settings)
{
    m_pool.setMaxThreadCount(1);
    Theme::apply(m_settings.theme);
    Language::apply(m_settings.language);
    buildUi();
    buildActions();

    const auto once = [this](QTimer &t, int ms, void (MainWindow::*f)()) {
        t.setSingleShot(true);
        t.setInterval(ms);
        connect(&t, &QTimer::timeout, this, f);
    };
    once(m_scanTimer, 300, &MainWindow::scan);
    once(m_wordTimer, 150, &MainWindow::updateStatus);
    once(m_messageTimer, 4000, &MainWindow::updateStatus);
    once(m_previewTimer, 40, &MainWindow::updatePreviews);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(350);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { saveNow(); });

    connect(m_editor, &QPlainTextEdit::textChanged, this, [this] {
        if (m_loading)
            return;
        if (!m_file.path().isEmpty())
            m_saveTimer.start();
        m_wordTimer.start();
        if (m_live)
            m_previewTimer.start();
    });
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::updateDirection);
    connect(m_editor, &Editor::zoomRequested, this, &MainWindow::zoom);
    connect(m_editor->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (m_live && !m_loading)
            m_live->scrollToLine(m_editor->visibleLines().first);
    });
    connect(m_editor->vim(), &Vim::changed, this, &MainWindow::updateDirection);
    Vim *vim = m_editor->vim();
    vim->setHasCommandLine(true);
    vim->currentFile = [this] { return m_file.path(); };
    connect(vim, &Vim::message, this, &MainWindow::showMessage);
    connect(vim, &Vim::spelling, this, [this](const QString &key) {
        if (key == u"]s" || key == u"[s") {
            if (!m_editor->findMistake(key[0] == u'[').isValid())
                showMessage(tr("No spelling mistakes"));
            return;
        }
        const Editor::Mistake m = m_editor->mistakeAt(m_editor->textCursor().position());
        if (key == u"z=")
            QTimer::singleShot(0, this, [this, m] { offerCorrections(m); });
        else if (m.isValid())
            m_spelling->addWord(m.word);
    });
    connect(vim, &Vim::fileCommand, this, &MainWindow::vimFileCommand);
    connect(vim, &Vim::lineOpened, this, [this](QChar kind, const QString &text) {
        m_vimHistory = 0;
        m_vimPrompt->setText(kind);
        m_vimLine->setText(text);
        m_fileLabel->hide();
        m_vimPrompt->show();
        m_vimLine->show();
        m_vimLine->setFocus();
    });
    connect(m_vimLine, &QLineEdit::textEdited, vim, &Vim::lineEdited);
    connect(vim, &Vim::listing, this, [this](const QString &title, const QStringList &rows) {
        QList<Palette::Item> items;
        for (const QString &row : rows)
            items << Palette::Item{ row, {}, [] {} };
        // After the command line has closed and given the focus back.
        QTimer::singleShot(0, this, [this, title, items] { m_palette->choose(title, items); });
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        // Editors often save by replacing the file, so give that a moment to finish.
        QTimer::singleShot(80, this, [this] { checkDisk(); watch(); });
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_scanTimer.start(); });
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { setTheme(m_settings.theme); });

    m_editor->setFontSize(m_settings.fontSize);
    m_editor->setDirection(m_settings.defaultDirection);
    m_editor->vim()->setEnabled(m_settings.vimMode);
    m_preview->setVimKeys(m_settings.vimMode);
    loadVimSettings();
    applyWriting();
    m_sidebar->hide(); // until a folder is open
    if (m_settings.geometry.isEmpty() || !restoreGeometry(m_settings.geometry))
        resize(1180, 780);
    closeFile();
}

MainWindow::~MainWindow() { delete m_live; }

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("Katib"));
    setWindowIcon(QIcon(QStringLiteral(":/katib.png")));

    m_sidebar = new QWidget;
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    m_projectName = new QLabel;
    m_projectName->setObjectName(QStringLiteral("projectname"));
    m_projectName->setTextFormat(Qt::PlainText);
    m_projectName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *add = new QToolButton;
    add->setText(QStringLiteral("+"));
    say([add] { add->setToolTip(tr("New file")); });
    connect(add, &QToolButton::clicked, this, &MainWindow::askNewFile);
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setIndentation(14);
    m_tree->setUniformRowHeights(true);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setTextElideMode(Qt::ElideMiddle);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::treeMenu);
    const auto activate = [this](QTreeWidgetItem *item) {
        const QString path = item->data(0, Qt::UserRole).toString();
        if (!path.isEmpty() && path != m_file.path() && !openFile(path))
            selectInTree();
    };
    connect(m_tree, &QTreeWidget::itemClicked, this, activate);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this, activate](QTreeWidgetItem *item) {
        activate(item);
        if (!item->data(0, Qt::UserRole).toString().isEmpty())
            m_editor->setFocus();
    });
    auto *head = new QHBoxLayout;
    head->setContentsMargins(8, 0, 0, 0);
    head->addWidget(m_projectName, 1);
    head->addWidget(add);
    auto *side = new QVBoxLayout(m_sidebar);
    side->setContentsMargins(8, 10, 8, 8);
    side->setSpacing(8);
    side->addLayout(head);
    side->addWidget(m_tree, 1);

    m_banner = new QWidget;
    m_banner->setObjectName(QStringLiteral("banner"));
    m_banner->setAttribute(Qt::WA_StyledBackground);
    m_bannerText = new QLabel;
    m_bannerText->setWordWrap(true);
    m_bannerText->setTextFormat(Qt::PlainText);
    auto *bar = new QHBoxLayout(m_banner);
    bar->setContentsMargins(16, 8, 12, 8);
    bar->addWidget(m_bannerText, 1);
    for (int i : { 0, 1 }) {
        bar->addWidget(m_bannerButtons[i] = new QPushButton);
        connect(m_bannerButtons[i], &QPushButton::clicked, this, [this, i] {
            const auto run = i ? m_onB : m_onA;
            hideBanner();
            if (run)
                run();
        });
    }
    m_banner->hide();

    m_editor = new Editor;
    m_composer = new Composer(m_editor, m_settings.folder());
    m_editor->setComposer(m_composer);
    say([this] { m_editor->setPlaceholderText(tr("Start writing…")); });
    auto *empty = new QWidget;
    auto *hint = new QLabel;
    say([hint] { hint->setText(tr("Open a folder of Markdown files, or start a new one.")); });
    hint->setObjectName(QStringLiteral("empty"));
    hint->setAlignment(Qt::AlignCenter);
    hint->setWordWrap(true);
    auto *openButton = new QPushButton;
    say([openButton] { openButton->setText(tr("Open folder")); });
    connect(openButton, &QPushButton::clicked, this, &MainWindow::chooseFolder);
    auto *newButton = new QPushButton;
    say([newButton] { newButton->setText(tr("New file")); });
    connect(newButton, &QPushButton::clicked, this, &MainWindow::askNewFile);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(openButton);
    buttons->addWidget(newButton);
    buttons->addStretch();
    auto *centre = new QVBoxLayout(empty);
    centre->addStretch();
    centre->addWidget(hint);
    centre->addSpacing(12);
    centre->addLayout(buttons);
    centre->addStretch();
    m_stack = new QStackedWidget;
    m_stack->addWidget(empty);
    m_stack->addWidget(m_editor);
    m_preview = makePreview(nullptr);
    m_stack->addWidget(m_preview);

    auto *status = new QWidget;
    status->setObjectName(QStringLiteral("statusline"));
    m_modeLabel = new QLabel;
    m_fileLabel = new QLabel;
    // Not by the direction of the names in them.
    say([this] {
        for (QLabel *l : { m_fileLabel, m_projectName })
            l->setAlignment((QGuiApplication::isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute | Qt::AlignVCenter);
    });
    m_fileLabel->setTextFormat(Qt::PlainText);
    m_fileLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_words = new QLabel;
    m_directionButton = new QToolButton;
    say([this] { m_directionButton->setToolTip(tr("Text direction (Ctrl+Alt+D)")); });
    connect(m_directionButton, &QToolButton::clicked, this, &MainWindow::cycleDirection);
    auto *menu = new QToolButton;
    menu->setText(QStringLiteral("⋯"));
    say([menu] { menu->setToolTip(tr("Commands and files (Ctrl+Shift+P)")); });
    connect(menu, &QToolButton::clicked, this, &MainWindow::showPalette);
    for (QToolButton *b : { m_directionButton, menu, add })
        b->setFocusPolicy(Qt::TabFocus);
    auto *line = new QHBoxLayout(status);
    line->setContentsMargins(12, 3, 6, 3);
    line->setSpacing(12);
    line->addWidget(m_modeLabel);
    m_vimPrompt = new QLabel;
    m_vimLine = new QLineEdit;
    m_vimLine->setObjectName(QStringLiteral("vimline"));
    m_vimLine->installEventFilter(this);
    m_vimPrompt->hide();
    m_vimLine->hide();
    line->addWidget(m_vimPrompt);
    line->addWidget(m_vimLine, 1);
    line->addWidget(m_fileLabel, 1);
    m_latinLabel = new QLabel(QStringLiteral("Latin → عربي"));
    line->addWidget(m_latinLabel);
    line->addWidget(m_words);
    line->addWidget(m_directionButton);
    line->addWidget(menu);

    auto *main = new QWidget;
    auto *column = new QVBoxLayout(main);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_banner);
    column->addWidget(m_stack, 1);
    column->addWidget(status);
    auto *split = new QSplitter;
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    split->addWidget(m_sidebar);
    split->addWidget(main);
    split->setStretchFactor(1, 1);
    split->setSizes({ 230, 950 });
    m_sidebar->setMinimumWidth(150);
    main->setMinimumWidth(320);
    setCentralWidget(split);

    m_palette = new Palette(this);
    connect(m_palette, &Palette::closed, this, [this] {
        if (m_stack->currentIndex())
            m_stack->currentWidget()->setFocus();
    });
}

QAction *MainWindow::addCommand(const char *text, const QList<QKeySequence> &keys, std::function<void()> run)
{
    auto *a = new QAction(this);
    a->setData(QString::fromUtf8(text));
    say([a, text] { a->setText(tr(text)); });
    a->setShortcuts(keys);
    connect(a, &QAction::triggered, this, std::move(run));
    addAction(a);
    m_commands << a;
    return a;
}

void MainWindow::buildActions()
{
    const auto key = [](const char *s) { return QKeySequence(QString::fromLatin1(s)); };
    addCommand(QT_TR_NOOP("New file"), { key("Ctrl+N") }, [this] { askNewFile(); });
    addCommand(QT_TR_NOOP("Open or create folder"), { key("Ctrl+O"), key("Ctrl+Shift+O") }, [this] { chooseFolder(); });
    addCommand(QT_TR_NOOP("Save now"), { key("Ctrl+S") }, [this] {
        if (!m_file.path().isEmpty() && saveNow())
            showMessage(tr("Saved"));
    });
    addCommand(QT_TR_NOOP("Rename file"), { key("F2") }, [this] {
        const QString path = m_tree->hasFocus() && !treePath().isEmpty() ? treePath() : m_file.path();
        if (!path.isEmpty())
            askRename(path);
    });
    // Only while the file list has the focus: Delete must never remove a file mid-sentence.
    auto *del = new QAction(m_tree);
    say([del] { del->setText(tr("Delete file")); });
    del->setShortcut(key("Del"));
    del->setShortcutContext(Qt::WidgetShortcut);
    connect(del, &QAction::triggered, this, [this] { if (!treePath().isEmpty()) confirmDelete(treePath()); });
    m_tree->addAction(del);
    addCommand(QT_TR_NOOP("Move file to trash"), {}, [this] { if (!m_file.path().isEmpty()) confirmDelete(m_file.path()); });
    addCommand(QT_TR_NOOP("Find"), { key("Ctrl+F") }, [this] { showFind(); });
    addCommand(QT_TR_NOOP("Find next"), { key("F3") }, [this] { isPreviewing() ? m_preview->findNext(false) : m_editor->findNext(false); });
    addCommand(QT_TR_NOOP("Find previous"), { key("Shift+F3") }, [this] { isPreviewing() ? m_preview->findNext(true) : m_editor->findNext(true); });
    addCommand(QT_TR_NOOP("Preview"), { key("Ctrl+P") }, [this] { togglePreview(); });
    addCommand(QT_TR_NOOP("Preview in its own window"), { key("Ctrl+Alt+P") }, [this] { togglePreviewWindow(); });
    addCommand(QT_TR_NOOP("Export as PDF"), { key("Ctrl+Shift+E") }, [this] { askExport(QStringLiteral("pdf")); });
    addCommand(QT_TR_NOOP("Export as Word"), {}, [this] { askExport(QStringLiteral("docx")); });
    addCommand(QT_TR_NOOP("Export as HTML"), {}, [this] { askExport(QStringLiteral("html")); });
    addCommand(QT_TR_NOOP("Page: margins"), {}, [this] {
        static constexpr int margins[] = { 13, 20, 30 };
        choosePage(tr("Margins"), { tr("Narrow"), tr("Normal"), tr("Wide") }, int(std::find(std::begin(margins), std::end(margins), m_settings.page.margin) - margins), [this](int i) {
            PageSetup p = m_settings.page;
            p.margin = margins[i];
            setPage(p);
        });
    });
    addCommand(QT_TR_NOOP("Page: text size"), {}, [this] {
        QStringList sizes;
        for (int s = 9; s <= 18; ++s)
            sizes << tr("%1 points").arg(s);
        choosePage(tr("Text size"), sizes, m_settings.page.fontSize - 9, [this](int i) {
            PageSetup p = m_settings.page;
            p.fontSize = i + 9;
            setPage(p);
        });
    });
    addCommand(QT_TR_NOOP("Page: font"), {}, [this] {
        QStringList fonts = QFontDatabase::families(QFontDatabase::Arabic);
        fonts.removeIf([](const QString &f) { return QFontDatabase::isPrivateFamily(f) || f == PageLayout::defaultFamily(); });
        fonts.prepend(PageLayout::defaultFamily());
        choosePage(tr("Font"), fonts, qMax(0, int(fonts.indexOf(m_settings.page.font))), [this, fonts](int i) {
            PageSetup p = m_settings.page;
            p.font = i ? fonts[i] : QString();
            setPage(p);
        });
    });
    addCommand(QT_TR_NOOP("Page: numbers on or off"), {}, [this] {
        PageSetup p = m_settings.page;
        p.numbers = !p.numbers;
        setPage(p);
        showMessage(p.numbers ? tr("Pages will be numbered") : tr("Pages will not be numbered"));
    });
    addCommand(QT_TR_NOOP("Show or hide sidebar"), { key("Ctrl+B") }, [this] {
        m_settings.sidebarVisible = !m_settings.sidebarVisible;
        m_sidebar->setVisible(m_settings.sidebarVisible && !m_project.isEmpty());
        persist();
    });
    addCommand(QT_TR_NOOP("Change text direction"), { key("Ctrl+Alt+D") }, [this] { cycleDirection(); });
    addCommand(QT_TR_NOOP("Type Arabic with Latin letters"), { key("Ctrl+Shift+A") }, [this] {
        m_settings.latinToArabic = !m_settings.latinToArabic;
        applyWriting();
        persist();
        showMessage(m_settings.latinToArabic ? tr("Latin letters now give Arabic") : tr("Latin letters stay Latin"));
    });
    addCommand(QT_TR_NOOP("Next spelling mistake"), { key("F7") }, [this] {
        if (!m_settings.spelling) {
            m_settings.spelling = true;
            applyWriting();
            persist();
        }
        if (!isPreviewing() && !m_file.path().isEmpty())
            offerCorrections(m_editor->findMistake(false));
    });
    addCommand(QT_TR_NOOP("Spellcheck on or off"), {}, [this] {
        m_settings.spelling = !m_settings.spelling;
        applyWriting();
        persist();
        showMessage(m_settings.spelling ? tr("Spellcheck is on") : tr("Spellcheck is off"));
    });
    addCommand(QT_TR_NOOP("Colour vowel marks on or off"), {}, [this] {
        m_settings.colourMarks = !m_settings.colourMarks;
        applyWriting();
        persist();
    });
    addCommand(QT_TR_NOOP("Remove vowel marks"), {}, [this] {
        if (isPreviewing() || m_file.path().isEmpty())
            return;
        m_editor->finishComposing();
        const QTextCursor c = m_editor->textCursor();
        const int n = c.hasSelection() ? Marks::remove(m_editor->document(), c.selectionStart(), c.selectionEnd())
                                       : Marks::remove(m_editor->document(), 0, m_editor->document()->characterCount() - 1);
        showMessage(n ? tr("Vowel marks removed: %1").arg(n) : tr("No vowel marks here"));
    });
    addCommand(QT_TR_NOOP("Join letters while typing on or off"), {}, [this] {
        m_settings.joinWhileTyping = !m_settings.joinWhileTyping;
        applyWriting();
        persist();
        showMessage(m_settings.joinWhileTyping ? tr("Letters join while you type") : tr("Letters join as usual"));
    });
    addCommand(QT_TR_NOOP("Vim mode"), { key("Ctrl+Alt+V") }, [this] {
        m_settings.vimMode = !m_settings.vimMode;
        m_editor->vim()->setEnabled(m_settings.vimMode);
        m_preview->setVimKeys(m_settings.vimMode);
        loadVimSettings();
        m_editor->refreshNumbers();
        persist();
    });
    addCommand(QT_TR_NOOP("Theme: follow system"), {}, [this] { setTheme(ThemeChoice::System); });
    addCommand(QT_TR_NOOP("Theme: light"), {}, [this] { setTheme(ThemeChoice::Light); });
    addCommand(QT_TR_NOOP("Theme: dark"), {}, [this] { setTheme(ThemeChoice::Dark); });
    addCommand(QT_TR_NOOP("Language: follow system"), {}, [this] { setLanguage({}); });
    addCommand(QT_TR_NOOP("Language: English"), {}, [this] { setLanguage(QStringLiteral("en")); });
    addCommand(QT_TR_NOOP("Language: Arabic (العربية)"), {}, [this] { setLanguage(QStringLiteral("ar")); });
    addCommand(QT_TR_NOOP("Larger text"), { key("Ctrl++"), key("Ctrl+=") }, [this] { zoom(1); });
    addCommand(QT_TR_NOOP("Smaller text"), { key("Ctrl+-") }, [this] { zoom(-1); });
    addCommand(QT_TR_NOOP("Default text size"), { key("Ctrl+0") }, [this] { zoom(0); });
    addCommand(QT_TR_NOOP("Fullscreen"), { key("F11") }, [this] { setWindowState(windowState() ^ Qt::WindowFullScreen); });
    addCommand(QT_TR_NOOP("Quit"), { key("Ctrl+Q") }, [this] { close(); });

    auto *palette = new QAction(this);
    palette->setShortcut(key("Ctrl+Shift+P"));
    connect(palette, &QAction::triggered, this, &MainWindow::showPalette);
    addAction(palette);
}

// Projects

void MainWindow::restoreSession()
{
    const QString project = m_settings.lastProject, file = m_settings.lastFile;
    if (!project.isEmpty() && QFileInfo(project).isDir())
        openProject(project, file);
    else if (!file.isEmpty() && QFileInfo(file).isFile())
        openPath(file);
}

void MainWindow::openPath(const QString &path)
{
    const QFileInfo info(path);
    if (info.isDir())
        openProject(path);
    else if (info.isFile())
        openProject(info.absolutePath(), path);
    else
        showMessage(tr("%1 was not found.").arg(path), true);
}

void MainWindow::openProject(const QString &folder, const QString &file)
{
    if (!saveNow())
        return;
    const QString root = absolute(folder);
    if (root != m_project) {
        m_project = root;
        m_files.clear();
        m_tree->clear();
        closeFile();
    }
    const QString name = QDir(root).dirName();
    m_projectName->setText(name.isEmpty() ? root : name);
    m_projectName->setToolTip(root);
    m_sidebar->setVisible(m_settings.sidebarVisible);
    if (!file.isEmpty() && QFileInfo(file).isFile())
        openFile(file);
    persist();
    scan();
}

// Lists files on another thread, so a large folder never delays the window.
void MainWindow::scan()
{
    if (m_project.isEmpty())
        return;
    const int id = ++m_scanId;
    m_pool.start([this, id, root = m_project] {
        const QStringList files = Project::listFiles(root);
        QMetaObject::invokeMethod(this, [this, id, files] { if (id == m_scanId) fillTree(files); }, Qt::QueuedConnection);
    });
}

void MainWindow::waitForScan()
{
    m_pool.waitForDone();
    QCoreApplication::sendPostedEvents(this);
}

void MainWindow::fillTree(const QStringList &files)
{
    if (files == m_files && m_tree->topLevelItemCount())
        return;
    const bool first = m_files.isEmpty();
    m_files = files;
    QSet<QString> collapsed;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->childCount() && !(*it)->isExpanded())
            collapsed.insert((*it)->data(0, Qt::UserRole + 1).toString());
    m_tree->setUpdatesEnabled(false);
    m_tree->clear();
    QHash<QString, QTreeWidgetItem *> folders;
    const std::function<QTreeWidgetItem *(const QString &)> folder = [&](const QString &path) -> QTreeWidgetItem * {
        if (path.isEmpty())
            return m_tree->invisibleRootItem();
        if (auto *known = folders.value(path))
            return known;
        const qsizetype slash = path.lastIndexOf(u'/');
        auto *item = new QTreeWidgetItem(folder(slash < 0 ? QString() : path.left(slash)), { path.sliced(slash + 1) });
        item->setData(0, Qt::UserRole + 1, path);
        folders.insert(path, item);
        return item;
    };
    const QDir root(m_project);
    for (const QString &f : files) {
        const QString relative = root.relativeFilePath(f);
        const qsizetype slash = relative.lastIndexOf(u'/');
        auto *item = new QTreeWidgetItem(folder(slash < 0 ? QString() : relative.left(slash)), { relative.sliced(slash + 1) });
        item->setData(0, Qt::UserRole, f);
        item->setToolTip(0, relative);
    }
    for (auto it = folders.cbegin(); it != folders.cend(); ++it)
        it.value()->setExpanded(!collapsed.contains(it.key()));
    m_tree->setUpdatesEnabled(true);
    if (first && m_file.path().isEmpty() && !files.isEmpty())
        openFile(files.first());
    selectInTree();
    watch();
}

void MainWindow::selectInTree()
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if (!m_file.path().isEmpty() && (*it)->data(0, Qt::UserRole).toString() == m_file.path()) {
            m_tree->setCurrentItem(*it);
            return;
        }
    }
    m_tree->setCurrentItem(nullptr);
}

QString MainWindow::treePath() const
{
    return m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
}

void MainWindow::watch()
{
    const QStringList old = m_watcher.files() + m_watcher.directories();
    QSet<QString> want;
    if (!m_file.path().isEmpty())
        want.insert(m_file.path());
    if (!m_project.isEmpty())
        want.insert(m_project);
    for (const QString &f : m_files)
        if (want.size() < 256) // the system limits how many folders can be watched
            want.insert(QFileInfo(f).path());
    QStringList drop;
    for (const QString &p : old)
        if (!want.remove(p))
            drop << p;
    if (!drop.isEmpty())
        m_watcher.removePaths(drop);
    want.removeIf([](const QString &p) { return !QFileInfo::exists(p); });
    if (!want.isEmpty())
        m_watcher.addPaths(QStringList(want.cbegin(), want.cend()));
}

// Files

bool MainWindow::openFile(const QString &path)
{
    m_editor->finishComposing();
    if (!saveNow())
        return false;
    DocumentFile next;
    QString error;
    const QString target = absolute(path);
    if (!next.load(target, &error)) {
        showMessage(tr("Could not open %1: %2").arg(QFileInfo(target).fileName(), error), true);
        return false;
    }
    if (!m_file.path().isEmpty() && m_file.path() != target)
        m_previousFile = m_file.path();
    m_file = next;
    hideBanner();
    loadText(false);
    m_editor->setDirection(m_settings.directionFor(target));
    if (!isPreviewing())
        m_stack->setCurrentIndex(1);
    m_stack->currentWidget()->setFocus();
    updatePreviews();
    selectInTree();
    watch();
    updateStatus();
    updateDirection();
    persist();
    return true;
}

void MainWindow::loadText(bool keepUndo)
{
    m_loading = true;
    if (keepUndo)
        m_editor->replaceText(m_file.text());
    else
        m_editor->openText(m_file.text());
    m_loading = false;
    m_saveTimer.stop();
    if (keepUndo)
        updatePreviews();
}

void MainWindow::closeFile()
{
    m_file.clear();
    hideBanner();
    loadText(false);
    m_stack->setCurrentIndex(0);
    updatePreviews();
    updateStatus();
    updateDirection();
}

bool MainWindow::saveNow()
{
    m_saveTimer.stop();
    if (m_file.path().isEmpty())
        return true;
    const QString text = m_editor->text();
    if (text == m_file.text())
        return true;
    if (!m_file.exists() || m_file.changedOnDisk()) {
        checkDisk();
        return false;
    }
    QString error;
    if (m_file.save(text, &error)) {
        hideBanner();
        return true;
    }
    showBanner(tr("Could not save %1: %2").arg(QFileInfo(m_file.path()).fileName(), error),
               tr("Try again"), [this] { saveNow(); }, {}, {});
    return false;
}

void MainWindow::checkDisk()
{
    if (m_file.path().isEmpty())
        return;
    const QString name = QFileInfo(m_file.path()).fileName();
    const auto keepMine = [this] {
        QString error;
        if (m_file.save(m_editor->text(), &error))
            m_scanTimer.start();
        else
            showMessage(error, true);
        watch();
    };
    if (!m_file.exists()) {
        showBanner(tr("%1 was deleted or moved by another program.").arg(name), tr("Save it again"), keepMine,
                   tr("Close it"), [this] { closeFile(); persist(); });
        return;
    }
    if (!m_file.changedOnDisk())
        return;
    const auto takeTheirs = [this] {
        QString error;
        if (m_file.load(QString(m_file.path()), &error))
            loadText(true);
        else
            showMessage(error, true);
        updateStatus();
    };
    if (m_editor->text() == m_file.text()) {
        takeTheirs();
        showMessage(tr("Reloaded: the file changed on disk"));
        return;
    }
    m_saveTimer.stop();
    showBanner(tr("%1 was changed by another program, and you have unsaved changes.").arg(name),
               tr("Keep my version"), keepMine, tr("Use the other version"), takeTheirs);
}

QString MainWindow::createFile(const QString &name)
{
    const QString path = Project::resolve(m_project, name);
    if (path.isEmpty())
        return tr("Enter a file name inside this folder.");
    if (QFileInfo::exists(path))
        return tr("A file with that name already exists.");
    if (!QDir().mkpath(QFileInfo(path).path()))
        return tr("Could not create the folder.");
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return f.errorString();
    f.close();
    openFile(path);
    scan();
    return {};
}

QString MainWindow::renameFile(const QString &path, const QString &name)
{
    const QString target = Project::resolve(m_project, name);
    if (target.isEmpty())
        return tr("Enter a file name inside this folder.");
    if (target == path)
        return {};
    // Changing only the case is fine, also where the disk ignores case.
    if (QFileInfo::exists(target) && target.compare(path, Qt::CaseInsensitive))
        return tr("A file with that name already exists.");
    if (path == m_file.path() && !saveNow())
        return tr("Save the current changes first.");
    if (!QDir().mkpath(QFileInfo(target).path()))
        return tr("Could not create the folder.");
    QFile f(path);
    if (!f.rename(target))
        return f.errorString();
    m_settings.moveFile(path, target);
    if (path == m_file.path())
        m_file.setPath(target);
    watch();
    updateStatus();
    persist();
    scan();
    return {};
}

bool MainWindow::deleteFile(const QString &path)
{
    if (path == m_file.path())
        m_saveTimer.stop();
    QFile f(path);
    if (!f.moveToTrash()) {
        showMessage(tr("Could not move the file to the trash: %1").arg(f.errorString()), true);
        return false;
    }
    m_settings.forgetFile(path);
    if (path == m_file.path())
        closeFile();
    persist();
    scan();
    return true;
}

// Preview and export

bool MainWindow::isPreviewing() const { return m_stack->currentWidget() == m_preview; }

Preview *MainWindow::makePreview(QWidget *parent)
{
    auto *p = new Preview(parent);
    p->setPage(m_settings.page);
    p->setFontSize(m_settings.fontSize);
    p->setVimKeys(m_settings.vimMode);
    connect(p, &Preview::zoomRequested, this, &MainWindow::zoom);
    connect(p, &Preview::linkActivated, this, [this, p](const QString &url) { openLink(p, url); });
    connect(p, &Preview::editRequested, this, [this] {
        if (isPreviewing())
            togglePreview();
        activateWindow();
        m_editor->setFocus();
    });
    return p;
}

void MainWindow::togglePreview()
{
    if (m_file.path().isEmpty())
        return;
    if (!isPreviewing()) {
        m_editor->finishComposing();
        m_stack->setCurrentWidget(m_preview);
        updatePreviews();
        m_previewLine = m_editor->visibleLines().first;
        m_preview->scrollToLine(m_previewLine);
        m_previewLine = m_preview->topLine();
        m_preview->setFocus();
    } else {
        // Carry on editing where the reading stopped.
        const double line = m_preview->topLine();
        m_stack->setCurrentWidget(m_editor);
        if (qAbs(line - m_previewLine) > 1) {
            QTextCursor c(m_editor->document()->findBlockByNumber(qBound(0, qRound(line), m_editor->blockCount() - 1)));
            m_editor->setTextCursor(c);
            m_editor->scrollCursorTo(0);
        }
        m_editor->setFocus();
    }
    updateDirection();
}

void MainWindow::togglePreviewWindow()
{
    if (m_live) {
        m_live->close();
        return;
    }
    m_live = makePreview(nullptr);
    m_live->setAttribute(Qt::WA_DeleteOnClose);
    m_live->setAttribute(Qt::WA_QuitOnClose, false);
    m_live->setWindowIcon(windowIcon());
    m_live->resize(760, 900);
    connect(m_live, &QObject::destroyed, this, [this] { m_live = nullptr; });
    // The same keys close it again from either window.
    auto *close = new QAction(m_live);
    close->setShortcuts({ QKeySequence(QStringLiteral("Ctrl+Alt+P")), QKeySequence(QStringLiteral("Ctrl+W")) });
    connect(close, &QAction::triggered, m_live, &QWidget::close);
    m_live->addAction(close);
    updateStatus();
    m_live->show();
    updatePreviews();
    m_live->scrollToLine(m_editor->visibleLines().first);
}

void MainWindow::updatePreviews()
{
    m_previewTimer.stop();
    if (!m_live && !isPreviewing())
        return;
    QElapsedTimer clock;
    clock.start();
    const QString folder = QFileInfo(m_file.path()).path();
    for (Preview *p : { isPreviewing() ? m_preview : nullptr, m_live })
        if (p)
            p->setText(m_editor->text(), m_editor->direction(), folder);
    if (m_live)
        m_live->showLine(m_editor->textCursor().blockNumber());
    // In a very long document, wait for a longer pause in the typing.
    m_previewTimer.setInterval(qMax(40, int(clock.elapsed()) * 4));
}

void MainWindow::openLink(Preview *from, const QString &url)
{
    if (url.startsWith(u'#')) {
        from->scrollToAnchor(QUrl::fromPercentEncoding(url.sliced(1).toLatin1()));
        return;
    }
    const QUrl link(url);
    if (link.scheme() == u"http" || link.scheme() == u"https" || link.scheme() == u"mailto") {
        QDesktopServices::openUrl(link);
        return;
    }
    if (!link.scheme().isEmpty() && link.scheme() != u"file")
        return;
    // Another file of the project.
    const QString path = QDir(QFileInfo(m_file.path()).path()).absoluteFilePath(link.isLocalFile() ? link.toLocalFile() : link.path());
    const QFileInfo info(path);
    if (!info.isFile()) {
        showMessage(tr("%1 was not found.").arg(link.path()), true);
    } else if (info.suffix().compare(u"md", Qt::CaseInsensitive) == 0 || info.suffix().compare(u"markdown", Qt::CaseInsensitive) == 0) {
        if (openFile(path) && link.hasFragment())
            from->scrollToAnchor(link.fragment(QUrl::FullyDecoded));
    } else if (!info.isExecutable()) { // never run a program because a document says so
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

void MainWindow::askExport(const QString &type)
{
    if (m_file.path().isEmpty())
        return;
    const QString name = type == u"pdf" ? tr("PDF") : type == u"docx" ? tr("Word") : tr("HTML");
    const QFileInfo info(m_file.path());
    QString path = QFileDialog::getSaveFileName(this, tr("Export as %1").arg(name), info.path() + u'/' + info.completeBaseName() + u'.' + type,
                                                QStringLiteral("%1 (*.%2)").arg(name, type));
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().compare(type, Qt::CaseInsensitive)) {
        path += u'.' + type;
        if (QFileInfo::exists(path)) { // the dialog asked about another name
            showMessage(tr("%1 already exists.").arg(QFileInfo(path).fileName()), true);
            return;
        }
    }
    exportTo(path);
}

bool MainWindow::exportTo(const QString &path)
{
    m_editor->finishComposing();
    const QFileInfo source(m_file.path());
    const QString type = QFileInfo(path).suffix().toLower();
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const Markdown::Block document = Markdown::parse(m_editor->text(), m_editor->direction());
    const auto make = type == u"docx" ? Export::docx : type == u"html" ? Export::html : Export::pdf;
    const QByteArray data = make(document, m_settings.page, source.completeBaseName(), source.path());
    QSaveFile f(path);
    const bool ok = !data.isEmpty() && f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
    QGuiApplication::restoreOverrideCursor();
    showMessage(ok ? tr("Exported %1").arg(QFileInfo(path).fileName()) : tr("Could not export: %1").arg(f.errorString()), !ok);
    return ok;
}

void MainWindow::choosePage(const QString &title, const QStringList &names, int now, std::function<void(int)> pick)
{
    QList<Palette::Item> items;
    for (int i = 0; i < names.size(); ++i)
        items << Palette::Item{ names[i], i == now ? tr("current") : QString(), [pick, i] { pick(i); } };
    // After the palette this was chosen from has closed.
    QTimer::singleShot(0, this, [this, title, items] { m_palette->choose(title, items); });
}

void MainWindow::setPage(const PageSetup &page)
{
    m_settings.page = page;
    m_preview->setPage(page);
    if (m_live)
        m_live->setPage(page);
    persist();
}

// Prompts

void MainWindow::chooseFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Open folder"), m_project.isEmpty() ? QDir::homePath() : m_project);
    if (!folder.isEmpty())
        openProject(folder);
}

void MainWindow::askNewFile()
{
    if (m_project.isEmpty()) {
        chooseFolder();
        if (m_project.isEmpty())
            return;
    }
    m_palette->ask(tr("New file name"), tr("untitled.md"), [this](const QString &name) { return createFile(name); });
}

void MainWindow::askRename(const QString &path)
{
    m_palette->ask(tr("Rename file"), QDir(m_project).relativeFilePath(path), [this, path](const QString &name) { return renameFile(path, name); });
}

void MainWindow::confirmDelete(const QString &path)
{
    QMessageBox box(QMessageBox::NoIcon, tr("Delete file"), tr("Move %1 to the trash?").arg(QFileInfo(path).fileName()), QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    auto *ok = box.addButton(tr("Move to trash"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == ok)
        deleteFile(path);
}

void MainWindow::showFind()
{
    if (!m_stack->currentIndex())
        return;
    const QString selected = isPreviewing() ? m_preview->selectedText() : m_editor->textCursor().selectedText();
    m_palette->ask(tr("Find in this file"), selected.contains(QChar::ParagraphSeparator) || selected.contains(u'\n') ? QString() : selected, [this](const QString &text) {
        return text.isEmpty() || (isPreviewing() ? m_preview->findText(text) : m_editor->findText(text)) ? QString() : tr("No matches.");
    });
}

void MainWindow::showPalette()
{
    QList<Palette::Item> items;
    for (QAction *a : m_commands)
        items << Palette::Item{ a->text(), a->shortcut().toString(QKeySequence::NativeText), [a] { a->trigger(); }, a->data().toString() };
    const QDir root(m_project);
    for (const QString &f : m_files)
        items << Palette::Item{ root.relativeFilePath(f), {}, [this, f] { openFile(f); } };
    m_palette->choose(tr("Type a command or file name"), items);
}

void MainWindow::treeMenu(const QPoint &pos)
{
    const QTreeWidgetItem *item = m_tree->itemAt(pos);
    const QString path = item ? item->data(0, Qt::UserRole).toString() : QString();
    QMenu menu(this);
    if (path.isEmpty()) {
        menu.addAction(tr("New file"), this, &MainWindow::askNewFile);
    } else {
        menu.addAction(tr("Open"), this, [this, path] { openFile(path); });
        menu.addAction(tr("Rename"), this, [this, path] { askRename(path); });
        menu.addAction(tr("Move to trash"), this, [this, path] { confirmDelete(path); });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void MainWindow::showBanner(const QString &text, const QString &a, std::function<void()> onA, const QString &b, std::function<void()> onB)
{
    m_bannerText->setText(text);
    m_onA = std::move(onA);
    m_onB = std::move(onB);
    m_bannerButtons[0]->setText(a);
    m_bannerButtons[1]->setText(b);
    m_bannerButtons[1]->setVisible(!b.isEmpty());
    m_banner->show();
}

void MainWindow::hideBanner() { m_banner->hide(); }

// Appearance and status

// ":" commands for Vim from a file of the user's own, like a small vimrc.
void MainWindow::loadVimSettings()
{
    const QString path = m_settings.folder() + QStringLiteral("/vimrc");
    if (!m_settings.vimMode || !QFile::exists(path))
        return;
    const QString error = m_editor->vim()->source(path);
    if (!error.isEmpty())
        showMessage(error, true);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_vimLine)
        return QMainWindow::eventFilter(watched, event);
    Vim *vim = m_editor->vim();
    const auto close = [this] {
        m_vimLine->hide();
        m_vimPrompt->hide();
        m_fileLabel->show();
        m_editor->setFocus();
    };
    if (event->type() == QEvent::FocusOut && m_vimLine->isVisible()
        && static_cast<QFocusEvent *>(event)->reason() == Qt::MouseFocusReason) {
        close();
        vim->lineCancelled();
        return false;
    }
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride)
        return false;
    const auto *key = static_cast<QKeyEvent *>(event);
    const bool ctrl = key->modifiers() == Qt::ControlModifier;
    const bool cancels = key->key() == Qt::Key_Escape || (ctrl && (key->key() == Qt::Key_C || key->key() == Qt::Key_BracketLeft) && !m_vimLine->hasSelectedText())
        || (key->key() == Qt::Key_Backspace && m_vimLine->text().isEmpty());
    const bool enters = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    const bool older = key->key() == Qt::Key_Up || (ctrl && key->key() == Qt::Key_P), newer = key->key() == Qt::Key_Down || (ctrl && key->key() == Qt::Key_N);
    const bool clears = ctrl && key->key() == Qt::Key_U, erases = ctrl && key->key() == Qt::Key_W;
    if (!cancels && !enters && !older && !newer && !clears && !erases)
        return false;
    if (event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
    }
    if (cancels) {
        close();
        vim->lineCancelled();
    } else if (enters) {
        const QString text = m_vimLine->text();
        close();
        vim->lineFinished(text);
    } else if (clears) {
        m_vimLine->clear();
    } else if (erases) {
        m_vimLine->cursorWordBackward(true);
        m_vimLine->del();
    } else {
        const int to = m_vimHistory + (older ? 1 : -1);
        const QString text = vim->history(m_vimPrompt->text()[0], to);
        if (to <= 0) {
            m_vimHistory = 0;
            m_vimLine->clear();
        } else if (!text.isEmpty()) {
            m_vimHistory = to;
            m_vimLine->setText(text);
        }
    }
    return true;
}

void MainWindow::vimFileCommand(const QString &name, const QString &argument, bool force, QString *error)
{
    const bool open = !m_file.path().isEmpty();
    const auto target = [&] {
        QString path = argument;
        if (path.startsWith(QStringLiteral("~/")))
            path = QDir::homePath() + path.mid(1);
        const QDir base(open ? QFileInfo(m_file.path()).path() : m_project);
        return QDir::cleanPath(base.absoluteFilePath(path));
    };
    if (name == u"w") {
        if (!open)
            *error = tr("No file is open");
        else if (!saveNow())
            *error = tr("Not saved");
        else
            showMessage(tr("Saved"));
    } else if (name == u"q") {
        // Later, because closing inside the command would pull the editor from under it.
        QTimer::singleShot(0, this, &QWidget::close);
    } else if (name == u"reload") {
        if (!open)
            return;
        DocumentFile fresh;
        if (!fresh.load(m_file.path(), error))
            return;
        if (!force && m_editor->text() != m_file.text()) {
            *error = tr("Unsaved changes. Add ! to throw them away");
            return;
        }
        m_file = fresh;
        loadText(true);
        hideBanner();
    } else if (name == u"previous") {
        if (m_previousFile.isEmpty() || !openFile(m_previousFile))
            *error = tr("No earlier file");
    } else if (name == u"copy" || name == u"saveas") {
        const QString path = target();
        if (QFileInfo::exists(path) && !force) {
            *error = tr("That file exists. Add ! to replace it");
            return;
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(m_editor->text().toUtf8()) < 0 || !f.commit()) {
            *error = f.errorString();
            return;
        }
        m_scanTimer.start();
        if (name == u"saveas")
            openFile(path);
    } else if (argument.isEmpty()) {
        QTimer::singleShot(0, this, &MainWindow::askNewFile);
    } else {
        const QString path = target();
        if (QFileInfo(path).isDir())
            openProject(path);
        else if (QFileInfo::exists(path))
            openFile(path) ? void() : void(*error = tr("Could not open %1").arg(argument));
        else
            *error = createFile(m_project.isEmpty() ? path : QDir(m_project).relativeFilePath(path));
    }
}

void MainWindow::say(std::function<void()> text)
{
    text();
    m_texts.append(std::move(text));
}

void MainWindow::setLanguage(const QString &language)
{
    m_settings.language = language;
    if (Language::apply(language)) {
        for (const auto &text : std::as_const(m_texts))
            text();
        updateStatus();
        updateDirection();
    }
    persist();
}

// Spelling, vowel marks and the rest, as the settings say.
void MainWindow::applyWriting()
{
    if (m_settings.spelling && !m_spelling)
        m_spelling = new Spelling(m_settings.folder(), this);
    m_editor->setSpelling(m_settings.spelling ? m_spelling : nullptr);
    m_editor->setColourMarks(m_settings.colourMarks);
    m_editor->setJoinWhileTyping(m_settings.joinWhileTyping);
    m_composer->setOn(m_settings.latinToArabic);
    updateDirection();
}

void MainWindow::offerCorrections(const Editor::Mistake &m)
{
    if (!m.isValid()) {
        showMessage(tr("No spelling mistakes"));
        return;
    }
    m_spelling->suggest(m.word, m.language, this, [this, m](const QStringList &all) {
        QList<Palette::Item> items;
        for (const QString &s : all.first(qMin(8, int(all.size()))))
            items << Palette::Item{ s, {}, [this, m, s] { m_editor->correct(m, s); } };
        items << Palette::Item{ tr("Add to dictionary"), {}, [this, m] { m_spelling->addWord(m.word); } };
        items << Palette::Item{ tr("Skip until Katib closes"), {}, [this, m] { m_spelling->skipWord(m.word); } };
        m_palette->choose(tr("Spelling of %1").arg(m.word), items);
    });
}

void MainWindow::cycleDirection()
{
    const Direction now = m_editor->direction();
    const Direction next = now == Direction::Auto ? Direction::Rtl : now == Direction::Rtl ? Direction::Ltr : Direction::Auto;
    m_editor->setDirection(next);
    if (!m_file.path().isEmpty())
        m_settings.setDirection(m_file.path(), next);
    updatePreviews();
    updateDirection();
    persist();
}

void MainWindow::setTheme(ThemeChoice choice)
{
    m_settings.theme = choice;
    if (Theme::apply(choice)) {
        m_editor->refreshTheme();
        m_preview->refreshTheme();
        if (m_live)
            m_live->refreshTheme();
    }
    persist();
}

void MainWindow::zoom(int steps)
{
    m_settings.fontSize = steps ? qBound(8, m_settings.fontSize + steps, 40) : 13;
    m_editor->setFontSize(m_settings.fontSize);
    m_preview->setFontSize(m_settings.fontSize);
    if (m_live)
        m_live->setFontSize(m_settings.fontSize);
    persist();
}

static int countWords(const QString &text)
{
    int n = 0;
    bool in = false;
    for (QChar c : text) {
        const bool word = c.isLetterOrNumber() || (in && (c.isMark() || c == u'\'' || c == u'’' || c == u'\u0640'));
        n += word && !in;
        in = word;
    }
    return n;
}

void MainWindow::updateStatus()
{
    m_messageTimer.stop();
    const bool open = !m_file.path().isEmpty();
    const QString name = open ? QDir(m_project).relativeFilePath(m_file.path()) : QString();
    m_fileLabel->setProperty("error", false);
    m_fileLabel->style()->polish(m_fileLabel);
    m_fileLabel->setText(name);
    m_words->setText(open ? tr("Words: %1").arg(countWords(m_editor->text())) : QString());
    if (m_live)
        m_live->setWindowTitle(open ? tr("%1 – Preview").arg(QFileInfo(name).fileName()) : tr("Preview"));
    setWindowTitle(open ? QFileInfo(name).fileName() + QStringLiteral(" – Katib") : QStringLiteral("Katib"));
}

void MainWindow::updateDirection()
{
    const QString mode = m_editor->vim()->label(), pending = m_editor->vim()->pending();
    m_modeLabel->setText(pending.isEmpty() ? mode : mode + QStringLiteral("  ") + pending);
    if (isPreviewing())
        m_modeLabel->setText(tr("Preview"));
    m_modeLabel->setVisible(!m_modeLabel->text().isEmpty() && !m_file.path().isEmpty());
    m_directionButton->setVisible(!m_file.path().isEmpty());
    m_latinLabel->setVisible(m_settings.latinToArabic && !m_file.path().isEmpty() && !isPreviewing());
    const Direction d = m_editor->direction();
    m_directionButton->setText(d == Direction::Auto ? tr("Auto") : d == Direction::Rtl ? tr("RTL") : tr("LTR"));
}

void MainWindow::showMessage(const QString &text, bool error)
{
    m_fileLabel->setProperty("error", error);
    m_fileLabel->style()->polish(m_fileLabel);
    m_fileLabel->setText(text);
    m_messageTimer.start(error ? 10000 : 2500);
}

void MainWindow::persist()
{
    m_settings.lastProject = m_project;
    m_settings.lastFile = m_file.path();
    m_settings.save();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange) {
        if (isActiveWindow())
            checkDisk(); // network folders do not report changes
        else
            saveNow();
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_editor->finishComposing();
    if (!saveNow()) {
        QMessageBox box(QMessageBox::NoIcon, QStringLiteral("Katib"), tr("Your latest changes are not saved. Close anyway?"), QMessageBox::Cancel, this);
        auto *discard = box.addButton(tr("Close without saving"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != discard) {
            event->ignore();
            return;
        }
    }
    m_settings.geometry = saveGeometry();
    persist();
    if (m_live)
        m_live->close();
    event->accept();
}
