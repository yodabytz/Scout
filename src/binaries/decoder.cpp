#include <QCoreApplication>
#include "decoder.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <algorithm>
#include <cstdint>

static quint32 crc32(const QByteArray &data)
{
    quint32 crc = 0xffffffffu;
    for (const auto byte : data) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return crc ^ 0xffffffffu;
}

static QByteArray unescapeYenc(const QByteArray &line)
{
    QByteArray out;
    bool escaped = false;
    for (const auto byte : line) {
        if (escaped) { out.append(static_cast<char>((byte - 64) & 0xff)); escaped = false; }
        else if (byte == '=') escaped = true;
        else out.append(static_cast<char>((byte - 42) & 0xff));
    }
    return out;
}

BinaryPart decodeYenc(const QByteArray &source)
{
    BinaryPart result;
    const auto lines = source.split('\n');
    int begin = -1;
    for (int i = 0; i < lines.size(); ++i) if (lines[i].startsWith("=ybegin")) { begin = i; break; }
    if (begin < 0) { result.error = QCoreApplication::translate("BinaryDecoder", "No yEnc header found"); return result; }
    const auto header = QString::fromLatin1(lines[begin]);
    // The yEnc filename may contain spaces. Capture the complete value to
    // the end of the =ybegin line instead of stopping at the first space.
    const auto nameMatch = QRegularExpression(QStringLiteral("\\bname=(.+)$")).match(header);
    const auto partMatch = QRegularExpression(QStringLiteral("\\bpart=(\\d+)")).match(header);
    const auto totalMatch = QRegularExpression(QStringLiteral("\\btotal=(\\d+)")).match(header);
    result.filename = nameMatch.hasMatch() ? nameMatch.captured(1).trimmed() : QStringLiteral("attachment.bin");
    result.part = partMatch.hasMatch() ? partMatch.captured(1).toInt() : 1;
    result.total = totalMatch.hasMatch() ? totalMatch.captured(1).toInt() : 1;
    int end = -1;
    for (int i = begin + 1; i < lines.size(); ++i) if (lines[i].startsWith("=yend")) { end = i; break; }
    if (end < 0) { result.error = QCoreApplication::translate("BinaryDecoder", "Incomplete yEnc part"); return result; }
    qint64 partBegin = -1;
    qint64 partEnd = -1;
    for (int i = begin + 1; i < end; ++i) {
        const auto line = lines[i].trimmed();
        if (line.startsWith("=ypart")) {
            const auto beginMatch = QRegularExpression(QStringLiteral("\\bbegin=(\\d+)")).match(QString::fromLatin1(line));
            const auto endMatch = QRegularExpression(QStringLiteral("\\bend=(\\d+)")).match(QString::fromLatin1(line));
            if (beginMatch.hasMatch()) partBegin = beginMatch.captured(1).toLongLong();
            if (endMatch.hasMatch()) partEnd = endMatch.captured(1).toLongLong();
            continue;
        }
        // Do not trim encoded data: leading/trailing spaces can represent
        // real binary bytes. Only remove the CR left by CRLF transport.
        QByteArray encodedLine = lines[i];
        if (!encodedLine.isEmpty() && encodedLine.endsWith('\r')) encodedLine.chop(1);
        result.data += unescapeYenc(encodedLine);
    }
    const auto endHeader = QString::fromLatin1(lines[end]);
    const auto sizeMatch = QRegularExpression(QStringLiteral("\\bsize=(\\d+)")).match(endHeader);
    const auto crcMatch = QRegularExpression(QStringLiteral("\\bpcrc32=([0-9a-fA-F]{8})")).match(endHeader);
    const qint64 expectedSize = partBegin >= 0 && partEnd >= partBegin
        ? partEnd - partBegin + 1
        : (sizeMatch.hasMatch() ? sizeMatch.captured(1).toLongLong() : -1);
    if (expectedSize >= 0 && expectedSize != result.data.size()) {
        result.error = QCoreApplication::translate("BinaryDecoder", "yEnc size check failed (expected %1 bytes, decoded %2)").arg(expectedSize).arg(result.data.size());
        return result;
    }
    if (crcMatch.hasMatch()) {
        bool ok = false;
        const quint32 expectedCrc = crcMatch.captured(1).toUInt(&ok, 16);
        if (ok && expectedCrc != crc32(result.data)) {
            result.error = QCoreApplication::translate("BinaryDecoder", "yEnc CRC check failed (expected %1, decoded %2)")
                .arg(crcMatch.captured(1).toUpper()).arg(QString::number(crc32(result.data), 16).toUpper());
            return result;
        }
    }
    result.valid = true;
    return result;
}

BinaryPart decodeUuencode(const QByteArray &source)
{
    BinaryPart result;
    const auto lines = source.split('\n');
    int begin = -1, end = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].startsWith("begin ")) begin = i;
        if (begin >= 0 && lines[i].trimmed() == "end") { end = i; break; }
    }
    if (begin < 0 || end < 0) { result.error = QCoreApplication::translate("BinaryDecoder", "No complete uuencoded part found"); return result; }
    const auto header = lines[begin].trimmed().split(' ');
    result.filename = header.size() >= 3 ? QString::fromLocal8Bit(header.at(2)) : QStringLiteral("attachment.bin");
    for (int i = begin + 1; i < end; ++i) {
        const auto line = lines[i].trimmed(); if (line.isEmpty()) continue;
        const int length = (line.at(0) - 32) & 63;
        int produced = 0;
        for (int j = 1; j + 3 < line.size() && produced < length; j += 4) {
            const int a = (line[j] - 32) & 63, b = (line[j+1] - 32) & 63, c = (line[j+2] - 32) & 63, d = (line[j+3] - 32) & 63;
            const char bytes[] = { char((a << 2) | (b >> 4)), char((b << 4) | (c >> 2)), char((c << 6) | d) };
            for (const auto byte : bytes) if (produced++ < length) result.data.append(byte);
        }
    }
    result.valid = true;
    return result;
}

QByteArray joinBinaryParts(const QVector<BinaryPart> &parts, QString *error)
{
    if (parts.isEmpty()) { if (error) *error = QCoreApplication::translate("BinaryDecoder", "No parts"); return {}; }
    QVector<BinaryPart> sorted = parts;
    std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.part < b.part; });
    const int total = sorted.first().total;
    for (int i = 0; i < sorted.size(); ++i) if (!sorted[i].valid || sorted[i].part != i + 1 || sorted[i].total != total) { if (error) *error = QCoreApplication::translate("BinaryDecoder", "Missing or invalid binary part"); return {}; }
    QByteArray result; for (const auto &part : sorted) result += part.data; return result;
}
