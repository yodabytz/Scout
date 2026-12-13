#include "scoring.h"

#include <QRegularExpression>

int scoreArticle(const ArticleHeader &article, const QVector<ScoreRule> &rules)
{
    int score = 0;
    for (const auto &rule : rules) {
        QString value;
        switch (rule.field) {
        case ScoreRule::Subject: value = article.subject; break;
        case ScoreRule::Author: value = article.author; break;
        case ScoreRule::MessageId: value = article.messageId; break;
        case ScoreRule::Group: break;
        }
        const bool matches = rule.regularExpression
            ? QRegularExpression(rule.pattern, QRegularExpression::CaseInsensitiveOption).match(value).hasMatch()
            : value.contains(rule.pattern, Qt::CaseInsensitive);
        if (matches) score += rule.points;
    }
    return score;
}
