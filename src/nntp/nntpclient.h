#pragma once

#include "core/article.h"

#include <QObject>
#include <QNetworkProxy>
#include <QSslSocket>
#include <QVector>
#include <QQueue>
#include <QTimer>
#include <functional>

class NntpClient final : public QObject {
    Q_OBJECT
public:
    explicit NntpClient(QObject *parent = nullptr);
    ~NntpClient() override;
    bool isConnected() const { return m_socket.state() == QAbstractSocket::ConnectedState; }
    bool isConnecting() const { return m_socket.state() == QAbstractSocket::ConnectingState || m_socket.state() == QAbstractSocket::HostLookupState; }
    void connectToServer(const QString &host, quint16 port, const QString &user = {}, const QString &password = {}, bool tls = true,
                         QNetworkProxy::ProxyType proxyType = QNetworkProxy::NoProxy, const QString &proxyHost = {}, quint16 proxyPort = 0);
    std::function<void(NntpClient &)> connectionFactory() const;
    void disconnectFromServer();
    void listGroups();
    void probeGroup(const QString &group);
    void getHeaders(const QString &group, qint64 first = 0, qint64 last = 0);
    void sampleHeadersByDate(const QString &group, QDate from, QDate through);
    void getArticle(const QString &group, qint64 number);
    void getArticleByMessageId(const QString &group, const QString &messageId);
    void post(const QByteArray &article);

signals:
    void connected();
    void groupsReceived(const QStringList &groups);
    void headersReceived(const QString &group, const QVector<ArticleHeader> &headers);
    void dateSampleReceived(const QString &group, const QVector<ArticleHeader> &headers);
    void articleReceived(const Article &article);
    void errorOccurred(const QString &message);
    void statusMessage(const QString &message);
    void directoryCounts(const QHash<QString,qint64> &counts);
    void groupCount(const QString &group, qint64 count);
    void groupRange(const QString &group, qint64 low, qint64 high);
    void postSucceeded(const QString &serverId = {});
    void postFailed(const QString &reason, bool uncertain = false);

private slots:
    void readyRead();
    void socketError(QAbstractSocket::SocketError error);
    void socketDisconnected();
    void sslErrors(const QList<QSslError> &errors);

private:
    enum class Operation { None, List, GroupRange, Headers, Article, ArticleByMessageId, Post };
    struct Request {
        Operation operation = Operation::None;
        QString group;
        qint64 first = 0;
        qint64 last = 0;
        qint64 number = 0;
        QString messageId;
        QByteArray post;
        QDate from, through;
        bool postRetried = false;
    };
    void requestDatePage(qint64 first);
    qint64 m_pageEnd = 0, m_sampleEnd = 0;
    QVector<ArticleHeader> m_dateMatches;
    void sendCommand(const QByteArray &command, Operation operation);
    void startNextRequest();
    void finishRequest();
    void finishResponse(QList<QByteArray> lines);
    void scheduleRead();
    void failQueuedPosts(const QString &reason);
    void recoverConnection(const QString &reason);
    QSslSocket m_socket;
    QByteArray m_buffer;
    bool m_readScheduled = false;
    bool m_finishingResponse = false;
    quint64 m_connectionGeneration = 0;
    QString m_group;
    QString m_user;
    QString m_password;
    Operation m_operation = Operation::None;
    bool m_tls = false;
    bool m_idleCloseNotified = false;
    bool m_postAwaitingReady = false;
    QByteArray m_pendingPost;
    bool m_awaitingGroupResponse = false;
    bool m_awaitingMultilineStatus = false;
    QList<QByteArray> m_responseLines;
    QByteArray m_pendingAfterGroup;
    Operation m_pendingOperation = Operation::None;
    qint64 m_requestedFirst = 0;
    qint64 m_requestedLast = 0;
    enum class AuthState { None, WaitingForUser, WaitingForPassword };
    AuthState m_authState = AuthState::None;
    QQueue<Request> m_requests;
    Request m_activeRequest;
    bool m_requestActive = false;
    QTimer m_connectionTimer;
    QTimer m_requestTimer;
    QString m_host;
    quint16 m_port = 0;
    QNetworkProxy::ProxyType m_proxyType = QNetworkProxy::NoProxy;
    QString m_proxyHost;
    quint16 m_proxyPort = 0;
    bool m_sessionReady = false;
    bool m_hasConnectionConfig = false;
    bool m_recoveryInProgress = false;
};
