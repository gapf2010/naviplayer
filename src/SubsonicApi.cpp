#include "SubsonicApi.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSet>

namespace {
const QString kClientName = QStringLiteral("naviplayer");
const QString kApiVersion = QStringLiteral("1.16.1");
constexpr int kPageSize = 500;      // the most getAlbumList2 returns per call
constexpr int kTimeoutMs = 20000;
}

SubsonicApi::SubsonicApi(QObject *parent)
    : QObject(parent)
{
}

QString SubsonicApi::normalizeUrl(const QString &url)
{
    QString u = url.trimmed();
    while (u.endsWith('/'))
        u.chop(1);
    return u;
}

SubsonicApi::Credentials SubsonicApi::makeCredentials(const QString &baseUrl, const QString &user,
                                                      const QString &password)
{
    Credentials c;
    c.baseUrl = normalizeUrl(baseUrl);
    c.user = user.trimmed();
    c.salt = QString::number(QRandomGenerator::system()->generate64(), 16).rightJustified(16, '0');
    c.token = QString::fromLatin1(
        QCryptographicHash::hash((password + c.salt).toUtf8(), QCryptographicHash::Md5).toHex());
    return c;
}

QUrl SubsonicApi::buildUrl(const QString &endpoint, QUrlQuery query) const
{
    QUrl url(m_cred.baseUrl + QStringLiteral("/rest/") + endpoint);
    query.addQueryItem(QStringLiteral("u"), m_cred.user);
    query.addQueryItem(QStringLiteral("t"), m_cred.token);
    query.addQueryItem(QStringLiteral("s"), m_cred.salt);
    query.addQueryItem(QStringLiteral("v"), kApiVersion);
    query.addQueryItem(QStringLiteral("c"), kClientName);
    query.addQueryItem(QStringLiteral("f"), QStringLiteral("json"));
    url.setQuery(query);
    return url;
}

void SubsonicApi::getJson(const QUrl &url, JsonCb cb)
{
    QNetworkRequest req(url);
    req.setTransferTimeout(kTimeoutMs);
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
        reply->deleteLater();
        ApiError err;
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const bool netError = reply->error() != QNetworkReply::NoError;

        if (netError && body.isEmpty()) {
            err.kind = (http == 401 || http == 403) ? ApiError::Auth : ApiError::Network;
            err.message = reply->errorString();
            cb(err, QJsonObject());
            return;
        }

        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
        const QJsonObject root = doc.object().value("subsonic-response").toObject();
        if (pe.error != QJsonParseError::NoError || root.isEmpty()) {
            err.kind = netError ? ApiError::Network : ApiError::Parse;
            err.message = netError ? reply->errorString()
                                   : QObject::tr("The server's reply wasn't a Subsonic API response. "
                                                 "Check the server address.");
            cb(err, QJsonObject());
            return;
        }

        if (root.value("status").toString() != QLatin1String("ok")) {
            const QJsonObject e = root.value("error").toObject();
            err.code = e.value("code").toInt();
            err.message = e.value("message").toString();
            if (err.code == 40 || err.code == 41 || err.code == 50)
                err.kind = ApiError::Auth;
            else if (err.code == 70)
                err.kind = ApiError::NotFound;
            else
                err.kind = ApiError::Server;
            cb(err, root);
            return;
        }
        cb(err, root);
    });
}

void SubsonicApi::ping(std::function<void(const ApiError &, const QString &)> cb)
{
    getJson(buildUrl(QStringLiteral("ping")), [cb](const ApiError &e, const QJsonObject &root) {
        QString info;
        if (e.ok()) {
            info = root.value("type").toString();
            const QString ver = root.value("serverVersion").toString();
            if (!ver.isEmpty())
                info += QLatin1Char(' ') + ver;
            info = info.trimmed();
            if (info.isEmpty())
                info = QObject::tr("Subsonic API %1").arg(root.value("version").toString());
        }
        cb(e, info);
    });
}

void SubsonicApi::fetchAllAlbums(std::function<void(const ApiError &, const QList<AlbumRef> &)> cb)
{
    fetchAlbumPage(std::make_shared<QList<AlbumRef>>(), 0, cb);
}

void SubsonicApi::fetchAlbumPage(std::shared_ptr<QList<AlbumRef>> acc, int offset, AlbumsCb cb)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("alphabeticalByName"));
    q.addQueryItem(QStringLiteral("size"), QString::number(kPageSize));
    q.addQueryItem(QStringLiteral("offset"), QString::number(offset));
    getJson(buildUrl(QStringLiteral("getAlbumList2"), q),
            [this, acc, offset, cb](const ApiError &e, const QJsonObject &root) {
                if (!e.ok()) {
                    cb(e, QList<AlbumRef>());
                    return;
                }
                const QJsonArray arr = root.value("albumList2").toObject().value("album").toArray();
                for (const QJsonValue &v : arr) {
                    const QJsonObject o = v.toObject();
                    AlbumRef r;
                    r.id = o.value("id").toString();
                    r.name = o.value("name").toString();
                    r.artist = o.value("artist").toString();
                    r.year = o.value("year").toInt();
                    if (!r.id.isEmpty())
                        acc->append(r);
                }
                if (arr.size() < kPageSize) {
                    // Drop duplicate ids, keeping the first of each.
                    QSet<QString> seen;
                    QList<AlbumRef> unique;
                    for (const AlbumRef &r : std::as_const(*acc)) {
                        if (!seen.contains(r.id)) {
                            seen.insert(r.id);
                            unique.append(r);
                        }
                    }
                    cb(ApiError(), unique);
                    return;
                }
                fetchAlbumPage(acc, offset + kPageSize, cb);
            });
}

void SubsonicApi::fetchAlbum(const QString &id,
                             std::function<void(const ApiError &, const Album &)> cb)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("id"), id);
    getJson(buildUrl(QStringLiteral("getAlbum"), q), [cb](const ApiError &e, const QJsonObject &root) {
        if (!e.ok()) {
            cb(e, Album());
            return;
        }
        const Album a = Album::fromJson(root.value("album").toObject());
        if (!a.isValid()) {
            ApiError pe;
            pe.kind = ApiError::Parse;
            pe.message = QObject::tr("The server returned an album without an id");
            cb(pe, Album());
            return;
        }
        cb(e, a);
    });
}

void SubsonicApi::fetchCover(const QString &coverId, int size, std::function<void(const QImage &)> cb)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("id"), coverId);
    q.addQueryItem(QStringLiteral("size"), QString::number(size));
    QNetworkRequest req(buildUrl(QStringLiteral("getCoverArt"), q));
    req.setTransferTimeout(kTimeoutMs);
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
        reply->deleteLater();
        QImage img;
        if (reply->error() == QNetworkReply::NoError)
            img.loadFromData(reply->readAll());
        cb(img);
    });
}

void SubsonicApi::scrobble(const QString &songId, bool submission)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("id"), songId);
    q.addQueryItem(QStringLiteral("submission"), submission ? QStringLiteral("true") : QStringLiteral("false"));
    QNetworkRequest req(buildUrl(QStringLiteral("scrobble"), q));
    req.setTransferTimeout(kTimeoutMs);
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

QUrl SubsonicApi::streamUrl(const QString &songId) const
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("id"), songId);
    // The original file, so seeking works through ordinary HTTP range requests.
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("raw"));
    return buildUrl(QStringLiteral("stream"), q);
}
