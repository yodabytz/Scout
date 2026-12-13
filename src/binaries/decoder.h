#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

struct BinaryPart {
    QString filename;
    int part = 1;
    int total = 1;
    QByteArray data;
    bool valid = false;
    QString error;
};

BinaryPart decodeYenc(const QByteArray &source);
BinaryPart decodeUuencode(const QByteArray &source);
QByteArray joinBinaryParts(const QVector<BinaryPart> &parts, QString *error = nullptr);
