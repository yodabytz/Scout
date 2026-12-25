#pragma once

#include <QBuffer>
#include <QIcon>
#include <QImageReader>
#include <QJsonObject>
#include <QPixmap>

inline QIcon pluginIcon(const QJsonObject &manifest)
{
    QByteArray imageBytes = QByteArray::fromBase64(manifest["iconPng"].toString().toLatin1());
    QBuffer imageBuffer(&imageBytes);
    imageBuffer.open(QIODevice::ReadOnly);
    QImageReader reader(&imageBuffer, "png");
    const QSize size = reader.size();
    QImage image;
    if (!size.isEmpty() && size.width() <= 256 && size.height() <= 256)
        image = reader.read();
    return image.isNull() ? QIcon{} : QIcon(QPixmap::fromImage(image));
}
