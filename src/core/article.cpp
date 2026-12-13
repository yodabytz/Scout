#include "article.h"

#include <QRegularExpression>

QString decodeHeaderValue(const QByteArray &value)
{
    return QString::fromUtf8(value).trimmed();
}

ArticleHeader parseOverviewLine(const QByteArray &line)
{
    const auto fields = line.split('\t');
    ArticleHeader result;
    if (fields.size() < 8)
        return result;

    result.number = fields.at(0).toLongLong();
    result.subject = decodeHeaderValue(fields.at(1));
    result.author = decodeHeaderValue(fields.at(2));
    result.messageId = decodeHeaderValue(fields.at(4));
    result.references = decodeHeaderValue(fields.at(5));
    result.bytes = fields.at(6).toLongLong();
    result.lines = fields.at(7).toLongLong();
    result.date = QDateTime::fromString(decodeHeaderValue(fields.at(3)), Qt::RFC2822Date);
    return result;
}

QString quoteText(const QString &text, const QString &prefix)
{
    const auto lines = text.split('\n');
    QStringList quoted;
    quoted.reserve(lines.size());
    for (const auto &line : lines)
        quoted << prefix + line;
    return quoted.join('\n');
}
