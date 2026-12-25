#include "storage/database.h"

#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

class DatabaseTest : public QObject {
    Q_OBJECT
private slots:
    void watchTracksAncestryAcrossGroupsAndServers() {
        Database db;
        QVERIFY(db.open(":memory:"));
        ArticleHeader root;
        root.number = 1; root.messageId = "<root@test>"; root.subject = "Subject";
        auto branch = root; branch.number = 2; branch.messageId = "<branch@test>"; branch.references = root.messageId;
        auto sibling = branch; sibling.number = 3; sibling.messageId = "<sibling@test>";
        auto late = branch; late.number = 4; late.messageId = "<late@test>"; late.subject = "Changed subject"; late.references = branch.messageId;
        auto unrelated = root; unrelated.number = 5; unrelated.messageId = "<unrelated@test>";
        QVERIFY(db.saveHeaders("b:two", {late, sibling, unrelated}));
        QVERIFY(db.saveHeaders("a:one", {root, branch, late}));
        QVERIFY(db.saveHeaders("deleted:old", {sibling}));
        QVERIFY(db.markArticleRead("a:one", late.number));
        const auto rows = db.watchedArticles({root.messageId, branch.messageId}, {"a","b"});
        QHash<QString,QStringList> found;
        for (const auto &row : rows) {
            found[row.anchor].append(row.id);
            if (row.id == late.messageId) QCOMPARE(row.source, "b:two");
        }
        QCOMPARE(found[root.messageId].size(), 4);
        QCOMPARE(found[branch.messageId].size(), 2);
        QVERIFY(found[branch.messageId].contains(late.messageId));
        QVERIFY(!found[branch.messageId].contains(sibling.messageId));
    }

    void storesHeadersAndBodies() {
        if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")))
            QSKIP("Qt SQLite driver is not installed in this environment");
        QTemporaryDir directory;
        Database database;
        QVERIFY(database.open(directory.filePath("test.sqlite")));
        ArticleHeader header; header.number = 1; header.messageId = "<one@example.com>"; header.subject = "Hello";
        QVERIFY(database.saveGroup("test.group"));
        QVERIFY(database.saveHeaders("test.group", {header}));
        QCOMPARE(database.headers("test.group").size(), 1);
        QCOMPARE(database.unreadCount("test.group"), 1);
        QVERIFY(database.markArticleRead("test.group", header.number));
        QCOMPARE(database.unreadCount("test.group"), 0);
        QVERIFY(database.saveBody(header.messageId, "body"));
        QCOMPARE(database.body(header.messageId), QByteArray("body"));
        Article direct; direct.header.messageId = "<direct@example.com>"; direct.header.subject = "Direct"; direct.body = "direct body";
        QVERIFY(database.saveDirectArticle("test.group", direct));
        Article loaded; QString loadedGroup;
        QVERIFY(database.articleByMessageId("<direct@example.com>", &loaded, &loadedGroup));
        QCOMPARE(loaded.body, QByteArray("direct body"));
        QCOMPARE(loadedGroup, QStringLiteral("test.group"));
    }

    void synchronizesCrosspostReadState() {
        if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")))
            QSKIP("Qt SQLite driver is not installed in this environment");
        QTemporaryDir directory;
        Database database;
        QVERIFY(database.open(directory.filePath("crosspost.sqlite")));
        QVERIFY(database.saveGroup("group.one"));
        QVERIFY(database.saveGroup("group.two"));
        ArticleHeader one; one.number = 10; one.messageId = "<same@example.com>";
        ArticleHeader two; two.number = 20; two.messageId = "<same@example.com>";
        QVERIFY(database.saveHeaders("group.one", {one}));
        QVERIFY(database.saveHeaders("group.two", {two}));
        QCOMPARE(database.unreadCount("group.one"), 1);
        QCOMPARE(database.unreadCount("group.two"), 1);
        QVERIFY(database.markMessageIdRead("<same@example.com>"));
        QCOMPARE(database.unreadCount("group.one"), 0);
        QCOMPARE(database.unreadCount("group.two"), 0);
    }
};

QTEST_MAIN(DatabaseTest)
#include "test_database.moc"
