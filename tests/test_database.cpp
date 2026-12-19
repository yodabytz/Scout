#include "storage/database.h"

#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

class DatabaseTest : public QObject {
    Q_OBJECT
private slots:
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
