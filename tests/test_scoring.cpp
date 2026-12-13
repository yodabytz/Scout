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
};
QTEST_MAIN(ScoringTest)
#include "test_scoring.moc"
