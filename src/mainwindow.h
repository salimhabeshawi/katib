#pragma once
#include "document.h"
#include "editor.h"
#include "settings.h"
#include <QFileSystemWatcher>
#include <QMainWindow>
#include <QThreadPool>
#include <QTimer>

class Composer;
class Palette;
class Preview;
class QAction;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QTreeWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const Settings &settings, QWidget *parent = nullptr);
    ~MainWindow() override;

    void restoreSession();
    void openPath(const QString &path); // a file or a folder
    void openProject(const QString &folder, const QString &file = {});
    bool openFile(const QString &path);
    bool saveNow();                     // false if the text is not safely on disk
    QString createFile(const QString &name);  // these return an error, or nothing
    QString renameFile(const QString &path, const QString &name);
    bool deleteFile(const QString &path);
    void checkDisk();                   // reload, or ask, if the file changed
    void togglePreview();
    void togglePreviewWindow();
    bool exportTo(const QString &path); // .pdf, .docx or .html

    Editor *editor() const { return m_editor; }
    QTreeWidget *tree() const { return m_tree; }
    Preview *preview() const { return m_preview; }
    Composer *composer() const { return m_composer; }
    Spelling *spelling() const { return m_spelling; }
    Preview *previewWindow() const { return m_live; }
    bool isPreviewing() const;
    QWidget *banner() const { return m_banner; }
    QPushButton *bannerButton(int i) const { return m_bannerButtons[i]; }
    QString currentFile() const { return m_file.path(); }
    void waitForScan();                 // for tests

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildUi();
    void buildActions();
    void say(std::function<void()> text); // sets a text now and when the language changes
    void setLanguage(const QString &language);
    void applyWriting();
    void offerCorrections(const Editor::Mistake &mistake);
    QAction *addCommand(const char *text, const QList<QKeySequence> &keys, std::function<void()> run);
    void scan();
    void fillTree(const QStringList &files);
    void selectInTree();
    void showPalette();
    void showFind();
    void askNewFile();
    void askRename(const QString &path);
    void confirmDelete(const QString &path);
    void chooseFolder();
    void treeMenu(const QPoint &pos);
    QString treePath() const;

    void closeFile();
    void loadText(bool keepUndo);
    void showBanner(const QString &text, const QString &a, std::function<void()> onA, const QString &b, std::function<void()> onB);
    void hideBanner();
    void watch();
    void cycleDirection();
    void setTheme(ThemeChoice choice);
    void zoom(int steps); // 0 resets
    Preview *makePreview(QWidget *parent);
    void updatePreviews();
    void openLink(Preview *from, const QString &url);
    void askExport(const QString &type);
    void choosePage(const QString &title, const QStringList &names, int now, std::function<void(int)> pick);
    void setPage(const PageSetup &page);
    void updateStatus();
    void updateDirection();
    void vimFileCommand(const QString &name, const QString &argument, bool force, QString *error);
    void loadVimSettings();
    void showMessage(const QString &text, bool error = false);
    void persist();

    Settings m_settings;
    DocumentFile m_file;
    QString m_project, m_previousFile;
    QStringList m_files;
    QFileSystemWatcher m_watcher;
    QTimer m_saveTimer, m_scanTimer, m_wordTimer, m_messageTimer, m_previewTimer;
    int m_scanId = 0;
    bool m_loading = false;
    std::function<void()> m_onA, m_onB;

    QWidget *m_sidebar, *m_banner;
    QTreeWidget *m_tree;
    QLabel *m_projectName, *m_bannerText, *m_fileLabel, *m_words, *m_modeLabel;
    QPushButton *m_bannerButtons[2];
    QToolButton *m_directionButton;
    QStackedWidget *m_stack;
    Editor *m_editor;
    Preview *m_preview, *m_live = nullptr; // in this window, and in one of its own
    double m_previewLine = 0;
    QLineEdit *m_vimLine;
    QLabel *m_vimPrompt;
    int m_vimHistory = 0;
    Palette *m_palette;
    QList<QAction *> m_commands;
    QList<std::function<void()>> m_texts;
    Composer *m_composer;
    Spelling *m_spelling = nullptr;
    QLabel *m_latinLabel;
    QThreadPool m_pool; // last: its destructor waits for a running scan
};
