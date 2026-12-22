#include "gui/mainwindow.h"
#include "scout_version.h"
#include "storage/transfer.h"
#include <QMessageBox>
#include <QSettings>
#include "i18n/language.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMutex>
#include <QStandardPaths>
#include <QTextStream>

static QFile *scoutLogFile = nullptr;
static QMutex scoutLogMutex;

static void scoutMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (!scoutLogFile || !scoutLogFile->isOpen()) return;
    QMutexLocker locker(&scoutLogMutex);
    if (scoutLogFile->size() > 5 * 1024 * 1024) {
        const auto path = scoutLogFile->fileName();
        scoutLogFile->close();
        QFile::remove(path + QStringLiteral(".1"));
        QFile::rename(path, path + QStringLiteral(".1"));
        scoutLogFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    }
    QTextStream stream(scoutLogFile);
    stream << QDateTime::currentDateTime().toString(Qt::ISODateWithMs) << " ";
    switch (type) { case QtDebugMsg: stream << "DEBUG "; break; case QtInfoMsg: stream << "INFO "; break; case QtWarningMsg: stream << "WARN "; break; case QtCriticalMsg: stream << "CRITICAL "; break; case QtFatalMsg: stream << "FATAL "; break; }
    stream << message << Qt::endl;
    scoutLogFile->flush();
}

int main(int argc, char **argv)
{
    Q_INIT_RESOURCE(scout);
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/scout-icon.png")));
    QCoreApplication::setOrganizationName(QStringLiteral("Scout"));
    QCoreApplication::setApplicationName(QStringLiteral("Scout"));
    QCoreApplication::setApplicationVersion(QStringLiteral(SCOUT_VERSION_STRING));
    QSettings settings;
    QString restoreError;
    if (!ScoutTransfer::activatePending(settings, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), &restoreError)) {
        QMessageBox::critical(nullptr, QObject::tr("Restore Settings and Library"), restoreError);
        return 1;
    }
    ScoutLanguage language;
    language.install(ScoutLanguage::preference());
    const auto logDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(logDir);
    scoutLogFile = new QFile(logDir + QStringLiteral("/scout.log"), &app);
    if (scoutLogFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) qInstallMessageHandler(scoutMessageHandler);
    MainWindow window;
    window.show();
    return app.exec();
}
