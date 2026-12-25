#include "pluginhost.h"
#include "pluginicon.h"
#include "gui/mainwindow.h"
#include "storage/database.h"
#include "core/threading.h"

#include <QtWidgets>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QPromise>
#include <QSaveFile>
#include <QThreadPool>
#include <atomic>

QString pluginArticleText(const Article &article);

namespace {
constexpr int packageLimit = 256 * 1024;
constexpr int outputLimit = 4 * 1024 * 1024;
const auto packages = QStringLiteral("*.scout-plugin");
bool identifier(const QString &s) {
    static const QRegularExpression valid("^[a-z][a-z0-9.-]{0,79}$");
    return valid.match(s).hasMatch() && !s.endsWith('.');
}

QString permissions(const QJsonObject &manifest)
{
    if (manifest["kind"] == "followup-review")
        return QObject::tr("Shows reply destinations in the composer and lets you choose where future replies go.");
    if (manifest["kind"] == "usenet-post")
        return QObject::tr("Posts plain text to %1 after you review the exact article and choose Send. Uses a separate identity and optional proxy.").arg(manifest["server"].toString());
    QStringList lines;
    for (const auto &entry : manifest["commands"].toArray()) {
        const auto cmd = entry.toObject();
        lines << QStringLiteral("%1 — %2 → %3%4").arg(cmd["label"].toString(), cmd["input"].toString(),
            cmd["output"].toString(), cmd.contains("event") ? " (" + cmd["event"].toString() + ")" : QString());
    }
    if (manifest.contains("endpoint")) lines << QObject::tr("May ask to send a request to %1").arg(manifest["endpoint"].toString());
    return lines.join('\n');
}

struct ContextResult { QJsonObject context; QString error; };

ContextResult readContext(const QString &path, const QString &source, const ArticleHeader &selected,
                          Article opened, bool thread, const std::shared_ptr<std::atomic_bool> &cancel)
{
    Database db;
    ContextResult result;
    if (!db.connectFile(path, true, &result.error)) return result;
    QVector<ThreadNode> nodes;
    QVector<int> pending;
    if (thread) {
        nodes = buildThreadTree(db.headers(source));
        for (int i = 0; i < nodes.size(); ++i) {
            if (nodes[i].article.messageId != selected.messageId) continue;
            while (nodes[i].parent >= 0) i = nodes[i].parent;
            pending.append(i);
            break;
        }
    }
    if (pending.isEmpty()) { nodes = {{selected, {}, -1, 0}}; pending.append(0); }
    QJsonArray articles;
    qsizetype total = 0;
    while (!pending.isEmpty() && !cancel->load()) {
        const auto &node = nodes.at(pending.takeLast());
        const auto &h = node.article;
        Article article;
        if (opened.header.messageId == h.messageId && !opened.body.isEmpty()) article = opened;
        else if (!db.pluginCachedText(source, h.number, h.messageId, &article)) {
            result.error = QObject::tr("Could not read the cached article."); return result;
        }
        const bool available = !article.body.isNull();
        QString text;
        if (article.body.size() <= outputLimit) text = pluginArticleText(article);
        total += text.toUtf8().size() + h.subject.size() + h.author.size() + h.messageId.size();
        if (total > outputLimit || articles.size() >= 2000 || article.body.size() > outputLimit) {
            result.error = QObject::tr("This selection is too large for a plugin job."); return result;
        }
        articles.append(QJsonObject{{"id",h.messageId},{"subject",h.subject},{"author",h.author},
            {"date",h.date.toString(Qt::ISODate)},{"depth",node.depth},{"cached",available},{"text",text}});
        for (auto it = node.children.crbegin(); it != node.children.crend(); ++it) pending.append(*it);
    }
    result.context = {{"group",source.section(':',1)},{"selectedId",selected.messageId},{"articles",articles}};
    return result;
}
}

