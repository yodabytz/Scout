#include "core/article.h"

#include <QtTest>

class ArticleTest : public QObject {
    Q_OBJECT
private slots:
    void messageIdValidationAndExtraction() {
        QVERIFY(isValidMessageId(QStringLiteral("<one@example.com>")));
        QVERIFY(isValidMessageId(QStringLiteral("one@example.com")));
        QVERIFY(!isValidMessageId(QStringLiteral("<bad id@example.com>")));
        QCOMPARE(normalizeMessageId(QStringLiteral("one@example.com")), QStringLiteral("<one@example.com>"));
        QCOMPARE(extractMessageIds(QStringLiteral("<a@example.com> <b@example.com>")), QStringList({QStringLiteral("<a@example.com>"), QStringLiteral("<b@example.com>")}));
    }
    void parsesOverview() {
        const auto article = parseOverviewLine("42\tA subject\tAuthor <a@example.com>\tThu, 12 Dec 2024 10:00:00 +0000\t<42@example.com>\t<41@example.com>\t123\t8\tXref: example 42");
        QCOMPARE(article.number, 42);
        QCOMPARE(article.subject, QStringLiteral("A subject"));
        QCOMPARE(article.messageId, QStringLiteral("<42@example.com>"));
        QCOMPARE(article.lines, 8);
    }

    void decodesUtf8EncodedEmojiHeaders() {
        const auto article = parseOverviewLine("43\tEmoji subject\t=?UTF-8?B?8J+YgA==?= Alice <emoji@example.net>\tThu, 12 Dec 2024 10:00:00 +0000\t<43@example.com>\t\t10\t1");
        QCOMPARE(article.author, QString::fromUtf8("😀 Alice <emoji@example.net>"));
    }

    void quotesText() { QCOMPARE(quoteText("one\ntwo"), QStringLiteral("> one\n> two")); }

    void wrapsAtWordBoundaries() {
        const auto result = wrapTextAtColumns(QStringLiteral("one two three four five six seven eight nine ten"), 20);
        for (const auto &line : result.split(QLatin1Char('\n'))) QVERIFY(line.size() <= 20);
        QVERIFY(!result.contains(QStringLiteral("on\ne")));
        QCOMPARE(wrapTextAtColumns(QStringLiteral("https://example.invalid/a/very-long-unbroken-url"), 20), QStringLiteral("https://example.invalid/a/very-long-unbroken-url"));
        const auto utf8 = wrapTextAtColumns(QString::fromUtf8("one 😀 two 😀 three 😀 four"), 12);
        for (const auto &line : utf8.split(QLatin1Char('\n'))) QVERIFY(line.toUtf8().size() <= 12 || !line.contains(QLatin1Char(' ')));
        QVERIFY(!utf8.contains(QStringLiteral("\xFFFD")));
    }
};

QTEST_MAIN(ArticleTest)
#include "test_article.moc"
