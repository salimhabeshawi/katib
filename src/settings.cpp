#include "settings.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

QSizeF PageSetup::size() const { return { 595.276, 841.89 }; } // always A4
double PageSetup::textWidth() const { return size().width() - 2 * margin * 72 / 25.4; }
double PageSetup::textHeight() const { return size().height() - 2 * margin * 72 / 25.4; }

QString directionName(Direction d)
{
    return d == Direction::Rtl ? QStringLiteral("rtl") : d == Direction::Ltr ? QStringLiteral("ltr") : QStringLiteral("auto");
}

Direction directionFromName(const QString &name, Direction fallback)
{
    return name == u"rtl" ? Direction::Rtl : name == u"ltr" ? Direction::Ltr : name == u"auto" ? Direction::Auto : fallback;
}

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

Settings::Settings(const QString &folder) : m_folder(folder) {}

QString Settings::defaultFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/katib");
}

void Settings::load()
{
    const QString path = m_folder + QStringLiteral("/native.json");
    if (!QFile::exists(path)) {
        importLegacy(readAll(m_folder + QStringLiteral("/settings.json")));
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(readAll(path)).object();
    lastProject = o[u"last_project"].toString();
    lastFile = o[u"last_file"].toString();
    sidebarVisible = o[u"sidebar_visible"].toBool(true);
    vimMode = o[u"vim_mode"].toBool(false);
    defaultDirection = directionFromName(o[u"default_direction"].toString(), Direction::Auto);
    const QString t = o[u"theme"].toString();
    theme = t == u"light" ? ThemeChoice::Light : t == u"dark" ? ThemeChoice::Dark : ThemeChoice::System;
    fontSize = qBound(8, o[u"font_size"].toInt(13), 40);
    const QJsonObject p = o[u"page"].toObject();
    page.margin = qBound(5, p[u"margin"].toInt(page.margin), 50);
    page.fontSize = qBound(8, p[u"font_size"].toInt(page.fontSize), 24);
    page.font = p[u"font"].toString();
    page.numbers = p[u"numbers"].toBool(true);
    language = o[u"language"].toString();
    spelling = o[u"spelling"].toBool(true);
    colourMarks = o[u"colour_marks"].toBool(true);
    joinWhileTyping = o[u"join_while_typing"].toBool(false);
    latinToArabic = o[u"latin_to_arabic"].toBool(false);
    geometry = QByteArray::fromBase64(o[u"geometry"].toString().toLatin1());
    const QJsonObject dirs = o[u"directions"].toObject();
    for (auto it = dirs.begin(); it != dirs.end(); ++it)
        m_directions.insert(it.key(), directionFromName(it.value().toString(), Direction::Auto));
}

void Settings::importLegacy(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty())
        return;
    lastProject = o[u"last_project"].toString();
    lastFile = o[u"last_file"].toString();
    sidebarVisible = o[u"sidebar_visible"].toBool(true);
    // The old app forced one direction on every file; its default was "rtl". Only
    // directions chosen for a file are kept. Everything else is now detected.
    const QJsonObject dirs = o[u"document_directions"].toObject();
    if (!lastProject.isEmpty())
        for (auto it = dirs.begin(); it != dirs.end(); ++it)
            m_directions.insert(QDir::cleanPath(lastProject + u'/' + it.key()),
                                directionFromName(it.value().toString(), Direction::Auto));
}

bool Settings::save() const
{
    QJsonObject dirs;
    for (auto it = m_directions.begin(); it != m_directions.end(); ++it)
        dirs.insert(it.key(), directionName(it.value()));
    const QJsonObject o{
        { QStringLiteral("last_project"), lastProject },
        { QStringLiteral("last_file"), lastFile },
        { QStringLiteral("sidebar_visible"), sidebarVisible },
        { QStringLiteral("vim_mode"), vimMode },
        { QStringLiteral("default_direction"), directionName(defaultDirection) },
        { QStringLiteral("theme"), theme == ThemeChoice::Light ? QStringLiteral("light") : theme == ThemeChoice::Dark ? QStringLiteral("dark") : QStringLiteral("system") },
        { QStringLiteral("font_size"), fontSize },
        { QStringLiteral("page"), QJsonObject{ { QStringLiteral("margin"), page.margin },
            { QStringLiteral("font_size"), page.fontSize }, { QStringLiteral("font"), page.font }, { QStringLiteral("numbers"), page.numbers } } },
        { QStringLiteral("language"), language },
        { QStringLiteral("spelling"), spelling },
        { QStringLiteral("colour_marks"), colourMarks },
        { QStringLiteral("join_while_typing"), joinWhileTyping },
        { QStringLiteral("latin_to_arabic"), latinToArabic },
        { QStringLiteral("geometry"), QString::fromLatin1(geometry.toBase64()) },
        { QStringLiteral("directions"), dirs },
    };
    QDir().mkpath(m_folder);
    QSaveFile f(m_folder + QStringLiteral("/native.json"));
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson()) > 0 && f.commit();
}

Direction Settings::directionFor(const QString &path) const { return m_directions.value(path, defaultDirection); }

void Settings::setDirection(const QString &path, Direction d)
{
    if (d == defaultDirection)
        m_directions.remove(path);
    else
        m_directions.insert(path, d);
}

void Settings::moveFile(const QString &from, const QString &to)
{
    const auto it = m_directions.constFind(from);
    if (it == m_directions.cend())
        return;
    const Direction d = *it;
    m_directions.remove(from);
    m_directions.insert(to, d);
}

void Settings::forgetFile(const QString &path) { m_directions.remove(path); }