class PluginJob final : public QObject {
public:
    explicit PluginJob(QObject *parent) : QObject(parent) {}
    QString id;
    QJsonObject manifest, command, input;
    std::shared_ptr<std::atomic_bool> canceled = std::make_shared<std::atomic_bool>(false);
    QPointer<QTextEdit> editor;
    QTextCursor cursor;
    int revision = 0, row = 0;
    QPointer<QProcess> process;
    QPointer<QDialog> prompt;
    QPointer<QNetworkReply> reply;
    QPointer<QPushButton> cancel;
    QTimer deadline;
    bool requested = false;
    QByteArray buffered;
};

QString PluginHost::validate(const QJsonObject &m)
{
    if (m["api"] != QJsonValue(1) || !identifier(m["id"].toString()) ||
        m["name"].toString().trimmed().isEmpty() || m["name"].toString().size() > 100 ||
        m["version"].toString().size() > 32 || m["version"].toString().isEmpty()) return tr("Invalid plugin manifest or unsupported API version.");
    if (m["kind"] == "followup-review") {
        const QStringList allowed{"api", "id", "name", "version", "kind", "iconPng"};
        for (const auto &key : m.keys())
            if (!allowed.contains(key)) return tr("Unsupported field in follow-up review package.");
        return {};
    }
    if (m.contains("kind")) {
        const QUrl url(m["server"].toString(), QUrl::StrictMode);
        if (m.contains("defaultFrom")) {
            static const QRegularExpression mailbox(QStringLiteral(R"(\A[A-Za-z0-9_-]+(?: [A-Za-z0-9_-]+)* <[A-Za-z0-9_-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+>\z)"));
            const auto from = m["defaultFrom"].toString();
            if (from.size() > 200 || !mailbox.match(from).hasMatch())
                return tr("The default From identity must be a single named mailbox.");
        }
        if (m["kind"] != "usenet-post" || !url.isValid() || url.scheme() != "nntps" ||
            url.host().isEmpty() || url.port(563) < 1 || !url.userInfo().isEmpty() || !url.path().isEmpty() ||
            url.hasQuery() || url.hasFragment() || m.contains("script") || m.contains("commands") || m.contains("endpoint"))
            return tr("Posting routes require one NNTP-over-TLS server and cannot run scripts.");
        return {};
    }
    if (m["script"].toString().trimmed().isEmpty()) return tr("Missing plugin script.");
    const auto cmds = m["commands"].toArray();
    if (cmds.isEmpty() || cmds.size() > 24) return tr("A plugin must declare 1 to 24 commands.");
    QSet<QString> ids;
    for (const auto &v : cmds) {
        const auto c = v.toObject();
        const auto id = c["id"].toString(), input = c["input"].toString(), output = c["output"].toString();
        const auto event = c["event"].toString();
        if (!identifier(id) || ids.contains(id) || c["label"].toString().trimmed().isEmpty() || c["label"].toString().size() > 100 ||
            !QStringList{"none","article","thread","selection"}.contains(input) ||
            !QStringList{"panel","export","replace"}.contains(output) || (output == "replace" && input != "selection") ||
            (c.contains("event") && (!QStringList{"articleOpened","articleSelected","draftOpened"}.contains(event) ||
              (event == "draftOpened") != (input == "selection") || output != "panel")))
            return tr("Invalid command, input, output or event declaration.");
        ids.insert(id);
    }
    if (m.contains("endpoint")) {
        const QUrl url(m["endpoint"].toString(), QUrl::StrictMode);
        if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment())
            return tr("The service endpoint must be an absolute HTTPS URL.");
    }
    return {};
}

