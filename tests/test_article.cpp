#include "core/article.h"

#include <QtTest>

class ArticleTest : public QObject {
    Q_OBJECT
private slots:
    void parsesOverview() {
        const auto article = parseOverviewLine("42\tA subject\tAuthor <a@example.com>\tThu, 12 Dec 2024 10:00:00 +0000\t<42@example.com>\t<41@example.com>\t123\t8\tXref: example 42");
        QCOMPARE(article.number, 42);
        QCOMPARE(article.subject, QStringLiteral("A subject"));
        QCOMPARE(article.messageId, QStringLiteral("<42@example.com>"));
        QCOMPARE(article.lines, 8);
    }

    void quotesText() { QCOMPARE(quoteText("one\ntwo"), QStringLiteral("> one\n> two")); }
};

QTEST_MAIN(ArticleTest)
#include "test_article.moc"
