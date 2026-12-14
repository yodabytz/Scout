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
        QVERIFY(part.valid);
        QCOMPARE(part.filename, QStringLiteral("two words.bin"));
        QCOMPARE(part.data, QByteArray("a"));
    }
    void preservesEncodedWhitespaceAtLineEnd() {
        const QByteArray encoded = QByteArray("=ybegin part=1 total=1 line=128 size=1 name=space.bin\n ")
            + "\n=yend size=1 part=1 pcrc32=86DCB8A4\n";
        const auto part = decodeYenc(encoded);
        QVERIFY(part.valid);
        QCOMPARE(part.data, QByteArray(1, static_cast<char>(246)));
    }
    void joinsParts() {
        BinaryPart a; a.part = 1; a.total = 2; a.valid = true; a.data = "a";
        BinaryPart b; b.part = 2; b.total = 2; b.valid = true; b.data = "b";
        QCOMPARE(joinBinaryParts({b, a}), QByteArray("ab"));
    }
};
QTEST_MAIN(BinaryTest)
#include "test_binary.moc"
