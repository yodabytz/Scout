#include "article.h"

#include <QRegularExpression>
#include <QLocale>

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
    result.date = parseArticleDate(decodeHeaderValue(fields.at(3)));
    return result;
}

QDateTime parseArticleDate(const QString &value)
{
    const auto text = value.trimmed();
    auto date = QDateTime::fromString(text, Qt::RFC2822Date);
    if (date.isValid()) return date;
    date = QDateTime::fromString(text, Qt::ISODate);
    if (date.isValid()) return date;
    const auto match = QRegularExpression(QStringLiteral("(?:^|,\\s*)(\\d{1,2})\\s+([A-Za-z]{3})\\s+(\\d{4})\\s+(\\d{2}):(\\d{2})(?::(\\d{2}))?\\s*([+-])(\\d{2})(?::?(\\d{2}))?")).match(text);
    if (!match.hasMatch()) return {};
    const QString normalized = QStringLiteral("%1 %2 %3").arg(match.captured(1), match.captured(2), match.captured(3));
    const auto parsedDate = QLocale::c().toDate(normalized, QStringLiteral("d MMM yyyy"));
    const auto parsedTime = QTime(match.captured(4).toInt(), match.captured(5).toInt(), match.captured(6).isEmpty() ? 0 : match.captured(6).toInt());
    const int offset = (match.captured(8).toInt() * 3600 + match.captured(9).toInt() * 60) * (match.captured(7) == QStringLiteral("-") ? -1 : 1);
    if (!parsedDate.isValid() || !parsedTime.isValid()) return {};
    return QDateTime(parsedDate, parsedTime, Qt::OffsetFromUTC, offset);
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

QString defaultReplyIntroduction()
{
    return QStringLiteral("On %Y-%m-%d at %H:%M, {name} wrote:");
}

QString formatReplyIntroduction(const QString &pattern, const ArticleHeader &article)
{
    QString name = article.author.trimmed();
    QString email;
    const auto address = QRegularExpression(QStringLiteral("^(.*?)<([^<>]+)>$")).match(name);
    if (address.hasMatch()) {
        name = address.captured(1).trimmed();
        email = address.captured(2).trimmed();
        if (name.startsWith(QLatin1Char('"')) && name.endsWith(QLatin1Char('"'))) name = name.mid(1, name.size() - 2);
        if (name.isEmpty()) name = email;
    } else if (name.contains(QLatin1Char('@'))) email = name;
    const QMap<QString, QString> values{
        {QStringLiteral("{name}"), name}, {QStringLiteral("{author}"), article.author},
        {QStringLiteral("{email}"), email}, {QStringLiteral("{subject}"), article.subject},
        {QStringLiteral("{message-id}"), article.messageId},
        {QStringLiteral("{date}"), article.date.isValid() ? article.date.toString(Qt::ISODate) : QString()},
        {QStringLiteral("{time}"), article.date.isValid() ? article.date.toString(QStringLiteral("HH:mm:ss")) : QString()},
        {QStringLiteral("{timezone}"), article.date.isValid() ? article.date.toString(QStringLiteral("t")) : QString()}
    };
    const QMap<QChar, QString> dateFormats{
        {'d', "dd"}, {'m', "MM"}, {'y', "yy"}, {'Y', "yyyy"},
        {'H', "HH"}, {'I', "hh"}, {'M', "mm"}, {'S', "ss"},
        {'a', "ddd"}, {'A', "dddd"}, {'b', "MMM"}, {'B', "MMMM"}, {'p', "AP"}
    };
    // One pass: placeholders inside an author's name or subject remain literal.
    QString output;
    for (qsizetype i = 0; i < pattern.size(); ++i) {
        if (pattern.at(i) == QLatin1Char('{')) {
            const auto end = pattern.indexOf(QLatin1Char('}'), i + 1);
            const auto token = end < 0 ? QString() : pattern.mid(i, end - i + 1);
            if (values.contains(token)) { output += values.value(token); i = end; continue; }
        }
        if (pattern.at(i) == QLatin1Char('%') && i + 1 < pattern.size()) {
            const auto code = pattern.at(i + 1);
            if (code == QLatin1Char('%')) { output += code; ++i; continue; }
            if (dateFormats.contains(code) || code == QLatin1Char('z')) {
                if (article.date.isValid()) {
                    if (code == QLatin1Char('z')) {
                        const int offset = article.date.offsetFromUtc();
                        output += QStringLiteral("%1%2%3").arg(offset < 0 ? '-' : '+')
                            .arg(qAbs(offset) / 3600, 2, 10, QLatin1Char('0'))
                            .arg(qAbs(offset) % 3600 / 60, 2, 10, QLatin1Char('0'));
                    } else if (code == QLatin1Char('I')) {
                        output += QStringLiteral("%1").arg((article.date.time().hour() + 11) % 12 + 1, 2, 10, QLatin1Char('0'));
                    } else output += QLocale().toString(article.date, dateFormats.value(code));
                }
                ++i; continue;
            }
        }
        output += pattern.at(i);
    }
    return output;
}
