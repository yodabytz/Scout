#include "database.h"

#include <QDir>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(scoutDatabaseLog, "scout.database")

Database::Database(QObject *parent) : QObject(parent) {}

Database::~Database()
{
    if (!m_db.isValid()) return;
    const auto connection = m_db.connectionName();
    m_db.close();
    m_db = {};
    QSqlDatabase::removeDatabase(connection);
}

bool Database::connectFile(const QString &path, bool readOnly, QString *error)
{
    const auto connection = QStringLiteral("scout_%1").arg(reinterpret_cast<quintptr>(this));
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    m_db.setDatabaseName(path);
    if (readOnly) m_db.setConnectOptions("QSQLITE_OPEN_READONLY");
    if (!m_db.open()) {
        qCCritical(scoutDatabaseLog) << "Database open failed" << path << m_db.lastError().text();
        if (error) *error = m_db.lastError().text();
        return false;
    }
    return true;
}

bool Database::open(const QString &path, QString *error)
{
    if (!connectFile(path, false, error)) return false;
    QSqlQuery query(m_db);
    const QStringList schema = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS filed_articles (id INTEGER PRIMARY KEY, scope TEXT NOT NULL, folder TEXT NOT NULL, source_group TEXT NOT NULL, message_id TEXT NOT NULL, subject TEXT, author TEXT, date TEXT, refs TEXT, lines INTEGER, bytes INTEGER, raw_headers TEXT, body BLOB NOT NULL, UNIQUE(scope,folder,message_id))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS saved_folders (scope TEXT NOT NULL,path TEXT NOT NULL,parent TEXT NOT NULL,name TEXT NOT NULL,PRIMARY KEY(scope,path))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS article_routes (id INTEGER PRIMARY KEY,scope TEXT NOT NULL,folder TEXT NOT NULL,field TEXT NOT NULL,pattern TEXT NOT NULL,UNIQUE(scope,folder,field,pattern))"),
        QStringLiteral("INSERT OR IGNORE INTO saved_folders SELECT DISTINCT scope,folder,'',folder FROM filed_articles"),
        QStringLiteral("CREATE TRIGGER IF NOT EXISTS register_filed_folder AFTER INSERT ON filed_articles "
                       "WHEN NOT EXISTS(SELECT 1 FROM saved_folders WHERE scope=NEW.scope AND path=NEW.folder) "
                       "BEGIN INSERT INTO saved_folders VALUES(NEW.scope,NEW.folder,'',NEW.folder); END"),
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

bool Database::snapshot(const QString &destination) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("VACUUM INTO ?"));
    query.addBindValue(destination);
    return query.exec();
}

bool Database::validSnapshot(const QString &path)
{
    Database reference, candidate;
    if (!reference.open(":memory:")) return false;
    // Open the transferred database read-only. Compare its schema with Scout's
    // own before running checks which might access a stored view or trigger.
    const auto connection = QStringLiteral("verify_%1").arg(reinterpret_cast<quintptr>(&candidate));
    candidate.m_db = QSqlDatabase::addDatabase("QSQLITE", connection);
    candidate.m_db.setDatabaseName(path);
    candidate.m_db.setConnectOptions("QSQLITE_OPEN_READONLY");
    if (!candidate.m_db.open()) return false;
    auto schema = [](QSqlDatabase db, QStringList &rows) {
        QSqlQuery query(db);
        if (!query.exec("PRAGMA trusted_schema=OFF") ||
            !query.exec("SELECT sql FROM sqlite_master WHERE name NOT GLOB 'sqlite_*' ORDER BY type,name")) return false;
        while (query.next()) rows.append(query.value(0).toString().simplified());
        return true;
    };
    QStringList expected, actual;
    if (!schema(reference.m_db, expected) || !schema(candidate.m_db, actual) || expected != actual) return false;
    QSqlQuery check(candidate.m_db);
    return check.exec("PRAGMA quick_check") && check.next() && check.value(0).toString() == "ok" && !check.next();
}

QStringList Database::savedFolders(const QString &scope) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT path FROM saved_folders WHERE scope=? ORDER BY path COLLATE NOCASE");
    query.addBindValue(scope);
    QStringList folders;
    if (query.exec()) while (query.next()) folders.append(query.value(0).toString());
    return folders;
}

QVector<Database::Folder> Database::folderTree(const QString &scope) const
{
    QSqlQuery q(m_db);
    // A parent's path is shorter than every child path, including for migrated
    // root folders whose original display names already contained a slash.
    q.prepare("SELECT path,parent,name FROM saved_folders WHERE scope=? ORDER BY length(path),path");
    q.addBindValue(scope);
    QVector<Folder> rows;
    if (q.exec()) while (q.next())
        rows.append(Folder{q.value(0).toString(), q.value(1).toString(), q.value(2).toString()});
    return rows;
}

