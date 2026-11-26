#pragma once

#include "Types.h"

#include <QImage>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

#include <functional>
#include <memory>

// Minimal client for the Subsonic API that Navidrome implements.
class SubsonicApi : public QObject
{
    Q_OBJECT
public:
    struct Credentials {
        QString baseUrl;
        QString user;
        QString salt;
        QString token; // md5(password + salt); the password itself is never stored
        bool isComplete() const
        {
            return !baseUrl.isEmpty() && !user.isEmpty() && !salt.isEmpty() && !token.isEmpty();
        }
    };

    explicit SubsonicApi(QObject *parent = nullptr);

    void setCredentials(const Credentials &c) { m_cred = c; }
    const Credentials &credentials() const { return m_cred; }
    static Credentials makeCredentials(const QString &baseUrl, const QString &user,
                                       const QString &password);
    static QString normalizeUrl(const QString &url);

    void ping(std::function<void(const ApiError &, const QString &serverInfo)> cb);
    void fetchAllAlbums(std::function<void(const ApiError &, const QList<AlbumRef> &)> cb);
    void fetchAlbum(const QString &id, std::function<void(const ApiError &, const Album &)> cb);
    void fetchCover(const QString &coverId, int size, std::function<void(const QImage &)> cb);
    void scrobble(const QString &songId, bool submission);
    QUrl streamUrl(const QString &songId) const;

private:
    using JsonCb = std::function<void(const ApiError &, const QJsonObject &)>;
    using AlbumsCb = std::function<void(const ApiError &, const QList<AlbumRef> &)>;

    QUrl buildUrl(const QString &endpoint, QUrlQuery query = QUrlQuery()) const;
    void getJson(const QUrl &url, JsonCb cb);
    void fetchAlbumPage(std::shared_ptr<QList<AlbumRef>> acc, int offset, AlbumsCb cb);

    QNetworkAccessManager m_nam;
    Credentials m_cred;
};
