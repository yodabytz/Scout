#pragma once

#include <QString>

class Database;
class QSettings;

namespace ScoutTransfer {
QString dataDirectory();
bool writeBackup(const QString &path, const QString &passphrase, QSettings &settings, Database &database,
                 const QString &sourceDirectory, QString *error);
bool stageRestore(const QString &path, const QString &passphrase, const QString &appDirectory, QString *error);
bool activatePending(QSettings &settings, const QString &appDirectory, QString *error);
}
