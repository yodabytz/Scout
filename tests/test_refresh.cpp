#include "gui/mainwindow.h"
#include "storage/database.h"
#include "storage/transfer.h"
#include <QMessageBox>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QAbstractItemDelegate>
#include "nntp/nntpclient.h"
#include <QtTest>
#include "scout_version.h"
#include <QDialog>
#include <QDateEdit>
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
#include <QFileDialog>
#include <QMenu>
#include <QMenuBar>
#include <QShortcut>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QCheckBox>
#include <QTabWidget>
#include <QTabBar>
#include <QVariantAnimation>
#include <QProcess>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QStatusBar>
#include <QSpinBox>
#include <QFontInfo>
#include <QMouseEvent>
#include <QTextBlock>
#include <QTextLayout>
#include <memory>
#include <QSettings>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QTableWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QToolBar>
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
        QCoreApplication::setApplicationName(qEnvironmentVariable("SCOUT_TEST_RESUME_APP", "ScoutRefreshTests-" + QString::number(QCoreApplication::applicationPid())));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, qEnvironmentVariable("SCOUT_TEST_RESUME_SETTINGS", m_settings.path()));
        QSettings().setValue("profiles/Default/server/host", "news.invalid");
    }
    void exportCurrentWorkspaceFromMenu() {
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-transfer");
        const auto restoreApp = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        QTemporaryDir dir;
        const auto backup = dir.filePath("from-menu.scout-backup");
        const bool nativeDisabled = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        const auto reset = qScopeGuard([&] { qApp->setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled); });
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        MainWindow window;
        window.m_filter->setText("live filter");
        QAction *action = nullptr;
        for (auto *item : window.findChildren<QAction *>())
            if (item->text() == MainWindow::tr("Export Settings and Library…")) action = item;
        QVERIFY(action);
        QTimer dialogs;
        dialogs.setInterval(10);
        int step = 0;
        connect(&dialogs, &QTimer::timeout, &window, [&] {
            auto *active = QApplication::activeModalWidget();
            if (auto *msg = qobject_cast<QMessageBox *>(active)) { msg->accept(); return; }
            if (step == 0) {
                if (auto *picker = qobject_cast<QFileDialog *>(active)) {
                    picker->selectFile(backup);
                    ++step;
                    QMetaObject::invokeMethod(picker, "accept");
                }
            } else if (step == 1 && active) {
                auto fields = active->findChildren<QLineEdit *>();
                auto *box = active->findChild<QDialogButtonBox *>();
                if (fields.size() == 2 && box) {
                    ++step;
                    fields.first()->setText("fixture passphrase");
                    fields.last()->setText("fixture passphrase");
                    box->button(QDialogButtonBox::Ok)->click();
                }
            }
        });
        dialogs.start();
        action->trigger();
        dialogs.stop();
        QCOMPARE(step, 2);
        QVERIFY(QFileInfo(backup).size() > 0);
        QTemporaryDir destination;
        QString error;
        QVERIFY2(ScoutTransfer::stageRestore(backup, "fixture passphrase", destination.path(), &error), qPrintable(error));
        QSettings restored(destination.filePath("restored.ini"), QSettings::IniFormat);
        QVERIFY2(ScoutTransfer::activatePending(restored, destination.path(), &error), qPrintable(error));
        QCOMPARE(restored.value("reading/filter").toString(), QString("live filter"));
        QSettings().remove("reading/filter");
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
        window.m_currentArticle.header.subject = "Loaded article";
        window.m_currentArticle.header.messageId = "<header-rule@test.invalid>";
        window.m_currentArticle.body = "Article text";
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
                const QColor rule = theme == "Default" ? QColor(dark ? "#3a444e" : "#d7dee6")
                    : color("chromeBorder", color("border", QColor(dark ? "#444a73" : "#d7dee6")));
                const auto continuousRule = [&] {
                    QWidget *pane = window.m_reader->parentWidget();
                    const auto strip = pane->grab(QRect(0, window.m_reader->y() - 2, pane->width(), 2)).toImage();
                    if (strip.isNull()) return false;
                    for (int y = 0; y < strip.height(); ++y)
                        for (int x = 0; x < strip.width(); ++x)
                            if (strip.pixelColor(x, y) != rule) return false;
                    return true;
                };
                QTest::qWait(30);
                const auto actualText = button->palette().color(QPalette::ButtonText);
                if (qAbs(qGray(text.rgb()) - qGray(background.rgb())) >= 96)
                    QCOMPARE(actualText, text);
                QVERIFY2(qAbs(qGray(actualText.rgb()) - qGray(background.rgb())) >= 96, qPrintable(theme + " " + mode + " unreadable normal button"));
                QVERIFY2(continuousRule(), qPrintable(theme + " " + mode + " basic header rule"));
                const auto snapshot = button->grab().toImage();
                QCOMPARE(snapshot.pixelColor(4 * snapshot.devicePixelRatio(), button->height() / 2 * snapshot.devicePixelRatio()), background);
                const QString stem = "/tmp/scout-header-" + theme.toLower().replace(' ', '-') + "-" + mode;
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.m_articleMeta->parentWidget()->grab().save(stem + ".png");
                QVERIFY(!window.m_showAllHeaders);
                const auto collapsedGeometry = button->geometry();
                const auto label = button->text();
                QCOMPARE(button->arrowType(), Qt::DownArrow);
                auto *area = button->parentWidget();
                QVERIFY(collapsedGeometry.right() < area->width() - 1);
                const auto surround = area->grab().toImage();
                QCOMPARE(surround.pixelColor(surround.width() - 1, surround.height() / 2), background);
                button->setFocus();
                QTest::keyClick(button, Qt::Key_Space);
                QVERIFY(window.m_showAllHeaders);
                QVERIFY(button->isChecked());
                QTest::qWait(30);
                QVERIFY2(continuousRule(), qPrintable(theme + " " + mode + " expanded header rule"));
                QCOMPARE(button->arrowType(), Qt::UpArrow);
                QCOMPARE(button->text(), label);
                QCOMPARE(button->geometry(), collapsedGeometry);
                const auto checkedImage = button->grab().toImage();
                const auto checkedBackground = checkedImage.pixelColor(4 * checkedImage.devicePixelRatio(), button->height() / 2 * checkedImage.devicePixelRatio());
                int readableTextPixels = 0;
                const int inset = 5 * checkedImage.devicePixelRatio();
                for (int y = inset; y < checkedImage.height() - inset; ++y)
                    for (int x = inset; x < checkedImage.width() - inset; ++x)
                        if (qAbs(qGray(checkedImage.pixelColor(x, y).rgb()) - qGray(checkedBackground.rgb())) >= 96) ++readableTextPixels;
                QVERIFY2(readableTextPixels > 10, qPrintable(theme + " " + mode + " unreadable selected button"));
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.m_articleMeta->parentWidget()->grab().save(stem + "-checked.png");
                button->click();
                QVERIFY(!window.m_showAllHeaders);
                qInfo() << "Verified header button" << theme << mode;
                ++cases;
            }
        }
        QVERIFY(cases >= 12);
    }
    void saveMessageIdFromReader() {
        MainWindow window;
        Article source;
        source.header.messageId = "<reader-only@test.invalid>";
        source.header.subject = "Found by Message-ID";
        source.body = "Article body from direct retrieval";
        source.rawHeaders = {"Newsgroups: test.source", "X-Test: retained"};
        window.m_pendingMessageId = source.header.messageId;
        window.m_pendingDirectGroup = "test.lookup";
        window.handleArticle(source);
        for (bool cached : {false, true}) {
            if (cached) window.openMessageId(source.header.messageId);
            window.m_articles->clearSelection();
            QVERIFY(window.m_saveOpenedAction->isEnabled());
            QTimer::singleShot(0, &window, [] {
                auto *prompt = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                QVERIFY(prompt);
                prompt->setTextValue("Lookup saves");
                prompt->accept();
            });
            window.m_saveOpenedAction->trigger();
            const auto rows = window.m_database->filedArticles(window.serverScopeId(), "Lookup saves");
            QCOMPARE(rows.size(), 1);
            QCOMPARE(rows.first().group, QString("test.source"));
            Article saved;
            QVERIFY(window.m_database->filedArticle(window.serverScopeId(), rows.first().id, &saved));
            QCOMPARE(saved.body, source.body);
            QCOMPARE(saved.rawHeaders, source.rawHeaders);
            QCOMPARE(saved.header.messageId, source.header.messageId);
        }
    }
    void moveCopyAndRouteArticles() {
        MainWindow window;
        auto &db = window.m_database;
        const QString scope = window.serverScopeId();
        QVERIFY(db->createFolder(scope, {}, "Archive"));
        QVERIFY(db->createFolder(scope, "Archive", "News"));
        QVERIFY(db->createFolder(scope, {}, "Research"));
        const QString destination = "Archive / News";
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto close = qScopeGuard([&] { dialog->accept(); });
            dialog->findChild<QLineEdit *>()->setText("release");
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text() == "Add rule") button->click();
            QCOMPARE(dialog->findChild<QTreeWidget *>()->topLevelItemCount(), 1);
        });
        window.editFolderRouting("Archive");
        QVERIFY(db->addFolderRule(scope, "Archive", "author", "SCOUT"));
        QVERIFY(db->addFolderRule(scope, destination, "group", "test.route"));
        Article article;
        article.header.messageId = "<routing@test.invalid>";
        article.header.subject = "Release notes";
        article.header.author = "Scout";
        article.rawHeaders = {"Newsgroups: test.route", "X-Test: archive"};
        article.body = "Body retained";
        window.m_pendingMessageId = article.header.messageId;
        window.m_pendingDirectGroup = "test.lookup";
        window.handleArticle(article);
        QCOMPARE(db->filedArticles(scope, destination).size(), 1);
        article.body = "Updated copy";
        QVERIFY(db->routeArticle(scope, "test.route", article));
        const auto rows = db->filedArticles(scope, "Archive");
        QCOMPARE(rows.size(), 1);
        QVERIFY(!db->transferFiledArticle(scope, rows.first().id, "Archive", destination, true));
        QVERIFY(!db->transferFiledArticle("another-server", rows.first().id, "Archive", "Research", true));
        for (bool move : {false, true}) {
            const QString from = move ? "Research" : "Archive";
            const QString to = move ? "Archive / Moved" : "Research";
            if (move) QVERIFY(db->createFolder(scope, "Archive", "Moved"));
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                auto close = qScopeGuard([&] { dialog->accept(); });
                for (auto *button : dialog->findChildren<QPushButton *>()) {
                    if (!button->text().startsWith(move ? "Move to" : "Copy to")) continue;
                    QTimer::singleShot(0, dialog, [&] {
                        auto *picker = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                        QVERIFY(picker);
                        picker->setTextValue(to);
                        picker->accept();
                    });
                    button->click();
                    break;
                }
                QCOMPARE(dialog->findChild<QTreeWidget *>()->topLevelItemCount(), move ? 0 : 1);
            });
            window.openSavedFolder(from);
            const auto transferred = db->filedArticles(scope, to);
            QCOMPARE(transferred.size(), 1);
            Article saved;
            QVERIFY(db->filedArticle(scope, transferred.first().id, &saved));
            QCOMPARE(saved.body, QByteArray("Body retained"));
            QCOMPARE(saved.rawHeaders, article.rawHeaders);
        }
        QVERIFY(db->filedArticles(scope, "Research").isEmpty());
        for (const auto &rule : db->folderRules(scope, "Archive"))
            QVERIFY(db->removeFolderRule(scope, rule.id));
        QVERIFY(db->folderRules(scope, "Archive").isEmpty());
        article.header = headers(1, "normal-route").first();
        window.m_currentGroup = window.m_displayedGroup = "test.route";
        window.m_currentHeaders = {article.header};
        window.m_pendingArticleRow = 0;
        window.handleArticle(article);
        QCOMPARE(db->filedArticles(scope, destination).size(), 2);
        QCOMPARE(db->filedArticles(scope, "Archive").size(), 1);
    }
    void createFolderFromSidebar() {
        MainWindow window;
        window.show();
        auto enterName = [&window](QString name) {
            QTimer::singleShot(0, &window, [name] {
                auto *prompt = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                QVERIFY(prompt);
                prompt->setTextValue(name);
                prompt->accept();
            });
        };
        QTest::mouseClick(window.m_groups->header()->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(12, 8));
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        menu->close();
        enterName("Projects");
        menu->actions().last()->trigger();
        QVERIFY(window.m_savedFolders->isVisible());
        auto *root = window.m_savedFolders->currentItem();
        QVERIFY(root && root->text(0) == "Projects");
        QTimer::singleShot(0, &window, [&] {
            auto *context = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(context);
            auto *action = context->actions().last();
            context->close();
            enterName("Scout");
            action->trigger();
        });
        window.m_savedFolders->customContextMenuRequested(window.m_savedFolders->visualItemRect(root).center());
        auto *child = window.m_savedFolders->currentItem();
        QVERIFY(child && child->parent());
        QCOMPARE(child->text(0), QString("Scout"));
        QCOMPARE(child->data(0, Qt::UserRole).toString(), QString("Projects / Scout"));
        QVERIFY(child->parent()->isExpanded());
    }
    void folderHierarchySurvivesRestart() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath("archive.sqlite");
        const QString scope = "test-scope";
        Article article;
        article.header.messageId = "<nested@test.invalid>";
        article.body = "Saved in a child";
        {
            Database db;
            QVERIFY(db.open(dbPath));
            QVERIFY(db.createFolder(scope, {}, "Mac"));
            QVERIFY(db.createFolder(scope, "Mac", "Tips"));
            QVERIFY(db.createFolder(scope, "Mac / Tips", "Offline"));
            QVERIFY(!db.createFolder(scope, "Missing", "Lost"));
            QVERIFY(!db.createFolder(scope, "Mac", "Tips"));
            QVERIFY(db.fileOpenedArticle(scope, "Mac / Tips", "test.mac", article));
            QVERIFY(db.fileOpenedArticle(scope, "Existing / literal", "test.mac", article));
        }
        Database reopened;
        QVERIFY(reopened.open(dbPath));
        QCOMPARE(reopened.folderTree(scope).size(), 4);
        for (const auto &folder : reopened.folderTree(scope)) {
            if (folder.path == "Mac / Tips") QCOMPARE(folder.parent, QString("Mac"));
            if (folder.path == "Existing / literal") QVERIFY(folder.parent.isEmpty());
        }
        QVERIFY(reopened.savedFolders(scope).contains("Mac / Tips / Offline"));
        QVERIFY(reopened.folderTree("other-scope").isEmpty());
        auto rows = reopened.filedArticles(scope, "Mac / Tips");
        QCOMPARE(rows.size(), 1);
        Article saved;
        QVERIFY(reopened.filedArticle(scope, rows.first().id, &saved));
        QCOMPARE(saved.body, article.body);
    }
    void savedFolderRetainsLocalCopy() {
        QSettings settings;
        const auto oldTheme = settings.value("appearance/themeName", "Default");
        const auto oldDark = settings.value("appearance/darkMode", false);
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", oldTheme);
            settings.setValue("appearance/darkMode", oldDark);
        });
        settings.setValue("appearance/themeName", "Kiln");
        MainWindow window;
        const QString group = "test.saved.folder";
        const auto scope = window.serverScopeId();
        auto h = headers(1, "folder").first();
        const QString folder = "Mac Tips";
        auto &db = window.m_database;
        QVERIFY(db->saveHeaders(window.databaseGroup(group), {h}));
        QVERIFY(!db->fileCachedArticle(scope, folder, group, h));
        QVERIFY(db->saveBody(h.messageId, "Original body"));
        QVERIFY(db->saveRawHeaders(window.databaseGroup(group), h.number, {"X-Test: retained"}));
        QVERIFY(db->fileCachedArticle(scope, folder, group, h));
        QVERIFY(db->fileCachedArticle(scope, folder, group, h));
        QVERIFY(db->saveBody(h.messageId, "Replacement"));
        const auto rows = db->filedArticles(scope, folder);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().group, group);
        Article copy;
        QVERIFY(!db->filedArticle("other", rows.first().id, &copy));
        QVERIFY(db->filedArticle(scope, rows.first().id, &copy));
        QCOMPARE(copy.body, QByteArray("Original body"));
        QCOMPARE(copy.rawHeaders, QStringList{"X-Test: retained"});
        window.refreshSavedFolders();
        const auto folders = window.m_savedFolders->findItems(folder, Qt::MatchExactly);
        QCOMPARE(folders.size(), 1);
        window.show();
        QTest::mouseClick(window.m_groups->header()->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(12, 8));
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu);
        menu->actions().at(1)->trigger();
        menu->close();
        QVERIFY(window.m_savedFolders->isVisible());
        QVERIFY(window.m_groups->isHidden());
        for (bool dark : {false, true}) {
            window.applyTheme(dark);
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { dialog->reject(); });
                auto *tree = dialog->findChild<QTreeWidget *>();
                auto *reader = dialog->findChild<QTextBrowser *>();
                QVERIFY(tree && reader);
                QCOMPARE(tree->currentItem()->text(2), group);
                QVERIFY(reader->toPlainText().contains("Original body"));
                const auto cursor = reader->document()->find("Original body");
                QVERIFY(!cursor.isNull());
                const auto brush = cursor.charFormat().foreground();
                const QColor ink = brush.style() == Qt::NoBrush
                    ? reader->palette().color(QPalette::Text) : brush.color();
                QCOMPARE(ink, QColor(dark ? "#f6f4ef" : "#272725"));
            });
            QTest::mouseClick(window.m_savedFolders->viewport(), Qt::LeftButton, Qt::NoModifier,
                              window.m_savedFolders->visualItemRect(window.m_savedFolders->findItems(folder, Qt::MatchExactly).first()).center());
        }
    }
    void dateHeaderReversesArticleOrder() {
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-date-sort");
        const auto reset = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        // Older layouts may carry a hidden indicator and a different sort column.
        QTreeWidget legacy;
        legacy.setColumnCount(6);
        legacy.header()->setSortIndicator(0, Qt::AscendingOrder);
        legacy.header()->setSortIndicatorShown(false);
        legacy.header()->setSectionsClickable(false);
        QByteArray layout = legacy.header()->saveState();
        if (qEnvironmentVariableIsSet("SCOUT_TEST_DATE_LAYOUT")) {
            const QSettings installed(qEnvironmentVariable("SCOUT_TEST_DATE_LAYOUT"), QSettings::NativeFormat);
            layout = installed.value("articles/headerState").toByteArray();
            QVERIFY(!layout.isEmpty());
        }
        QSettings().setValue("articles/headerState", layout);
        auto rows = headers(3, "sort-date");
        rows[0].date = QDateTime::fromSecsSinceEpoch(1700000025);
        rows[1].date = QDateTime::fromSecsSinceEpoch(1700000002);
        rows[2].date = QDateTime::fromSecsSinceEpoch(1700000014);
        const QString group = "test.sort";
        for (int launch = 0; launch < 2; ++launch) {
            MainWindow window;
            window.resize(1450, 820);
            window.show();
            initGroup(window, group);
            auto *tree = window.m_articles;
            auto *header = tree->header();
            window.renderHeaderList(group, rows);
            QTRY_COMPARE(tree->topLevelItemCount(), 3);
            const auto subjects = [&] {
                QStringList result;
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    result.append(tree->topLevelItem(i)->text(0));
                return result;
            };
            const QStringList ascending{rows[1].subject, rows[2].subject, rows[0].subject};
            const QStringList descending{rows[0].subject, rows[2].subject, rows[1].subject};
            QCOMPARE(subjects(), launch ? ascending : descending);
            QCOMPARE(header->sortIndicatorSection(), 5);
            QVERIFY(header->isSortIndicatorShown());
            if (launch) break;
            const QPoint date(header->sectionViewportPosition(5) + header->sectionSize(5) / 2,
                              header->height() / 2);
            QVERIFY(header->viewport()->rect().contains(date));
            for (const auto order : {Qt::AscendingOrder, Qt::DescendingOrder, Qt::AscendingOrder}) {
                QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, date);
                QTRY_COMPARE(subjects(), order == Qt::AscendingOrder ? ascending : descending);
                QCOMPARE(header->sortIndicatorOrder(), order);
            }
            rows[0].subject += " refreshed";
            window.renderHeaderList(group, rows);
            QTRY_COMPARE(tree->topLevelItem(2)->text(0), rows[0].subject);
            window.close();
        }
    }

    void toggleDarkModeShortcut() {
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-mode-shortcut");
        const auto reset = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        QSettings settings;
        settings.setValue("appearance/themeName", "Ember");
        settings.setValue("appearance/darkMode", false);
        MainWindow window;
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QAction *action = nullptr;
        for (auto *candidate : window.findChildren<QAction *>())
            if (candidate->text() == MainWindow::tr("Dark Mode")) action = candidate;
        QVERIFY(action);
        QVERIFY(!action->isChecked());
        window.m_filter->setFocus();
        const auto light = window.m_articles->palette().color(QPalette::Base);
        for (const bool dark : {true, false}) {
            QTest::keyClick(window.m_filter, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
            QTRY_COMPARE(action->isChecked(), dark);
            QCOMPARE(settings.value("appearance/darkMode").toBool(), dark);
            QCOMPARE(settings.value("appearance/themeName").toString(), QString("Ember"));
            QCOMPARE(window.m_articles->palette().color(QPalette::Base) != light, dark);
            QVERIFY(window.m_filter->text().isEmpty());
        }
    }

    void reportHiddenCachedHeaders() {
        MainWindow window;
        window.show();
        const QString group = "alt.checkmate";
        initGroup(window, group);
        auto rows = headers(3, "hidden-cache");
        ScoreRule kill;
        kill.field = ScoreRule::Author;
        kill.pattern = "Test";
        kill.action = ScoreRule::Kill;
        window.m_scoreRules = {kill};
        QVERIFY(window.m_database->saveHeaders(window.databaseGroup(group), rows));
        window.applyHeaders(group, {}, true, true);
        QTRY_VERIFY(window.m_articleCounts->isVisible());
        QCOMPARE(window.m_articleCounts->text(), QString("0 shown · 3 hidden by killfile"));
        QCOMPARE(window.m_articles->topLevelItemCount(), 0);
        window.setStatus("Network idle");
        QVERIFY(window.m_articleCounts->isVisible());
        window.handleHeaders(group, {});
        QTRY_VERIFY(window.m_tasks->rowCount() > 0);
        QCOMPARE(window.m_tasks->item(window.m_tasks->rowCount()-1, 2)->text(),
                 QString("0 received · 0 shown · 3 hidden by killfile"));
        auto extra = rows.last();
        extra.number = 4;
        extra.messageId = "<visible@test.invalid>";
        extra.subject = "Visible";
        extra.author = "Other";
        window.handleHeaders(group, {extra});
        QTRY_COMPARE(window.m_articleCounts->text(), QString("1 shown · 3 hidden by killfile"));
        window.m_filter->setText("does not match");
        window.applyFilter();
        QCOMPARE(window.m_articleCounts->text(), QString("0 shown · 3 hidden by killfile · 1 hidden by filters"));
        window.m_filter->clear();
        window.m_scoreRules.clear();
        window.handleHeaders(group, {});
        QTRY_COMPARE(window.m_articleCounts->text(), QString("4 shown"));
        QVERIFY(!window.m_articleCounts->isVisible());
        window.m_scoreRules = {kill};
        window.m_applyRulesToCurrentView = true;
        window.applyFilter();
        QCOMPARE(window.m_articleCounts->text(), QString("1 shown · 3 hidden by killfile"));
        window.m_groups->setCurrentItem(window.m_groupRows.value(group));
        window.markGroupRead();
        QCOMPARE(window.m_articleCounts->text(), QString("0 shown · 3 hidden by killfile · 1 hidden by filters"));
    }

    void insertEmojiFromGrid() {
        QSettings settings;
        settings.remove("writing/recentEmoji");
        MainWindow window;
        QTimer::singleShot(75, &window, [&] {
            auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(composer);
            const auto closeComposer = qScopeGuard([&] { composer->reject(); });
            auto *body = composer->findChild<QTextEdit *>("articleBody");
            if (!body) {
                for (auto *edit : composer->findChildren<QTextEdit *>())
                    if (!edit->isReadOnly()) { body = edit; break; }
            }
            QVERIFY(body);
            body->setPlainText("axb");
            auto cursor = body->textCursor();
            cursor.setPosition(1);
            cursor.setPosition(2, QTextCursor::KeepAnchor);
            body->setTextCursor(cursor);
            auto *action = composer->findChild<QAction *>("insertEmoji");
            QVERIFY(action);
            QTimer::singleShot(100, composer, [&] {
                auto *picker = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(picker && picker != composer);
                const auto closePicker = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                auto *grid = picker->findChild<QListView *>("emojiGrid");
                auto *search = picker->findChild<QLineEdit *>("emojiSearch");
                auto *rail = picker->findChild<QListWidget *>("emojiCategories");
                QVERIFY(grid && search && rail);
                QCOMPARE(grid->model()->rowCount(), 3972);
                auto rect = [&](int row) { return grid->visualRect(grid->model()->index(row, 0)); };
                QCOMPARE(rect(0).top(), rect(1).top());
                QVERIFY(rect(1).left() > rect(0).left());
                QVERIFY(rect(20).top() > rect(0).top());
                rail->setCurrentRow(rail->count() - 1);
                QVERIFY(grid->model()->rowCount() > 250);
                search->setText("not-an-emoji-name");
                QCOMPARE(grid->model()->rowCount(),0);
                search->setText("woman astronaut medium-dark");
                QCOMPARE(grid->model()->rowCount(),1);
                QCOMPARE(grid->currentIndex().data(Qt::UserRole).toString(), QStringLiteral("👩🏾‍🚀"));
                QTest::keyClick(search,Qt::Key_Return);
            });
            action->trigger();
            QCOMPARE(body->toPlainText(), QStringLiteral("a👩🏾‍🚀b"));
            QTimer::singleShot(100, composer, [&] {
                auto *picker = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(picker && picker != composer);
                const auto closePicker = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                auto *grid = picker->findChild<QListView *>("emojiGrid");
                auto *rail = picker->findChild<QListWidget *>("emojiCategories");
                rail->setCurrentRow(1);
                QCOMPARE(grid->model()->rowCount(),1);
                QCOMPARE(grid->currentIndex().data(Qt::UserRole).toString(), QStringLiteral("👩🏾‍🚀"));
                QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(grid->currentIndex()).center());
            });
            action->trigger();
            QCOMPARE(body->toPlainText(), QStringLiteral("a👩🏾‍🚀👩🏾‍🚀b"));
        });
        window.composePost("test.emoji", {}, "Emoji test");
    }

    void articleTextAndAttachmentDetection() {
        MainWindow window;
        Article article;
        article.header.subject = "Reader test";
        for (const QByteArray &body : QList<QByteArray>{
                "We begin work tomorrow.", "begin with this sentence\nend",
                "The =ybegin marker is used for yEnc.",
                "> begin 644 example.bin\n> !    \n> end",
                "begin 644 example.bin\nThis is prose with a header example.\nend",
                "=ybegin line=128 size=5 name=example.bin\nAn incomplete example."}) {
            article.body = body;
            window.renderArticleInto(article, window.m_articleMeta, window.m_reader);
            QVERIFY2(window.m_reader->toPlainText().contains(QString::fromUtf8(body).section('\n', 0, 0)), body.constData());
            QVERIFY(!window.m_reader->toPlainText().contains("Binary attachment"));
        }
        for (const QByteArray &body : QList<QByteArray>{
                "A caption mentions =ybegin.\r\nbegin 644 example.bin\r\n!    \r\n`\r\nend\r\n",
                encodeYencPart("Hello", "example.bin", 5, 0, 1, 1)}) {
            article.body = body;
            window.renderArticleInto(article, window.m_articleMeta, window.m_reader);
            QVERIFY(window.m_reader->toPlainText().contains("Binary attachment"));
            QVERIFY(window.m_reader->toPlainText().contains("example.bin"));
        }
    }

    void binaryPostAndDownload_data() {
        QTest::addColumn<int>("size");
        QTest::newRow("single") << 512;
        QTest::newRow("multipart") << int(yencPartSize + 8192);
        QTest::newRow("empty") << 0;
    }
    void binaryPostAndDownload() {
        QFETCH(int, size);
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-binary-" + QString::number(size));
        const bool native = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto reset = qScopeGuard([&] {
            QCoreApplication::setApplicationName(app);
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, native);
        });
        QTemporaryDir dir;
        QByteArray bytes(size, '\0');
        for (int i = 0; i < size; ++i) bytes[i] = static_cast<char>(i);
        QFile source(dir.filePath("all bytes.bin"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(bytes), size);
        source.close();
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSettings settings;
        settings.setValue("profiles/Default/server/host", "127.0.0.1");
        settings.setValue("profiles/Default/server/port", server.serverPort());
        settings.setValue("profiles/Default/server/tls", false);
        settings.setValue("profiles/Default/profile/from", "test@example.invalid");
        MainWindow window;
        disconnect(window.m_client, &NntpClient::connected, &window, &MainWindow::handleConnected);
        const QString group = "test.binaries";
        initGroup(window, group);
        QList<QByteArray> articles;
        QVector<ArticleHeader> overview;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto *peer = server.nextPendingConnection();
            peer->write("200 ready\r\n");
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer, receiving = false, message = QByteArray{}]() mutable {
                while (peer->canReadLine()) {
                    const auto line = peer->readLine();
                    if (receiving) {
                        if (line != ".\r\n") { message += line; continue; }
                        // Independent posters often omit total= from the body and
                        // advertise it only in the final subject counter.
                        message.replace(" total=2 line=128", " line=128");
                        articles << message;
                        ArticleHeader h;
                        h.number = articles.size();
                        for (const auto &field : message.left(message.indexOf("\r\n\r\n")).split('\n')) {
                            if (field.startsWith("Subject: ")) h.subject = QString::fromUtf8(field.mid(9)).trimmed();
                            if (field.startsWith("Message-ID: ")) h.messageId = QString::fromLatin1(field.mid(12)).trimmed();
                        }
                        QVERIFY(isValidMessageId(h.messageId));
                        overview << h;
                        receiving = false;
                        peer->write("240 accepted\r\n");
                    } else if (line == "POST\r\n") {
                        message.clear();
                        receiving = true;
                        peer->write("340 send article\r\n");
                    } else if (line.startsWith("GROUP ")) peer->write("211 2 1 2 test.binaries\r\n");
                    else if (line.startsWith("ARTICLE ")) {
                        const int index = line.mid(8).trimmed().toInt() - 1;
                        QVERIFY(index >= 0 && index < articles.size());
                        peer->write("220 article\r\n" + articles[index] + ".\r\n");
                    }
                }
            });
        });
        QTimer::singleShot(50, &window, [&] {
            auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(composer);
            QTimer::singleShot(100, composer, [&] {
                auto *pick = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                QVERIFY(pick);
                pick->setDirectory(dir.path());
                auto *edit = pick->findChild<QLineEdit *>("fileNameEdit");
                QVERIFY(edit);
                edit->setText(QFileInfo(source).fileName());
                QMetaObject::invokeMethod(pick, "accept");
            });
            composer->findChild<QPushButton *>("attachFile")->click();
            composer->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        window.composePost(group, {}, "Test file");
        QTRY_VERIFY(window.m_pendingDraftPrefix.isEmpty());
        QCOMPARE(articles.size(), size > yencPartSize ? 2 : 1);
        window.handleHeaders(group, overview);
        QTRY_COMPARE(window.m_currentHeaders.size(), articles.size());
        window.selectArticle(window.m_articles->topLevelItem(0), 0);
        QTRY_VERIFY(window.m_currentArticle.body.contains("=ybegin"));
        const QString output = dir.filePath("downloaded.bin");
        QTimer save;
        connect(&save, &QTimer::timeout, &window, [&] {
            auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!picker) {
                if (auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    const auto text = warning->text();
                    warning->reject();
                    QFAIL(qPrintable(text));
                }
                return;
            }
            picker->setDirectory(dir.path());
            auto *edit = picker->findChild<QLineEdit *>("fileNameEdit");
            QVERIFY(edit);
            edit->setText(QFileInfo(output).fileName());
            QMetaObject::invokeMethod(picker, "accept");
        });
        save.start(20);
        window.saveDecodedAttachment();
        QTRY_VERIFY(QFileInfo::exists(output));
        QFile downloaded(output);
        QVERIFY(downloaded.open(QIODevice::ReadOnly));
        QCOMPARE(downloaded.readAll(), bytes);
    }

    void reconnectToPost_data() {
        QTest::addColumn<QString>("scenario");
        for (const char *name : {"offline", "expired", "before-body", "after-body", "auth-denied", "refused"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void reconnectToPost() {
        QFETCH(QString, scenario);
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-post-" + scenario);
        const auto reset = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSettings settings;
        settings.setValue("profiles/Default/server/host", "127.0.0.1");
        settings.setValue("profiles/Default/server/port", server.serverPort());
        settings.setValue("profiles/Default/server/tls", false);
        settings.setValue("profiles/Default/server/username", "fixture");
        settings.setValue("profiles/Default/server/password", "fixture");
        settings.setValue("profiles/Default/profile/from", "fixture@example.invalid");
        MainWindow window;
        disconnect(window.m_client, &NntpClient::connected, &window, &MainWindow::handleConnected);
        QSignalSpy accepted(window.m_client, &NntpClient::postSucceeded);
        QSignalSpy failed(window.m_client, &NntpClient::postFailed);
        int connections = 0, commands = 0, bodies = 0;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            ++connections;
            auto *peer = server.nextPendingConnection();
            peer->write("200 ready\r\n");
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer, authorized = false, receiving = false]() mutable {
                while (peer->canReadLine()) {
                    const auto line = peer->readLine().trimmed();
                    if (receiving) {
                        if (line == ".") {
                            ++bodies;
                            receiving = false;
                            if (scenario == "after-body") peer->disconnectFromHost();
                            else peer->write("240 accepted\r\n");
                        }
                    } else if (line.startsWith("AUTHINFO USER ")) peer->write("381 password\r\n");
                    else if (line.startsWith("AUTHINFO PASS ")) {
                        authorized = scenario != "auth-denied";
                        peer->write(authorized ? "281 ok\r\n" : "481 denied\r\n");
                        if (scenario == "expired" && connections == 1) peer->disconnectFromHost();
                    } else if (line == "POST") {
                        QVERIFY(authorized);
                        ++commands;
                        if (scenario == "before-body" && commands == 1) peer->disconnectFromHost();
                        else { receiving = true; peer->write("340 send\r\n"); }
                    }
                }
            });
        });
        if (scenario == "expired") {
            window.connectServer();
            QTRY_COMPARE(connections, 1);
            QTRY_VERIFY(!window.m_client->isConnected() && !window.m_client->isConnecting());
        }
        QTimer::singleShot(0, &window, [] {
            auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(composer);
            composer->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        if (scenario == "refused") server.close();
        window.composePost("test.post", "Test", "Synthetic article");
        const QString draft = window.m_pendingDraftPrefix;
        QVERIFY(!draft.isEmpty());
        QVERIFY(settings.value(draft + "hasContent").toBool());
        const bool noTransfer = scenario == "refused" || scenario == "auth-denied";
        const bool delivered = scenario != "after-body" && !noTransfer;
        QTRY_COMPARE(accepted.size() + failed.size(), 1);
        QTest::qWait(250);
        QCOMPARE(accepted.size(), delivered ? 1 : 0);
        QCOMPARE(failed.size(), delivered ? 0 : 1);
        QCOMPARE(commands, noTransfer ? 0 : scenario == "before-body" ? 2 : 1);
        QCOMPARE(bodies, noTransfer ? 0 : 1);
        if (scenario == "after-body") QVERIFY(failed.first().first().toString().contains("uncertain"));
        QCOMPARE(settings.contains(draft + "body"), !delivered);
        QVERIFY(window.m_pendingDraftPrefix.isEmpty());
    }

    void articleColumnTopLine() {
        QSettings settings;
        const auto saved = settings.value("appearance/themeName", "Default");
        const auto restore = qScopeGuard([&] {
            settings.setValue("appearance/themeName", saved);
            settings.remove("appearance/themes/ColumnLineTest");
        });
        settings.setValue("appearance/themeName", "ColumnLineTest");
        MainWindow window;
        window.show();
        auto *line = window.findChild<QFrame *>("articleColumnTopLine");
        QVERIFY(line);
        QCOMPARE(line->height(), line->devicePixelRatioF() >= 2 ? 1 : 2);
        QCOMPARE(line->width(), window.m_articles->width());
        const auto bevel = line->grab().toImage();
        QVERIFY(qGray(bevel.pixel(4, 0)) > qGray(bevel.pixel(4, bevel.height() - 1)));
        QTemporaryDir artwork;
        QImage strip(8, 2, QImage::Format_RGB32);
        strip.fill(Qt::magenta);
        const QString path = artwork.filePath("line.png");
        QVERIFY(strip.save(path));
        settings.setValue("appearance/themes/ColumnLineTest/images/articleColumnTopLine", path);
        window.applyTheme(false);
        QCOMPARE(line->grab().toImage().pixelColor(4, 0), QColor(Qt::magenta));
    }
    void removeInstalledTheme() {
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-theme-removal");
        const bool native = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto reset = qScopeGuard([&] {
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, native);
            QCoreApplication::setApplicationName(app);
        });
        QSettings settings;
        settings.setValue("appearance/themeName", "Current");
        settings.setValue("appearance/themeNames", QStringList{"Current"});
        settings.setValue("appearance/themes/Current/iconSize", 42);
        settings.setValue("appearance/themes/Legacy/iconSize", 32);
        QTemporaryDir originals;
        QFile original(originals.filePath("art.png"));
        QVERIFY(original.open(QIODevice::WriteOnly));
        original.write("test");
        original.close();
        settings.setValue("appearance/themes/Legacy/images/original", original.fileName());
        const QString installed = QDir(ScoutTransfer::dataDirectory()).filePath("themes/Legacy");
        QVERIFY(QDir().mkpath(installed));
        QVERIFY(original.copy(installed + "/art.png"));
        MainWindow window;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto *selector = dialog->findChild<QComboBox *>("editableThemeSelector");
            auto *remove = dialog->findChild<QPushButton *>("removeTheme");
            QVERIFY(selector && remove);
            auto choose = [&](QMessageBox::StandardButton answer) {
                QTimer::singleShot(0, dialog, [answer] {
                    if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                        box->button(answer)->click();
                });
                remove->click();
            };
            selector->setCurrentText("Default");
            QVERIFY(!remove->isEnabled());
            selector->setCurrentText("Legacy");
            QVERIFY(remove->isEnabled());
            choose(QMessageBox::Cancel);
            QVERIFY(QFileInfo::exists(installed + "/art.png"));
            QCOMPARE(selector->currentText(), QString("Legacy"));
            choose(QMessageBox::Yes);
            QVERIFY(!QFileInfo::exists(installed));
            QVERIFY(QFileInfo::exists(original.fileName()));
            QVERIFY(!settings.contains("appearance/themes/Legacy/iconSize"));
            QCOMPARE(selector->currentText(), QString("Current"));
            QCOMPARE(settings.value("appearance/themeName").toString(), QString("Current"));
            choose(QMessageBox::Yes);
            QCOMPARE(selector->currentText(), QString("Default"));
            QVERIFY(!remove->isEnabled());
        });
        window.customizeTheme();
        QCOMPARE(settings.value("appearance/themeName").toString(), QString("Default"));
        QCOMPARE(settings.value("appearance/themeNames").toStringList(), QStringList{"Default"});
        QVERIFY(!settings.contains("appearance/themes/Current/iconSize"));
    }

    void groupListFontControls() {
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-group-font");
        const auto restore = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        QSettings settings;
        settings.setValue("appearance/themeName", "CatScan");
        settings.setValue("appearance/themeNames", QStringList{"CatScan", "Kiln"});
        MainWindow window;
        const int systemSize = QFontInfo(window.m_groups->font()).pointSize();
        QVERIFY(systemSize > 1);
        qInfo() << "System group list size in points:" << systemSize;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QSpinBox *>("defaultGroupSize")->setValue(systemSize - 1);
            dialog->findChild<QSpinBox *>("themeGroupSize")->setValue(20);
            dialog->accept();
        });
        window.customizeTheme();
        QCOMPARE(window.m_groups->font().pointSize(), 20);
        QCOMPARE(window.m_savedFolders->font().pointSize(), 20);
        settings.remove("appearance/themes/CatScan/groupFontSize");
        const auto themes = qEnvironmentVariable("SCOUT_GROUP_FONT_THEMES", "Default|CatScan|Kiln").split('|');
        for (const auto &theme : themes) {
            settings.setValue("appearance/themeName", theme);
            for (bool dark : {false, true}) {
                window.applyTheme(dark);
                QCOMPARE(window.m_groups->font().pointSize(), systemSize - 1);
            }
        }
    }

    void themeImporterReadsToolbarFields() {
        QTemporaryDir dir;
        QFile file(dir.filePath("Example.scout-theme.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"name\":\"ToolbarImportTest\",\"toolbarIconSize\":48,\"toolbarIconSpacing\":8,"
                   "\"groupFontSize\":17,\"groupFontFamily\":\"Serif\",\"headerButtonRadius\":10,\"modes\":{\"light\":{\"headerButtonBackground\":\"#182c44\","
                   "\"headerButtonAccent\":\"#c05020\"}}}");
        file.close();
        QSettings settings;
        const auto theme = settings.value("appearance/themeName", "Default");
        const auto names = settings.value("appearance/themeNames");
        const bool nativeDisabled = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] {
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
            settings.setValue("appearance/themeName", theme);
            settings.setValue("appearance/themeNames", names);
            settings.remove("appearance/themes/ToolbarImportTest");
        });
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        MainWindow window;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            for (auto *button : dialog->findChildren<QPushButton *>()) {
                if (button->text() != MainWindow::tr("Install Theme…")) continue;
                QTimer::singleShot(0, dialog, [&] {
                    auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                    QVERIFY(picker);
                    picker->selectFile(file.fileName());
                    QMetaObject::invokeMethod(picker, "accept");
                });
                button->click();
                break;
            }
        });
        window.customizeTheme();
        QCOMPARE(settings.value("appearance/themes/ToolbarImportTest/headerButtonRadius").toInt(), 10);
        window.applyTheme(false);
        QCOMPARE(window.m_groups->font().pointSize(), 17);
        QCOMPARE(window.m_groups->font().family(), QStringLiteral("Serif"));
        auto *headerButton = window.findChild<QToolButton *>("headerToggle");
        QVERIFY(headerButton);
        QCOMPARE(headerButton->palette().color(QPalette::Button), QColor("#182c44"));
        headerButton->click();
        const auto image = headerButton->grab().toImage();
        QCOMPARE(image.pixelColor(4 * image.devicePixelRatio(), image.height() / 2), QColor("#c05020"));
        QCOMPARE(settings.value("appearance/themes/ToolbarImportTest/iconSize").toInt(), 48);
        QCOMPARE(settings.value("appearance/themes/ToolbarImportTest/iconSpacing").toInt(), 8);
        QCOMPARE(window.findChild<QToolBar *>("ReadingToolbar")->iconSize(), QSize(48, 48));
    }
    void catScanToolbarSpacing_data() {
        QTest::addColumn<int>("base");
        QTest::addColumn<int>("growth");
        QTest::newRow("48-to-50") << 48 << 2;
        QTest::newRow("40-to-50") << 40 << 10;
    }
    void catScanToolbarSpacing() {
        QFETCH(int, base);
        QFETCH(int, growth);
        QSettings settings;
        const auto saved = settings.value("appearance/themeName", "Default");
        const auto restore = qScopeGuard([&] { settings.setValue("appearance/themeName", saved); });
        settings.setValue("appearance/themeName", "ToolbarGeometryTest");
        settings.setValue("appearance/themes/ToolbarGeometryTest/iconSize", base);
        settings.setValue("appearance/themes/ToolbarGeometryTest/iconSpacing", 8);
        settings.setValue("appearance/themes/ToolbarGeometryTest/iconHoverGrow", growth);
        const auto cleanTheme = qScopeGuard([&] { settings.remove("appearance/themes/ToolbarGeometryTest"); });
        MainWindow window;
        window.resize(1600, 800);
        const bool cocoa = QApplication::platformName() == QStringLiteral("cocoa");
        // Keep the physical Mac pointer from racing the scripted hover sequence.
        if (cocoa) window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        auto *bar = window.findChild<QToolBar *>("ReadingToolbar");
        QVERIFY(bar);
        auto *first = bar->widgetForAction(window.m_themeIconActions.value("connect"));
        auto *next = bar->widgetForAction(window.m_themeIconActions.value("settings"));
        auto *last = bar->widgetForAction(window.m_themeIconActions.value("tasks"));
        QVERIFY(first && next && last);
        QTRY_VERIFY(last->isVisible());
        QCOMPARE(window.m_themeIconActions.size(), 8);
        QPixmap marker(96, 96);
        marker.fill(Qt::magenta);
        for (auto *action : window.m_themeIconActions) {
            auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(action));
            QVERIFY(button && button->isVisible() && !button->icon().isNull());
            QVERIFY(bar->rect().contains(button->geometry()));
            const auto geometry = button->geometry();
            const auto originalIcon = action->icon();
            action->setIcon(QIcon(marker));
            auto paintedSize = [&] {
                const auto pixmap = button->grab();
                const auto image = pixmap.toImage();
                int width = 0;
                for (int x = 0; x < image.width(); ++x)
                    if (image.pixelColor(x, image.height()/2) == QColor(Qt::magenta)) ++width;
                int height = 0;
                for (int y = 0; y < image.height(); ++y)
                    if (image.pixelColor(image.width()/2, y) == QColor(Qt::magenta)) ++height;
                return QSize(qRound(width / pixmap.devicePixelRatio()), qRound(height / pixmap.devicePixelRatio()));
            };
            auto moveTo = [&](const QPoint &point) {
                if (cocoa) {
                    const auto local = button->mapFrom(&window, point);
                    const auto type = button->rect().contains(local) ? QEvent::HoverEnter : QEvent::HoverLeave;
                    QHoverEvent hover(type, local, window.mapToGlobal(point), QPointF());
                    QApplication::sendEvent(button, &hover);
                } else QTest::mouseMove(window.windowHandle(), point);
                QApplication::processEvents();
            };
            moveTo(window.rect().center());
            QTRY_COMPARE(paintedSize(), QSize(base, base));
#ifdef Q_OS_LINUX
            // Sample the toolbar margin outside the artwork, including its outer border.
            const QRect margin(0, button->height() - 3, 2, 3);
            const QImage restingMargin = button->grab(margin).toImage();
#endif
            moveTo(button->mapTo(&window, button->rect().center()));
            auto *motion = button->findChild<QVariantAnimation *>();
            QVERIFY(motion);
            QCOMPARE(motion->duration(), growth == 10 ? 325 : 150);
            QTRY_VERIFY(motion->currentTime() > 0);
            motion->setCurrentTime(motion->duration() / 2);
            const qreal fraction = qreal(motion->currentTime()) / motion->duration();
            const qreal expected = QEasingCurve(QEasingCurve::InOutSine).valueForProgress(fraction);
            QVERIFY(qAbs(motion->currentValue().toReal() - expected) < 0.001);
            const auto halfway = motion->currentTime();
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(button, &leave);
            QCOMPARE(motion->direction(), QAbstractAnimation::Backward);
            QCOMPARE(motion->currentTime(), halfway);
            QHoverEvent hoverEnter(QEvent::HoverEnter, QPointF(5, 5), QPointF(5, 5), QPointF());
            QApplication::sendEvent(button, &hoverEnter);
            QCOMPARE(motion->direction(), QAbstractAnimation::Forward);
            QTRY_COMPARE(paintedSize(), QSize(base + growth, base + growth));
#ifdef Q_OS_LINUX
            QCOMPARE(button->grab(margin).toImage(), restingMargin);
#endif
            moveTo(window.rect().center());
            QTRY_COMPARE(motion->currentTime(), 0);
            QCOMPARE(paintedSize(), QSize(base, base));
            QCOMPARE(button->geometry(), geometry);
            const QString themeRoot = qEnvironmentVariable("SCOUT_TEST_ICON_THEMES");
            if (!themeRoot.isEmpty()) {
                for (const QString theme : {QString("CatScan"), QString("Tuxedo"), QString("RootBadger"), QString("Rapid Unscheduled Reading")}) {
                    QDir images(themeRoot + "/" + theme + "/images");
                    const auto matches = images.entryList({"*-icon-" + window.m_themeIconActions.key(action) + ".png"}, QDir::Files);
                    QCOMPARE(matches.size(), 1);
                    const QString path = images.filePath(matches.first());
                    QVERIFY2(QFileInfo::exists(path), qPrintable(path));
                    action->setIcon(QIcon(path));
                    const QRect center = button->rect().adjusted(8, 8, -8, -8);
                    const auto rest = button->grab(center).toImage();
                    moveTo(button->mapTo(&window, button->rect().center()));
                    QTRY_COMPARE(motion->currentTime(), motion->duration());
                    QVERIFY(button->grab(center).toImage() != rest);
                    moveTo(window.rect().center());
                    QTRY_COMPARE(motion->currentTime(), 0);
                    QCOMPARE(button->grab(center).toImage(), rest);
                }
            }
            action->setIcon(originalIcon);
        }
        QCOMPARE(bar->iconSize(), QSize(base, base));
        QCOMPARE(next->x() - first->geometry().right() - 1, 8);
        QVERIFY(window.m_viewFilter->mapToGlobal(QPoint()).x() > last->mapToGlobal(QPoint(last->width()-1, 0)).x());
        QVERIFY(window.m_filter->isVisible());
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
    void utf8ArticleBody_data() {
        QTest::addColumn<QByteArray>("encoding");
        QTest::addColumn<QByteArray>("payload");
        const QByteArray text = QStringLiteral("café 👩🏽‍💻 😀").toUtf8();
        QTest::newRow("8bit") << QByteArray("8bit") << text;
        QTest::newRow("base64") << QByteArray("base64") << text.toBase64();
        QTest::newRow("quoted-printable") << QByteArray("quoted-printable")
            << QByteArray("caf=C3=A9 =F0=9F=91=A9=F0=9F=8F=BD=E2=80=8D=\r\n=F0=9F=92=BB =F0=9F=98=80");
    }

    void utf8ArticleBody() {
        QFETCH(QByteArray, encoding);
        QFETCH(QByteArray, payload);
        MainWindow window;
        Article article;
        article.rawHeaders = {"Content-Type: text/plain; charset=UTF-8", "Content-Transfer-Encoding:",
                              " " + QString::fromLatin1(encoding)};
        article.body = payload;
        window.renderArticleInto(article, window.m_articleMeta, window.m_reader);
        const auto expected = QStringLiteral("café 👩🏽‍💻 😀");
        QCOMPARE(window.m_reader->toPlainText().trimmed(), expected);
#ifdef Q_OS_MACOS
        auto *doc = window.m_reader->document();
        doc->adjustSize();
        const auto block = doc->findBlock(doc->toPlainText().indexOf(expected));
        const auto runs = block.layout()->glyphRuns(block.text().indexOf(QStringLiteral("😀")), 2);
        QVERIFY(std::any_of(runs.begin(), runs.end(), [](const QGlyphRun &run) {
            return run.rawFont().familyName().contains("Emoji", Qt::CaseInsensitive)
                && !run.glyphIndexes().isEmpty() && !run.glyphIndexes().contains(0);
        }));
#endif
    }

    void linkHoverPreviewsDestination() {
        MainWindow window;
        window.show();
        auto *reader = window.m_reader;
        auto *bar = window.statusBar();
        const QString url = "https://example.org/path?q=one%20two&lang=en#section";
        reader->setHtml("<a href=\"" + url.toHtmlEscaped() + "\">Read article</a> plain text");
        auto hover = [&](const QString &text) {
            auto cursor = reader->document()->find(text);
            QVERIFY(!cursor.isNull());
            cursor.setPosition(cursor.selectionStart() + 1);
            const QPointF point = reader->cursorRect(cursor).center();
            QMouseEvent move(QEvent::MouseMove, point, reader->viewport()->mapToGlobal(point.toPoint()),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(reader->viewport(), &move);
        };
        hover("Read article");
        QCOMPARE(bar->currentMessage(), url);
        window.setStatus("Finished refreshing");
        QCOMPARE(bar->currentMessage(), url);
        hover("plain text");
        QVERIFY(bar->currentMessage().isEmpty());
        QCOMPARE(window.m_status->text(), QString("Finished refreshing"));
        hover("Read article");
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(reader->viewport(), &leave);
        QVERIFY(bar->currentMessage().isEmpty());
        hover("Read article");
        reader->setPlainText("Another article");
        QVERIFY(bar->currentMessage().isEmpty());
    }

    void embeddedEmojiWordsInArticleBody() {
        const QByteArray flag = "=?UTF-8?B?8J+Ps++4j+KAjfCfjIg=?=";
        Article article;
        article.rawHeaders = {"Content-Type: text/plain; charset=utf-8", "Content-Transfer-Encoding: 8bit"};
        article.body = flag + "Inarticle" + '\n' + flag + flag + "OnMon café\n"
            + "=?utf-8?q?=F0=9F=98=80?= =?UTF-8?B?/w==?= =?UTF-8?Q?=ZZ?=";
        MainWindow window;
        window.renderArticleInto(article, window.m_articleMeta, window.m_reader);
        QCOMPARE(window.m_reader->toPlainText().trimmed(),
                 QStringLiteral("🏳️‍🌈Inarticle\n🏳️‍🌈🏳️‍🌈OnMon café\n😀 =?UTF-8?B?/w==?= =?UTF-8?Q?=ZZ?="));
    }

    void outgoingSourceIncludesBuildVersion() {
        QSettings settings;
        settings.setValue("profiles/Default/postingIdentity", "PostingTest");
        settings.setValue("profiles/PostingTest/profile/from", "assigned@example.invalid");
        settings.setValue("profiles/PostingTest/profile/signature", "assigned signature");
        const auto cleanup = qScopeGuard([&] {
            settings.remove("profiles/Default/postingIdentity");
            settings.remove("profiles/PostingTest");
        });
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
        window.composePost("test.version", "Version check", QStringLiteral("Test body 😀 👩🏽‍💻"));
        QVERIFY(source.contains(QStringLiteral("Test body 😀 👩🏽‍💻")));
        QVERIFY(source.contains(QStringLiteral("User-Agent: Scout/" SCOUT_VERSION_STRING "\n")));
        QVERIFY(source.contains("From: assigned@example.invalid\n"));
        QVERIFY(source.contains("assigned signature"));
        QCOMPARE(source.count("User-Agent:"), 1);
        QVERIFY(source.contains(QStringLiteral("MIME-Version: 1.0\n")));
        QVERIFY(source.contains(QStringLiteral("Content-Type: text/plain; charset=UTF-8\n")));
        QVERIFY(source.contains(QStringLiteral("Content-Transfer-Encoding: 8bit\n")));
    }
    void concurrentSubscriptions_data() {
        QTest::addColumn<bool>("singleConnection");
        QTest::newRow("parallel") << false;
        QTest::newRow("provider-limits-connections") << true;
    }

    void concurrentSubscriptions() {
        QFETCH(bool, singleConnection);
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + QTest::currentDataTag());
        const auto restore = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSettings settings;
        settings.setValue("profiles/Default/server/host", "127.0.0.1");
        settings.setValue("profiles/Default/server/port", server.serverPort());
        settings.setValue("profiles/Default/server/tls", false);
        settings.setValue("reading/groupView", 1);
        QString prefix;
        {
            MainWindow seed;
            prefix = seed.serverSettingKey("");
        }
        const QStringList groups{"local.first", "local.second"};
        QStringList directory;
        for (int i = 0; i < 50000; ++i) directory.append(QString("directory.%1").arg(i));
        directory.append(groups);
        settings.setValue(prefix + "groupDirectory", directory);
        settings.setValue("profiles/Old/groupDirectory", QStringList{"old.example"});
        for (const auto &group : groups) settings.setValue(prefix + "subscriptions/" + group, true);

        int connections = 0;
        bool newReply = false;
        QStringList secondRanges;
        bool requestedBodyOrPost = false;
        QHash<QString, QTcpSocket *> outstanding;
        QTcpSocket *directorySocket = nullptr;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto *peer = server.nextPendingConnection();
            const bool refused = ++connections > 1 && singleConnection;
            peer->write(refused ? "400 Connection limit\r\n" : "200 Test server\r\n");
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
                while (peer->canReadLine()) {
                    const auto line = peer->readLine().trimmed();
                    if (line.startsWith("ARTICLE") || line.startsWith("BODY") || line == "POST") requestedBodyOrPost = true;
                    if (line.startsWith("LIST")) {
                        directorySocket = peer;
                        if (singleConnection) peer->write("215 directory\r\n.\r\n");
                    } else if (line.startsWith("GROUP ")) {
                        peer->setProperty("group", QString::fromUtf8(line.mid(6)));
                        peer->write(newReply && peer->property("group").toString() == groups.first()
                            ? "211 3 1 3 group\r\n" : "211 1 1 1 group\r\n");
                    } else if (line.startsWith("XOVER ")) {
                        const QString group = peer->property("group").toString();
                        if (newReply) {
                            secondRanges << group + " " + QString::fromLatin1(line);
                            peer->write("224 headers\r\n3\tRe: Subject\tAuthor\t17 Dec 2026 10:02:00 +0000\t<new@test>\t<x@test> <read@test>\t100\t1\r\n.\r\n");
                            continue;
                        }
                        outstanding.insert(group, peer);
                        if (singleConnection) peer->write("224 headers\r\n1\tSubject\tAuthor\t17 Dec 2026 10:00:00 +0000\t<x@test>\t\t100\t1\r\n.\r\n");
                    }
                }
            });
        });
        MainWindow window;
        QCOMPARE(window.m_groups->topLevelItemCount(), groups.size());
        QCOMPARE(connections, 0);
        QVERIFY(!settings.contains(prefix + "groupDirectory"));
        QCOMPARE(window.m_database->directoryCache(prefix + "groupDirectory"), directory);
        QVERIFY(!settings.contains("profiles/Old/groupDirectory"));
        QCOMPARE(window.m_database->directoryCache("profiles/Old/groupDirectory"), QStringList{"old.example"});
        window.connectServer();
        QTRY_VERIFY(directorySocket != nullptr);
        QTRY_COMPARE(outstanding.size(), groups.size());
        if (!singleConnection) {
            QVERIFY(outstanding.value(groups.first()) != outstanding.value(groups.last()));
            // Both workers are waiting on the server. Cancel must close the composer and preserve edits.
            QTimer::singleShot(0, &window, [] {
                auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!composer) return;
                composer->findChild<QLineEdit *>("composeSubject")->setText("saved on cancel");
                composer->reject();
            });
            window.composePost(groups.first(), {}, {});
            bool foundDraft = false;
            settings.beginGroup("drafts");
            for (const auto &key : settings.allKeys())
                if (key.endsWith("/subject") && settings.value(key) == "saved on cancel") foundDraft = true;
            settings.endGroup();
            QVERIFY(foundDraft);
            for (auto *peer : outstanding)
                peer->write("224 headers\r\n1\tSubject\tAuthor\t17 Dec 2026 10:00:00 +0000\t<x@test>\t\t100\t1\r\n.\r\n");
        }
        for (const auto &group : groups) {
            QTRY_COMPARE(settings.value(prefix + "highWater/" + group).toInt(), 1);
            QCOMPARE(window.m_database->unreadCount(window.databaseGroup(group)), 1);
        }
        if (!singleConnection) directorySocket->write("215 directory\r\n.\r\n");
        QTRY_VERIFY(!window.m_refreshingSubscriptions && !window.m_pendingLanes);
        const auto group = groups.first();
        const auto cache = window.databaseGroup(group);
        auto thread = window.m_database->headers(cache);
        QCOMPARE(thread.size(), 1);
        auto reply = thread.first();
        reply.number = 2;
        reply.references = thread.first().messageId;
        reply.messageId = "<read@test>";
        thread.append(reply);
        QVERIFY(window.m_database->saveHeaders(cache, thread));
        window.m_currentGroup = group;
        window.m_userSelectedGroup = true;
        window.m_viewFilter->setCurrentIndex(1);
        window.renderHeaderList(group, thread);
        QTRY_COMPARE(window.m_currentHeaders.size(), 2);
        for (QTreeWidgetItemIterator it(window.m_articles); *it; ++it) {
            const auto header = window.m_currentHeaders.at((*it)->data(0, Qt::UserRole).toInt());
            QVERIFY(window.m_database->saveBody(header.messageId, "cached thread text"));
            QVERIFY(window.m_database->saveRawHeaders(cache, header.number, {"Subject: Subject"}));
            window.selectArticle(*it, 0);
        }
        QCOMPARE(window.m_database->unreadCount(cache), 0);
        const auto openId = window.m_currentArticle.header.messageId;
        settings.remove(prefix + "highWater/" + group);
        newReply = true;
        window.m_themeIconActions.value("download")->trigger();
        QTRY_COMPARE(window.m_currentHeaders.size(), 1);
        QCOMPARE(window.m_currentHeaders.first().messageId, QString("<new@test>"));
        QCOMPARE(window.m_currentArticle.header.messageId, openId);
        QCOMPARE(window.m_currentArticle.body, QByteArray("cached thread text"));
        QTRY_VERIFY(!window.m_refreshingSubscriptions && !window.m_pendingLanes);
        QCOMPARE(secondRanges, QStringList{group + " XOVER 3-3"});
        QCOMPARE(window.m_database->headers(cache).size(), 3);
        QCOMPARE(window.m_database->unreadCount(cache), 1);
        QVERIFY(!requestedBodyOrPost);
    }

    void unsubscribeRemovesSubscriptionRowImmediately() {
        const auto app = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(app + "-unsubscribe");
        const auto restore = qScopeGuard([&] { QCoreApplication::setApplicationName(app); });
        MainWindow window;
        const QString group = "test.unsubscribe";
        initGroup(window, group);
        window.m_groupView->setCurrentIndex(1);
        auto *other = window.m_groupRows.value("test.other");
        QVERIFY(other);
        auto *row = window.m_groupRows.value(group);
        QVERIFY(row);
        window.m_groups->setCurrentItem(row);
        QAction *unsubscribe = nullptr;
        for (auto *action : window.m_groups->actions())
            if (action->text() == "Unsubscribe from Selected Group") unsubscribe = action;
        QVERIFY(unsubscribe);
        unsubscribe->trigger();
        QVERIFY(!window.isSubscribed(group));
        QVERIFY(!window.m_groupRows.contains(group));
        QVERIFY(row->isHidden());
        window.refreshGroupRow(group);
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 1);
        QCOMPARE(window.m_groups->topLevelItem(0), other);
        window.m_groupView->setCurrentIndex(0);
        QTRY_VERIFY(window.m_groupRows.contains(group));
        row = window.m_groupRows.value(group);
        QCOMPARE(row->checkState(0), Qt::Unchecked);
        row->setCheckState(0, Qt::Checked);
        QVERIFY(window.isSubscribed(group));
        QVERIFY(!row->data(0, Qt::CheckStateRole).isValid());
        window.m_groups->setCurrentItem(row);
        unsubscribe->trigger();
        QCOMPARE(window.m_groupRows.value(group), row);
        QCOMPARE(row->checkState(0), Qt::Unchecked);
        window.m_groupView->setCurrentIndex(1);
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 1);
        window.m_groups->setCurrentItem(window.m_groups->topLevelItem(0));
        unsubscribe->trigger();
        QTRY_COMPARE(window.m_groups->topLevelItemCount(), 0);
        QVERIFY(window.subscribedGroups().isEmpty());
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
    void articleToolbarControls() {
        MainWindow window;
        window.show();
        auto *bar = window.findChild<QToolBar *>("ArticleFilterToolbar");
        QVERIFY(bar && bar->isMovable());
        auto *view = window.m_viewFilter;
        auto *search = window.m_filter;
        QImage light;
        for (bool dark : {false, true}) {
            window.applyTheme(dark);
            QApplication::processEvents();
            QCOMPARE(search->height(), view->height());
            const auto image = bar->grab().toImage();
            if (dark) QVERIFY(image != light);
            else light = image;
            const QString capture = qEnvironmentVariable("SCOUT_TEST_FILTER_CAPTURE");
            if (!capture.isEmpty()) QVERIFY(image.save(capture + (dark ? "-dark.png" : "-light.png")));
            view->showPopup();
            QTRY_VERIFY(view->view()->isVisible());
            const QModelIndex index = view->model()->index(2, 0);
            QTest::mouseClick(view->view()->viewport(), Qt::LeftButton, {}, view->view()->visualRect(index).center());
            QCOMPARE(view->currentIndex(), 2);
            search->setFocus();
            QTest::keyClicks(search, "example");
            QCOMPARE(search->text(), QString("example"));
            QTRY_VERIFY(search->findChild<QToolButton *>() && search->findChild<QToolButton *>()->isVisible());
            QTest::mouseClick(search->findChild<QToolButton *>(), Qt::LeftButton);
            QCOMPARE(search->text(), QString());
        }
    }

    void serverSwitcherUsesAssignedProfile() {
        const auto originalApp = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(originalApp + "-switcher");
        const auto restore = qScopeGuard([&] { QCoreApplication::setApplicationName(originalApp); });
        QSettings settings;
        settings.setValue("profileNames", QStringList{"North", "South"});
        settings.setValue("activeProfile", "North");
        settings.setValue("postingProfileNames", QStringList{"North", "Newsroom"});
        settings.setValue("profiles/South/postingIdentity", "Newsroom");
        settings.setValue("profiles/South/displayName", "Evening News");
        settings.setValue("appearance/themeName", "Kiln");
        MainWindow window;
        window.show();
        auto *combo = window.findChild<QComboBox *>("serverSwitcher");
        QVERIFY(combo);
        QCOMPARE(combo->currentText(), QString("North"));
        QImage light;
        for (bool dark : {false, true}) {
            window.applyTheme(dark);
            combo->setFocus();
            QApplication::processEvents();
            const auto field = combo->grab().toImage();
            if (dark) QVERIFY(field != light);
            else light = field;
            combo->showPopup();
            QTRY_VERIFY(combo->view()->isVisible());
            QCOMPARE(combo->itemData(1, Qt::AccessibleDescriptionRole).toString(), QString("Posting profile: Newsroom"));
            const auto capture = qEnvironmentVariable("SCOUT_TEST_SWITCHER_CAPTURE");
            if (!capture.isEmpty()) {
                const QString mode = dark ? "-dark" : "-light";
                QVERIFY(field.save(capture + mode + ".png"));
                QVERIFY(combo->view()->grab().save(capture + mode + "-menu.png"));
            }
            QTest::keyClick(combo->view(), Qt::Key_Escape);
            QTRY_VERIFY(!combo->view()->isVisible());
            QCOMPARE(settings.value("activeProfile").toString(), QString("North"));
        }
        combo->showPopup();
        auto *view = combo->view();
        const auto target = combo->model()->index(1, 0);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(target).center());
        QTRY_COMPARE(settings.value("activeProfile").toString(), QString("South"));
        QCOMPARE(combo->currentText(), QString("Evening News"));
    }

    void helpTracksCurrentCommands() {
        MainWindow window;
        auto *menu = window.menuBar()->addMenu("Help test commands");
        auto *action = menu->addMenu("Nested")->addAction("A future command");
        action->setShortcut(QKeySequence("Ctrl+Shift+9"));
        auto *keyboardHelp = static_cast<QAction *>(nullptr);
        for (auto *entry : window.findChildren<QAction *>())
            if (entry->text() == "Keyboard Shortcuts…") keyboardHelp = entry;
        QVERIFY(keyboardHelp);
        const auto shortcuts = window.findChildren<QShortcut *>();
        QVERIFY(!shortcuts.isEmpty());
        for (auto *shortcut : shortcuts) QVERIFY(!shortcut->whatsThis().isEmpty());
        bool inspected = false;
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *browser = dialog->findChild<QTextBrowser *>("helpContent");
            auto *search = dialog->findChild<QLineEdit *>("helpSearch");
            if (browser && search) {
                const auto content = browser->toPlainText();
                inspected = content.contains("A future command")
                    && content.contains(action->shortcut().toString(QKeySequence::NativeText))
                    && content.contains("Ignore", Qt::CaseInsensitive)
                    && content.contains("hollow circle")
                    && content.contains("saved credentials")
                    && content.contains("New Reader Tab")
                    && content.contains("Attach File") && content.contains("256 KiB")
                    && content.contains("3,972") && content.contains("Redo the last edit");
                for (auto *shortcut : shortcuts)
                    inspected = inspected && content.contains(shortcut->whatsThis())
                        && content.contains(shortcut->key().toString(QKeySequence::NativeText));
                search->setText("rEtRiEvAl");
                inspected = inspected && browser->textCursor().hasSelection();
            }
            dialog->reject();
        });
        keyboardHelp->trigger();
        QVERIFY(inspected);
    }
    void articleReadCircle() {
        MainWindow window; window.show();
        initGroup(window, "test.circle");
        window.handleHeaders("test.circle", headers(1, "circle"));
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 1);
        auto *item = window.m_articles->topLevelItem(0);
        QCOMPARE(item->text(1), QStringLiteral("●"));
        auto render = [&] {
            QImage image(40, 30, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            QStyleOptionViewItem option;
            option.initFrom(window.m_articles);
            option.rect = image.rect();
            option.state &= ~QStyle::State_Selected;
            auto index = window.m_articles->model()->index(0, 1);
            window.m_articles->itemDelegate()->paint(&painter, option, index);
            return image;
        };
        const auto unread = render();
        window.markArticleRead(item->data(0, Qt::UserRole).toInt());
        QCOMPARE(item->text(1), QStringLiteral("○"));
        const auto read = render();
        QVERIFY(unread.pixelColor(20, 15) != read.pixelColor(20, 15));
        QCOMPARE(read.pixelColor(20, 15), read.pixelColor(3, 15));
        window.handleHeaders("test.circle", {});
        QTRY_COMPARE(window.m_articles->topLevelItem(0)->text(1), QStringLiteral("○"));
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
        QSignalSpy sessionReady(window.m_client, &NntpClient::connected);
        window.m_client->connectToServer("127.0.0.1", server.serverPort(), {}, {}, false);
        QTRY_COMPARE(sessionReady.count(), 1);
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
    void dateSampleScansSparseOutOfOrderOverview() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MainWindow window;
        auto &client = *window.m_client;
        disconnect(&client, &NntpClient::connected, &window, &MainWindow::handleConnected);
        auto *group = new QTreeWidgetItem(window.m_groups, {"test.dates"});
        group->setData(0, Qt::UserRole, "test.dates");
        window.m_groups->setCurrentItem(group);
        QStringList commands;
        connect(&server, &QTcpServer::newConnection, [&] {
            auto *peer = server.nextPendingConnection();
            peer->write("200 ready\r\n");
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
                while (peer->canReadLine()) {
                    const QByteArray command = peer->readLine().trimmed();
                    commands.append(QString::fromLatin1(command));
                    if (command.startsWith("GROUP ")) peer->write("211 4 1 9000 test.dates\r\n");
                    else if (command == "XOVER 1-4096") peer->write(
                        "224 overview\r\n1\tFirst\tA\t18 Dec 2026 12:00:00 +0000\t<a@test>\t\t20\t1\r\n"
                        "2\tOld\tA\t11 Dec 2026 12:00:00 +0000\t<b@test>\t\t20\t1\r\n.\r\n");
                    else if (command == "XOVER 4097-8192") peer->write("423 range empty\r\n");
                    else if (command == "XOVER 8193-9000") peer->write(
                        "224 overview\r\n8999\tMissing date\tB\tinvalid\t<c@test>\t\t20\t1\r\n"
                        "9000\tLast\tB\t17 Dec 2026 12:00:00 +0000\t<d@test>\t\t20\t1\r\n.\r\n");
                }
            });
        });
        QVector<ArticleHeader> result;
        int replies = 0;
        connect(&client, &NntpClient::dateSampleReceived, [&](const QString &, const QVector<ArticleHeader> &rows) {
            result = rows;
            ++replies;
        });
        connect(&client, &NntpClient::connected, [&] {
            QTimer::singleShot(0, &window, [] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                for (auto *mode : dialog->findChildren<QRadioButton *>())
                    if (mode->text() == "Posting date range") mode->setChecked(true);
                const auto dates = dialog->findChildren<QDateEdit *>();
                dates.first()->setDate(QDate(2026,12,17));
                dates.last()->setDate(QDate(2026,12,18));
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            });
            window.sampleRecentHeaders();
        });
        client.connectToServer("127.0.0.1", server.serverPort(), {}, {}, false);
        QTRY_COMPARE(replies, 1);
        QCOMPARE(result.size(), 2);
        QCOMPARE(result.first().number, 1);
        QCOMPARE(result.last().number, 9000);
        QCOMPARE(commands.size(), 4);
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 2);
        QCOMPARE(window.m_database->headers(window.databaseGroup("test.dates")).size(), 2);
    }
    void dateFilterSearchesSelectedGroupCacheFromEmptyUnreadView() {
        MainWindow window;
        const QString group = "test.read.cache";
        initGroup(window, group);
        auto rows = headers(3, "cachedate");
        rows[0].date = QDateTime(QDate(2026,12,14), QTime(0,0));
        rows[1].date = QDateTime(QDate(2026,12,20), QTime(23,59));
        rows[2].date = QDateTime(QDate(2026,12,13), QTime(12,0));
        const auto key = window.databaseGroup(group);
        QVERIFY(window.m_database->saveHeaders(key, rows));
        QVERIFY(window.m_database->markGroupRead(key));
        window.m_viewFilter->setCurrentIndex(1);
        window.applyHeaders(group, {}, true);
        QTRY_COMPARE(window.m_displayedGroup, group);
        QCOMPARE(window.m_articles->topLevelItemCount(), 0);
        QTimer::singleShot(0, &window, [] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto dates = dialog->findChildren<QDateEdit *>();
            dates.first()->setDate(QDate(2026,12,14));
            dates.last()->setDate(QDate(2026,12,20));
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        window.m_dateFilterAction->trigger();
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 2);
        QCOMPARE(window.m_viewFilter->currentIndex(), 0);
        QVERIFY(!window.m_articles->topLevelItem(0)->isHidden());
        QVERIFY(!window.m_articles->topLevelItem(1)->isHidden());
        QVERIFY(window.m_status->text().contains("2 of 3"));
        QCOMPARE(window.m_database->unreadCount(key), 0);
        QTimer::singleShot(0, &window, [] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text() == "Clear date filter") { button->click(); return; }
            dialog->reject();
        });
        window.m_dateFilterAction->trigger();
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 0);
        QCOMPARE(window.m_viewFilter->currentIndex(), 1);
    }
    void readerTabsResumeAcrossWindows() {
        const QString firstGroup = "test.tabs.first", secondGroup = "test.tabs.second";
        QString key;
        constexpr int offset = 240;
        const auto cleanup = qScopeGuard([&] { if (!key.isEmpty()) QSettings().remove(key); });
        if (!qEnvironmentVariableIsSet("SCOUT_TEST_RESUME_APP")) {
            MainWindow window;
            key = "readerSessions/" + window.serverScopeId();
            QSettings().remove(key);
            window.loadReaderSession();
            window.show();
            auto openCached = [&](const QString &group, const QString &prefix) {
                initGroup(window, group);
                auto rows = headers(1, prefix);
                auto cacheKey = window.databaseGroup(group);
                QVERIFY(window.m_database->saveHeaders(cacheKey, rows));
                QVERIFY(window.m_database->saveBody(rows.first().messageId, QByteArray("A line of article text\n").repeated(400)));
                QVERIFY(window.m_database->saveRawHeaders(cacheKey, 1, {"Subject: A cached article"}));
                window.renderHeaderList(group, rows);
                QTRY_COMPARE(window.m_displayedGroup, group);
                auto *item = window.m_articles->topLevelItem(0);
                window.m_articles->setCurrentItem(item);
                window.selectArticle(item, 0);
                QVERIFY(!window.m_currentArticle.body.isEmpty());
            };
            openCached(firstGroup, "tabs-one");
            QTRY_VERIFY(window.m_reader->verticalScrollBar()->maximum() > 200);
            window.m_reader->verticalScrollBar()->setValue(180);
            window.m_filter->setText("Article");
            QAction *newTab = nullptr;
            for (auto *action : window.findChildren<QAction *>())
                if (action->text() == "New Reader Tab") newTab = action;
            QVERIFY(newTab);
            newTab->trigger();
            QCOMPARE(window.m_readerTabs->count(), 2);
            QVERIFY(window.m_filter->text().isEmpty());
            openCached(secondGroup, "tabs-two");
            window.m_readerTabs->setCurrentIndex(0);
            QTRY_COMPARE(window.m_displayedGroup, firstGroup);
            QCOMPARE(window.m_filter->text(), QString("Article"));
            QCOMPARE(window.m_reader->verticalScrollBar()->value(), 180);
            window.m_readerTabs->setCurrentIndex(1);
            QTRY_COMPARE(window.m_displayedGroup, secondGroup);
            QCOMPARE(window.m_currentArticle.header.messageId, QString("<tabs-two-1@test.invalid>"));
            window.m_reader->verticalScrollBar()->setValue(offset);
            window.close();
            QProcess reopened;
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("SCOUT_TEST_RESUME_APP", QCoreApplication::applicationName());
            env.insert("SCOUT_TEST_RESUME_SETTINGS", m_settings.path());
            reopened.setProcessEnvironment(env);
            reopened.setProcessChannelMode(QProcess::MergedChannels);
            reopened.start(QCoreApplication::applicationFilePath(), {"readerTabsResumeAcrossWindows", "-silent"});
            QVERIFY(reopened.waitForFinished(30000));
            QVERIFY2(reopened.exitStatus() == QProcess::NormalExit && reopened.exitCode() == 0, reopened.readAll().constData());
            return;
        }
        MainWindow resumed;
        key = "readerSessions/" + resumed.serverScopeId();
        resumed.show();
        QTRY_COMPARE(resumed.m_displayedGroup, secondGroup);
        QCOMPARE(resumed.m_readerTabs->count(), 2);
        QCOMPARE(resumed.m_readerTabs->currentIndex(), 1);
        QCOMPARE(resumed.m_currentArticle.header.messageId, QString("<tabs-two-1@test.invalid>"));
        QCOMPARE(resumed.m_reader->verticalScrollBar()->value(), offset);
        QVERIFY(resumed.m_articles->currentItem());
        resumed.m_readerTabs->setCurrentIndex(0);
        QTRY_COMPARE(resumed.m_displayedGroup, firstGroup);
        QCOMPARE(resumed.m_currentArticle.header.messageId, QString("<tabs-one-1@test.invalid>"));
        QCOMPARE(resumed.m_reader->verticalScrollBar()->value(), 180);
        resumed.closeReaderTab(0);
        QTRY_COMPARE(resumed.m_displayedGroup, secondGroup);
        QCOMPARE(resumed.m_readerTabs->count(), 1);
        resumed.saveReaderSession();
        QCOMPARE(QSettings().value(key).toMap().value("tabs").toList().size(), 1);
    }
    void dateFilterUsesLocalInclusiveDays() {
        MainWindow window;
        initGroup(window, "test.datefilter");
        auto rows = headers(4, "datefilter");
        const QDate first(2026, 4, 1);
        rows[0].date = QDateTime(first, QTime(0, 0));
        rows[1].date = QDateTime(first.addDays(1), QTime(23, 59));
        rows[2].date = QDateTime(first.addDays(-1), QTime(23, 59));
        rows[3].date = {};
        rows[0].references = rows[2].messageId;
        rows[1].references = rows[3].messageId;
        window.handleHeaders("test.datefilter", rows);
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 2);
        QCOMPARE(window.m_articles->topLevelItem(0)->childCount(), 1);
        auto visible = [&] {
            int count = 0;
            for (int i = 0; i < window.m_articles->topLevelItemCount(); ++i) count += !window.m_articles->topLevelItem(i)->isHidden();
            return count;
        };
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto fields = dialog->findChildren<QDateEdit *>();
            QCOMPARE(fields.size(), 2);
            fields.first()->setDate(first);
            fields.last()->setDate(first.addDays(-1));
            auto *ok = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            QVERIFY(!ok->isEnabled());
            fields.last()->setDate(first.addDays(1));
            ok->click();
        });
        window.m_dateFilterAction->trigger();
        QTRY_COMPARE(window.m_currentHeaders.size(), 2);
        QCOMPARE(visible(), 2);
        for (int i = 0; i < 2; ++i) {
            auto *item = window.m_articles->topLevelItem(i);
            QCOMPARE(item->childCount(), 0);
            QVERIFY(item->text(0) == rows[0].subject || item->text(0) == rows[1].subject);
        }
        window.m_filter->setText("Article 2");
        QCOMPARE(visible(), 1);
        window.m_filter->clear();
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto dates = dialog->findChildren<QDateEdit *>();
            for (auto *date : dates) date->setDate(first.addYears(-1));
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        window.m_dateFilterAction->trigger();
        QTRY_COMPARE(window.m_articles->topLevelItemCount(), 0);
        QVERIFY(window.m_status->text().contains("0 of 4"));
        QTimer::singleShot(0, &window, [] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text() == "Clear date filter") { button->click(); return; }
            dialog->reject();
        });
        window.m_dateFilterAction->trigger();
        QTRY_COMPARE(window.m_currentHeaders.size(), 4);
        QCOMPARE(visible(), 2);
        QCOMPARE(window.m_articles->topLevelItem(0)->childCount(), 1);
        QCOMPARE(window.m_articles->topLevelItem(1)->childCount(), 1);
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
