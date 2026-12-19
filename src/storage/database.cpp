#include "database.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(scoutDatabaseLog, "scout.database")

Database::Database(QObject *parent) : QObject(parent) {}

Database::~Database()
{
    if (m_db.isOpen())
        m_db.close();
}

bool Database::open(const QString &path, QString *error)
{
    const auto connection = QStringLiteral("scout_%1").arg(reinterpret_cast<quintptr>(this));
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        qCCritical(scoutDatabaseLog) << "Database open failed" << path << m_db.lastError().text();
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    const QStringList schema = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS groups (name TEXT PRIMARY KEY, description TEXT NOT NULL DEFAULT '')"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS articles (group_name TEXT NOT NULL, number INTEGER NOT NULL, subject TEXT, author TEXT, date TEXT, message_id TEXT, references_text TEXT, bytes INTEGER, lines INTEGER, read INTEGER NOT NULL DEFAULT 0, body BLOB, PRIMARY KEY(group_name, number))"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_articles_message_id ON articles(message_id)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS direct_articles (message_id TEXT PRIMARY KEY, group_name TEXT NOT NULL DEFAULT '', subject TEXT, author TEXT, date TEXT, references_text TEXT, bytes INTEGER, lines INTEGER, read INTEGER NOT NULL DEFAULT 0, body BLOB, raw_headers TEXT)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_direct_articles_group ON direct_articles(group_name)")
    };
    for (const auto &statement : schema) {
        if (!query.exec(statement)) {
            qCCritical(scoutDatabaseLog) << "Schema migration failed" << query.lastError().text();
            if (error) *error = query.lastError().text();
            return false;
        }
    }
    bool hasRawHeaders = false;
    if (query.exec(QStringLiteral("PRAGMA table_info(articles)"))) {
        while (query.next()) {
            if (query.value(1).toString() == QStringLiteral("raw_headers")) {
                hasRawHeaders = true;
                break;
            }
        }
    }
    if (!hasRawHeaders && !query.exec(QStringLiteral("ALTER TABLE articles ADD COLUMN raw_headers TEXT"))) {
        qCWarning(scoutDatabaseLog) << "Adding raw header cache column failed" << query.lastError().text();
        if (error) *error = query.lastError().text();
        return false;
    }
    return true;
}

bool Database::saveGroup(const QString &name, const QString &description)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO groups(name, description) VALUES(?, ?)"));
    query.addBindValue(name);
    query.addBindValue(description);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Saving group failed" << name << query.lastError().text();
    return ok;
}

bool Database::saveGroups(const QStringList &names)
{
    if (!m_db.transaction()) { qCWarning(scoutDatabaseLog) << "Unable to begin group transaction" << m_db.lastError().text(); return false; }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO groups(name, description) VALUES(?, '')"));
    for (const auto &name : names) {
        query.addBindValue(name);
        if (!query.exec()) { qCWarning(scoutDatabaseLog) << "Saving groups failed" << query.lastError().text(); m_db.rollback(); return false; }
    }
    return m_db.commit();
}

QStringList Database::cachedGroups() const
{
    QStringList result;
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT name FROM groups ORDER BY name"))) {
        qCWarning(scoutDatabaseLog) << "Loading cached groups failed" << query.lastError().text();
        return result;
    }
    while (query.next()) result << query.value(0).toString();
    return result;
}

bool Database::saveHeaders(const QString &group, const QVector<ArticleHeader> &headers)
{
    if (headers.isEmpty()) return true;
    if (!m_db.transaction()) { qCWarning(scoutDatabaseLog) << "Unable to begin header transaction" << m_db.lastError().text(); return false; }
    QSqlQuery query(m_db);
    // Update overview fields without replacing the row. INSERT OR REPLACE
    // would delete and recreate the row, wiping the cached body and local
    // read state every time a group was refreshed.
    query.prepare(QStringLiteral("INSERT INTO articles(group_name, number, subject, author, date, message_id, references_text, bytes, lines, read) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                                  "ON CONFLICT(group_name, number) DO UPDATE SET subject=excluded.subject, author=excluded.author, date=excluded.date, message_id=excluded.message_id, references_text=excluded.references_text, bytes=excluded.bytes, lines=excluded.lines"));
    for (const auto &article : headers) {
        if (article.number <= 0) continue;
        query.bindValue(0, group); query.bindValue(1, article.number); query.bindValue(2, article.subject);
        query.bindValue(3, article.author); query.bindValue(4, article.date.toString(Qt::ISODate));
        query.bindValue(5, article.messageId); query.bindValue(6, article.references);
        query.bindValue(7, article.bytes); query.bindValue(8, article.lines); query.bindValue(9, article.read);
        if (!query.exec()) { qCWarning(scoutDatabaseLog) << "Saving headers failed" << query.lastError().text(); m_db.rollback(); return false; }
    }
    return m_db.commit();
}

bool Database::markGroupRead(const QString &group)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE articles SET read=1 WHERE group_name=?"));
    query.addBindValue(group);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Marking group read failed" << group << query.lastError().text();
    return ok;
}

bool Database::markArticleRead(const QString &group, qint64 number, bool read)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE articles SET read=? WHERE group_name=? AND number=?"));
    query.addBindValue(read ? 1 : 0);
    query.addBindValue(group);
    query.addBindValue(number);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Marking article read state failed" << group << number << query.lastError().text();
    return ok;
}

bool Database::markMessageIdRead(const QString &messageId, bool read)
{
    if (!isValidMessageId(messageId)) return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE articles SET read=? WHERE message_id=?"));
    query.addBindValue(read ? 1 : 0);
    query.addBindValue(messageId);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Marking cross-post read state failed" << messageId << query.lastError().text();
    return ok;
}

