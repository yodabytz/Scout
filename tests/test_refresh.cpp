#include "gui/mainwindow.h"
#include "storage/database.h"
#include "nntp/nntpclient.h"
#include <QtTest>
#include "scout_version.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QRadioButton>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QUrlQuery>
#include <QCompleter>
#include <QScopeGuard>
#include <QAbstractItemView>
#include <QPushButton>
#include <QToolButton>
#include <QAction>
#include <QFileInfo>
#include <QLabel>
#include <QCheckBox>
#include <QTabWidget>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <memory>
#include <QSettings>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QScrollBar>
#include <QTcpServer>
#include <QTcpSocket>
#include <QElapsedTimer>

class MailCapture : public QObject {
    Q_OBJECT
public:
    QUrl url;
public slots:
    void capture(const QUrl &value) { url = value; }
};

class RefreshTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;
    static QVector<ArticleHeader> headers(int count, const QString &prefix) {
        QVector<ArticleHeader> result;
        for (int i = 1; i <= count; ++i) {
            ArticleHeader h; h.number = i; h.messageId = QString("<%1-%2@test.invalid>").arg(prefix).arg(i);
            h.subject = QString("Article %1").arg(i); h.author = "Test";
            h.date = QDateTime::fromSecsSinceEpoch(1700000000 + i); h.lines = 1;
            result.append(h);
        }
        return result;
    }
    static void initGroup(MainWindow &window, const QString &group) {
        window.m_userSelectedGroup = true;
        window.m_currentGroup = group;
        window.m_allGroups = {group, "test.other"};
        QSettings settings;
        settings.setValue(window.serverSettingKey("subscriptions/" + group), true);
        settings.setValue(window.serverSettingKey("subscriptions/test.other"), true);
        window.filterGroups({});
    }