bool Database::createFolder(const QString &scope, const QString &parent, const QString &name)
{
    const auto label = name.trimmed();
    if (scope.isEmpty() || label.isEmpty()) return false;
    const QString path = parent.isEmpty() ? label : parent + QStringLiteral(" / ") + label;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO saved_folders(scope,path,parent,name) SELECT ?,?,?,? "
              "WHERE ?='' OR EXISTS(SELECT 1 FROM saved_folders WHERE scope=? AND path=?)");
    const QString parentPath = parent.isNull() ? QStringLiteral("") : parent;
    for (const auto &value : {scope,path,parentPath,label,parentPath,scope,parentPath}) q.addBindValue(value);
    return q.exec() && q.numRowsAffected() == 1;
}

bool Database::transferFiledArticle(const QString &scope, qint64 id, const QString &from, const QString &to, bool move)
{
    if (from == to || to.isEmpty()) return false;
    QSqlQuery query(m_db);
    const QString operation = move ? QStringLiteral("UPDATE filed_articles SET folder=?")
        : QStringLiteral("INSERT INTO filed_articles(folder,scope,source_group,message_id,subject,author,date,refs,lines,bytes,raw_headers,body) "
                         "SELECT ?,scope,source_group,message_id,subject,author,date,refs,lines,bytes,raw_headers,body FROM filed_articles");
    query.prepare(operation + " WHERE scope=? AND id=? AND folder=? AND EXISTS(SELECT 1 FROM saved_folders WHERE scope=? AND path=?)");
    query.addBindValue(to);
    query.addBindValue(scope);
    query.addBindValue(id);
    query.addBindValue(from);
    query.addBindValue(scope);
    query.addBindValue(to);
    return query.exec() && query.numRowsAffected() == 1;
}

QVector<Database::RouteRule> Database::folderRules(const QString &scope, const QString &folder) const
{
    QSqlQuery q(m_db);
    q.prepare("SELECT id,field,pattern FROM article_routes WHERE scope=? AND folder=? ORDER BY id");
    q.addBindValue(scope);
    q.addBindValue(folder);
    QVector<RouteRule> result;
    if (q.exec()) while (q.next()) result.append(RouteRule{q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString()});
    return result;
}

bool Database::addFolderRule(const QString &scope, const QString &folder, const QString &field, const QString &pattern)
{
    if (pattern.trimmed().isEmpty() || (field != "subject" && field != "author" && field != "group")) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO article_routes(scope,folder,field,pattern) SELECT scope,path,?,? FROM saved_folders WHERE scope=? AND path=?");
    q.addBindValue(field);
    q.addBindValue(pattern.trimmed());
    q.addBindValue(scope);
    q.addBindValue(folder);
    return q.exec() && q.numRowsAffected() == 1;
}

bool Database::removeFolderRule(const QString &scope, qint64 id)
{
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM article_routes WHERE scope=? AND id=?");
    q.addBindValue(scope);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool Database::routeArticle(const QString &scope, const QString &group, const Article &article)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT folder,field,pattern FROM article_routes WHERE scope=?");
    q.addBindValue(scope);
    if (!q.exec()) return false;
    QSet<QString> destinations;
    while (q.next()) {
        const QString field = q.value(1).toString();
        const QString value = field == "subject" ? article.header.subject : field == "author" ? article.header.author : group;
        if (value.contains(q.value(2).toString(), Qt::CaseInsensitive)) destinations.insert(q.value(0).toString());
    }
    q.finish();
    if (destinations.isEmpty()) return true;
    if (!m_db.transaction()) return false;
    for (const auto &folder : destinations) {
        if (!fileOpenedArticle(scope, folder, group, article, true)) { m_db.rollback(); return false; }
    }
    if (m_db.commit()) return true;
    m_db.rollback();
    return false;
}

bool Database::fileOpenedArticle(const QString &scope, const QString &folder, const QString &group, const Article &article, bool preserveExisting)
{
    if (folder.trimmed().isEmpty() || !isValidMessageId(article.header.messageId)) return false;
    QSqlQuery query(m_db);
    const QString insert = preserveExisting ? QStringLiteral("INSERT") : QStringLiteral("INSERT OR REPLACE");
    query.prepare(insert + " INTO filed_articles(scope,folder,source_group,message_id,subject,author,date,refs,lines,bytes,raw_headers,body) "
                  "VALUES(?,?,?,?,?,?,?,?,?,?,?,?)" + (preserveExisting ? QStringLiteral(" ON CONFLICT(scope,folder,message_id) DO NOTHING") : QString()));
    const auto &h = article.header;
    query.addBindValue(scope);
    query.addBindValue(folder.trimmed());
    query.addBindValue(group.isNull() ? QStringLiteral("") : group);
    query.addBindValue(h.messageId);
    query.addBindValue(h.subject);
    query.addBindValue(h.author);
    query.addBindValue(h.date.toString(Qt::ISODate));
    query.addBindValue(h.references);
    query.addBindValue(h.lines);
    query.addBindValue(h.bytes);
    query.addBindValue(article.rawHeaders.join('\n'));
    query.addBindValue(article.body.isNull() ? QByteArray("") : article.body);
    return query.exec();
}

