#pragma once

#include "article.h"

#include <QVector>
#include <QStringList>

struct ScoreRule {
    enum Field { Subject, Author, Group, MessageId, AnyHeader, Header, Bytes, Lines, Body } field = Subject;
    enum MatchMode { Contains, Exact, Wildcard, RegularExpression };
    enum Action { Score, Kill, IgnoreSubthread, MarkRead, Watch, SkipBody, Protect };
    QString pattern;
    QString headerName;
    // Empty means global; otherwise the rule applies only to this newsgroup.
    QString groupScope;
    int points = 0;
    MatchMode matchMode = Contains;
    Action action = Score;
    // Kept for settings compatibility with Scout 0.1.0 and earlier.
    bool regularExpression = false;
};

struct RuleResult {
    int score = 0;
    bool killed = false;
    bool ignoreSubthread = false;
    bool markRead = false;
    bool watched = false;
    bool skipBody = false;
    bool protectedArticle = false;
    QStringList matchedRules;
};

RuleResult evaluateArticleRules(const ArticleHeader &article,
                                const QString &group,
                                const QMap<QString, QString> &headers,
                                const QByteArray &body,
                                const QVector<ScoreRule> &rules);
int scoreArticle(const ArticleHeader &article, const QVector<ScoreRule> &rules);
