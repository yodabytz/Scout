#include "storage/database.h"
#include "storage/transfer.h"
#include <QColor>
#include <QUuid>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QString password = QStringLiteral("Synthetic test workspace – December");
const QString imageKey = QStringLiteral("appearance/themes/CatScan/images/light/icon-compose");
bool put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return QDir().mkpath(QFileInfo(f).absolutePath()) && f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}
QByteArray read(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

void makeBackup(const QString &file)
{
    QTemporaryDir source, external;
    QVERIFY(source.isValid() && external.isValid());
    Database db;
    QVERIFY(db.open(source.filePath("scout.sqlite")));
    Article article;
    article.header.number = 5;
    article.header.messageId = "<migration@fixture.invalid>";
    article.header.subject = "Restored subject";
    article.header.author = "Test";
    article.body = "Saved article body";
    article.rawHeaders = {"X-Test: retained"};
    QVERIFY(db.saveHeaders("scope:test.group", {article.header}));
    QVERIFY(db.saveBody(article.header.messageId, article.body));
    QVERIFY(db.saveRawHeaders("scope:test.group", 5, article.rawHeaders));
    QVERIFY(db.markGroupRead("scope:test.group"));
    QVERIFY(db.createFolder("scope", {}, "Saved"));
    QVERIFY(db.createFolder("scope", "Saved", "Nested"));
    QVERIFY(db.fileOpenedArticle("scope", "Saved / Nested", "test.group", article));
    QVERIFY(db.addFolderRule("scope", "Saved / Nested", "subject", "test"));

    QSettings settings(source.filePath("fixture.ini"), QSettings::IniFormat);
    settings.setValue("profiles/Second/server/password", QStringLiteral("synthetic credential only"));
    settings.setValue("profiles/Second/profile/customHeaders/1/value", QStringLiteral("München"));
    settings.setValue("window/geometry", QByteArray("\0\xff", 2));
    settings.setValue("appearance/themes/CatScan/light/body", QColor(1, 2, 3));
    settings.setValue("readerSessions/scope", QVariantMap{{"active", 1}, {"tabs", QVariantList{QVariantMap{{"date", QDate(2026,12,20)}}}}});
    settings.setValue("writing/personalWords", QStringList{"Krellix", "Cerberix"});
    settings.setValue("future/unknownSetting", QStringList{"one","two"});
    settings.setValue("appearance/themes/CatScan/iconHoverGrow", 10);
    const QString image = source.filePath("themes/CatScan/images/icon.png");
    QVERIFY(put(image, "artwork"));
    QVERIFY(put(source.filePath("themes/CatScan/images/legacy.png"), "fallback"));
    settings.setValue(imageKey, image);
    const auto dictionary = external.filePath("personal.dic");
    QVERIFY(put(dictionary, "1\nreader\n"));
    QVERIFY(put(external.filePath("personal.aff"), "SET UTF-8"));
    settings.setValue("writing/dictionaryPath", dictionary);
    QString error;
    QVERIFY2(ScoutTransfer::writeBackup(file, password, settings, db, source.path(), &error), qPrintable(error));
}

void checkBackup(const QString &file)
{
    QTemporaryDir target;
    QSettings settings(target.filePath("target.ini"), QSettings::IniFormat);
    settings.setValue("prior/value", true);
    QString error;
    QVERIFY(!ScoutTransfer::stageRestore(file, "wrong", target.path(), &error));
    QVERIFY(settings.value("prior/value").toBool());
    QVERIFY(!QFile::exists(target.filePath("pending-transfer")));
    QVERIFY2(ScoutTransfer::stageRestore(file, password, target.path(), &error), qPrintable(error));
    QVERIFY(settings.value("prior/value").toBool());
    QVERIFY2(ScoutTransfer::activatePending(settings, target.path(), &error), qPrintable(error));
    QVERIFY(!settings.contains("prior/value"));
    QVERIFY(settings.value("profiles/Second/server/password").toString() == "synthetic credential only");
    QCOMPARE(settings.value("profiles/Second/profile/customHeaders/1/value").toString(), QString("München"));
    QCOMPARE(settings.value("writing/personalWords").toStringList(), (QStringList{"Krellix", "Cerberix"}));
    QCOMPARE(settings.value("future/unknownSetting").toStringList(), (QStringList{"one","two"}));
    QCOMPARE(settings.value("window/geometry").toByteArray(), QByteArray("\0\xff", 2));
    QCOMPARE(settings.value("appearance/themes/CatScan/light/body").value<QColor>(), QColor(1,2,3));
    QCOMPARE(settings.value("appearance/themes/CatScan/iconHoverGrow").toInt(), 10);
    const auto tabs = settings.value("readerSessions/scope").toMap();
    QCOMPARE(tabs.value("active").toInt(), 1);
    QCOMPARE(tabs.value("tabs").toList().first().toMap().value("date").toDate(), QDate(2026,12,20));
    const auto root = target.filePath(settings.value("storage/transferGeneration").toString());
    QCOMPARE(read(settings.value(imageKey).toString()), QByteArray("artwork"));
    QCOMPARE(read(QDir(root).filePath("themes/CatScan/images/legacy.png")), QByteArray("fallback"));
    const auto dict = settings.value("writing/dictionaryPath").toString();
    QCOMPARE(read(dict), QByteArray("1\nreader\n"));
    QCOMPARE(read(QFileInfo(dict).dir().filePath("personal.aff")), QByteArray("SET UTF-8"));
    Database restored;
    QVERIFY(restored.open(QDir(root).filePath("scout.sqlite")));
    auto headers = restored.headers("scope:test.group");
    QCOMPARE(headers.size(), 1);
    QVERIFY(headers.first().read);
    QCOMPARE(restored.body(headers.first().messageId), QByteArray("Saved article body"));
    QCOMPARE(restored.rawHeaders("scope:test.group", 5), QStringList{"X-Test: retained"});
    auto filed = restored.filedArticles("scope", "Saved / Nested");
    QCOMPARE(filed.size(), 1);
    QCOMPARE(restored.folderRules("scope", "Saved / Nested").size(), 1);
    Article saved;
    QVERIFY(restored.filedArticle("scope", filed.first().id, &saved));
    QCOMPARE(saved.body, QByteArray("Saved article body"));
    QVERIFY(!QFile::exists(QDir(root).filePath("preferences.bin")));
}
}

