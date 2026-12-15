#pragma once

#include "core/article.h"

#include <QObject>
#include <QNetworkProxy>
#include <QSslSocket>
#include <QVector>
#include <QQueue>
#include <QTimer>

class NntpClient final : public QObject {
    Q_OBJECT
public:
    explicit NntpClient(QObject *parent = nullptr);
    bool isConnected() const { return m_socket.state() == QAbstractSocket::ConnectedState; }
    bool isConnecting() const { return m_socket.state() == QAbstractSocket::ConnectingState || m_socket.state() == QAbstractSocket::HostLookupState; }
    void connectToServer(const QString &host, quint16 port, const QString &user = {}, const QString &password = {}, bool tls = true,
                         QNetworkProxy::ProxyType proxyType = QNetworkProxy::NoProxy, const QString &proxyHost = {}, quint16 proxyPort = 0);
    void listGroups();
    void probeGroup(const QString &group);
    void getHeaders(const QString &group, qint64 first = 0, qint64 last = 0);
    void getArticle(const QString &group, qint64 number);
    void post(const QByteArray &article);

signals:
    void connected();
    void groupsReceived(const QStringList &groups);
    void headersReceived(const QString &group, const QVector<ArticleHeader> &headers);
    void articleReceived(const Article &article);
    void errorOccurred(const QString &message);
    void statusMessage(const QString &message);
    void groupRange(const QString &group, qint64 low, qint64 high);
    void postSucceeded();

private slots:
    void readyRead();
    void socketError(QAbstractSocket::SocketError error);
    void sslErrors(const QList<QSslError> &errors);

private:
    enum class Operation { None, List, GroupRange, Headers, Article, Post };
    struct Request {
        Operation operation = Operation::None;
        QString group;
        qint64 first = 0;
        qint64 last = 0;
        qint64 number = 0;
        QByteArray post;
    };
    void sendCommand(const QByteArray &command, Operation operation);
    void startNextRequest();
    void finishRequest();
    void finishResponse(const QList<QByteArray> &lines);
    QSslSocket m_socket;
    QByteArray m_buffer;
    QString m_group;
    QString m_user;
    QString m_password;
    Operation m_operation = Operation::None;
    bool m_tls = false;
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
    bool m_requestActive = false;
    QTimer m_connectionTimer;
};
