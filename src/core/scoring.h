#pragma once

#include "article.h"

#include <QVector>

struct ScoreRule {
    enum Field { Subject, Author, Group, MessageId } field = Subject;
    QString pattern;
    int points = 0;
    bool regularExpression = false;
};

int scoreArticle(const ArticleHeader &article, const QVector<ScoreRule> &rules);