PluginHost::PluginHost(MainWindow *w, QMenu *article) : QObject(w), window(w), articleMenu(article)
{
    directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/plugins-v1";
    for (const auto &file : QDir(directory).entryInfoList({packages}, QDir::Files | QDir::NoSymLinks)) {
        QFile f(file.filePath());
        if (!f.open(QIODevice::ReadOnly) || f.size() > packageLimit * 2) continue;
        const auto record = QJsonDocument::fromJson(f.readAll()).object();
        const auto manifest = record["manifest"].toObject();
        if (validate(manifest).isEmpty() && manifest["id"].toString() == file.completeBaseName())
            entries.insert(file.completeBaseName(), {manifest, record["enabled"].toBool()});
    }
    rebuild();
    connect(this, &PluginHost::pluginsChanged, this, &PluginHost::rebuild);
    connect(w->m_articles, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *row) { if (row) notify("articleSelected"); });
}

PluginHost::~PluginHost()
{
    for (auto *job : jobs.values()) finish(job, tr("Cancelled"), {});
}

bool PluginHost::store(const QJsonObject &m, bool enabled, QString *error)
{
    *error = validate(m);
    if (!error->isEmpty()) return false;
    const auto id = m["id"].toString();
    QSaveFile f(directory + "/" + id + ".scout-plugin");
    const QByteArray bytes = QJsonDocument(QJsonObject{{"manifest",m},{"enabled",enabled}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > packageLimit * 2 || !QDir().mkpath(directory) || !f.open(QIODevice::WriteOnly) ||
        f.write(bytes) != bytes.size() || !f.commit()) { *error = tr("Could not save plugin settings."); return false; }
    unload(id);
    entries.insert(id,{m,enabled});
    emit pluginsChanged();
    return true;
}

bool PluginHost::remove(const QString &id, QString *error)
{
    if (!entries.contains(id) || !QFile::remove(directory + "/" + id + ".scout-plugin")) {
        *error = tr("Could not remove the installed plugin."); return false;
    }
    unload(id);
    entries.remove(id);
    emit pluginsChanged();
    return true;
}

void PluginHost::unload(const QString &id)
{
    if (auto *job = jobs.value(id)) finish(job, tr("Cancelled"), {});
    if (auto panel = panels.take(id)) { panel->hide(); panel->deleteLater(); }
}

QList<QAction *> PluginHost::addCommands(QMenu *target, QTextEdit *editor)
{
    QList<QAction *> added;
    for (const auto &entry : std::as_const(entries)) {
        if (!entry.enabled) continue;
        for (const auto &v : entry.manifest["commands"].toArray()) {
            const auto c = v.toObject();
            if ((c["input"] == "selection") != bool(editor)) continue;
            auto *action = target->addAction(c["label"].toString(), this, [this,id=entry.manifest["id"].toString(),c,editor] {
                dispatch(id,c,editor);
            });
            action->setMenuRole(QAction::NoRole);
            added.append(action);
        }
    }
    return added;
}

void PluginHost::rebuild()
{
    qDeleteAll(articleActions);
    articleActions = addCommands(articleMenu);
    if (!articleActions.isEmpty())
        articleActions.prepend(articleMenu->insertSeparator(articleActions.first()));
    qDeleteAll(toolbarActions); toolbarActions.clear();
    auto *bar = window->findChild<QToolBar *>("ReadingToolbar");
    if (!bar) return;
    for (const auto &entry : std::as_const(entries)) {
        if (!entry.enabled) continue;
        for (const auto &v : entry.manifest["commands"].toArray()) {
            const auto c = v.toObject();
            if (c["toolbar"].toBool() && c["input"] != "selection") {
                auto *a = bar->addAction(window->style()->standardIcon(QStyle::SP_FileDialogDetailedView), c["label"].toString(),
                    this,[this,id=entry.manifest["id"].toString(),c] { dispatch(id,c,nullptr); });
                toolbarActions.append(a);
            }
        }
    }
}

QList<QJsonObject> PluginHost::postingRoutes() const
{
    QList<QJsonObject> routes;
    for (const auto &entry : entries)
        if (entry.enabled && entry.manifest["kind"] == "usenet-post") routes.append(entry.manifest);
    return routes;
}

QComboBox *PluginHost::addFollowupReview(QFormLayout *form, QLineEdit *groups, const QStringList &original,
                                         const QString &requested, const QString &savedTarget)
{
    for (const auto &entry : entries) {
        if (!entry.enabled || entry.manifest["kind"] != "followup-review") continue;
        auto *card = new QGroupBox(entry.manifest["name"].toString(), form->parentWidget());
        auto *layout = new QHBoxLayout(card);
        auto *logo = new QLabel(card);
        logo->setPixmap(pluginIcon(entry.manifest).pixmap(QSize(48, 48), card->devicePixelRatioF()));
        layout->addWidget(logo);
        auto *rows = new QFormLayout;
        layout->addLayout(rows, 1);
        auto *summary = new QLabel(card);
        summary->setObjectName("followupSummary");
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        rows->addRow(summary);
        auto *target = new QComboBox(card);
        target->setObjectName("followupTarget");
        rows->addRow(tr("Direct future replies to"), target);
        auto refresh = [=] {
            const QString previous = target->count() ? target->currentData().toString() : savedTarget;
            QStringList destinations;
            static const QRegularExpression valid(QStringLiteral(R"(\A[a-zA-Z0-9+_-]+(?:\.[a-zA-Z0-9+_-]+)*\z)"));
            for (const auto &part : groups->text().split(',')) {
                const auto name = part.trimmed().toLower();
                if (valid.match(name).hasMatch() && !destinations.contains(name)) destinations << name;
            }
            card->setVisible(original.size() > 1 || !requested.isEmpty() || destinations != original);
            target->clear();
            target->addItem(tr("Same groups as this reply"), QString());
            for (const auto &name : destinations) target->addItem(name, name);
            target->setCurrentIndex(qMax(0, target->findData(previous)));
            QStringList lines;
            if (!original.isEmpty()) lines << tr("Original groups: %1").arg(original.join(", "));
            if (!requested.isEmpty()) lines << (requested.compare("poster", Qt::CaseInsensitive) == 0
                ? tr("The author requested a private email reply.") : tr("Author’s Followup-To: %1").arg(requested));
            lines << tr("Your public reply goes to: %1").arg(groups->text().trimmed());
            summary->setText(lines.join('\n'));
        };
        refresh();
        connect(groups, &QLineEdit::textChanged, card, refresh);
        form->addRow(card);
        return target;
    }
    return nullptr;
}

void PluginHost::composerOpened(QTextEdit *editor,QToolBar *bar)
{
    auto *button = new QToolButton(bar);
    button->setText(tr("Plugins")); button->setPopupMode(QToolButton::InstantPopup);
    auto *commands = new QMenu(button); button->setMenu(commands);
    auto *action = bar->addWidget(button);
    auto update = [this,commands,editor,action] {
        commands->clear(); addCommands(commands,editor); action->setVisible(!commands->isEmpty());
    };
    update();
    connect(this,&PluginHost::pluginsChanged,editor,update);
    notify("draftOpened",editor);
}

void PluginHost::notify(const QString &event,QTextEdit *editor)
{
    for (const auto &entry : std::as_const(entries)) {
        if (!entry.enabled) continue;
        for (const auto &v : entry.manifest["commands"].toArray()) {
            const auto c = v.toObject();
            if (c["event"] == event) dispatch(entry.manifest["id"].toString(),c,editor,event);
        }
    }
}

void PluginHost::articleOpened()
{
    const auto key = window->m_currentArticle.body.isEmpty() ? QString() :
        window->databaseGroup(window->m_openedSourceGroup) + window->m_currentArticle.header.messageId;
    if (lastOpen == key) return;
    lastOpen = key;
    if (!key.isEmpty()) notify("articleOpened");
}

void PluginHost::manage(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Scout Plugins")); dialog.resize(630,390);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QTreeWidget(&dialog);
    list->setHeaderLabels({tr("Plugin"),tr("Version"),tr("Status")});
    list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    layout->addWidget(list);
    auto *details = new QLabel(&dialog); details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true); layout->addWidget(details);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
    auto *install = buttons->addButton(tr("Install or Update…"),QDialogButtonBox::ActionRole);
    auto *toggle = buttons->addButton(tr("Enable"),QDialogButtonBox::ActionRole);
    auto *erase = buttons->addButton(tr("Remove"),QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    auto selected = [&] { return list->currentItem() ? list->currentItem()->data(0,Qt::UserRole).toString() : QString(); };
    auto update = [&] {
        const auto id = selected(); const auto e = entries.value(id);
        erase->setEnabled(!id.isEmpty()); toggle->setEnabled(!id.isEmpty());
        toggle->setText(e.enabled ? tr("Disable") : tr("Enable"));
        details->setText(id.isEmpty() ? tr("Choose a local .scout-plugin file to install.") : permissions(e.manifest));
    };
    auto reload = [&] {
        const auto old = selected(); list->clear();
        for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
            const auto &e = it.value();
            auto *item = new QTreeWidgetItem(list,{e.manifest["name"].toString(),e.manifest["version"].toString(),
                                                  e.enabled ? tr("Enabled") : tr("Disabled")});
            item->setData(0,Qt::UserRole,it.key());
            if (e.manifest.contains("iconPng")) item->setIcon(0, pluginIcon(e.manifest));
            if (it.key() == old) list->setCurrentItem(item);
        }
        if (!list->currentItem()) list->setCurrentItem(list->topLevelItem(0));
        update();
    };
    auto load = [&](const QString &path) {
        if (path.isEmpty()) return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size() > packageLimit) {
            QMessageBox::warning(&dialog,tr("Plugin"),tr("Cannot read this plugin or package exceeds 256 KiB.")); return;
        }
        const auto m = QJsonDocument::fromJson(f.read(packageLimit+1)).object();
        QString error = validate(m);
        if (error.isEmpty()) {
            const bool replacing = entries.contains(m["id"].toString());
            const auto title = replacing ? tr("Update Plugin") : tr("Install Plugin");
            QMessageBox review(QMessageBox::Question,title,
                tr("%1 %2 (%3)\n\n%4").arg(m["name"].toString(),m["version"].toString(),m["id"].toString(),permissions(m)),
                QMessageBox::Ok | QMessageBox::Cancel,&dialog);
            review.setTextFormat(Qt::PlainText); review.setDefaultButton(QMessageBox::Cancel);
            if (review.exec() != QMessageBox::Ok) return;
            store(m,!replacing || entries.value(m["id"].toString()).enabled,&error);
        }
        if (!error.isEmpty()) QMessageBox::warning(&dialog,tr("Plugin"),error);
    };
    connect(install,&QPushButton::clicked,&dialog,[&]{ load(QFileDialog::getOpenFileName(&dialog,tr("Install Scout Plugin"),{},tr("Scout plugins (*.scout-plugin)"))); });
    connect(toggle,&QPushButton::clicked,&dialog,[&] {
        const auto e = entries.value(selected()); QString error;
        if (!store(e.manifest,!e.enabled,&error)) QMessageBox::warning(&dialog,tr("Plugin"),error);
    });
    connect(erase,&QPushButton::clicked,&dialog,[&] {
        const auto id = selected();
        if (QMessageBox::question(&dialog,tr("Remove Plugin"),tr("Remove %1?").arg(entries.value(id).manifest["name"].toString())) != QMessageBox::Yes) return;
        QString error; if (!remove(id,&error)) QMessageBox::warning(&dialog,tr("Plugin"),error);
    });
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(this,&PluginHost::pluginsChanged,&dialog,reload);
    connect(list,&QTreeWidget::currentItemChanged,&dialog,update);
    reload(); dialog.exec();
}

