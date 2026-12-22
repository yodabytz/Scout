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

QByteArray encodeYencPart(const QByteArray &bytes, const QString &filename, qint64 fileSize,
                          qint64 offset, int part, int total)
{
    const auto index = QByteArray::number(part);
    QByteArray out = "=ybegin ";
    if (total > 1) out += "part=" + index + " total=" + QByteArray::number(total) + " ";
    out += "line=128 size=" + QByteArray::number(fileSize) + " name=" + filename.toUtf8() + "\r\n";
    if (total > 1)
        out += "=ypart begin=" + QByteArray::number(offset + 1) + " end=" + QByteArray::number(offset + bytes.size()) + "\r\n";
    int column = 0;
    for (const char byte : bytes) {
        const auto value = static_cast<unsigned char>(static_cast<unsigned char>(byte) + 42);
        // Escape dots and whitespace too so the encoded body is safe for NNTP transport.
        const bool escape = !value || value == '=' || value == '.' || value == ' ' || value == '\t' || value == '\r' || value == '\n';
        const int width = escape ? 2 : 1;
        if (column + width > 128) { out += "\r\n"; column = 0; }
        if (escape) out += '=';
        out += static_cast<char>(escape ? value + 64 : value);
        column += width;
    }
    if (column) out += "\r\n";
    out += "=yend size=" + QByteArray::number(bytes.size());
    if (total > 1) out += " part=" + index;
    out += (total > 1 ? " pcrc32=" : " crc32=") + QByteArray::number(crc32(bytes), 16).rightJustified(8, '0') + "\r\n";
    return out;
}

static bool unescapeYenc(const QByteArray &line, QByteArray &out)
{
    bool escaped = false;
    for (const auto byte : line) {
        if (escaped) { out.append(static_cast<char>((byte - 64 - 42) & 0xff)); escaped = false; }
        else if (byte == '=') escaped = true;
        else out.append(static_cast<char>((byte - 42) & 0xff));
    }
    return !escaped;
}

