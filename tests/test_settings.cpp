#include "gui/settingsdialog.h"
#include "core/article.h"
#include <QLabel>
#include <QCheckBox>
#include <QMenu>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QInputDialog>
#include <QMessageBox>
#include <QTimer>
#include <QApplication>
#include <QListWidget>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class SettingsTest : public QObject {
    Q_OBJECT
    QUrl signupUrl;
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("ScoutSettingsTests");
    }

    void receiveSignupUrl(const QUrl &url) { signupUrl = url; }

    void rootBadgerSetup() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("activeProfile", "RootBadger");
        settings.setValue("profileNames", QStringList{"RootBadger", "Other"});
        settings.setValue("profiles/RootBadger/server/host", "original.invalid");
        SettingsDialog dialog;
        QAction *add = nullptr;
        for (auto *action : dialog.findChildren<QAction *>())
            if (action->text() == "RootBadger…") add = action;
        QVERIFY(add);
        QDesktopServices::setUrlHandler("https", this, "receiveSignupUrl");
        const bool live = qEnvironmentVariableIsSet("SCOUT_TEST_RB_PASSWORD");
        for (bool authenticate : {false, true}) {
            if (authenticate && !live) break;
            QTimer::singleShot(0, &dialog, [&, authenticate] {
                auto *setup = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(setup);
                QTimer::singleShot(25000, setup, &QDialog::reject);
                auto fields = setup->findChildren<QLineEdit *>();
                QCOMPARE(fields.size(), 2);
                auto *buttons = setup->findChild<QDialogButtonBox *>();
                QPushButton *signIn = nullptr;
                for (auto *button : setup->findChildren<QPushButton *>()) {
                    if (button->text() == "Sign in") signIn = button;
                    if (button->text() == "Create account…") button->click();
                }
                QVERIFY(signIn && !signIn->isEnabled());
                QCOMPARE(signupUrl, QUrl("https://rootbadger.com/join"));
                QCOMPARE(fields.last()->echoMode(), QLineEdit::Password);
                if (!authenticate) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                    return;
                }
                fields.first()->setText(qEnvironmentVariable("SCOUT_TEST_RB_USER"));
                fields.last()->setText(qEnvironmentVariable("SCOUT_TEST_RB_PASSWORD"));
                setup->findChild<QComboBox *>()->setCurrentText("Other");
                setup->findChild<QCheckBox *>()->setChecked(true);
                QVERIFY(signIn->isEnabled());
                signIn->click();
            });
            add->trigger();
            QCOMPARE(dialog.host(), authenticate ? QString("news.rootbadger.com") : QString("original.invalid"));
        }
        QDesktopServices::unsetUrlHandler("https");
        if (live) {
            QVERIFY(dialog.tls() && dialog.connectOnStartup());
            QCOMPARE(dialog.port(), 563);
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept"));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
            QCOMPARE(settings.value("profiles/RootBadger (2)/postingIdentity").toString(), QString("Other"));
            QCOMPARE(settings.value("profiles/RootBadger/server/host").toString(), QString("original.invalid"));
            QVERIFY(settings.value("profiles/RootBadger (2)/server/password").toString() == qEnvironmentVariable("SCOUT_TEST_RB_PASSWORD"));
        }
    }

    void replyIntroductionsBelongToProfiles() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"First", "Second"});
        settings.setValue("activeProfile", "First");
        settings.setValue("profiles/First/profile/replyIntroduction", "From {name} on %d/%m/%Y:");
        {
            SettingsDialog dialog;
            auto *selector = dialog.findChild<QComboBox *>("editProfileSelector");
            auto *editor = dialog.findChild<QPlainTextEdit *>("replyIntroduction");
            auto *preview = dialog.findChild<QLabel *>("replyIntroductionPreview");
            QVERIFY(selector); QVERIFY(editor); QVERIFY(preview);
            QCOMPARE(editor->toPlainText(), QString("From {name} on %d/%m/%Y:"));
            QCOMPARE(preview->text(), QString("From Alex Example on 18/12/2026:"));
            editor->setPlainText("First custom\n{name}:");
            selector->setCurrentText("Second");
            QCOMPARE(editor->toPlainText(), defaultReplyIntroduction());
            editor->clear();
            selector->setCurrentText("First");
            QCOMPARE(editor->toPlainText(), QString("First custom\n{name}:"));
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
        }
        SettingsDialog reopened;
        reopened.findChild<QComboBox *>("editProfileSelector")->setCurrentText("Second");
        QVERIFY(reopened.findChild<QPlainTextEdit *>("replyIntroduction")->toPlainText().isEmpty());
        QCOMPARE(settings.value("activeProfile").toString(), QString("First"));
        if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) {
            for (auto *list : reopened.findChildren<QListWidget *>()) {
                const auto matches = list->findItems("Profiles", Qt::MatchExactly);
                if (!matches.isEmpty()) list->setCurrentItem(matches.first());
            }
            reopened.findChild<QComboBox *>("editProfileSelector")->setCurrentText("First");
            reopened.show(); QTest::qWait(100);
            reopened.grab().save("/tmp/scout-reply-introduction.png");
        }
    }

    void publicKeyChoiceBelongsToPostingIdentity() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"News"});
        settings.setValue("activeProfile", "News");
        settings.setValue("postingProfileNames", QStringList{"Home", "Work"});
        settings.setValue("profiles/News/postingIdentity", "Home");
        SettingsDialog dialog;
        auto *profiles = dialog.findChild<QComboBox *>("editProfileSelector");
        auto *choice = dialog.findChild<QComboBox *>("profilePublicKeyInPosts");
        QVERIFY(profiles && choice);
        QCOMPARE(choice->currentIndex(), 0);
        choice->setCurrentIndex(choice->findData("omit"));
        profiles->setCurrentText("Work");
        QCOMPARE(choice->currentIndex(), 0);
        choice->setCurrentIndex(choice->findData("include"));
        QVERIFY(QMetaObject::invokeMethod(&dialog, "accept"));
        QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(settings.value("profiles/Home/profile/publicKeyInPosts").toString(), QString("omit"));
        QCOMPARE(settings.value("profiles/Work/profile/publicKeyInPosts").toString(), QString("include"));
        SettingsDialog reopened;
        auto *restored = reopened.findChild<QComboBox *>("profilePublicKeyInPosts");
        QVERIFY(restored);
        QCOMPARE(restored->currentData().toString(), QString("omit"));
    }

    void assignAndDeletePostingIdentity() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"One", "Two"});
        settings.setValue("activeProfile", "One");
        settings.setValue("profiles/One/server/host", "one.invalid");
        settings.setValue("profiles/Two/server/password", "test-password");
        settings.setValue("profiles/Two/servers/test/subscriptions/example", true);
        settings.setValue("profiles/Two/profile/signature", "Second identity");
        {
            SettingsDialog dialog;
            dialog.findChild<QComboBox *>("serverPostingProfile")->setCurrentText("Two");
            QCOMPARE(dialog.host(), QString("one.invalid"));
            QCOMPARE(dialog.signature(), QString("Second identity"));
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept"));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
        }
        QCOMPARE(SettingsDialog::postingProfileForServer("One"), QString("Two"));
        for (const bool commit : {false, true}) {
            SettingsDialog dialog;
            QCOMPARE(dialog.profileName(), QString("Two"));
            QTimer::singleShot(0, [] {
                if (auto *replacement = qobject_cast<QInputDialog *>(QApplication::activeModalWidget()))
                    replacement->accept();
            });
            dialog.findChild<QPushButton *>("deletePostingProfile")->click();
            QCOMPARE(dialog.profileName(), QString("One"));
            QVERIFY(QMetaObject::invokeMethod(&dialog, commit ? "accept" : "reject"));
            if (commit) QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
        }
        QCOMPARE(SettingsDialog::postingProfileForServer("One"), QString("One"));
        QCOMPARE(SettingsDialog::postingProfileForServer("Two"), QString("One"));
        QVERIFY(!settings.contains("profiles/Two/profile/signature"));
        QCOMPARE(settings.value("profileNames").toStringList(), QStringList({"One", "Two"}));
        QCOMPARE(settings.value("profiles/Two/server/password").toString(), QString("test-password"));
        QVERIFY(settings.value("profiles/Two/servers/test/subscriptions/example").toBool());
    }

    void renameServerInPlace() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"First", "Second"});
        settings.setValue("activeProfile", "First");
        settings.setValue("profiles/First/server/host", "news.invalid");
        settings.setValue("profiles/First/postingIdentity", "Second");
        settings.setValue("profiles/First/servers/example/subscriptions/test.group", true);
        for (bool save : {false, true}) {
            SettingsDialog dialog;
            dialog.show();
            auto *list = dialog.findChild<QListWidget *>("savedServers");
            QVERIFY(list);
            QCOMPARE(list->currentItem()->text(), QString("First"));
            list->editItem(list->currentItem());
            auto *editor = list->findChild<QLineEdit *>();
            QVERIFY(editor);
            editor->setText("Reading server");
            QTest::keyClick(editor, Qt::Key_Return);
            QTRY_COMPARE(list->currentItem()->text(), QString("Reading server"));
            if (save) {
                QVERIFY(QMetaObject::invokeMethod(&dialog, "accept"));
                QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
            } else dialog.reject();
        }
        SettingsDialog reopened;
        QCOMPARE(reopened.findChild<QListWidget *>("savedServers")->currentItem()->text(), QString("Reading server"));
        QCOMPARE(reopened.host(), QString("news.invalid"));
        QCOMPARE(reopened.profileName(), QString("Second"));
        QCOMPARE(settings.value("activeProfile").toString(), QString("First"));
        QVERIFY(settings.value("profiles/First/servers/example/subscriptions/test.group").toBool());
    }

    void deleteActiveAndLastServer() {
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("profileNames", QStringList{"One", "Two"});
        settings.setValue("activeProfile", "One");
        settings.setValue("server/password", "old-login");
        settings.setValue("profiles/One/server/host", "one.invalid");
        settings.setValue("profiles/One/profile/signature", "kept signature");
        settings.setValue("profiles/Two/server/host", "two.invalid");
        for (int step = 0; step < 3; ++step) {
            SettingsDialog dialog;
            QTimer::singleShot(0, [] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    box->button(QMessageBox::Yes)->click();
            });
            dialog.findChild<QPushButton *>("deleteServer")->click();
            if (!step) { dialog.reject(); continue; }
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept"));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
            if (step == 1) {
                QCOMPARE(settings.value("activeProfile").toString(), QString("Two"));
                QVERIFY(!settings.contains("profiles/One/server/host"));
                QCOMPARE(dialog.host(), QString("two.invalid"));
                QCOMPARE(dialog.password(), QString("old-login"));
            }
        }
        SettingsDialog empty;
        QVERIFY(settings.value("profileNames").toStringList().isEmpty());
        QVERIFY(settings.value("activeProfile").toString().isEmpty());
        QVERIFY(empty.host().isEmpty() && empty.password().isEmpty());
        QVERIFY(!empty.findChild<QPushButton *>("deleteServer")->isEnabled());
        QVERIFY(!settings.contains("server/password"));
        QVERIFY(!settings.contains("profiles/Two/server/password"));
        QCOMPARE(settings.value("profiles/One/profile/signature").toString(), QString("kept signature"));
    }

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
            auto *editor = dialog.findChild<QPlainTextEdit *>("profileSignature");
            QVERIFY(editor);
            editor->setPlainText("Second revised");
            editor->moveCursor(QTextCursor::End);
            QTest::keyClick(editor, Qt::Key_Return);
            QTest::keyClick(editor, Qt::Key_Return);
            QTest::keyClicks(editor, "  Last line");
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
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
