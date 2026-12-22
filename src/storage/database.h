#pragma once

#include "core/article.h"

#include <QObject>
#include <QSqlDatabase>
#include <QVector>

class Database final : public QObject {
    Q_OBJECT
public:
    explicit Database(QObject *parent = nullptr);
    ~Database() override;

    // Worker connections share an existing library initialized by open().
    bool connectFile(const QString &path, bool readOnly, QString *error = nullptr);
    bool open(const QString &path, QString *error = nullptr);
    QString path() const { return m_db.databaseName(); }
    bool snapshot(const QString &destination) const;
    static bool validSnapshot(const QString &path);
    bool saveGroup(const QString &name, const QString &description = {});
    bool saveGroups(const QStringList &names);
    QStringList cachedGroups() const;
    QStringList directoryCache(const QString &key) const;
    bool saveDirectoryCache(const QString &key, const QStringList &groups);
    bool saveHeaders(const QString &group, const QVector<ArticleHeader> &headers);
    bool markGroupRead(const QString &group);
    bool markArticleRead(const QString &group, qint64 number, bool read = true);
    bool markMessageIdRead(const QString &messageId, bool read = true);
    bool saveBody(const QString &messageId, const QByteArray &body);
    bool saveDirectArticle(const QString &group, const Article &article);
    bool articleByMessageId(const QString &messageId, Article *article, QString *group = nullptr, const QString &scopedGroup = {}) const;
    bool saveRawHeaders(const QString &group, qint64 number, const QStringList &headers);
    QStringList rawHeaders(const QString &group, qint64 number) const;
    QVector<ArticleHeader> headers(const QString &group) const;
    QStringList groupsForMessage(const QString &messageId) const;
    qint64 lastArticleNumber(const QString &group) const;
    int unreadCount(const QString &group) const;
    QByteArray body(const QString &messageId) const;
    QStringList savedFolders(const QString &scope) const;
    struct Folder { QString path, parent, name; };
    QVector<Folder> folderTree(const QString &scope) const;
    bool createFolder(const QString &scope, const QString &parent, const QString &name);
    bool fileOpenedArticle(const QString &scope, const QString &folder, const QString &group, const Article &article,
                           bool preserveExisting = false);
    bool transferFiledArticle(const QString &scope, qint64 id, const QString &from, const QString &to, bool move);
    struct RouteRule { qint64 id; QString field, pattern; };
    QVector<RouteRule> folderRules(const QString &scope, const QString &folder) const;
    bool addFolderRule(const QString &scope, const QString &folder, const QString &field, const QString &pattern);
    bool removeFolderRule(const QString &scope, qint64 id);
    bool routeArticle(const QString &scope, const QString &group, const Article &article);
    bool fileCachedArticle(const QString &scope, const QString &folder, const QString &group,
                           const ArticleHeader &header);
    struct SavedRow { qint64 id; QString subject, author, group; };
    QVector<SavedRow> filedArticles(const QString &scope, const QString &folder) const;
    bool filedArticle(const QString &scope, qint64 id, Article *out) const;

private:
    QSqlDatabase m_db;
};
