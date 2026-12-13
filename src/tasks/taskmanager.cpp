#include "taskmanager.h"

TaskManager::TaskManager(QObject *parent) : QObject(parent) {}

QString TaskManager::enqueue(TaskRecord task)
{
    m_tasks.append(task); emit taskAdded(task); return task.id;
}

void TaskManager::cancel(const QString &id)
{
    for (auto &task : m_tasks) if (task.id == id && task.state == TaskRecord::Queued) {
        task.state = TaskRecord::Cancelled; emit taskChanged(task); return;
    }
}

QVector<TaskRecord> TaskManager::tasks() const { return m_tasks; }
