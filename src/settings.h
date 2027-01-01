#pragma once
#include <QByteArray>
#include <QHash>
#include <QSizeF>
#include <QString>
#include <QStringList>

enum class Direction { Auto, Rtl, Ltr };
enum class ThemeChoice { System, Light, Dark };

// How exported documents look. The preview uses the same width and proportions.
struct PageSetup
{
    int margin = 20;     // millimetres
    int fontSize = 12;   // points
    QString font;        // empty for the built-in one
    bool numbers = true;

    QSizeF size() const; // A4, in points
    double textWidth() const;
    double textHeight() const;
    bool operator==(const PageSetup &) const = default;
};

QString directionName(Direction d);
Direction directionFromName(const QString &name, Direction fallback);

// Saved in native.json, beside the settings.json of Katib 0.1. That older file is
// imported once and never written.
class Settings
{
public:
    explicit Settings(const QString &folder = defaultFolder());
    static QString defaultFolder();

    QString folder() const { return m_folder; }
    void load();
    bool save() const;

    Direction directionFor(const QString &path) const;
    void setDirection(const QString &path, Direction d);
    void moveFile(const QString &from, const QString &to);
    void forgetFile(const QString &path);

    QString lastProject, lastFile;
    bool sidebarVisible = true;
    bool vimMode = false;
    Direction defaultDirection = Direction::Auto;
    ThemeChoice theme = ThemeChoice::System;
    int fontSize = 13;
    PageSetup page;
    QString language;          // of the interface: "en", "ar", or empty to follow the system
    bool spelling = true;
    bool colourMarks = true;
    bool joinWhileTyping = false;
    bool latinToArabic = false;
    QByteArray geometry;

private:
    void importLegacy(const QByteArray &json);
    QString m_folder;
    QHash<QString, Direction> m_directions; // by absolute path
};