private slots:
    void initTestCase() {
        Q_INIT_RESOURCE(scout);
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("ScoutRefreshTests");
        QCoreApplication::setApplicationName("ScoutRefreshTests-" + QString::number(QCoreApplication::applicationPid()));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
        QSettings().setValue("profiles/Default/server/host", "news.invalid");
    }
    void connectUsesSavedServerWithoutSettingsDialog() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        QSettings settings;
        settings.setValue("profiles/Default/server/host", "127.0.0.1");
        settings.setValue("profiles/Default/server/port", server.serverPort());
        settings.setValue("profiles/Default/server/tls", false);
        settings.setValue("profiles/Default/proxy/type", "none");
        MainWindow window;
        settings.setValue(window.serverSettingKey("subscriptions/test.connect"), true);
        settings.setValue(window.serverSettingKey("highWater/test.connect"), 10);
        QStringList commands;
        connect(&server, &QTcpServer::newConnection, [&] {
            auto *peer = server.nextPendingConnection(); peer->write("200 test\r\n");
            auto buffer = std::make_shared<QByteArray>();
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer, buffer] {
                *buffer += peer->readAll();
                while (buffer->contains("\r\n")) {
                    const int end = buffer->indexOf("\r\n");
                    const auto command = buffer->left(end); buffer->remove(0, end + 2);
                    commands.append(QString::fromUtf8(command));
                    if (command.startsWith("LIST")) peer->write("215 groups\r\ntest.connect 11 1 y\r\n.\r\n");
                    else if (command.startsWith("GROUP")) peer->write("211 11 1 11 test.connect\r\n");
                    else if (command.startsWith("XOVER")) peer->write("224 overview\r\n11\tNew post\tAuthor\t17 Dec 2026 10:00:00 +0000\t<11@connect>\t\t100\t1\r\n.\r\n");
                }
            });
        });
        bool prompted = false;
        QTimer watchdog;
        connect(&watchdog, &QTimer::timeout, [&] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) { prompted = true; dialog->reject(); }
        });
        watchdog.start(10);
        window.connectServer();
        QVERIFY(!prompted);
        QTRY_COMPARE(window.m_database->headers(window.databaseGroup("test.connect")).size(), 1);
        QVERIFY(commands.contains("XOVER 11-11"));
        for (const auto &command : commands) QVERIFY(!command.startsWith("ARTICLE"));
        QCOMPARE(settings.value("activeProfile", "Default").toString(), QString("Default"));
        settings.setValue("profiles/Default/server/host", "news.invalid");
        settings.remove("profiles/Default/server/port");
        settings.remove("profiles/Default/server/tls");
    }
    void composerCompletesSubscriptionsAndUsesFullWidth() {
        MainWindow window; window.show();
        window.m_allGroups = {"rb.os.unsubscribed", "rb.os.alpha"};
        QSettings settings;
        for (const auto &name : {"alpha", "beta", "delta", "epsilon", "gamma", "zeta"})
            settings.setValue(window.serverSettingKey(QString("subscriptions/rb.os.%1").arg(name)), true);
        settings.setValue(window.serverSettingKey("subscriptions/rb.os.unsubscribed"), false);
        settings.setValue("servers/other/subscriptions/rb.os.other", true);
        bool checked = false;
        QTimer::singleShot(100, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            // Always close the modal even if an assertion fails.
            const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            auto *group = dialog->findChild<QLineEdit *>("composeNewsgroups");
            auto *subject = dialog->findChild<QLineEdit *>("composeSubject");
            QVERIFY(group); QVERIFY(subject);
            QVERIFY(group->width() > dialog->width() * 0.65);
            QCOMPARE(group->width(), subject->width());
            dialog->activateWindow();
            group->setFocus();
            QTRY_VERIFY(group->hasFocus());
            group->clear();
            QTest::keyClicks(group, "test.first, RB.OS.");
            auto *completion = group->findChild<QCompleter *>();
            QVERIFY(completion);
            QTRY_VERIFY(completion->popup()->isVisible());
            QCOMPARE(completion->completionModel()->rowCount(), 5);
            QCOMPARE(completion->completionModel()->index(0, 0).data().toString(), QString("rb.os.alpha"));
            for (int i = 0; i < completion->completionModel()->rowCount(); ++i) {
                const auto value = completion->completionModel()->index(i, 0).data().toString();
                QVERIFY(value != "rb.os.unsubscribed" && value != "rb.os.other");
            }
            QTest::keyClick(completion->popup(), Qt::Key_Down);
            QTest::keyClick(completion->popup(), Qt::Key_Return);
            QCOMPARE(group->text(), QString("test.first, rb.os.alpha"));
            QVERIFY(dialog->isVisible());
            group->setText("test.first, rb.os.b, test.last");
            group->setCursorPosition(QString("test.first, rb.os.b").size());
            QTest::keyClicks(group, "e");
            QTRY_VERIFY(completion->popup()->isVisible());
            QTest::mouseClick(completion->popup()->viewport(), Qt::LeftButton, Qt::NoModifier,
                completion->popup()->visualRect(completion->completionModel()->index(0, 0)).center());
            QCOMPARE(group->text(), QString("test.first, rb.os.beta, test.last"));
            group->setText("rb.os.alpha, ");
            QTest::keyClicks(group, "rb.os.a");
            QVERIFY(!completion->popup()->isVisible());
            group->setText("rb.os.");
            QTest::keyClicks(group, "b");
            QTRY_VERIFY(completion->popup()->isVisible());
            QTest::keyClick(completion->popup(), Qt::Key_Escape);
            QVERIFY(dialog->isVisible());
            QCOMPARE(group->text(), QString("rb.os.b"));
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog->grab().save("/tmp/scout-composer-wide.png");
            checked = true;
            dialog->reject();
        });
        window.composePost({}, {}, {});
        QVERIFY(checked);
    }
    void articleMetadataUsesThemeText() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
        });
        settings.setValue("appearance/themeName", "KilnTest");
        settings.setValue("appearance/darkMode", true);
        settings.setValue("appearance/themes/KilnTest/dark/bodyText", "#f6f4ef");
        settings.setValue("appearance/themes/KilnTest/dark/bodyBackground", "#222220");
        settings.setValue("appearance/themes/KilnTest/dark/alternateBackground", "#2a2a28");
        settings.setValue("appearance/themes/KilnTest/dark/headerText", "#ff985f");
        settings.setValue("appearance/themes/KilnTest/dark/headerEmail", "#ffc492");
        settings.setValue("appearance/themes/KilnTest/light/bodyText", "#272725");
        settings.setValue("appearance/themes/KilnTest/light/bodyBackground", "#ffffff");
        settings.setValue("appearance/themes/KilnTest/light/groupBackground", "#222220");
        settings.setValue("appearance/themes/KilnTest/light/groupText", "#f6f4ef");
        settings.setValue("appearance/themes/KilnTest/light/groupUnread", "#ff985f");
        settings.setValue("appearance/themes/KilnTest/light/chromeBackground", "#2a2a28");
        settings.setValue("appearance/themes/KilnTest/light/chromeText", "#ffffff");
        settings.setValue("appearance/themes/KilnTest/light/chromeAccent", "#f66b31");
        settings.setValue("appearance/themes/KilnTest/light/chromeBorder", "#191917");
        settings.setValue("appearance/themes/KilnTest/light/selectionText", "#171512");
        MainWindow window; window.show();
        initGroup(window, "test.kiln");
        auto incoming = headers(2, "kiln");
        incoming[1].references = incoming[0].messageId;
        window.handleHeaders("test.kiln", incoming);
        QTRY_COMPARE(window.m_currentHeaders.size(), 2);
        auto *root = window.m_articles->topLevelItem(0);
        QCOMPARE(root->childCount(), 1);
        for (auto *item : {root, root->child(0)}) {
            for (int column : {3, 4, 5})
                QCOMPARE(item->foreground(column).color(), QColor("#f6f4ef"));
        }
        window.markArticleRead(root->data(0, Qt::UserRole).toInt());
        for (int column : {3, 4, 5})
            QCOMPARE(root->foreground(column).color(), root->foreground(0).color());
        window.handleHeaders("test.kiln", incoming);
        QTRY_VERIFY(window.m_articles->topLevelItem(0) != root);
        root = window.m_articles->topLevelItem(0);
        for (int column : {3, 4, 5}) {
            QCOMPARE(root->foreground(column).color(), root->foreground(0).color());
            QCOMPARE(root->child(0)->foreground(column).color(), QColor("#f6f4ef"));
        }
        root->setExpanded(true);
        if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.grab().save("/tmp/scout-kiln-metadata.png");
        window.applyTheme(false);
        for (int column : {3, 4, 5})
            QCOMPARE(root->child(0)->foreground(column).color(), QColor("#272725"));
        QCOMPARE(window.m_groups->viewport()->palette().color(QPalette::Base), QColor("#222220"));
        QCOMPARE(window.m_groups->topLevelItem(0)->foreground(0).color(), QColor("#f6f4ef"));
        QCOMPARE(window.m_groups->topLevelItem(0)->foreground(1).color(), QColor("#ff985f"));
        QCOMPARE(window.m_groups->palette().color(QPalette::Highlight), QColor("#f66b31"));
        QCOMPARE(window.m_articles->viewport()->palette().color(QPalette::Base), QColor("#ffffff"));
        auto *headerButton = window.findChild<QToolButton *>("headerToggle");
        QVERIFY(headerButton);
        QCOMPARE(headerButton->palette().color(QPalette::ButtonText), QColor("#ffffff"));
        QTest::qWait(80);
        if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.grab().save("/tmp/scout-kiln-light.png");
        headerButton->setChecked(true);
        QTest::qWait(80);
        if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.grab().save("/tmp/scout-kiln-header-checked.png");
        headerButton->setChecked(false);
        settings.setValue("appearance/themeName", "Default");
        window.applyTheme(false);
        QVERIFY(window.m_groups->viewport()->palette().color(QPalette::Base) != QColor("#222220"));
    }
    void headerButtonFollowsEveryTheme() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
        });
        // Read only theme settings from an optional native Mac fixture. All
        // changes remain in this test's isolated temporary settings store.
        const auto fixture = qEnvironmentVariable("SCOUT_THEME_PREFS");
        if (!fixture.isEmpty()) {
            QSettings installed(fixture, QSettings::NativeFormat);
            for (const auto &key : installed.allKeys())
                if (key.startsWith("appearance/themes/")) settings.setValue(key, installed.value(key));
        }
        settings.beginGroup("appearance/themes");
        QStringList themes = settings.childGroups();
        settings.endGroup();
        themes << "Default" << "Agent 95" << "Agent 99" << "Ember" << "Tokyo Night Moon" << "Verdant Paper";
        themes.removeDuplicates();
        themes.sort();
        MainWindow window;
        window.show();
        initGroup(window, "test.themebuttons");
        auto *button = window.findChild<QToolButton *>("headerToggle");
        QVERIFY(button);
        int cases = 0;
        for (const auto &theme : themes) {
            for (bool dark : {false, true}) {
                settings.setValue("appearance/themeName", theme);
                window.applyTheme(dark);
                const QString mode = dark ? "dark" : "light";
                const QString prefix = "appearance/themes/" + theme + "/" + mode + "/";
                if (theme == "Nautilus") {
                    for (auto it = window.m_themeIconActions.cbegin(); it != window.m_themeIconActions.cend(); ++it) {
                        const QString imagePrefix = "appearance/themes/" + theme + "/images/";
                        QString path = settings.value(imagePrefix + mode + "/icon-" + it.key()).toString();
                        if (path.isEmpty()) path = settings.value(imagePrefix + "icon-" + it.key()).toString();
                        QVERIFY2(QFileInfo::exists(path), qPrintable(path));
                        const QIcon expected(path);
                        QVERIFY(!expected.isNull());
                        QCOMPARE(it.value()->icon().pixmap(QSize(18, 18)).toImage(), expected.pixmap(QSize(18, 18)).toImage());
                    }
                    if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.grab().save("/tmp/scout-nautilus-" + mode + ".png");
                }
                const auto color = [&](const QString &key, QColor fallback) {
                    const auto value = settings.value(prefix + key);
                    const QColor c = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
                    return c.isValid() ? c : fallback;
                };
                const QColor text = theme == "Default" ? QColor(dark ? "#d8e5f0" : "#364858")
                    : color("chromeText", color("bodyText", QColor(dark ? "#e7edf3" : "#23313d")));
                const QColor background = theme == "Default" ? QColor(dark ? "#303943" : "#e5e9ee")
                    : color("chromeBackground", color("bodyBackground", QColor(dark ? "#252b32" : "#ffffff")));
                QTest::qWait(30);
                const auto actualText = button->palette().color(QPalette::ButtonText);
                if (qAbs(qGray(text.rgb()) - qGray(background.rgb())) >= 96)
                    QCOMPARE(actualText, text);
                QVERIFY2(qAbs(qGray(actualText.rgb()) - qGray(background.rgb())) >= 96, qPrintable(theme + " " + mode + " unreadable normal button"));
                const auto snapshot = button->grab().toImage();
                QCOMPARE(snapshot.pixelColor(3, button->height() / 2 * snapshot.devicePixelRatio()), background);
                const QString stem = "/tmp/scout-header-" + theme.toLower().replace(' ', '-') + "-" + mode;
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) button->parentWidget()->grab().save(stem + ".png");
                QVERIFY(!window.m_showAllHeaders);
                button->click();
                QVERIFY(window.m_showAllHeaders);
                QVERIFY(button->isChecked());
                QTest::qWait(30);
                const auto checkedImage = button->grab().toImage();
                const auto checkedBackground = checkedImage.pixelColor(3, button->height() / 2 * checkedImage.devicePixelRatio());
                int readableTextPixels = 0;
                const int inset = 5 * checkedImage.devicePixelRatio();
                for (int y = inset; y < checkedImage.height() - inset; ++y)
                    for (int x = inset; x < checkedImage.width() - inset; ++x)
                        if (qAbs(qGray(checkedImage.pixelColor(x, y).rgb()) - qGray(checkedBackground.rgb())) >= 96) ++readableTextPixels;
                QVERIFY2(readableTextPixels > 10, qPrintable(theme + " " + mode + " unreadable selected button"));
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) button->parentWidget()->grab().save(stem + "-checked.png");
                button->click();
                QVERIFY(!window.m_showAllHeaders);
                qInfo() << "Verified header button" << theme << mode;
                ++cases;
            }
        }
        QVERIFY(cases >= 12);
    }
    void themeIconsSurviveStartup() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
            settings.remove("appearance/themes/IconStartupTest");
        });
        QTemporaryDir artwork;
        QVERIFY(artwork.isValid());
        const QStringList icons{"connect", "settings", "download", "refetch", "compose", "reply", "post", "tasks"};
        for (const auto &mode : {QString("light"), QString("dark")}) {
            QImage image(32, 32, QImage::Format_ARGB32);
            image.fill(mode == "light" ? QColor("#e5bf79") : QColor("#acd0e4"));
            const QString path = artwork.filePath(mode + ".png");
            QVERIFY(image.save(path));
            for (const auto &icon : icons)
                settings.setValue("appearance/themes/IconStartupTest/images/" + mode + "/icon-" + icon, path);
        }
        settings.setValue("appearance/themeName", "IconStartupTest");
        for (bool dark : {false, true}) {
            settings.setValue("appearance/darkMode", dark);
            MainWindow window;
            QCOMPARE(window.m_themeIconActions.size(), icons.size());
            const auto verifyIcons = [&](bool mode) {
                const QIcon expected(artwork.filePath(mode ? "dark.png" : "light.png"));
                for (const auto &icon : icons)
                    QCOMPARE(window.m_themeIconActions.value(icon)->icon().pixmap(QSize(18, 18)).toImage(), expected.pixmap(QSize(18, 18)).toImage());
            };
            verifyIcons(dark);
            window.applyTheme(!dark);
            verifyIcons(!dark);
        }
    }
    void lightThemeDialogsKeepReadableLabels() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto oldNames = settings.value("appearance/themeNames");
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
            settings.setValue("appearance/themeNames", oldNames);
            settings.remove("appearance/themes/NautilusDialogTest");
        });
        settings.setValue("appearance/themeName", "NautilusDialogTest");
        settings.setValue("appearance/themeNames", QStringList{"Default", "NautilusDialogTest"});
        settings.setValue("appearance/darkMode", false);
        const QString prefix = "appearance/themes/NautilusDialogTest/light/";
        settings.setValue(prefix + "chromeBackground", "#102338");
        settings.setValue(prefix + "chromeText", "#f8f0dd");
        settings.setValue(prefix + "bodyBackground", "#f8f5ed");
        settings.setValue(prefix + "bodyText", "#122337");
        MainWindow window;
        window.show();
        bool checkedSettings = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            QCOMPARE(dialog->palette().color(QPalette::Window), QColor("#102338"));
            QVERIFY(!dialog->findChildren<QLabel *>().isEmpty());
            for (auto *label : dialog->findChildren<QLabel *>())
                QCOMPARE(label->palette().color(QPalette::WindowText), QColor("#f8f0dd"));
            for (auto *check : dialog->findChildren<QCheckBox *>())
                QCOMPARE(check->palette().color(QPalette::WindowText), QColor("#f8f0dd"));
            for (auto *edit : dialog->findChildren<QLineEdit *>())
                QCOMPARE(edit->palette().color(QPalette::Text), QColor("#122337"));
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog->grab().save("/tmp/scout-nautilus-settings.png");
            checkedSettings = true;
        });
        window.configureServer();
        QVERIFY(checkedSettings);
        bool checkedCustomize = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            for (auto *label : dialog->findChildren<QLabel *>())
                QCOMPARE(label->palette().color(QPalette::WindowText), QColor("#f8f0dd"));
            for (auto *button : dialog->findChildren<QPushButton *>()) {
                const auto color = button->property("themeColor").value<QColor>();
                if (color.isValid())
                    QVERIFY(qAbs(qGray(color.rgb()) - qGray(button->palette().color(QPalette::ButtonText).rgb())) >= 96);
            }
            auto *tabs = dialog->findChild<QTabWidget *>();
            QVERIFY(tabs);
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QTest::qWait(30);
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog->grab().save(QString("/tmp/scout-nautilus-customize-%1.png").arg(i));
            }
            checkedCustomize = true;
        });
        window.customizeTheme();
        QVERIFY(checkedCustomize);
    }
    void themePickerShortcutPreservesTypingAndReading() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto oldNames = settings.value("appearance/themeNames");
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
            settings.setValue("appearance/themeNames", oldNames);
        });
        settings.setValue("appearance/themeName", "ZPickerAlpha");
        settings.setValue("appearance/themeNames", QStringList{"Default", "ZPickerAlpha", "ZPickerBeta"});
        settings.setValue("appearance/darkMode", true);
        MainWindow window;
        window.show(); window.raise(); window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        initGroup(window, "test.themepicker");
        window.handleHeaders("test.themepicker", headers(2, "themepicker"));
        QTRY_COMPARE(window.m_currentHeaders.size(), 2);
        auto *articleRow = window.m_articles->topLevelItem(0);
        bool handled = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            QCOMPARE(dialog->objectName(), QString("themePicker"));
            auto *list = dialog->findChild<QListWidget *>("themePickerList");
            QVERIFY(list);
            dialog->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(dialog));
            list->setFocus();
            QTRY_VERIFY(list->hasFocus());
            QCOMPARE(list->currentItem()->text(), QString("ZPickerAlpha"));
            QTest::keyClick(list, Qt::Key_Down);
            QCOMPARE(list->currentItem()->text(), QString("ZPickerBeta"));
            QCOMPARE(settings.value("appearance/themeName").toString(), QString("ZPickerAlpha"));
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog->grab().save("/tmp/scout-theme-picker.png");
            handled = true;
            QTest::keyClick(list, Qt::Key_Return);
            QCOMPARE(dialog->result(), static_cast<int>(QDialog::Accepted));
            closeDialog.dismiss();
        });
        window.m_groups->setFocus();
        QTRY_VERIFY(window.m_groups->hasFocus());
        QTest::keyClick(window.m_groups, Qt::Key_T);
        QVERIFY(handled);
        QCOMPARE(settings.value("appearance/themeName").toString(), QString("ZPickerBeta"));
        QVERIFY(settings.value("appearance/darkMode").toBool());
        QCOMPARE(window.m_articles->topLevelItem(0), articleRow);
        QCOMPARE(window.m_currentHeaders.size(), 2);
        for (QWidget *view : {static_cast<QWidget *>(window.m_articles), static_cast<QWidget *>(window.m_reader)}) {
            handled = false;
            window.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&window));
            view->setFocus();
            QTRY_VERIFY(view->hasFocus());
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
                dialog->activateWindow();
                QVERIFY(QTest::qWaitForWindowActive(dialog));
                auto *list = dialog->findChild<QListWidget *>("themePickerList");
                QVERIFY(list);
                list->setFocus();
                QTRY_VERIFY(list->hasFocus());
                list->setCurrentRow(0);
                handled = true;
                QTest::keyClick(list, Qt::Key_Escape);
            });
            QTest::keyClick(view, Qt::Key_T);
            QVERIFY(handled);
            QCOMPARE(settings.value("appearance/themeName").toString(), QString("ZPickerBeta"));
        }
        auto *action = window.findChild<QAction *>("switchThemeAction");
        QVERIFY(action);
        handled = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog); handled = true; dialog->reject();
        });
        action->trigger();
        QVERIFY(handled);
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        for (auto *edit : {window.m_groupSearch, window.m_filter}) {
            edit->clear(); edit->setFocus();
            QTRY_VERIFY(edit->hasFocus());
            QTest::keyClicks(edit, "t");
            QCOMPARE(edit->text(), QString("t"));
            QVERIFY(!QApplication::activeModalWidget());
        }
        bool typed = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            auto *subject = dialog->findChild<QLineEdit *>("composeSubject");
            QTextEdit *body = nullptr;
            for (auto *edit : dialog->findChildren<QTextEdit *>())
                if (!edit->isReadOnly()) { body = edit; break; }
            QVERIFY(subject); QVERIFY(body);
            subject->clear(); subject->setFocus(); QTest::keyClicks(subject, "t");
            QCOMPARE(subject->text(), QString("t"));
            body->clear(); body->setFocus(); QTRY_VERIFY(body->hasFocus()); QTest::keyClicks(body, "t");
            QCOMPARE(body->toPlainText(), QString("t"));
            QCOMPARE(QApplication::activeModalWidget(), dialog);
            typed = true;
        });
        window.composePost("test.themepicker", "", "");
        QVERIFY(typed);
    }
    void revisitReadArticlesFromBeginningOfGroup() {
        MainWindow window;
        const QString group = "rb.comp.programs.scout-newsreader";
        initGroup(window, group);
        for (int i = 0; i < window.m_groups->topLevelItemCount(); ++i) {
            auto *item = window.m_groups->topLevelItem(i);
            if (item->data(0, Qt::UserRole).toString() == group) {
                QSignalBlocker blocked(window.m_groups); window.m_groups->setCurrentItem(item);
            }
        }
        window.handleHeaders(group, headers(49, "revisit"));
        QTRY_COMPARE(window.m_currentHeaders.size(), 49);
        window.markGroupRead();
        QCOMPARE(window.m_database->unreadCount(window.databaseGroup(group)), 0);
        window.m_viewFilter->setCurrentIndex(1);
        window.applyHeaders(group, {}, true);
        QTRY_COMPARE(window.m_currentHeaders.size(), 0);
        window.loadOlderArticles();
        QTRY_COMPARE(window.m_currentHeaders.size(), 49);
        QCOMPARE(window.m_viewFilter->currentIndex(), 0);
        for (const auto &header : window.m_currentHeaders) QVERIFY(header.read);
        QCOMPARE(window.m_database->unreadCount(window.databaseGroup(group)), 0);
        QVERIFY(QSettings().value(window.serverSettingKey("onlyNew/" + group)).toBool());
        // Switching from an unread-only render to All must recover the rows too.
        window.m_viewFilter->setCurrentIndex(1);
        window.applyHeaders(group, {}, true);
        QTRY_COMPARE(window.m_currentHeaders.size(), 0);
        window.m_viewFilter->setCurrentIndex(0);
        QTRY_COMPARE(window.m_currentHeaders.size(), 49);
        // Explicit server samples preserve local read flags.
        window.prepareExplicitHeaderRetrieval(group);
        window.m_recentSampleOnly = true;
        window.handleHeaders(group, headers(10, "revisit"));
        QTRY_COMPARE(window.m_currentHeaders.size(), 10);
        for (const auto &header : window.m_currentHeaders) QVERIFY(header.read);
        QCOMPARE(window.m_database->unreadCount(window.databaseGroup(group)), 0);
    }

    void activeProfileReplyIntroduction() {
        MainWindow window;
        window.m_currentArticle.header.author = "Alex <alex@example.org>";
        QSettings settings;
        settings.setValue("profiles/One/profile/replyIntroduction", "{name} said:");
        settings.setValue("profiles/Two/profile/replyIntroduction", "");
        settings.setValue("activeProfile", "One");
        QCOMPARE(window.replyIntroduction(), QString("Alex said:\n"));
        settings.setValue("activeProfile", "Two");
        QVERIFY(window.replyIntroduction().isEmpty());
        settings.setValue("activeProfile", "Default");
    }
    void replyIntroductionRecoversRawDate() {
        MainWindow window;
        window.m_currentArticle.header.author = "poacher <poacher@example.org>";
        window.m_currentArticle.header.fields.insert("date", "Wed, 18 Dec 2026 14:05:09 -0500");
        QSettings settings;
        settings.setValue("profiles/Default/profile/replyIntroduction", "On %Y-%m-%d at %H:%M {name} wrote:");
        settings.setValue("activeProfile", "Default");
        QCOMPARE(window.replyIntroduction(), QString("On 2026-12-18 at 14:05 poacher wrote:\n"));
        settings.remove("profiles/Default/profile/replyIntroduction");
    }
    void legacyReplyIntroductionFallback() {
        MainWindow window;
        window.m_currentArticle.header.author = "Alex <alex@example.org>";
        QSettings settings;
        settings.remove("profiles/Legacy/profile/replyIntroduction");
        settings.setValue("profile/replyIntroduction", "Legacy {name}:");
        settings.setValue("activeProfile", "Legacy");
        QCOMPARE(window.replyIntroduction(), QString("Legacy Alex:\n"));
        settings.remove("profile/replyIntroduction");
        settings.setValue("activeProfile", "Default");
    }
    void crosspostReplyDestination_data() {
        QTest::addColumn<QStringList>("rawHeaders");
        QTest::addColumn<QString>("choice");
        QTest::addColumn<QString>("expectedGroups");
        QTest::addColumn<QString>("defaultRadio");
        QTest::addColumn<bool>("recoveredDraft");
        const QStringList cross{"Newsgroups: test.alpha,", " test.beta, TEST.ALPHA"};
        QTest::newRow("all-groups") << cross << "all" << "test.alpha,test.beta" << "replyDestinationAll" << false;
        QTest::newRow("one-group") << cross << "one" << "test.beta" << "replyDestinationAll" << false;
        QTest::newRow("cancel") << cross << "cancel" << "" << "replyDestinationAll" << false;
        QTest::newRow("single-group") << QStringList{"Newsgroups: test.alpha"} << "direct" << "test.alpha" << "" << false;
        QTest::newRow("missing-header") << QStringList{} << "direct" << "test.alpha" << "" << false;
        QTest::newRow("suggested-groups") << (cross + QStringList{"Followup-To: test.gamma"}) << "suggested" << "test.gamma" << "replyDestinationSuggested" << false;
        QTest::newRow("override-suggestion") << (cross + QStringList{"Followup-To: test.gamma"}) << "all" << "test.alpha,test.beta" << "replyDestinationSuggested" << false;
        QTest::newRow("email-request-cancel") << (cross + QStringList{"Followup-To: Poster"}) << "cancel" << "" << "replyDestinationEmail" << false;
        QTest::newRow("email-request") << (cross + QStringList{"Followup-To: poster", "Reply-To: Replies <replies@test.invalid>"}) << "email" << "" << "replyDestinationEmail" << false;
        QTest::newRow("email-explicit-public") << (cross + QStringList{"Followup-To: poster"}) << "all" << "test.alpha,test.beta" << "replyDestinationEmail" << false;
        QTest::newRow("draft-keeps-chosen-destination") << cross << "all" << "test.alpha,test.beta" << "replyDestinationAll" << true;
    }
    void crosspostReplyDestination() {
        QFETCH(QStringList, rawHeaders);
        QFETCH(QString, choice);
        QFETCH(QString, expectedGroups);
        QFETCH(QString, defaultRadio);
        QFETCH(bool, recoveredDraft);
        QSettings settings;
        settings.setValue("profiles/Default/profile/from", "test@example.invalid");
        settings.setValue("profiles/Default/profile/replyIntroduction", "{name} said:");
        settings.setValue("activeProfile", "Default");
        MainWindow window; window.show();
        initGroup(window, "test.alpha");
        window.m_currentArticle.header.subject = "Crosspost test";
        window.m_currentArticle.header.author = "Original <original@test.invalid>";
        const QString parent = "<crosspost-" + QString::fromLatin1(QTest::currentDataTag()) + "@test.invalid>";
        window.m_currentArticle.header.messageId = parent;
        window.m_currentArticle.header.references = "<root@test.invalid>";
        window.m_currentArticle.rawHeaders = rawHeaders;
        window.m_currentArticle.body = "Hello from the parent.";
        const auto draftHash = QCryptographicHash::hash((QString("Default\n") + expectedGroups + "\nRe: Crosspost test\n" + parent).toUtf8(), QCryptographicHash::Sha256).toHex();
        const QString draftPrefix = "drafts/" + QString::fromLatin1(draftHash) + "/";
        const auto clearDraft = qScopeGuard([&] { settings.remove(draftPrefix); });
        if (recoveredDraft) {
            settings.setValue(draftPrefix + "hasContent", true);
            settings.setValue(draftPrefix + "group", "test.beta");
            settings.setValue(draftPrefix + "subject", "Re: Crosspost test");
            settings.setValue(draftPrefix + "body", "Recovered draft text");
        }
        MailCapture mail;
        QDesktopServices::setUrlHandler("mailto", &mail, "capture");
        const auto resetMail = qScopeGuard([] { QDesktopServices::unsetUrlHandler("mailto"); });
        bool sawChoice = false;
        bool sawComposer = false;
        QString source;
        const std::function<void()> inspectComposer = [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto closeComposer = qScopeGuard([dialog] { dialog->reject(); });
            auto *groups = dialog->findChild<QLineEdit *>("composeNewsgroups");
            QVERIFY(groups);
            QCOMPARE(groups->text(), expectedGroups);
            if (recoveredDraft) {
                bool foundBody = false;
                for (auto *edit : dialog->findChildren<QTextEdit *>())
                    if (!edit->isReadOnly()) { QCOMPARE(edit->toPlainText(), QString("Recovered draft text")); foundBody = true; }
                QVERIFY(foundBody);
            }
            QPushButton *preview = nullptr;
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text().startsWith("Preview source")) preview = button;
            QVERIFY(preview);
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto closePreview = qScopeGuard([dialog] { dialog->reject(); });
                auto *text = dialog->findChild<QPlainTextEdit *>();
                QVERIFY(text);
                source = text->toPlainText();
            });
            preview->click();
            sawComposer = true;
        };
        QTimer::singleShot(0, &window, [&] {
            if (choice == "direct") { inspectComposer(); return; }
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto closeChoice = qScopeGuard([dialog] { dialog->reject(); });
            QCOMPARE(dialog->objectName(), QString("crosspostReplyDialog"));
            auto *initial = dialog->findChild<QRadioButton *>(defaultRadio);
            QVERIFY(initial); QVERIFY(initial->isChecked());
            auto *one = dialog->findChild<QRadioButton *>("replyDestinationOne");
            auto *groups = dialog->findChild<QComboBox *>("replyDestinationGroup");
            QVERIFY(one); QVERIFY(groups);
            QVERIFY(!groups->isEnabled());
            QCOMPARE(groups->currentText(), QString("test.alpha"));
            sawChoice = true;
            if (choice == "cancel") return;
            if (choice == "one") {
                one->click(); QVERIFY(groups->isEnabled());
                QVERIFY(groups->findText("test.beta") >= 0);
                groups->setCurrentText("test.beta");
            } else if (choice == "all") dialog->findChild<QRadioButton *>("replyDestinationAll")->click();
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS") && QString::fromLatin1(QTest::currentDataTag()) == "all-groups") dialog->grab().save("/tmp/scout-crosspost-reply.png");
            if (choice != "email") QTimer::singleShot(0, &window, inspectComposer);
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(buttons);
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(dialog->result(), static_cast<int>(QDialog::Accepted));
            closeChoice.dismiss();
        });
        window.followUpToGroup();
        QCOMPARE(sawChoice, choice != "direct");
        QCOMPARE(sawComposer, choice != "cancel" && choice != "email");
        if (sawComposer) {
            QVERIFY(source.contains("Newsgroups: " + expectedGroups + "\n"));
            QVERIFY(source.contains("References: <root@test.invalid> " + parent + "\n"));
            QVERIFY(source.contains("In-Reply-To: " + parent + "\n"));
            QVERIFY(!source.contains("Newsgroups: poster"));
            if (!recoveredDraft) QVERIFY(source.contains("Original said:\n> Hello from the parent."));
        }
        if (choice == "email") {
            QCOMPARE(mail.url.scheme(), QString("mailto"));
            QCOMPARE(mail.url.path(), QString("replies@test.invalid"));
            QVERIFY(QUrlQuery(mail.url).queryItemValue("body", QUrl::FullyDecoded).startsWith("Original said:\n> Hello from the parent."));
        } else QVERIFY(mail.url.isEmpty());
    }
    void outgoingSourceIncludesBuildVersion() {
        QSettings().setValue("profiles/Default/profile/from", "test@example.invalid");
        MainWindow window;
        QString source;
        QTimer::singleShot(0, &window, [&] {
            auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!composer) return;
            for (auto *button : composer->findChildren<QPushButton *>()) {
                if (!button->text().startsWith("Preview source")) continue;
                QTimer::singleShot(0, &window, [&] {
                    auto *preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!preview) return;
                    if (auto *editor = preview->findChild<QPlainTextEdit *>()) source = editor->toPlainText();
                    preview->reject();
                });
                button->click();
                break;
            }
            composer->reject();
        });
        window.composePost("test.version", "Version check", "Test body");
        QVERIFY(source.contains(QStringLiteral("User-Agent: Scout/" SCOUT_VERSION_STRING "\n")));
        QCOMPARE(source.count("User-Agent:"), 1);
    }
    void backgroundRefreshKeepsGroupRows() {
        MainWindow window; window.show();
        initGroup(window, "test.stable");
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 2);
        auto *row = window.m_groups->topLevelItem(0);
        window.m_groups->setCurrentItem(row);
        const auto selected = window.m_groups->currentItem();
        const int scroll = window.m_groups->verticalScrollBar()->value();
        window.handleHeaders("test.other", headers(3, "background"));
        QCOMPARE(window.m_groups->topLevelItemCount(), 2);
        QCOMPARE(window.m_groups->topLevelItem(0), row);
        QCOMPARE(window.m_groups->currentItem(), selected);
        QCOMPARE(window.m_groups->verticalScrollBar()->value(), scroll);
        QCOMPARE(window.m_groups->topLevelItem(1)->text(1), QString("3"));
        window.handleHeaders("test.other", {});
        QCOMPARE(window.m_groups->topLevelItem(0), row);
        QCOMPARE(window.m_groups->topLevelItem(1)->text(1), QString("3"));
    }
    void largeRefreshYieldsAndKeepsOldView() {
        MainWindow window; window.show();
        initGroup(window, "test.large");
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 2);
        window.handleHeaders("test.large", headers(1, "large"));
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 1);
        auto *groupRow = window.m_groups->topLevelItem(0);
        auto *oldArticle = window.m_articles->topLevelItem(0);
        int ticks = 0;
        QTimer heartbeat; heartbeat.setInterval(0);
        connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start();
        const auto incoming = headers(5000, "large");
        window.handleHeaders("test.large", incoming);
        QCOMPARE(window.m_articles->topLevelItem(0), oldArticle);
        QTRY_COMPARE_WITH_TIMEOUT(window.m_currentHeaders.size(), 5000, 20000);
        QCOMPARE(window.m_articles->topLevelItemCount(), 5000);
        QVERIFY(ticks > 20);
        QCOMPARE(window.m_groups->topLevelItem(0), groupRow);
        QCOMPARE(window.m_database->headers(window.databaseGroup("test.large")).size(), 5000);
        QCOMPARE(window.m_groups->topLevelItem(0)->text(1), QString("5000"));
    }
    void oldRefreshCannotReplaceNewGroup() {
        MainWindow window; window.show();
        initGroup(window, "test.old");
        window.handleHeaders("test.old", headers(2000, "old"));
        window.m_currentGroup = "test.new";
        ++window.m_articleRenderGeneration;
        window.handleHeaders("test.new", headers(1, "new"));
        QTRY_COMPARE(window.m_displayedGroup, QString("test.new"));
        QTRY_COMPARE_WITH_TIMEOUT(window.m_database->headers(window.databaseGroup("test.old")).size(), 2000, 20000);
        QCOMPARE(window.m_displayedGroup, QString("test.new"));
        QCOMPARE(window.m_currentHeaders.size(), 1);
        QCOMPARE(window.m_currentHeaders.at(0).messageId, QString("<new-1@test.invalid>"));
    }
    void readStateAndThreadCountsSurviveRefresh() {
        MainWindow window; window.show();
        initGroup(window, "test.thread");
        auto incoming = headers(3, "thread");
        incoming[1].references = incoming[0].messageId;
        incoming[2].references = incoming[1].messageId;
        window.handleHeaders("test.thread", incoming);
        QTRY_COMPARE(window.m_currentHeaders.size(), 3);
        QCOMPARE(window.m_articles->topLevelItemCount(), 1);
        auto *root = window.m_articles->topLevelItem(0);
        QCOMPARE(root->data(0, Qt::UserRole + 1).toInt(), 2);
        QCOMPARE(root->child(0)->childCount(), 1);
        window.markArticleRead(root->data(0, Qt::UserRole).toInt());
        window.handleHeaders("test.thread", incoming);
        QTRY_VERIFY(window.m_articles->topLevelItem(0) != root);
        QVERIFY(window.m_currentHeaders.at(window.m_articles->topLevelItem(0)->data(0, Qt::UserRole).toInt()).read);
        QCOMPARE(window.m_database->unreadCount(window.databaseGroup("test.thread")), 2);
    }
    void groupClicksFetchInitialThenOnlyNew() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        MainWindow window;
        initGroup(window, "test.incremental");
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 2);
        disconnect(window.m_client, &NntpClient::connected, &window, &MainWindow::handleConnected);
        QStringList requests;
        int high = 1000;
        connect(&server, &QTcpServer::newConnection, [&] {
            auto *peer = server.nextPendingConnection(); peer->write("200 test\r\n");
            auto buffer = std::make_shared<QByteArray>();
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer, buffer] {
                *buffer += peer->readAll();
                while (buffer->contains("\r\n")) {
                    const int end = buffer->indexOf("\r\n");
                    const auto command = buffer->left(end); buffer->remove(0, end + 2);
                    if (command.startsWith("GROUP ")) peer->write("211 " + QByteArray::number(high) + " 1 " + QByteArray::number(high) + " test.incremental\r\n");
                    else if (command.startsWith("XOVER ")) {
                        requests.append(QString::fromUtf8(command));
                        const auto range = command.mid(6).split('-');
                        QByteArray response("224 overview\r\n");
                        for (int i = range[0].toInt(); i <= range[1].toInt(); ++i)
                            response += QByteArray::number(i) + "\tSubject\tAuthor\t17 Dec 2026 10:00:00 +0000\t<" + QByteArray::number(i) + "@incremental>\t\t100\t1\r\n";
                        peer->write(response + ".\r\n");
                    }
                }
            });
        });
        window.m_client->connectToServer("127.0.0.1", server.serverPort(), {}, {}, false);
        QTRY_VERIFY(window.m_client->isConnected());
        window.selectGroup(window.m_groups->topLevelItem(0), 0);
        QTRY_COMPARE(window.m_currentHeaders.size(), 300);
        QCOMPARE(requests, QStringList{"XOVER 701-1000"});
        high = 1001;
        window.selectGroup(window.m_groups->topLevelItem(0), 0);
        QTRY_COMPARE(window.m_currentHeaders.size(), 301);
        QCOMPARE(requests.last(), QString("XOVER 1001-1001"));
        window.selectGroup(window.m_groups->topLevelItem(0), 0);
        QTest::qWait(100);
        QCOMPARE(requests.size(), 2);
        QCOMPARE(QSettings().value(window.serverSettingKey("highWater/test.incremental")).toLongLong(), qint64(1001));
    }
    void noNewHeadersKeepsReadArticlesWithoutPrompt() {
        MainWindow window; window.show();
        initGroup(window, "test.nonew");
        window.handleHeaders("test.nonew", headers(1, "nonew"));
        QTRY_COMPARE(window.m_currentHeaders.size(), 1);
        window.markArticleRead(0);
        bool prompted = false;
        QTimer watchdog;
        connect(&watchdog, &QTimer::timeout, [&] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) { prompted = true; dialog->reject(); }
        });
        watchdog.start(10);
        window.handleHeaders("test.nonew", {});
        QTest::qWait(50);
        QVERIFY(!prompted);
        QCOMPARE(window.m_currentHeaders.size(), 1);
        QVERIFY(window.m_currentHeaders.first().read);
        QCOMPARE(window.m_articles->topLevelItemCount(), 1);
    }
    void streamedOverviewKeepsEventLoopAlive() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        NntpClient client;
        int ticks = 0, received = 0, errors = 0;
        QTimer heartbeat; heartbeat.setInterval(0);
        connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
        connect(&client, &NntpClient::errorOccurred, [&](const QString &) { ++errors; });
        connect(&client, &NntpClient::headersReceived, [&](const QString &group, const QVector<ArticleHeader> &result) {
            QCOMPARE(group, QString("test.flood")); received = result.size();
        });
        connect(&server, &QTcpServer::newConnection, [&] {
            auto *peer = server.nextPendingConnection(); peer->write("200 test server\r\n");
            auto buffer = std::make_shared<QByteArray>();
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer, buffer] {
                *buffer += peer->readAll();
                while (buffer->contains("\r\n")) {
                    const int end = buffer->indexOf("\r\n"); const auto command = buffer->left(end); buffer->remove(0, end + 2);
                    if (command.startsWith("GROUP ")) peer->write("211 20000 1 20000 test.flood\r\n");
                    else if (command.startsWith("XOVER ")) {
                        QCOMPARE(command, QByteArray("XOVER 1-10000"));
                        QByteArray data("224 overview\r\n");
                        for (int i = 1; i <= 10000; ++i) data += QByteArray::number(i) + "\tSubject\tAuthor\t17 Dec 2026 10:00:00 +0000\t<" + QByteArray::number(i) + "@test>\t\t100\t1\r\n";
                        data += ".\r\n";
                        ticks = 0; heartbeat.start(); peer->write(data); peer->disconnectFromHost();
                    }
                }
            });
        });
        connect(&client, &NntpClient::connected, [&] { client.getHeaders("test.flood", 1, 10000); });
        client.connectToServer("127.0.0.1", server.serverPort(), {}, {}, false);
        QTRY_COMPARE_WITH_TIMEOUT(received, 10000, 20000);
        QCOMPARE(errors, 0);
        QVERIFY(ticks > 20);
    }
    void fragmentedArticlePreservesContent() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        NntpClient client; Article result; int received = 0, ticks = 0;
        QTimer heartbeat; heartbeat.setInterval(0); connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start();
        connect(&server, &QTcpServer::newConnection, [&] {
            auto *peer = server.nextPendingConnection(); peer->write("200 test\r\n");
            connect(peer, &QTcpSocket::readyRead, peer, [peer] {
                const auto request = peer->readAll();
                if (request.startsWith("ARTICLE ")) {
                    peer->write("220 article\r\nMessage-ID: <fragment@test>\r\nSubject: Test\r\n\r\nFirst\r\n..");
                    QTimer::singleShot(70, peer, [peer] { peer->write("dot\r\nLast\r\n.\r\n"); });
                }
            });
        });
        connect(&client, &NntpClient::connected, [&] { client.getArticleByMessageId("test", "<fragment@test>"); });
        connect(&client, &NntpClient::articleReceived, [&](const Article &a) { result = a; ++received; });
        client.connectToServer("127.0.0.1", server.serverPort(), {}, {}, false);
        QTRY_COMPARE_WITH_TIMEOUT(received, 1, 5000);
        QCOMPARE(result.header.messageId, QString("<fragment@test>"));
        QCOMPARE(result.body, QByteArray("First\r\n.dot\r\nLast\r\n"));
        QVERIFY(ticks > 10);
    }
};
QTEST_MAIN(RefreshTest)
#include "test_refresh.moc"