class TransferTest : public QObject {
    Q_OBJECT
private slots:
    void roundTrip() {
        QTemporaryDir temp;
        const auto file = temp.filePath("Scout.scout-backup");
        makeBackup(file);
        if (QTest::currentTestFailed()) return;
        checkBackup(file);
        if (QTest::currentTestFailed()) return;
        auto bytes = read(file);
        QVERIFY(!bytes.contains("synthetic credential"));
        bytes.truncate(bytes.size()/2);
        QVERIFY(put(file, bytes));
        QTemporaryDir destination;
        QString error;
        QVERIFY(!ScoutTransfer::stageRestore(file, password, destination.path(), &error));
        QVERIFY(!QFile::exists(destination.filePath("pending-transfer")));
    }
    void installedCopy() {
        const auto dbCopy = qEnvironmentVariable("SCOUT_TEST_LIBRARY_COPY");
        const auto source = qEnvironmentVariable("SCOUT_TEST_ASSET_SOURCE");
        if (dbCopy.isEmpty() || source.isEmpty()) QSKIP("Requires a disposable copy of an installed library.");
        Database db;
        QVERIFY(db.open(dbCopy));
        QSettings installed(QSettings::NativeFormat, QSettings::UserScope, "Scout", "Scout");
        installed.setFallbacksEnabled(false);
        QTemporaryDir privateDir;
        const auto file = privateDir.filePath("private.scout-backup");
        const auto secret = QUuid::createUuid().toString() + QUuid::createUuid().toString();
        QString error;
        QVERIFY2(ScoutTransfer::writeBackup(file, secret, installed, db, source, &error), qPrintable(error));
        QTemporaryDir destination;
        QSettings restored(destination.filePath("settings.ini"), QSettings::IniFormat);
        QVERIFY2(ScoutTransfer::stageRestore(file, secret, destination.path(), &error), qPrintable(error));
        QVERIFY2(ScoutTransfer::activatePending(restored, destination.path(), &error), qPrintable(error));
        int count = 0, linkedFiles = 0;
        for (const auto &key : installed.allKeys()) {
            if (key == "storage/transferGeneration") continue;
            QVERIFY(restored.contains(key));
            const auto original = installed.value(key);
            const auto result = restored.value(key);
            if ((key.contains("/images/") || key == "writing/dictionaryPath") &&
                !original.toString().isEmpty() && QFileInfo(original.toString()).isFile()) {
                QVERIFY(QFileInfo(result.toString()).isFile());
                QVERIFY(read(original.toString()) == read(result.toString()));
                ++linkedFiles;
            } else QVERIFY(result == original);
            ++count;
        }
        qInfo("Verified %d installed preferences including %d artwork or dictionary links.", count, linkedFiles);
    }
    void portableFixture() {
        const auto output = qEnvironmentVariable("SCOUT_TEST_WRITE_TRANSFER");
        const auto input = qEnvironmentVariable("SCOUT_TEST_READ_TRANSFER");
        if (!output.isEmpty()) makeBackup(output);
        if (!input.isEmpty()) checkBackup(input);
    }
};
QTEST_MAIN(TransferTest)
#include "test_transfer.moc"
