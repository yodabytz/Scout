#include "scoring.h"

#include <QRegularExpression>

namespace {
QString normalizedHeaderName(QString name)
{
    return name.trimmed().toLower();
}

QString authorEmail(const QString &author)
{
    const int left = author.indexOf(QLatin1Char('<'));
    const int right = author.indexOf(QLatin1Char('>'), left + 1);
    if (left >= 0 && right > left) return author.mid(left + 1, right - left - 1).trimmed();
    return author.contains(QLatin1Char('@')) ? author.trimmed() : QString();
}

bool matches(const QString &value, const ScoreRule &rule)
{
    if (rule.regularExpression) {
        const QRegularExpression expression(rule.pattern, QRegularExpression::CaseInsensitiveOption);
        return expression.isValid() && expression.match(value).hasMatch();
    }
    const Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
    switch (rule.matchMode) {
    case ScoreRule::Exact: return value.compare(rule.pattern, sensitivity) == 0;
    case ScoreRule::Wildcard:
        return QRegularExpression(QRegularExpression::wildcardToRegularExpression(rule.pattern),
                                  QRegularExpression::CaseInsensitiveOption).match(value).hasMatch();
    case ScoreRule::RegularExpression: {
        const QRegularExpression expression(rule.pattern, QRegularExpression::CaseInsensitiveOption);
        return expression.isValid() && expression.match(value).hasMatch();
    }
    case ScoreRule::Contains: return value.contains(rule.pattern, sensitivity);
    }
    return false;
}

QMap<QString, QString> valuesFor(const ArticleHeader &article,
                                 const QString &group,
                                 const QMap<QString, QString> &headers,
                                 const QByteArray &body)
{
    QMap<QString, QString> values;
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) values.insert(normalizedHeaderName(it.key()), it.value());
    values.insert(QStringLiteral("subject"), article.subject);
    values.insert(QStringLiteral("from"), article.author);
    values.insert(QStringLiteral("author"), article.author);
    values.insert(QStringLiteral("message-id"), article.messageId);
    values.insert(QStringLiteral("references"), article.references);
    values.insert(QStringLiteral("newsgroups"), group);
    values.insert(QStringLiteral("group"), group);
    values.insert(QStringLiteral("bytes"), QString::number(article.bytes));
    values.insert(QStringLiteral("lines"), QString::number(article.lines));
    values.insert(QStringLiteral("body"), QString::fromUtf8(body));
    return values;
}
}

RuleResult evaluateArticleRules(const ArticleHeader &article, const QString &group,
                                const QMap<QString, QString> &headers,
                                const QByteArray &body, const QVector<ScoreRule> &rules)
{
    RuleResult result;
    if (rules.isEmpty()) return result;
    const auto values = valuesFor(article, group, headers, body);
    const auto allHeaderValues = [&] {
        QStringList result;
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            if (it.key() != QStringLiteral("body") && it.key() != QStringLiteral("bytes") && it.key() != QStringLiteral("lines"))
                result << it.value();
        }
        return result;
    }();
    for (const auto &rule : rules) {
        if (!rule.groupScope.isEmpty() && rule.groupScope.compare(group, Qt::CaseInsensitive) != 0) continue;
        QStringList candidates;
        switch (rule.field) {
        case ScoreRule::Subject: candidates << values.value(QStringLiteral("subject")); break;
        case ScoreRule::Author:
            candidates << values.value(QStringLiteral("author"));
            if (!authorEmail(article.author).isEmpty()) candidates << authorEmail(article.author);
            break;
        case ScoreRule::Group: candidates << values.value(QStringLiteral("group")); break;
        case ScoreRule::MessageId: candidates << values.value(QStringLiteral("message-id")); break;
        case ScoreRule::Header: candidates << values.value(normalizedHeaderName(rule.headerName)); break;
        case ScoreRule::AnyHeader: candidates = allHeaderValues; break;
        case ScoreRule::Bytes: candidates << values.value(QStringLiteral("bytes")); break;
        case ScoreRule::Lines: candidates << values.value(QStringLiteral("lines")); break;
        case ScoreRule::Body: candidates << values.value(QStringLiteral("body")); break;
        }
        bool matched = false;
        for (const auto &candidate : candidates) if (matches(candidate, rule)) { matched = true; break; }
        if (!matched) continue;
        result.matchedRules << rule.pattern;
        switch (rule.action) {
        case ScoreRule::Score: result.score += rule.points; break;
        case ScoreRule::Kill: result.killed = true; break;
        case ScoreRule::IgnoreSubthread: result.ignoreSubthread = true; break;
        case ScoreRule::MarkRead: result.markRead = true; break;
        case ScoreRule::Watch: result.watched = true; break;
        case ScoreRule::SkipBody: result.skipBody = true; break;
        case ScoreRule::Protect: result.protectedArticle = true; break;
        }
    }
    return result;
}

int scoreArticle(const ArticleHeader &article, const QVector<ScoreRule> &rules)
{
    return evaluateArticleRules(article, {}, article.fields, {}, rules).score;
}
