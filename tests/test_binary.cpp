#include "binaries/decoder.h"
#include <QtTest>

class BinaryTest : public QObject {
    Q_OBJECT
private slots:
    void decodesYenc() {
        const QByteArray encoded = QByteArray("=ybegin part=1 total=1 line=128 size=3 name=test.bin\n") + QByteArray("\x8b\x8c\x8d\n", 4) + "=yend size=3 part=1 pcrc32=352441C2\n";
        const auto part = decodeYenc(encoded); QVERIFY(part.valid); QCOMPARE(part.filename, QStringLiteral("test.bin")); QCOMPARE(part.data, QByteArray("abc"));
    }
    void decodesMultipartYencPartSize() {
        const QByteArray encoded = QByteArray("=ybegin part=1 total=2 line=128 size=2 name=two words.bin\n=ypart begin=1 end=1\n")
            + QByteArray("\x8b\n", 2) + "=yend size=2 part=1 pcrc32=E8B7BE43\n";
        const auto part = decodeYenc(encoded);
        QVERIFY2(part.valid, qPrintable(part.error));
        QCOMPARE(part.filename, QStringLiteral("two words.bin"));
        QCOMPARE(part.data, QByteArray("a"));
    }
    void preservesEncodedWhitespaceAtLineEnd() {
        const QByteArray encoded = QByteArray("=ybegin part=1 total=1 line=128 size=1 name=space.bin\n ")
            + "\n=yend size=1 part=1 pcrc32=86DCB8A4\n";
        const auto part = decodeYenc(encoded);
        QVERIFY2(part.valid, qPrintable(part.error));
        QCOMPARE(part.data, QByteArray(1, static_cast<char>(246)));
    }
    void escapedTransportBytesAndChecksums() {
        const QByteArray wire = "=ybegin line=128 size=1 name=escaped.bin\r\n=@\r\n=yend size=1 crc32=bdb2986c\r\n";
        const auto decoded = decodeYenc(wire);
        QVERIFY2(decoded.valid, qPrintable(decoded.error));
        QCOMPARE(decoded.data, QByteArray(1, char(214)));
        auto corrupt = wire;
        corrupt.replace("=@", "=A");
        QVERIFY(!decodeYenc(corrupt).valid);
    }
    void uuencodedTrailingSpaces() {
        const QByteArray wire = "begin 644 zero.bin\r\n!    \r\n`\r\nend\r\n";
        const auto decoded = decodeUuencode(wire);
        QVERIFY2(decoded.valid, qPrintable(decoded.error));
        QCOMPARE(decoded.data, QByteArray(1, char(0)));
        auto truncated = wire;
        truncated.replace("!    ", "!   ");
        QVERIFY(!decodeUuencode(truncated).valid);
    }
    void mismatchedOffsets() {
        auto first = decodeYenc(encodeYencPart("abc", "example.bin", 6, 0, 1, 2));
        auto overlap = decodeYenc(encodeYencPart("def", "example.bin", 6, 2, 2, 2));
        QVERIFY(first.valid && overlap.valid);
        QString error;
        QVERIFY(joinBinaryParts({overlap, first}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }
    void subjectSuppliesMissingPartTotal() {
        QByteArray first = "=ybegin part=1 line=128 size=249601 name=file.bin\n=ypart begin=1 end=249600\n";
        for (int i = 0; i < 1950; ++i) first += QByteArray(128, '*') + '\n';
        first += "=yend size=249600 part=1\n";
        const QByteArray last = "=ybegin part=2 line=128 size=249601 name=file.bin\n=ypart begin=249601 end=249601\n*\n=yend size=1 part=2\n";
        const auto a = decodeYenc(first, "[1/1] file (01/02)");
        const auto b = decodeYenc(last, "[1/1] file (02/02)");
        QVERIFY2(a.valid, qPrintable(a.error));
        QVERIFY2(b.valid, qPrintable(b.error));
        QCOMPARE(joinBinaryParts({b, a}), QByteArray(249601, '\0'));
        QVERIFY(!decodeYenc(first).valid);
        QVERIFY(!decodeYenc(last, "[1/1] file (01/02)").valid);
    }
    void joinsParts() {
        BinaryPart a; a.part = 1; a.total = 2; a.valid = true; a.data = "a";
        BinaryPart b; b.part = 2; b.total = 2; b.valid = true; b.data = "b";
        QString error;
        QVERIFY(joinBinaryParts({a}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        QCOMPARE(joinBinaryParts({b, a}), QByteArray("ab"));
    }
};
QTEST_MAIN(BinaryTest)
#include "test_binary.moc"