bool Database::saveBody(const QString &messageId, const QByteArray &body)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE articles SET body=? WHERE message_id=?"));
    query.addBindValue(body); query.addBindValue(messageId);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Saving body failed" << query.lastError().text();
    return ok;
}

bool Database::saveDirectArticle(const QString &group, const Article &article)
{
    if (!isValidMessageId(article.header.messageId)) return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT INTO direct_articles(message_id, group_name, subject, author, date, references_text, bytes, lines, read, body, raw_headers) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(message_id) DO UPDATE SET group_name=excluded.group_name, subject=excluded.subject, author=excluded.author, date=excluded.date, references_text=excluded.references_text, bytes=excluded.bytes, lines=excluded.lines, body=excluded.body, raw_headers=excluded.raw_headers"));
    query.addBindValue(article.header.messageId);
    query.addBindValue(group);
    query.addBindValue(article.header.subject);
    query.addBindValue(article.header.author);
    query.addBindValue(article.header.date.toString(Qt::ISODate));
    query.addBindValue(article.header.references);
    query.addBindValue(article.header.bytes);
    query.addBindValue(article.header.lines);
    query.addBindValue(article.header.read ? 1 : 0);
    query.addBindValue(article.body);
    query.addBindValue(article.rawHeaders.join(QStringLiteral("\n")));
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Saving direct article failed" << article.header.messageId << query.lastError().text();
    return ok;
}

bool Database::articleByMessageId(const QString &messageId, Article *article, QString *group) const
{
    if (!article || !isValidMessageId(messageId)) return false;
    QSqlQuery direct(m_db);
    direct.prepare(QStringLiteral("SELECT group_name, subject, author, date, references_text, bytes, lines, read, body, raw_headers FROM direct_articles WHERE message_id=?"));
    direct.addBindValue(messageId);
    if (direct.exec() && direct.next()) {
        article->header.messageId = messageId;
        article->header.subject = direct.value(1).toString();
        article->header.author = direct.value(2).toString();
        article->header.date = QDateTime::fromString(direct.value(3).toString(), Qt::ISODate);
        article->header.references = direct.value(4).toString();
        article->header.bytes = direct.value(5).toLongLong();
        article->header.lines = direct.value(6).toLongLong();
        article->header.read = direct.value(7).toBool();
        article->body = direct.value(8).toByteArray();
        article->rawHeaders = direct.value(9).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (group) *group = direct.value(0).toString();
        return true;
    }
    QSqlQuery cached(m_db);
    cached.prepare(QStringLiteral("SELECT group_name, number, subject, author, date, references_text, bytes, lines, read, body, raw_headers FROM articles WHERE message_id=? ORDER BY body IS NOT NULL DESC LIMIT 1"));
    cached.addBindValue(messageId);
    if (!cached.exec() || !cached.next()) return false;
    article->header.messageId = messageId;
    article->header.number = cached.value(1).toLongLong();
    article->header.subject = cached.value(2).toString();
    article->header.author = cached.value(3).toString();
    article->header.date = QDateTime::fromString(cached.value(4).toString(), Qt::ISODate);
    article->header.references = cached.value(5).toString();
    article->header.bytes = cached.value(6).toLongLong();
    article->header.lines = cached.value(7).toLongLong();
    article->header.read = cached.value(8).toBool();
    article->body = cached.value(9).toByteArray();
    article->rawHeaders = cached.value(10).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (group) *group = cached.value(0).toString();
    return true;
}

bool Database::saveRawHeaders(const QString &group, qint64 number, const QStringList &headers)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE articles SET raw_headers=? WHERE group_name=? AND number=?"));
    query.addBindValue(headers.join(QStringLiteral("\n")));
    query.addBindValue(group);
    query.addBindValue(number);
    const bool ok = query.exec();
    if (!ok) qCWarning(scoutDatabaseLog) << "Saving raw headers failed" << group << number << query.lastError().text();
    return ok;
}

QStringList Database::rawHeaders(const QString &group, qint64 number) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT raw_headers FROM articles WHERE group_name=? AND number=?"));
    query.addBindValue(group);
    query.addBindValue(number);
    if (!query.exec() || !query.next()) return {};
    return query.value(0).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

QVector<ArticleHeader> Database::headers(const QString &group) const
{
    QVector<ArticleHeader> result;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT number, subject, author, date, message_id, references_text, bytes, lines, read FROM articles WHERE group_name=? ORDER BY number DESC"));
    query.addBindValue(group);
    if (!query.exec()) return result;
    while (query.next()) {
        ArticleHeader a;
        a.number = query.value(0).toLongLong(); a.subject = query.value(1).toString();
        a.author = query.value(2).toString(); a.date = QDateTime::fromString(query.value(3).toString(), Qt::ISODate);
        a.messageId = query.value(4).toString(); a.references = query.value(5).toString();
        a.bytes = query.value(6).toLongLong(); a.lines = query.value(7).toLongLong(); a.read = query.value(8).toBool();
        result.append(a);
    }
    return result;
}

int Database::unreadCount(const QString &group) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM articles WHERE group_name=? AND read=0"));
    query.addBindValue(group);
    return query.exec() && query.next() ? query.value(0).toInt() : 0;
}

QByteArray Database::body(const QString &messageId) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT body FROM articles WHERE message_id=?"));
    query.addBindValue(messageId);
    return query.exec() && query.next() ? query.value(0).toByteArray() : QByteArray{};
}