void PluginHost::dispatch(const QString &id,const QJsonObject &command,QTextEdit *editor,const QString &event)
{
    const auto entry = entries.value(id);
    if (!entry.enabled || !entry.manifest["commands"].toArray().contains(command)) return;
    if (auto *old = jobs.value(id)) {
        if (event.isEmpty()) { window->statusBar()->showMessage(tr("This plugin already has an active task."),4000); return; }
        if (old->input["event"].toString().isEmpty()) return;
        finish(old,tr("Cancelled"),tr("Selection changed"));
    }
    const QString input = command["input"].toString();
    const bool opened = event == "articleOpened";
    const auto header = opened ? window->m_currentArticle.header : window->watchSelection();
    if ((input == "article" || input == "thread") && !isValidMessageId(header.messageId)) {
        if (event.isEmpty()) window->statusBar()->showMessage(tr("Select an article first."),4000);
        return;
    }
    auto *job = new PluginJob(this);
    jobs.insert(id,job);
    job->command = command; job->manifest = entry.manifest; job->id = id; job->editor = editor;
    job->input = {{"api",1},{"command",command["id"]},{"event",event}};
    job->row = window->m_tasks->rowCount();
    auto *table = window->m_tasks;
    table->insertRow(job->row);
    table->setItem(job->row,0,new QTableWidgetItem(command["label"].toString()));
    table->setItem(job->row,1,new QTableWidgetItem(tr("Running")));
    auto *cancel = new QPushButton(tr("Cancel"),table);
    job->cancel = cancel; table->setCellWidget(job->row,2,cancel);
    connect(cancel,&QPushButton::clicked,job,[this,job]{ finish(job,tr("Cancelled"),{}); });
    connect(&job->deadline,&QTimer::timeout,job,[this,job]{ finish(job,tr("Timed out"),{}); });
    job->deadline.setSingleShot(true); job->deadline.start(30000);
    if (editor) {
        job->cursor = editor->textCursor(); job->revision = editor->document()->revision();
        connect(editor,&QObject::destroyed,job,[this,job]{ finish(job,tr("Cancelled"),tr("Draft closed")); });
    }
    if (input == "selection" || input == "none") {
        if (input == "selection" && editor) job->input["selection"] = job->cursor.selectedText().replace(QChar::ParagraphSeparator,'\n');
        run(job); return;
    }
    const bool current = window->m_currentArticle.header.messageId == header.messageId;
    const QString source = window->databaseGroup(opened || (current && (window->m_reader->hasFocus() || !window->m_articles->currentItem()))
                                        ? window->m_openedSourceGroup : window->m_displayedGroup);
    auto *watcher = new QFutureWatcher<ContextResult>(job);
    connect(watcher,&QFutureWatcher<ContextResult>::finished,job,[this,watcher,job] {
        if (job->canceled->load()) return;
        const auto data = watcher->result();
        if (!data.error.isEmpty()) { finish(job,tr("Failed"),data.error); return; }
        job->input["context"] = data.context;
        run(job);
    });
    auto promise = std::make_shared<QPromise<ContextResult>>(); promise->start();
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise,path=window->m_database->path(),source,header,
                article=current ? window->m_currentArticle : Article{},thread=input=="thread",cancel=job->canceled] {
        promise->addResult(readContext(path,source,header,article,thread,cancel)); promise->finish();
    });
}

