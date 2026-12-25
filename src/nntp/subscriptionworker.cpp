#include "subscriptionworker.h"
#include "nntpclient.h"
#include "storage/database.h"
#include <QEventLoop>
#include <QTimer>

void SubscriptionWorker::run()
{
    Database database;
    if (groups.isEmpty() || !database.connectFile(databasePath, false)) return;
    NntpClient client;
    connect(&client,&NntpClient::groupCount,this,&SubscriptionWorker::groupCount,Qt::DirectConnection);
    QEventLoop loop;
    QTimer cancellation;
    connect(&cancellation, &QTimer::timeout, &loop, [&] { if (isInterruptionRequested()) loop.quit(); });
    cancellation.start(100);
    QTimer deadline;
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(&client, &NntpClient::errorOccurred, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    auto request = [&] {
        if (completed == groups.size() || isInterruptionRequested()) { loop.quit(); return; }
        auto &group = groups[completed];
        if (!group.highWater) group.highWater = database.lastArticleNumber(scope + ':' + group.name);
        deadline.start(120000);
        client.getHeaders(group.name, group.highWater ? group.highWater + 1 : 0, group.highWater ? 0 : 300);
    };
    bool started = false;
    connect(&client, &NntpClient::connected, &loop, [&] {
        // The client already owns the in-flight request on automatic reconnect.
        if (!started) {
            started = true;
            request();
        }
    });
    connect(&client, &NntpClient::headersReceived, &loop, [&](const QString &name, const QVector<ArticleHeader> &headers) {
        if (isInterruptionRequested() || name != groups.at(completed).name) { loop.quit(); return; }
        qint64 high = groups.at(completed).highWater;
        for (qsizetype offset = 0; offset < headers.size(); offset += 256) {
            if (isInterruptionRequested() || !database.saveHeaders(scope + ':' + name, headers.mid(offset, 256))) {
                loop.quit(); return;
            }
        }
        for (const auto &header : headers) high = qMax(high, header.number);
        ++completed;
        emit cached(name, high, !headers.isEmpty());
        request();
    });
    deadline.start(20000);
    connectClient(client);
    if (!isInterruptionRequested()) loop.exec();
}
