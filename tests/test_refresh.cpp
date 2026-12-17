#include "gui/mainwindow.h"
#include "storage/database.h"
#include "nntp/nntpclient.h"
#include <QtTest>
#include "scout_version.h"
#include <QDialog>
#include <QCompleter>
#include <QScopeGuard>
#include <QAbstractItemView>
#include <QPushButton>
#include <QPlainTextEdit>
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
