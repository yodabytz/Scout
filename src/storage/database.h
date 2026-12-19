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

    bool open(const QString &path, QString *error = nullptr);
    bool saveGroup(const QString &name, const QString &description = {});
    bool saveGroups(const QStringList &names);
    QStringList cachedGroups() const;
    bool saveHeaders(const QString &group, const QVector<ArticleHeader> &headers);
    bool markGroupRead(const QString &group);
    bool markArticleRead(const QString &group, qint64 number, bool read = true);
    bool markMessageIdRead(const QString &messageId, bool read = true);
    bool saveBody(const QString &messageId, const QByteArray &body);
    bool saveDirectArticle(const QString &group, const Article &article);
    bool articleByMessageId(const QString &messageId, Article *article, QString *group = nullptr) const;
    bool saveRawHeaders(const QString &group, qint64 number, const QStringList &headers);
    QStringList rawHeaders(const QString &group, qint64 number) const;
    QVector<ArticleHeader> headers(const QString &group) const;
    int unreadCount(const QString &group) const;
    QByteArray body(const QString &messageId) const;

private:
    QSqlDatabase m_db;
};
