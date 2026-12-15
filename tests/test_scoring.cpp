#include "core/scoring.h"
#include <QtTest>

class ScoringTest : public QObject {
    Q_OBJECT
private slots:
    void scoresMatchingRules() {
        ArticleHeader article; article.subject = "Important announcement"; article.author = "Alice";
        ScoreRule rule; rule.field = ScoreRule::Subject; rule.pattern = "important"; rule.points = 10;
        QCOMPARE(scoreArticle(article, {rule}), 10);
    }

    void matchesArbitraryHeadersAndWildcards() {
        ArticleHeader article; article.subject = "ordinary";
        QMap<QString, QString> headers{{"X-Spam-Score", "3.7"}, {"X-Topic", "Whiskey"}};
        ScoreRule header; header.field = ScoreRule::Header; header.headerName = "x-spam-score"; header.pattern = "3.*"; header.matchMode = ScoreRule::Wildcard; header.points = -20;
        ScoreRule any; any.field = ScoreRule::AnyHeader; any.pattern = "whisk"; any.points = 4;
        const auto result = evaluateArticleRules(article, "rb.test", headers, {}, {header, any});
        QCOMPARE(result.score, -16);
    }

    void killAndIgnoreActionsAreReported() {
        ArticleHeader article; article.author = "Noisy Poster";
        ScoreRule kill; kill.field = ScoreRule::Author; kill.pattern = "noisy"; kill.action = ScoreRule::Kill;
        ScoreRule ignore; ignore.field = ScoreRule::Subject; ignore.pattern = "reply"; ignore.action = ScoreRule::IgnoreSubthread;
        const auto result = evaluateArticleRules(article, "rb.test", {}, {}, {kill, ignore});
        QVERIFY(result.killed);
        QVERIFY(!result.ignoreSubthread);
    }

    void authorWildcardMatchesEmailInsideDisplayName() {
        ArticleHeader article; article.author = "Blain <Blain@example.net>";
        ScoreRule rule; rule.field = ScoreRule::Author; rule.pattern = "Blain@*";
        rule.matchMode = ScoreRule::Wildcard; rule.action = ScoreRule::Kill;
        QVERIFY(evaluateArticleRules(article, "rb.test", {}, {}, {rule}).killed);
    }

    void authorFieldMatchesEmojiText() {
        ArticleHeader article; article.author = QString::fromUtf8("😀 Alice <emoji@example.net>");
        ScoreRule emoji; emoji.field = ScoreRule::Author; emoji.pattern = QString::fromUtf8("😀 Alice"); emoji.matchMode = ScoreRule::Contains; emoji.action = ScoreRule::Kill;
        QVERIFY(evaluateArticleRules(article, "rb.test", {}, {}, {emoji}).killed);
    }

    void wildcardAndRegexModesAreDistinctAndCaseInsensitive() {
        ArticleHeader article; article.subject = "Scout release candidate";
        ScoreRule wildcard; wildcard.field = ScoreRule::Subject; wildcard.pattern = "Scout * candidate"; wildcard.matchMode = ScoreRule::Wildcard; wildcard.action = ScoreRule::Kill;
        QVERIFY(evaluateArticleRules(article, "rb.test", {}, {}, {wildcard}).killed);

        ScoreRule regex; regex.field = ScoreRule::Subject; regex.pattern = "release\\s+candidate$"; regex.matchMode = ScoreRule::RegularExpression; regex.regularExpression = true; regex.action = ScoreRule::Kill;
        QVERIFY(evaluateArticleRules(article, "rb.test", {}, {}, {regex}).killed);

        ScoreRule invalid; invalid.field = ScoreRule::Subject; invalid.pattern = "[unterminated"; invalid.matchMode = ScoreRule::RegularExpression; invalid.regularExpression = true; invalid.action = ScoreRule::Kill;
        QVERIFY(!evaluateArticleRules(article, "rb.test", {}, {}, {invalid}).killed);
    }

    void groupScopedRuleDoesNotLeak() {
        ArticleHeader article; article.subject = "blocked";
        ScoreRule rule; rule.field = ScoreRule::Subject; rule.pattern = "blocked";
        rule.groupScope = "rb.private"; rule.action = ScoreRule::Kill;
        QVERIFY(evaluateArticleRules(article, "rb.private", {}, {}, {rule}).killed);
        QVERIFY(!evaluateArticleRules(article, "alt.test", {}, {}, {rule}).killed);
    }
};
QTEST_MAIN(ScoringTest)
#include "test_scoring.moc"
