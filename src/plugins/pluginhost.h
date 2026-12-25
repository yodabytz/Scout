#pragma once

#include "core/article.h"
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPointer>

class QWidget;
class QAction;
class MainWindow;
class QMenu;
class QComboBox;
class QFormLayout;
class QLineEdit;
class QTextEdit;
class QDockWidget;
class PluginJob;

class PluginHost final : public QObject {
    Q_OBJECT
    friend class RefreshTest;
public:
    PluginHost(MainWindow *window, QMenu *articleMenu);
    ~PluginHost() override;
    void manage(QWidget *parent);
    QList<QAction *> addCommands(QMenu *menu, QTextEdit *editor = nullptr);
    void composerOpened(QTextEdit *editor, class QToolBar *toolbar);
    void articleOpened();
    QComboBox *addFollowupReview(QFormLayout *form, QLineEdit *groups, const QStringList &original,
                                 const QString &requested, const QString &savedTarget);
    QList<QJsonObject> postingRoutes() const;
signals:
    void pluginsChanged();
private:
    struct Entry { QJsonObject manifest; bool enabled; };
    MainWindow *window;
    QString directory;
    QMenu *articleMenu;
    QList<QAction *> articleActions;
    QMap<QString,Entry> entries;
    QMap<QString,PluginJob *> jobs;
    QMap<QString,QPointer<QDockWidget>> panels;
    QList<QAction *> toolbarActions;
    QString lastOpen;
    static QString validate(const QJsonObject &manifest);
    bool store(const QJsonObject &manifest, bool enabled, QString *error);
    bool remove(const QString &id, QString *error);
    void unload(const QString &id);
    void rebuild();
    void dispatch(const QString &id, const QJsonObject &command, QTextEdit *editor, const QString &event = {});
    void run(PluginJob *job);
    void result(PluginJob *job, const QJsonObject &output);
    void finish(PluginJob *job, const QString &state, const QString &details);
    void notify(const QString &event, QTextEdit *editor = nullptr);
};
