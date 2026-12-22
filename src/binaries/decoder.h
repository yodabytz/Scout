#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <optional>

struct BinaryPart {
    QString filename;
    int part = 1;
    int total = 1;
    QByteArray data;
    qint64 fileSize = -1;
    qint64 offset = -1;
    QByteArray fileCrc;
    bool valid = false;
    QString error;
};

constexpr qint64 yencPartSize = 256 * 1024;
QByteArray encodeYencPart(const QByteArray &bytes, const QString &filename, qint64 fileSize,
                          qint64 offset, int part, int total);
BinaryPart decodeYenc(const QByteArray &source, const QString &subject = {});
BinaryPart decodeUuencode(const QByteArray &source);
std::optional<BinaryPart> decodeArticleAttachment(const QByteArray &source, const QString &subject);
QByteArray joinBinaryParts(const QVector<BinaryPart> &parts, QString *error = nullptr);