void PluginHost::run(PluginJob *job)
{
    if (job->canceled->load()) return;
    const auto envelope = QJsonDocument(QJsonObject{{"script",job->manifest["script"]},{"input",job->input}}).toJson(QJsonDocument::Compact);
    if (envelope.size() > 8*1024*1024) { finish(job,tr("Failed"),tr("Plugin input is too large.")); return; }
    auto *p = new QProcess(job); job->process = p; job->buffered.clear();
    auto base = QCoreApplication::applicationDirPath();
#ifdef Q_OS_MACOS
    auto helper = base + "/../Helpers/scout-plugin-runner";
#elif defined(Q_OS_WIN)
    auto helper = base + "/scout-plugin-runner.exe";
#else
    auto helper = base + "/../lib/scout/scout-plugin-runner";
#endif
    if (!QFileInfo::exists(helper)) helper = base + "/scout-plugin-runner";
    QProcessEnvironment env; env.insert("LANG","en_US.UTF-8"); p->setProcessEnvironment(env);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p,&QProcess::started,job,[p,envelope]{ p->write(envelope); p->closeWriteChannel(); });
    auto drain = [this,p,job] {
        job->buffered += p->readAllStandardOutput();
        if (job->buffered.size() > outputLimit+4096) { finish(job,tr("Failed"),tr("Plugin output exceeded the limit.")); return; }
        while (job->buffered.startsWith("{\"progress\":")) {
            int end = job->buffered.indexOf('\n'); if (end < 0) break;
            const auto value = QJsonDocument::fromJson(job->buffered.left(end)).object()["progress"].toInt();
            window->m_tasks->item(job->row,1)->setText(tr("Running %1%").arg(value));
            job->buffered.remove(0,end+1);
        }
    };
    connect(p,&QProcess::readyReadStandardOutput,job,drain);
    connect(p,&QProcess::errorOccurred,job,[this,job](QProcess::ProcessError err){
        if (err == QProcess::FailedToStart) finish(job,tr("Failed"),tr("Could not start the plugin helper."));
    });
    connect(p,&QProcess::finished,job,[this,job,p,drain](int code,QProcess::ExitStatus status) {
        if (job->canceled->load()) return;
        drain(); if (job->canceled->load()) return;
        if (status != QProcess::NormalExit || code) { finish(job,tr("Failed"),tr("Plugin helper exited with code %1.").arg(code)); return; }
        const auto v = QJsonDocument::fromJson(job->buffered).object().value("result");
        p->deleteLater(); job->process = nullptr;
        if (!v.isObject()) { finish(job,tr("Failed"),tr("Plugin returned invalid output.")); return; }
        result(job,v.toObject());
    });
    p->start(helper,QStringList{});
}