BinaryPart decodeYenc(const QByteArray &source, const QString &subject)
{
    BinaryPart result;
    const auto lines = source.split('\n');
    int begin = -1;
    for (int i = 0; i < lines.size(); ++i) if (lines[i].startsWith("=ybegin")) { begin = i; break; }
    if (begin < 0) { result.error = QCoreApplication::translate("BinaryDecoder", "No yEnc header found"); return result; }
    const auto header = lines[begin].isValidUtf8() ? QString::fromUtf8(lines[begin]) : QString::fromLatin1(lines[begin]);
    // The yEnc filename may contain spaces. Capture the complete value to
    // the end of the =ybegin line instead of stopping at the first space.
    const auto nameMatch = QRegularExpression(QStringLiteral("\\bname=(.+)$")).match(header);
    const auto attributes = header.section(QStringLiteral(" name="), 0, 0);
    const auto partMatch = QRegularExpression(QStringLiteral("\\bpart=(\\d+)")).match(attributes);
    const auto totalMatch = QRegularExpression(QStringLiteral("\\btotal=(\\d+)")).match(attributes);
    result.filename = nameMatch.hasMatch() ? nameMatch.captured(1).trimmed() : QStringLiteral("attachment.bin");
    result.part = partMatch.hasMatch() ? partMatch.captured(1).toInt() : 1;
    result.total = totalMatch.hasMatch() ? totalMatch.captured(1).toInt() : 1;
    const auto size = QRegularExpression(QStringLiteral("\\bsize=(\\d+)")).match(attributes);
    result.fileSize = size.hasMatch() ? size.captured(1).toLongLong() : -1;
    if (partMatch.hasMatch() && !totalMatch.hasMatch()) {
        // A multipart yEnc header can omit total. Posters commonly put the
        // segment count after a separate archive/file count in the subject.
        static const QRegularExpression segment(QStringLiteral(
            R"((?:\[|\()\s*(\d+)\s*(?:/|of)\s*(\d+)\s*(?:\]|\))\s*$)"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = segment.match(subject);
        if (match.hasMatch() && match.captured(1).toInt() == result.part)
            result.total = match.captured(2).toInt();
        else if (result.part != 1 || result.fileSize < 0) {
            result.error = QCoreApplication::translate("BinaryDecoder", "Cannot determine the total number of yEnc parts from the header or subject");
            return result;
        }
    }
    if (result.part < 1 || result.part > result.total) {
        result.error = QCoreApplication::translate("BinaryDecoder", "Invalid yEnc part number");
        return result;
    }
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
        if (!unescapeYenc(encodedLine, result.data)) {
            result.error = QCoreApplication::translate("BinaryDecoder", "Incomplete yEnc escape");
            return result;
        }
    }
    const auto endHeader = QString::fromLatin1(lines[end]);
    const auto sizeMatch = QRegularExpression(QStringLiteral("\\bsize=(\\d+)")).match(endHeader);
    const auto partCrc = QRegularExpression(QStringLiteral("\\bpcrc32=([0-9a-fA-F]{8})\\b")).match(endHeader);
    const auto fullCrc = QRegularExpression(QStringLiteral("\\bcrc32=([0-9a-fA-F]{8})\\b")).match(endHeader);
    result.fileCrc = fullCrc.captured(1).toLatin1().toLower();
    const auto crcMatch = partCrc.hasMatch() ? partCrc : (result.total == 1 ? fullCrc : QRegularExpressionMatch{});
    result.offset = partBegin >= 1 ? partBegin - 1 : -1;
    const qint64 footerSize = sizeMatch.captured(1).toLongLong();
    // Some posters repeat the whole file size in each footer. The inclusive
    // part range still gives the exact byte count for these articles.
    const qint64 expectedSize = result.total > 1 && footerSize == result.fileSize && result.offset >= 0
        ? partEnd - result.offset : footerSize;
    if (result.total == 1 && result.fileSize >= 0 && result.fileSize != result.data.size()) {
        result.error = QCoreApplication::translate("BinaryDecoder", "The header declares a %1-byte file, but this article contains %2 bytes. Check the multipart count in the subject.").arg(result.fileSize).arg(result.data.size());
        return result;
    }
    if ((result.total > 1 || partBegin >= 0 || partEnd >= 0) &&
        (result.offset < 0 || partEnd - result.offset != result.data.size() || partEnd > result.fileSize)) {
        result.error = QCoreApplication::translate("BinaryDecoder", "The yEnc byte range does not match the decoded part or file size");
        return result;
    }
    if (!sizeMatch.hasMatch() || result.data.size() != expectedSize) {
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
        if (begin < 0 && lines[i].startsWith("begin ")) begin = i;
        if (begin >= 0 && lines[i].trimmed() == "end") { end = i; break; }
    }
    if (begin < 0 || end < 0) { result.error = QCoreApplication::translate("BinaryDecoder", "No complete uuencoded part found"); return result; }
    result.filename = QString::fromLocal8Bit(lines[begin].trimmed()).section(
        QRegularExpression(QStringLiteral(" +")), 2, -1, QString::SectionSkipEmpty);
    for (int i = begin + 1; i < end; ++i) {
        auto line = lines[i];
        if (line.endsWith('\r')) line.chop(1);
        if (line.isEmpty()) continue;
        const int length = (line.at(0) - 32) & 63;
        if (line.size() != 1 + 4 * ((length + 2) / 3) ||
            std::any_of(line.cbegin(), line.cend(), [](char c) { return c < ' ' || c > '`'; })) {
            result.error = QCoreApplication::translate("BinaryDecoder", "Invalid uuencoded data line");
            return result;
        }
        int produced = 0;
        for (int j = 1; j + 3 < line.size() && produced < length; j += 4) {
            const int a = (line[j] - 32) & 63, b = (line[j+1] - 32) & 63, c = (line[j+2] - 32) & 63, d = (line[j+3] - 32) & 63;
            const char bytes[] = { char((a << 2) | (b >> 4)), char((b << 4) | (c >> 2)), char((c << 6) | d) };
            for (const auto byte : bytes) if (produced++ < length) result.data.append(byte);
        }
        if (produced < length) { result.error = QCoreApplication::translate("BinaryDecoder", "Incomplete uuencoded line"); return result; }
    }
    result.valid = true;
    return result;
}

// Test only whole, unquoted control lines. Prose and quoted examples must
// remain readable, even when they mention the names of the encodings.
std::optional<BinaryPart> decodeArticleAttachment(const QByteArray &source, const QString &subject)
{
    static const QRegularExpression yencHeader(QStringLiteral(
        R"(^=ybegin +(?=(?:[^ ]+ +)*line=[1-9][0-9]* +)(?=(?:[^ ]+ +)*size=[0-9]+ +)(?:[^ ]+ +)*name=\S.*$)"));
    static const QRegularExpression uuHeader(QStringLiteral(R"(^begin +[0-7]{3,4} +\S.*$)"));
    std::optional<BinaryPart> damaged;
    qsizetype next = 0;
    while ((next = source.indexOf("begin ", next)) >= 0) {
        const qsizetype marker = next;
        next += 6;
        const bool yenc = marker >= 2 && source.at(marker - 2) == '=' && source.at(marker - 1) == 'y';
        const qsizetype start = yenc ? marker - 2 : marker;
        if (start && source.at(start - 1) != '\n') continue;
        const auto end = source.indexOf('\n', next);
        const auto line = QString::fromLatin1(source.constData() + start,
            (end < 0 ? source.size() : end) - start).trimmed();
        if (!(yenc ? yencHeader : uuHeader).match(line).hasMatch()) continue;
        auto part = yenc ? decodeYenc(source.mid(start), subject) : decodeUuencode(source.mid(start));
        if (part.valid) return part;
        if (!damaged) damaged = std::move(part);
    }
    return damaged;
}

QByteArray joinBinaryParts(const QVector<BinaryPart> &parts, QString *error)
{
    if (parts.isEmpty()) { if (error) *error = QCoreApplication::translate("BinaryDecoder", "No parts"); return {}; }
    QVector<BinaryPart> sorted = parts;
    std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.part < b.part; });
    const int total = sorted.first().total;
    if (sorted.size() != total) { if (error) *error = QCoreApplication::translate("BinaryDecoder", "Missing binary parts"); return {}; }
    for (int i = 0; i < sorted.size(); ++i) if (sorted[i].filename != sorted.first().filename || !sorted[i].valid || sorted[i].part != i + 1 || sorted[i].total != total) { if (error) *error = QCoreApplication::translate("BinaryDecoder", "Missing or invalid binary part"); return {}; }
    QByteArray result;
    for (const auto &part : sorted) {
        if (part.fileSize != sorted.first().fileSize || (part.offset >= 0 && part.offset != result.size())) {
            if (error) *error = QCoreApplication::translate("BinaryDecoder", "Inconsistent yEnc part offsets");
            return {};
        }
        result += part.data;
    }
    if ((sorted.first().fileSize >= 0 && result.size() != sorted.first().fileSize) ||
        (!sorted.last().fileCrc.isEmpty() && sorted.last().fileCrc.toUInt(nullptr, 16) != crc32(result))) {
        if (error) *error = QCoreApplication::translate("BinaryDecoder", "Complete file size or CRC check failed");
        return {};
    }
    return result;
}
