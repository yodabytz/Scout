#include "i18n/language.h"
#include "gui/settingsdialog.h"
#include "gui/mainwindow.h"
#include <QtTest>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QListWidget>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QXmlStreamReader>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFormLayout>

class LanguageTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;
private slots:
    void initTestCase() {
        Q_INIT_RESOURCE(scout);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("ScoutLanguageTests");
        QCoreApplication::setApplicationName("ScoutLanguageTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }
    void resolveLocales() {
        QCOMPARE(ScoutLanguage::resolve("system", {"it-IT"}), QString("it"));
        QCOMPARE(ScoutLanguage::resolve("system", {"es-MX"}), QString("es"));
        QCOMPARE(ScoutLanguage::resolve("system", {"de-CH"}), QString("de"));
        QCOMPARE(ScoutLanguage::resolve("system", {"fr-FR", "de-DE"}), QString("de"));
        QCOMPARE(ScoutLanguage::resolve("system", {"ja-JP"}), QString("en"));
        QCOMPARE(ScoutLanguage::resolve("en", {"it-IT"}), QString("en"));
        QCOMPARE(ScoutLanguage::resolve("unsupported", {"it-IT"}), QString("en"));
        QCOMPARE(ScoutLanguage::resolve("de_DE", {}), QString("de"));
    }
    void catalogsAndInterface_data() {
        QTest::addColumn<QString>("locale");
        QTest::addColumn<QString>("settingsTitle");
        QTest::newRow("Italian") << "it" << "Impostazioni di Scout";
        QTest::newRow("Spanish") << "es" << "Configuración de Scout";
        QTest::newRow("German") << "de" << "Scout-Einstellungen";
    }
    void catalogsAndInterface() {
        QFETCH(QString, locale);
        QFETCH(QString, settingsTitle);
        QSettings().clear();
        QSettings().setValue("interface/language", "en");
        QSettings().setValue("profiles/Default/server/host", "news.invalid");
        ScoutLanguage language;
        QVERIFY(language.install(locale));
        QCOMPARE(language.language(), locale);
        QCOMPARE(QCoreApplication::translate("SettingsDialog", "Scout Settings"), settingsTitle);
        QCOMPARE(QCoreApplication::translate("Missing", "English fallback"), QString("English fallback"));
        QFile file(QStringLiteral(SCOUT_SOURCE_DIR "/translations/scout_%1.ts").arg(locale));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QXmlStreamReader xml(&file);
        QString context, source, translated;
        int checked = 0;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                if (xml.name() == QStringLiteral("name")) context = xml.readElementText();
                else if (xml.name() == QStringLiteral("source")) source = xml.readElementText();
                else if (xml.name() == QStringLiteral("translation")) translated = xml.readElementText();
            } else if (xml.isEndElement() && xml.name() == QStringLiteral("message")) {
                QCOMPARE(QCoreApplication::translate(context.toUtf8().constData(), source.toUtf8().constData()), translated);
                ++checked;
            }
        }
        QVERIFY(!xml.hasError());
        QVERIFY(checked >= 471);
        {
            SettingsDialog dialog;
            QCOMPARE(dialog.windowTitle(), settingsTitle);
            dialog.show();
            QTest::qWait(30);
            auto *selector = dialog.findChild<QComboBox *>("interfaceLanguage");
            QVERIFY(selector);
            QCOMPARE(selector->count(), 5);
            QCOMPARE(selector->currentData().toString(), QString("en"));
            QListWidget *sections = nullptr;
            for (auto *list : dialog.findChildren<QListWidget *>()) {
                if (list->count() >= 7 && list->item(6)->text() == QCoreApplication::translate("SettingsDialog", "Language")) sections = list;
            }
            QVERIFY(sections);
            for (int row = 0; row < sections->count(); ++row) {
                sections->setCurrentRow(row);
                QApplication::processEvents();
                QVERIFY(dialog.width() <= 1200);
                for (auto *label : dialog.findChildren<QLabel *>()) {
                    if (!label->isVisible() || label->text().isEmpty() || label->wordWrap()) continue;
                    QVERIFY2(label->width() + 4 >= label->minimumSizeHint().width(), qPrintable(label->text()));
                }
            }
            sections->setCurrentRow(1);
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog.grab().save(QString("/tmp/scout-profile-%1.png").arg(locale));
            sections->setCurrentRow(6);
            QVERIFY(selector->isVisible());
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) dialog.grab().save(QString("/tmp/scout-language-%1.png").arg(locale));
            auto *buttons = dialog.findChild<QDialogButtonBox *>();
            QVERIFY(buttons);
            QVERIFY(buttons->button(QDialogButtonBox::Cancel)->text() != QString("Cancel"));
            selector->setCurrentIndex(selector->findData(locale));
            // Cancel leaves the preference untouched.
            dialog.reject();
            QCOMPARE(ScoutLanguage::preference(), QString("en"));
        }
        {
            SettingsDialog dialog;
            auto *selector = dialog.findChild<QComboBox *>("interfaceLanguage");
            selector->setCurrentIndex(selector->findData(locale));
            class CloseRestartNotice final : public QObject {
                bool eventFilter(QObject *object, QEvent *event) override {
                    if (event->type() == QEvent::Show) {
                        if (auto *notice = qobject_cast<QMessageBox *>(object))
                            QTimer::singleShot(0, notice, &QDialog::accept);
                    }
                    return false;
                }
            } closeNotice;
            qApp->installEventFilter(&closeNotice);
            QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
            QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
            QCOMPARE(ScoutLanguage::preference(), locale);
        }
        SettingsDialog reopened;
        QCOMPARE(reopened.findChild<QComboBox *>("interfaceLanguage")->currentData().toString(), locale);
        {
            if (qEnvironmentVariableIsSet("SCOUT_THEME_FIXTURE")) {
                QFile fixture(qEnvironmentVariable("SCOUT_THEME_FIXTURE"));
                QVERIFY(fixture.open(QIODevice::ReadOnly));
                const auto theme = QJsonDocument::fromJson(fixture.readAll()).object();
                const auto name = theme.value("name").toString();
                QSettings().setValue("appearance/themeName", name);
                QSettings().setValue("appearance/darkMode", qEnvironmentVariableIsSet("SCOUT_THEME_DARK"));
                const auto modes = theme.value("modes").toObject();
                for (auto mode = modes.begin(); mode != modes.end(); ++mode) {
                    const auto colors = mode.value().toObject();
                    for (auto color = colors.begin(); color != colors.end(); ++color)
                        QSettings().setValue("appearance/themes/" + name + "/" + mode.key() + "/" + color.key(), QColor(color.value().toString()));
                }
            }
            MainWindow window;
            window.show();
            QTest::qWait(50);
            auto *articles = window.findChild<QTreeWidget *>("articlesView");
            QVERIFY(articles);
            QCOMPARE(articles->headerItem()->text(0), QCoreApplication::translate("MainWindow", "Subject"));
            bool foundView = false;
            for (auto *action : window.menuBar()->actions()) if (action->text() == QCoreApplication::translate("MainWindow", "View")) foundView = true;
            QVERIFY(foundView);
            if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) window.grab().save(QString("/tmp/scout-main-%1.png").arg(locale));
            bool composerChecked = false;
            QTimer::singleShot(100, [&] {
                auto *composer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!composer) return;
                composerChecked = composer->windowTitle() == QCoreApplication::translate("MainWindow", "Compose Usenet Post");
                if (qEnvironmentVariableIsSet("SCOUT_UI_SCREENSHOTS")) composer->grab().save(QString("/tmp/scout-composer-%1.png").arg(locale));
                composer->reject();
            });
            QVERIFY(QMetaObject::invokeMethod(&window, "newPost", Qt::DirectConnection));
            QVERIFY(composerChecked);
        }
        QVERIFY(language.install("en"));
        QCOMPARE(QCoreApplication::translate("SettingsDialog", "Scout Settings"), QString("Scout Settings"));
    }
};
QTEST_MAIN(LanguageTest)
#include "test_language.moc"