void PluginHost::finish(PluginJob *job,const QString &state,const QString &details)
{
    if (job->canceled->exchange(true)) return;
    jobs.remove(job->id);
    job->deadline.stop();
    if (auto *process = job->process.data()) {
        process->disconnect(job);
        // Let Qt reap the child asynchronously, even when Cancel races startup.
        process->setParent(qApp);
        connect(process,&QProcess::finished,process,&QObject::deleteLater);
        connect(process,&QProcess::started,process,&QProcess::kill);
        connect(process,&QProcess::errorOccurred,process,[process](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) process->deleteLater();
        });
        if (process->state() == QProcess::NotRunning) process->deleteLater();
        else process->kill();
    }
    if (job->reply) { job->reply->disconnect(job); job->reply->abort(); }
    if (job->prompt) { job->prompt->disconnect(job); job->prompt->close(); }
    auto *table = window->m_tasks;
    table->removeCellWidget(job->row,2);
    table->item(job->row,1)->setText(state);
    table->setItem(job->row,2,new QTableWidgetItem(details));
    window->statusBar()->showMessage(job->command["label"].toString() + " — " + state +
                                     (details.isEmpty() ? QString() : " · " + details),6000);
    job->deleteLater();
}

void PluginHost::result(PluginJob *job,const QJsonObject &out)
{
    if (out.contains("request")) {
        const QUrl endpoint(job->manifest["endpoint"].toString());
        if (job->requested || endpoint.isEmpty() || !out["request"].isString() || !job->input["event"].toString().isEmpty()) {
            finish(job,tr("Failed"),tr("Service request was not authorized for this invocation.")); return;
        }
        job->requested = true;
        const auto payload = out["request"].toString().toUtf8();
        auto *box = new QMessageBox(QMessageBox::Question,tr("Plugin Service Request"),
            tr("Send %1 bytes to %2? Open Details to review the exact request.").arg(payload.size()).arg(endpoint.toString()),
            QMessageBox::Ok|QMessageBox::Cancel,window);
        box->setTextFormat(Qt::PlainText); box->setDetailedText(QString::fromUtf8(payload)); box->setDefaultButton(QMessageBox::Cancel);
        box->setAttribute(Qt::WA_DeleteOnClose); job->prompt=box; job->deadline.stop();
        connect(box,&QDialog::finished,job,[this,job,endpoint,payload](int answer) {
            if (answer != QMessageBox::Ok) { finish(job,tr("Cancelled"),{}); return; }
            job->deadline.start(60000);
            auto *network = new QNetworkAccessManager(job);
            QNetworkRequest req(endpoint);
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
            req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
            req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
            auto *reply = network->post(req,payload); job->reply = reply;
            reply->setReadBufferSize(outputLimit+1);
            connect(reply,&QIODevice::readyRead,job,[this,job,reply] {
                if (reply->bytesAvailable() > outputLimit) finish(job,tr("Failed"),tr("Service response exceeded the limit."));
            });
            connect(reply,&QNetworkReply::finished,job,[this,job,reply] {
                const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() || code < 200 || code >= 300 || reply->bytesAvailable() > outputLimit) {
                    finish(job,tr("Failed"),tr("Service request failed (HTTP %1).").arg(code)); return;
                }
                job->input["response"] = QString::fromUtf8(reply->readAll());
                job->deadline.start(30000); run(job);
            });
        });
        box->open(); return;
    }
    if (!out["text"].isString()) { finish(job,tr("Failed"),tr("Expected a text result.")); return; }
    job->deadline.stop();
    const QString text = out["text"].toString();
    const QString kind = job->command["output"].toString();
    if (kind == "panel") {
        auto panel = panels.value(job->id);
        if (!panel) {
            panel = new QDockWidget(job->manifest["name"].toString(),window);
            panel->setObjectName("PluginPanel-"+job->id);
            auto *view = new QPlainTextEdit(panel); view->setReadOnly(true); panel->setWidget(view);
            window->addDockWidget(Qt::RightDockWidgetArea,panel); panels.insert(job->id,panel);
        }
        qobject_cast<QPlainTextEdit *>(panel->widget())->setPlainText(text);
        panel->show(); panel->raise(); finish(job,tr("Complete"),{}); return;
    }
    if (kind == "export") {
        auto *save = new QFileDialog(window,tr("Save Plugin Output"));
        save->setAcceptMode(QFileDialog::AcceptSave); save->setFileMode(QFileDialog::AnyFile);
        save->selectFile("output.txt"); save->setAttribute(Qt::WA_DeleteOnClose); job->prompt=save;
        connect(save,&QDialog::finished,job,[this,job,text,save](int answer) {
            if (answer != QDialog::Accepted || save->selectedFiles().isEmpty()) { finish(job,tr("Cancelled"),{}); return; }
            QSaveFile file(save->selectedFiles().first()); const auto data = text.toUtf8();
            if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit()) {
                finish(job,tr("Failed"),tr("Could not save the selected file.")); return;
            }
            finish(job,tr("Complete"),tr("File saved"));
        });
        save->open(); return;
    }
    if (!job->editor) { finish(job,tr("Cancelled"),tr("Draft closed")); return; }
    auto *box = new QMessageBox(QMessageBox::Question,tr("Insert Plugin Result"),tr("Insert this result into your draft?"),
                                QMessageBox::Ok|QMessageBox::Cancel,job->editor);
    box->setDetailedText(text); box->setDefaultButton(QMessageBox::Cancel); box->setAttribute(Qt::WA_DeleteOnClose);
    job->prompt=box;
    connect(box,&QDialog::finished,job,[this,job,text](int answer) {
        if (answer != QMessageBox::Ok || !job->editor || job->editor->document()->revision()!=job->revision) {
            finish(job,tr("Cancelled"),tr("Draft left intact")); return;
        }
        job->cursor.insertText(text); job->editor->setTextCursor(job->cursor); finish(job,tr("Complete"),{});
    });
    box->open();
}
