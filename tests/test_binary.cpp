#include "binaries/decoder.h"
#include <QtTest>

class BinaryTest : public QObject {
    Q_OBJECT
private slots:
    void decodesYenc() {
        const QByteArray encoded = QByteArray("=ybegin part=1 total=1 line=128 size=3 name=test.bin\n") + QByteArray("\x8b\x8c\x8d\n", 4) + "=yend size=3 part=1 pcrc32=00000000\n";
        const auto part = decodeYenc(encoded); QVERIFY(part.valid); QCOMPARE(part.filename, QStringLiteral("test.bin")); QCOMPARE(part.data, QByteArray("abc"));
    }
    void joinsParts() {
        BinaryPart a; a.part = 1; a.total = 2; a.valid = true; a.data = "a";
        BinaryPart b; b.part = 2; b.total = 2; b.valid = true; b.data = "b";
        QCOMPARE(joinBinaryParts({b, a}), QByteArray("ab"));
    }
};
QTEST_MAIN(BinaryTest)
#include "test_binary.moc"
