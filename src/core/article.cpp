#include "article.h"

#include <QRegularExpression>

QString decodeHeaderValue(const QByteArray &value)
{
    const QString input = QString::fromUtf8(value).trimmed();
    static const QRegularExpression encodedWord(QStringLiteral("=\\?([^?]+)\\?([bBqQ])\\?([^?]*)\\?="));
    QString output;
    int cursor = 0;
    auto matches = encodedWord.globalMatch(input);
    while (matches.hasNext()) {
        const auto match = matches.next();
        output += input.mid(cursor, match.capturedStart() - cursor);
        QByteArray encoded = match.captured(3).toLatin1();
        QByteArray decoded;
        if (match.captured(2).compare(QStringLiteral("B"), Qt::CaseInsensitive) == 0) {
            decoded = QByteArray::fromBase64(encoded);
        } else {
            decoded.reserve(encoded.size());
            for (int i = 0; i < encoded.size(); ++i) {
                if (encoded.at(i) == '_') { decoded.append(' '); continue; }
                if (encoded.at(i) == '=' && i + 2 < encoded.size()) {
                    bool ok = false; const int byte = QByteArray(encoded.constData() + i + 1, 2).toInt(&ok, 16);
                    if (ok) { decoded.append(static_cast<char>(byte)); i += 2; continue; }
                }
                decoded.append(encoded.at(i));
            }
        }
        // UTF-8 is the normal Usenet charset for emoji. Latin-1 provides a
        // safe fallback for legacy encoded words without losing the rest.
        const QString decodedText = match.captured(1).compare(QStringLiteral("utf-8"), Qt::CaseInsensitive) == 0
            ? QString::fromUtf8(decoded) : QString::fromLatin1(decoded);
        output += decodedText;
        cursor = match.capturedEnd();
    }
    output += input.mid(cursor);
    return output;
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

QString wrapTextAtColumns(const QString &text, int columns)
{
    if (columns < 1) return text;
    const auto normalized = text.toUtf8().replace("\r\n", "\n").replace('\r', '\n');
    const auto inputLines = QString::fromUtf8(normalized).split(QLatin1Char('\n'));
    QStringList output;
    for (QString line : inputLines) {
        if (line.isEmpty() || line.startsWith(QLatin1Char('>')) || line == QStringLiteral("-- ")) {
            output.append(line);
            continue;
        }
        while (line.toUtf8().size() > columns) {
            int cut = line.size();
            while (cut > 0 && line.left(cut).toUtf8().size() > columns) --cut;
            if (cut > 0 && line.at(cut - 1).isLowSurrogate()) --cut;
            while (cut > 0 && !line.at(cut - 1).isSpace()) --cut;
            // A single URL, identifier, or other unbroken token is kept
            // intact. Splitting it would corrupt the transmitted content.
            if (cut == 0) break;
            output.append(line.left(cut).trimmed());
            line = line.mid(cut).trimmed();
        }
        output.append(line);
    }
    return output.join(QLatin1Char('\n'));
}

bool isValidMessageId(const QString &value)
{
    const auto normalized = normalizeMessageId(value);
    if (normalized.size() < 5 || !normalized.startsWith(QLatin1Char('<')) || !normalized.endsWith(QLatin1Char('>'))) return false;
    const auto inner = normalized.mid(1, normalized.size() - 2);
    if (inner.contains(QRegularExpression(QStringLiteral("[\\s\\x00-\\x1f\\x7f<>]")))) return false;
    const int at = inner.lastIndexOf(QLatin1Char('@'));
    return at > 0 && at < inner.size() - 1;
}

QString normalizeMessageId(const QString &value)
{
    QString result = value.trimmed();
    if (result.startsWith(QLatin1Char('<')) && result.endsWith(QLatin1Char('>'))) return result;
    if (!result.isEmpty() && !result.contains(QRegularExpression(QStringLiteral("[\\s<>\\x00-\\x1f\\x7f]")))) return QStringLiteral("<%1>").arg(result);
    return {};
}

QStringList extractMessageIds(const QString &value)
{
    static const QRegularExpression expression(QStringLiteral("<[^<>\\s\\x00-\\x1f\\x7f]+@[^<>\\s\\x00-\\x1f\\x7f]+>"));
    QStringList result;
    auto matches = expression.globalMatch(value);
    while (matches.hasNext()) {
        const auto id = matches.next().captured(0);
        if (isValidMessageId(id)) result.append(id);
    }
    return result;
}
