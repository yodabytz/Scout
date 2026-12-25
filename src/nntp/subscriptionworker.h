#pragma once

#include <QThread>
#include <QStringList>
#include <functional>

class NntpClient;

// Each lane owns its socket and SQLite connection on its worker thread.
class SubscriptionWorker final : public QThread {
    Q_OBJECT
public:
    struct Group { QString name; qint64 highWater; };
    QList<Group> groups;
    QString databasePath, scope;
    std::function<void(NntpClient &)> connectClient;
    // Read by the owner only after finished().
    int completed = 0;

signals:
    void groupCount(const QString &group,qint64 count);
    void cached(const QString &name, qint64 highWater, bool changed);

protected:
    void run() override;
};
