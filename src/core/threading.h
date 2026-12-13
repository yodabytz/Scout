#pragma once

#include "article.h"

#include <QHash>
#include <QVector>

struct ThreadNode {
    ArticleHeader article;
    QVector<int> children;
    int parent = -1;
    int depth = 0;
};

QVector<ThreadNode> buildThreadTree(const QVector<ArticleHeader> &articles);