bool Database::fileCachedArticle(const QString &scope, const QString &folder, const QString &group,
                                const ArticleHeader &header)
{
    if (folder.trimmed().isEmpty() || group.isEmpty() || header.messageId.isEmpty()) return false;
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO filed_articles(scope,folder,source_group,message_id,subject,author,date,refs,lines,bytes,raw_headers,body) "
                  "SELECT ?,?,?,message_id,subject,author,date,references_text,lines,bytes,raw_headers,body FROM articles "
                  "WHERE group_name=? AND number=? AND message_id=? AND body IS NOT NULL");
    query.addBindValue(scope);
    query.addBindValue(folder.trimmed());
    query.addBindValue(group);
    query.addBindValue(scope + ':' + group);
    query.addBindValue(header.number);
    query.addBindValue(header.messageId);
    return query.exec() && query.numRowsAffected() == 1;
}

QVector<Database::SavedRow> Database::filedArticles(const QString &scope, const QString &folder) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT id,subject,author,source_group FROM filed_articles WHERE scope=? AND folder=? ORDER BY date DESC,id DESC");
    query.addBindValue(scope);
    query.addBindValue(folder);
    QVector<SavedRow> rows;
    if (query.exec()) while (query.next())
        rows.append(SavedRow{query.value(0).toLongLong(), query.value(1).toString(),
                             query.value(2).toString(), query.value(3).toString()});
    return rows;
}

bool Database::filedArticle(const QString &scope, qint64 id, Article *out) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT message_id,subject,author,date,refs,lines,bytes,raw_headers,body FROM filed_articles WHERE scope=? AND id=?");
    query.addBindValue(scope);
    query.addBindValue(id);
    if (!query.exec() || !query.next()) return false;
    Article article;
    article.header.messageId = query.value(0).toString();
    article.header.subject = query.value(1).toString();
    article.header.author = query.value(2).toString();
    article.header.date = QDateTime::fromString(query.value(3).toString(), Qt::ISODate);
    article.header.references = query.value(4).toString();
    article.header.lines = query.value(5).toLongLong();
    article.header.bytes = query.value(6).toLongLong();
    article.rawHeaders = query.value(7).toString().split('\n', Qt::SkipEmptyParts);
    article.body = query.value(8).toByteArray();
    *out = article;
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

QStringList Database::directoryCache(const QString &key) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT value FROM settings WHERE key=?");
    query.addBindValue(key);
    if (!query.exec() || !query.next()) return {};
    return query.value(0).toString().split('\n', Qt::SkipEmptyParts);
}

bool Database::saveDirectoryCache(const QString &key, const QStringList &groups)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO settings(key,value) VALUES(?,?)");
    query.addBindValue(key);
    query.addBindValue(groups.isEmpty() ? QStringLiteral("") : groups.join('\n'));
    return query.exec();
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

bool Database::articleByMessageId(const QString &messageId, Article *article, QString *group, const QString &scopedGroup) const
{
    if (!article || !isValidMessageId(messageId)) return false;
    QSqlQuery direct(m_db);
    direct.prepare(QStringLiteral("SELECT group_name, subject, author, date, references_text, bytes, lines, read, body, raw_headers FROM direct_articles WHERE message_id=?"));
    direct.addBindValue(messageId);
    if (direct.exec() && direct.next() && (scopedGroup.isEmpty() || direct.value(0).toString() == scopedGroup.section(':', 1))) {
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
    QString query = QStringLiteral("SELECT group_name, number, subject, author, date, references_text, bytes, lines, read, body, raw_headers FROM articles WHERE message_id=?");
    if (!scopedGroup.isEmpty()) query += QStringLiteral(" AND group_name=?");
    cached.prepare(query + QStringLiteral(" ORDER BY body IS NOT NULL DESC LIMIT 1"));
    cached.addBindValue(messageId);
    if (!scopedGroup.isEmpty()) cached.addBindValue(scopedGroup);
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

QStringList Database::groupsForMessage(const QString &messageId) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT DISTINCT group_name FROM articles WHERE message_id=?");
    query.addBindValue(messageId);
    QStringList groups;
    if (query.exec()) while (query.next()) groups.append(query.value(0).toString());
    return groups;
}

qint64 Database::lastArticleNumber(const QString &group) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT MAX(number) FROM articles WHERE group_name=?");
    query.addBindValue(group);
    return query.exec() && query.next() ? query.value(0).toLongLong() : 0;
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
