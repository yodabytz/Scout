#include "gui/settingsdialog.h"
#include <QApplication>
#include <QListWidget>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class SettingsTest : public QObject {
    Q_OBJECT
private slots:
    void editInactiveProfileWithoutSwitchingServer() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"First", "Second"});
        settings.setValue("activeProfile", "First");
        settings.setValue("profiles/First/profile/signature", "First signature");
        settings.setValue("profiles/Second/profile/signature", "Second signature");
        settings.sync();
        {
            SettingsDialog dialog;
            dialog.show();
            QListWidget *profiles = nullptr;
            QListWidget *sections = nullptr;
            for (auto *list : dialog.findChildren<QListWidget *>()) {
                if (!list->findItems("Second", Qt::MatchExactly).isEmpty()) profiles = list;
                if (!list->findItems("Profiles", Qt::MatchExactly).isEmpty()) sections = list;
            }
            QVERIFY(profiles);
            QVERIFY(sections);
            sections->setCurrentItem(sections->findItems("Profiles", Qt::MatchExactly).first());
            QVERIFY(!profiles->isVisible());
            auto *selector = dialog.findChild<QComboBox *>("editProfileSelector");
            QVERIFY(selector);
            QVERIFY(selector->isVisible());
            sections->setCurrentItem(sections->findItems("Writing", Qt::MatchExactly).first());
            QVERIFY(!selector->isVisible());
            QVERIFY(!profiles->isVisible());
            sections->setCurrentItem(sections->findItems("Profiles", Qt::MatchExactly).first());
            selector->setCurrentText("Second");
            QCOMPARE(dialog.signature(), QString("Second signature"));
            QCOMPARE(settings.value("activeProfile").toString(), QString("First"));
            auto *editor = dialog.findChild<QPlainTextEdit *>();
            QVERIFY(editor);
            editor->setPlainText("Second revised");
            editor->moveCursor(QTextCursor::End);
            QTest::keyClick(editor, Qt::Key_Return);
            QTest::keyClick(editor, Qt::Key_Return);
            QTest::keyClicks(editor, "  Last line");
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
        }
        settings.sync();
        QCOMPARE(settings.value("activeProfile").toString(), QString("First"));
        QCOMPARE(settings.value("profiles/First/profile/signature").toString(), QString("First signature"));
        QCOMPARE(settings.value("profiles/Second/profile/signature").toString(), QString("Second revised\n\n  Last line"));
        SettingsDialog reopened;
        QCOMPARE(reopened.profileName(), QString("First"));
        QCOMPARE(reopened.signature(), QString("First signature"));
        for (auto *list : reopened.findChildren<QListWidget *>()) {
            const auto matches = list->findItems("Second", Qt::MatchExactly);
            if (!matches.isEmpty()) list->setCurrentItem(matches.first());
        }
        QCOMPARE(reopened.signature(), QString("Second revised\n\n  Last line"));
    }
};
QTEST_MAIN(SettingsTest)
#include "test_settings.moc"
