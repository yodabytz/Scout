#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QMap>

struct ArticleHeader {
    qint64 number = 0;
    QString subject;
    QString author;
    QDateTime date;
    QString messageId;
    QString references;
    qint64 bytes = 0;
    qint64 lines = 0;
    bool read = false;
    // Normalized header fields captured when a full article is available.
    // Overview-only rows still expose the standard fields to rule matching.
    QMap<QString, QString> fields;
};

struct Article {
    ArticleHeader header;
    QStringList rawHeaders;
    QByteArray body;
};

QString defaultReplyIntroduction();
QDateTime parseArticleDate(const QString &value);
QString formatReplyIntroduction(const QString &pattern, const ArticleHeader &article);

QString decodeHeaderValue(const QByteArray &value);
ArticleHeader parseOverviewLine(const QByteArray &line);
QString quoteText(const QString &text, const QString &prefix = "> ");
QString wrapTextAtColumns(const QString &text, int columns = 72);
bool isValidMessageId(const QString &value);
QString normalizeMessageId(const QString &value);
QStringList extractMessageIds(const QString &value);
