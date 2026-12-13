#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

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
};

struct Article {
    ArticleHeader header;
    QStringList rawHeaders;
    QByteArray body;
};

QString decodeHeaderValue(const QByteArray &value);
ArticleHeader parseOverviewLine(const QByteArray &line);
QString quoteText(const QString &text, const QString &prefix = "> ");
