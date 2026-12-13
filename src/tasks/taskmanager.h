#pragma once

#include <QObject>
#include <QVector>
#include <QUuid>

struct TaskRecord {
    enum Type { RetrieveGroups, RetrieveHeaders, RetrieveArticle, DecodeBinary, PostArticle } type = RetrieveHeaders;
    enum State { Queued, Running, Complete, Failed, Cancelled } state = Queued;
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString description;
    QString group;
    qint64 articleNumber = 0;
    int priority = 0;
    QString error;
};

class TaskManager final : public QObject {
    Q_OBJECT
public:
    explicit TaskManager(QObject *parent = nullptr);
    QString enqueue(TaskRecord task);
    void cancel(const QString &id);
    QVector<TaskRecord> tasks() const;
signals:
    void taskAdded(const TaskRecord &task);
    void taskChanged(const TaskRecord &task);
private:
    QVector<TaskRecord> m_tasks;
};
