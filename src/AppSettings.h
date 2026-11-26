#pragma once

#include "SubsonicApi.h"

#include <QFile>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>

// Small helpers around QSettings (~/.config/naviplayer/naviplayer.conf on Linux,
// the registry on Windows). Only used after main() has set the application name.
namespace AppSettings {

inline QSettings &store()
{
    static QSettings s;
    return s;
}

inline QString value(const char *key, const QString &def = QString())
{
    return store().value(QLatin1String(key), def).toString();
}

inline bool flag(const char *key, bool def)
{
    return store().value(QLatin1String(key), def).toBool();
}

inline void set(const char *key, const QVariant &v)
{
    store().setValue(QLatin1String(key), v);
    store().sync();
#ifndef Q_OS_WIN
    // The file holds a login token: keep it readable by this user only.
    QFile::setPermissions(store().fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

inline QString theme() { return value("appearance/theme", QStringLiteral("auto")); }
inline bool resumePlaying() { return value("startup/mode", QStringLiteral("resume")) == QLatin1String("resume"); }
inline bool closeToTray() { return flag("window/closeToTray", true); }
inline bool startHidden() { return flag("window/startHidden", false); }
inline bool middleClickPlayPause() { return flag("tray/middleClick", true); }
inline float volume() { return store().value(QStringLiteral("player/volume"), 0.7).toFloat(); }

inline SubsonicApi::Credentials credentials()
{
    SubsonicApi::Credentials c;
    c.baseUrl = value("server/url");
    c.user = value("server/user");
    c.salt = value("server/salt");
    c.token = value("server/token");
    return c;
}

inline void setCredentials(const SubsonicApi::Credentials &c)
{
    set("server/url", c.baseUrl);
    set("server/user", c.user);
    set("server/salt", c.salt);
    set("server/token", c.token);
}

inline QStringList localFolders()
{
    return store().value(QStringLiteral("local/folders")).toStringList();
}

// Where albums come from: "local", "navidrome" or "both".
inline QString albumSource()
{
    const QString v = value("library/source");
    if (!v.isEmpty())
        return v;
    // The default is local folders. An existing Navidrome-only setup (from before
    // this setting existed) keeps playing from Navidrome until a source is chosen.
    return (credentials().isComplete() && localFolders().isEmpty()) ? QStringLiteral("navidrome")
                                                                     : QStringLiteral("local");
}

// When an album is both in a local folder and on Navidrome (with "both" sources):
// "local" or "navidrome" plays only that copy, "both" plays each copy.
inline QString duplicatePreference() { return value("library/duplicates", QStringLiteral("local")); }

} // namespace AppSettings
