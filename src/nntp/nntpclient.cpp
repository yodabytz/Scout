#include "nntpclient.h"

#include <QLoggingCategory>
#include <QElapsedTimer>
#include <memory>

#include "core/article.h"

Q_LOGGING_CATEGORY(scoutNntpLog, "scout.nntp")

NntpClient::NntpClient(QObject *parent) : QObject(parent)
{
    qCInfo(scoutNntpLog) << "NNTP client created";
    m_connectionTimer.setSingleShot(true);
    m_connectionTimer.setInterval(20000);
    connect(&m_connectionTimer, &QTimer::timeout, this, [this] {
        if (!m_sessionReady) {
            const auto reason = tr("Connection timed out while connecting or signing in.");
            failQueuedPosts(reason);
            m_socket.abort();
            emit errorOccurred(reason);
        }
    });
    m_requestTimer.setSingleShot(true);
    m_requestTimer.setInterval(30000);
    connect(&m_requestTimer, &QTimer::timeout, this, [this] {
        if (!m_requestActive) return;
        qCWarning(scoutNntpLog) << "NNTP request timed out; recovering connection";
        recoverConnection(tr("NNTP request timed out; reconnecting"));
    });
    connect(&m_socket, &QTcpSocket::readyRead, this, &NntpClient::readyRead);
    connect(&m_socket, &QTcpSocket::errorOccurred, this, &NntpClient::socketError);
    connect(&m_socket, &QAbstractSocket::disconnected, this, &NntpClient::socketDisconnected);
    connect(&m_socket, &QSslSocket::sslErrors, this, &NntpClient::sslErrors);
}

NntpClient::~NntpClient()
{
    // QSslSocket can emit disconnected during destruction. Its slots use
    // request state and timers which would already have been destroyed.
    disconnect(&m_socket, nullptr, this, nullptr);
    m_socket.abort();
}

void NntpClient::connectToServer(const QString &host, quint16 port, const QString &user, const QString &password, bool tls,
                                 QNetworkProxy::ProxyType proxyType, const QString &proxyHost, quint16 proxyPort)
{
    qCInfo(scoutNntpLog) << "Connecting" << host << port << "TLS" << tls << "proxy" << proxyType << proxyHost << proxyPort
                         << "usernameConfigured" << !user.trimmed().isEmpty()
                         << "passwordConfigured" << !password.isEmpty();
    ++m_connectionGeneration;
    m_finishingResponse = false;
    m_responseLines.clear();
    m_user = user; m_password = password; m_tls = tls;
    m_host = host; m_port = port; m_proxyType = proxyType; m_proxyHost = proxyHost; m_proxyPort = proxyPort;
    m_hasConnectionConfig = true;
    m_idleCloseNotified = false;
    m_authState = AuthState::None;
    if (!m_recoveryInProgress) {
        failQueuedPosts(tr("Connection replaced. Your draft was kept."));
        m_requests.clear();
    }
    m_sessionReady = false;
    m_requestActive = false;
    m_operation = Operation::None;
    m_awaitingGroupResponse = false;
    m_awaitingMultilineStatus = false;
    m_postAwaitingReady = false;
    m_buffer.clear();
    m_socket.setProxy(proxyType == QNetworkProxy::NoProxy ? QNetworkProxy::NoProxy : QNetworkProxy(proxyType, proxyHost, proxyPort));
    if (proxyType != QNetworkProxy::NoProxy) qCInfo(scoutNntpLog) << "Proxy enabled" << proxyType << proxyHost << proxyPort;
    if (m_socket.state() != QAbstractSocket::UnconnectedState) m_socket.abort();
    if (tls && !QSslSocket::supportsSsl()) {
        qCCritical(scoutNntpLog) << "TLS backend unavailable";
        failQueuedPosts(tr("TLS is unavailable. Your draft was kept."));
        emit errorOccurred(tr("TLS is unavailable: Qt could not load an SSL backend."));
        return;
    }
    if (tls)
        m_socket.connectToHostEncrypted(host, port);
    else
        m_socket.connectToHost(host, port);
    m_connectionTimer.start();
}

std::function<void(NntpClient &)> NntpClient::connectionFactory() const
{
    if (!m_hasConnectionConfig) return {};
    return [host = m_host, port = m_port, user = m_user, password = m_password, tls = m_tls,
            proxy = m_proxyType, proxyHost = m_proxyHost, proxyPort = m_proxyPort](NntpClient &client) {
        client.connectToServer(host, port, user, password, tls, proxy, proxyHost, proxyPort);
    };
}

void NntpClient::disconnectFromServer()
{
    ++m_connectionGeneration;
    failQueuedPosts(tr("Disconnected. Your draft was kept."));
    m_sessionReady = false;
    m_hasConnectionConfig = false;
    m_requestActive = false;
    m_recoveryInProgress = false;
    m_finishingResponse = false;
    m_operation = Operation::None;
    m_authState = AuthState::None;
    m_user.clear();
    m_password.clear();
    m_host.clear();
    m_requests.clear();
    m_activeRequest = {};
    m_responseLines.clear();
    m_buffer.clear();
    m_connectionTimer.stop();
    m_requestTimer.stop();
    m_socket.abort();
}

void NntpClient::scheduleRead()
{
    if (m_readScheduled) return;
    m_readScheduled = true;
    QTimer::singleShot(0, this, [this] {
        m_readScheduled = false;
        readyRead();
    });
}

void NntpClient::readyRead()
{
    if (m_finishingResponse) return;
    const auto incoming = m_socket.bytesAvailable() > 0 ? m_socket.read(256 * 1024) : QByteArray{};
    if (!incoming.isEmpty()) {
        if (m_requestActive) m_requestTimer.start();
        m_buffer += incoming;
    }
    QElapsedTimer budget; budget.start();
    int processed = 0;
    while (true) {
        if (++processed > 256 || budget.elapsed() >= 5) { scheduleRead(); return; }
        const auto end = m_buffer.indexOf("\r\n");
        if (end < 0) {
            if (m_socket.bytesAvailable() > 0) scheduleRead();
            else if (m_requestActive && m_socket.state() == QAbstractSocket::UnconnectedState)
                recoverConnection(tr("NNTP connection closed while retrieving data"));
            return;
        }
        const auto line = m_buffer.left(end);
        m_buffer.remove(0, end + 2);
        if (m_authState != AuthState::None) {
            qCInfo(scoutNntpLog) << "Auth response" << line.left(3);
            if (m_authState == AuthState::WaitingForUser && line.startsWith("381")) {
                m_socket.write("AUTHINFO PASS " + m_password.toUtf8() + "\r\n");
                m_authState = AuthState::WaitingForPassword;
            } else if (m_authState == AuthState::WaitingForPassword &&
                       (line.startsWith("480") || line.startsWith("482"))) {
                // A few NNTP servers/proxies emit an intermediate 480/482
                // while processing AUTHINFO PASS and then deliver the final
                // 281 response. Keep the parser in authentication state;
                // otherwise the following 281 is incorrectly consumed as the
                // response to GROUP, desynchronizing the entire NNTP session.
                qCWarning(scoutNntpLog) << "Intermediate authentication response" << line.left(3);
            } else if (m_authState == AuthState::WaitingForPassword && line.startsWith("281")) {
                m_authState = AuthState::None;
                m_sessionReady = true;
                m_connectionTimer.stop();
                emit connected();
                startNextRequest();
            } else if (line.startsWith("2")) {
                m_authState = AuthState::None;
                m_sessionReady = true;
                m_connectionTimer.stop();
                emit connected();
                startNextRequest();
            } else {
                m_authState = AuthState::None;
                m_connectionTimer.stop();
                failQueuedPosts(tr("Authentication failed. Your draft was kept."));
                m_socket.abort();
                emit errorOccurred(tr("NNTP authentication failed: %1").arg(QString::fromUtf8(line)));
            }
            continue;
        }
        if (m_operation == Operation::Post && m_postAwaitingReady) {
            if (line.startsWith("340")) {
                m_postAwaitingReady = false;
                m_awaitingMultilineStatus = true;
                m_socket.write(m_pendingPost);
                if (!m_pendingPost.endsWith("\r\n")) m_socket.write("\r\n");
                m_socket.write(".\r\n");
                qCInfo(scoutNntpLog) << "POST body sent" << m_pendingPost.size() << "bytes";
            } else if ((line.startsWith("400") || line.startsWith("480") || line.startsWith("482")) && !m_activeRequest.postRetried) {
                recoverConnection(tr("Reconnecting before posting"));
            } else {
                finishRequest();
                emit postFailed(QString::fromUtf8(line));
                m_pendingPost.clear();
                startNextRequest();
            }
            continue;
        }
        if (m_awaitingGroupResponse) {
            qCInfo(scoutNntpLog) << "GROUP response" << line;
            m_awaitingGroupResponse = false;
            if (line.startsWith("211 ")) {
                const auto fields = line.simplified().split(' ');
                bool ok = false;
                const qint64 count = fields.value(1).toLongLong(&ok);
                if (fields.size() >= 4 && ok && count >= 0) emit groupCount(m_group,count);
            }
            if (!line.startsWith("2")) {
                m_pendingAfterGroup.clear(); m_pendingOperation = Operation::None;
                finishRequest();
                emit errorOccurred(QString::fromUtf8(line));
                startNextRequest();
            } else if (m_pendingOperation == Operation::GroupRange) {
                const auto fields = line.simplified().split(' ');
                if (fields.size() >= 4) {
                    emit groupRange(m_group, fields.at(2).toLongLong(), fields.at(3).toLongLong());
                }
                m_pendingAfterGroup.clear();
                m_pendingOperation = Operation::None;
                finishRequest();
                startNextRequest();
            } else if (!m_pendingAfterGroup.isEmpty()) {
                auto command = m_pendingAfterGroup;
                if (m_pendingOperation == Operation::Headers) {
                    const auto fields = line.simplified().split(' ');
                    if (fields.size() >= 4) {
                        const qint64 low = fields.at(2).toLongLong();
                        const qint64 high = fields.at(3).toLongLong();
                        emit groupRange(m_group, low, high);
                        qint64 first = m_requestedFirst > 0 ? m_requestedFirst : (m_requestedLast > 0 ? qMax(low, high - m_requestedLast + 1) : qMax(low, high - 199));
                        // When first == 0, requestedLast is a count (“last N”),
                        // not an article number.  The range must end at the
                        // server's current high-water mark.
                        qint64 last = m_requestedFirst > 0 && m_requestedLast > 0 ? qMin(high, m_requestedLast) : high;
                        first = qMax(first, low);
                        if (m_activeRequest.from.isValid()) {
                            m_pendingAfterGroup.clear();
                            m_pendingOperation = Operation::None;
                            m_dateMatches.clear();
                            m_sampleEnd = high;
                            if (high >= first && high > 0) requestDatePage(first);
                            else {
                                finishRequest();
                                emit dateSampleReceived(m_group, {});
                                startNextRequest();
                            }
                            continue;
                        }
                        if (first > last || high < low) { m_pendingAfterGroup.clear(); m_pendingOperation = Operation::None; finishRequest(); emit headersReceived(m_group, {}); startNextRequest(); continue; }
                        command = "XOVER " + QByteArray::number(first) + "-" + QByteArray::number(last);
                    }
                }
                const auto operation = m_pendingOperation;
                m_pendingAfterGroup.clear(); m_pendingOperation = Operation::None;
                sendCommand(command, operation);
            }
            continue;
        }
        if (m_operation == Operation::None) {
            if (line.startsWith("200") || line.startsWith("201")) {
                if (!m_user.isEmpty()) {
                    m_socket.write("AUTHINFO USER " + m_user.toUtf8() + "\r\n");
                    m_authState = AuthState::WaitingForUser;
                } else {
                    m_sessionReady = true;
                    m_connectionTimer.stop();
                    emit connected();
                    startNextRequest();
                }
            } else if ((m_sessionReady || m_idleCloseNotified) && !m_requestActive && (line.startsWith("400 ") || line.startsWith("205 ") || line=="400" || line=="205")) {
                // A server can announce its idle timeout before closing the socket.
                m_socket.disconnectFromHost();
            } else {
                if (!m_sessionReady) {
                    m_connectionTimer.stop();
                    failQueuedPosts(QString::fromUtf8(line));
                    m_socket.abort();
                }
                emit errorOccurred(QString::fromUtf8(line));
            }
            continue;
        }
        if (m_awaitingMultilineStatus) {
            qCInfo(scoutNntpLog) << "Multiline response status" << line;
            m_awaitingMultilineStatus = false;
            if (!line.startsWith("2") || (m_operation == Operation::Post && !line.startsWith("240"))) {
                m_responseLines.clear();
                if (line.startsWith("423") && m_operation == Operation::Headers && m_activeRequest.from.isValid()) {
                    m_finishingResponse = true;
                    m_requestTimer.stop();
                    finishResponse({});
                    return;
                }
                // Some servers allow the greeting and GROUP command before
                // requiring authentication for ARTICLE/XOVER. Reconnect so
                // the normal greeting/authentication path can run, then retry
                // the request. Never retry POST here: delivery could already
                // have reached the server and must remain user-reconciled.
                if ((line.startsWith("480") || line.startsWith("482")) &&
                    m_activeRequest.operation != Operation::Post &&
                    !m_user.isEmpty()) {
                    qCWarning(scoutNntpLog) << "Server requested authentication; reconnecting and retrying request";
                    recoverConnection(tr("NNTP server requested authentication"));
                } else {
                    const bool posting = m_operation == Operation::Post;
                    finishRequest();
                    if (posting) emit postFailed(QString::fromUtf8(line),!line.startsWith("441") && !line.startsWith("440"));
                    else emit errorOccurred(QString::fromUtf8(line));
                    startNextRequest();
                }
            } else if (m_operation == Operation::Post) {
                finishRequest();
                m_pendingPost.clear();
                emit postSucceeded(extractMessageIds(QString::fromUtf8(line)).value(0));
                startNextRequest();
            }
            continue;
        }
        if (line == ".") {
            qCInfo(scoutNntpLog) << "Multiline response complete; lines" << m_responseLines.size();
            auto lines = std::move(m_responseLines);
            m_responseLines.clear();
            m_finishingResponse = true;
            m_requestTimer.stop();
            finishResponse(std::move(lines));
            return;
        } else {
            // NNTP dot-stuffs a body line beginning with a dot. Restore the
            // original article content before handing it to the codec.
            m_responseLines.append(line.startsWith("..") ? line.mid(1) : line);
        }
    }
}

void NntpClient::socketError(QAbstractSocket::SocketError error)
{
    m_connectionTimer.stop();
    if (m_finishingResponse) return; // A complete response is already buffered.
    if (error == QAbstractSocket::RemoteHostClosedError && (m_socket.bytesAvailable() > 0 || m_buffer.contains("\r\n"))) { scheduleRead(); return; }
    if (error == QAbstractSocket::RemoteHostClosedError && m_sessionReady && !m_requestActive) return;
    qCWarning(scoutNntpLog) << "Socket error" << m_socket.errorString();
    if (m_requestActive) recoverConnection(m_socket.errorString());
    else {
        if (!m_sessionReady) failQueuedPosts(m_socket.errorString());
        emit errorOccurred(m_socket.errorString());
    }
}

void NntpClient::socketDisconnected()
{
    if (!m_sessionReady && !m_requestActive && m_connectionTimer.isActive())
        failQueuedPosts(tr("Disconnected before posting. Your draft was kept."));
    m_connectionTimer.stop();
    const bool idle = m_sessionReady && !m_requestActive && m_requests.isEmpty() && !m_finishingResponse;
    m_sessionReady = false;
    if (idle) {
        m_idleCloseNotified = true;
        emit statusMessage(tr("Notice: the server closed the idle connection."));
    }
    qCInfo(scoutNntpLog) << "NNTP socket disconnected";
    if (!m_finishingResponse && (m_socket.bytesAvailable() > 0 || m_buffer.contains("\r\n"))) { scheduleRead(); return; }
    if (m_requestActive && !m_finishingResponse) recoverConnection(tr("NNTP connection closed while retrieving data"));
}

void NntpClient::sslErrors(const QList<QSslError> &errors)
{
    QStringList messages;
    for (const auto &error : errors) messages << error.errorString();
    qCCritical(scoutNntpLog) << "TLS certificate errors" << messages;
    emit errorOccurred(tr("TLS certificate error: %1").arg(messages.join(QStringLiteral("; "))));
}

void NntpClient::sendCommand(const QByteArray &command, Operation operation)
{
    if (m_socket.state() != QAbstractSocket::ConnectedState) { recoverConnection(tr("NNTP connection is no longer active")); return; }
    m_operation = operation;
    m_responseLines.clear();
    m_awaitingMultilineStatus = true;
    qCInfo(scoutNntpLog) << "Sending command" << command;
    m_socket.write(command + "\r\n");
    m_requestTimer.start();
}

void NntpClient::startNextRequest()
{
    if (m_finishingResponse || m_requestActive || m_requests.isEmpty()) return;
    if (m_socket.state() != QAbstractSocket::ConnectedState) {
        if (m_hasConnectionConfig && !m_connectionTimer.isActive() && !isConnecting()) {
            m_recoveryInProgress = true;
            connectToServer(m_host, m_port, m_user, m_password, m_tls, m_proxyType, m_proxyHost, m_proxyPort);
        }
        return;
    }
    if (!m_sessionReady) return;
    m_recoveryInProgress = false;
    const Request request = m_requests.dequeue();
    m_activeRequest = request;
    m_requestActive = true;
    if (request.operation == Operation::List) {
        sendCommand("LIST ACTIVE", Operation::List);
    } else if (request.operation == Operation::Post) {
        m_operation = Operation::Post;
        m_pendingPost = request.post;
        m_postAwaitingReady = true;
        m_awaitingMultilineStatus = false;
        qCInfo(scoutNntpLog) << "Requesting POST permission" << request.post.size() << "bytes";
        m_socket.write("POST\r\n");
        m_requestTimer.start();
    } else if (request.operation == Operation::ArticleByMessageId) {
        m_group = request.group;
        m_requestedFirst = 0; m_requestedLast = 0;
        sendCommand("ARTICLE " + request.messageId.toUtf8(), Operation::ArticleByMessageId);
    } else {
        m_group = request.group;
        m_requestedFirst = request.first; m_requestedLast = request.last;
        m_pendingAfterGroup = request.operation == Operation::Headers
            ? "XOVER " + QByteArray::number(request.first) + "-" + QByteArray::number(request.last)
            : "ARTICLE " + QByteArray::number(request.number);
        if (request.operation == Operation::GroupRange) m_pendingAfterGroup.clear();
        m_pendingOperation = request.operation;
        m_awaitingGroupResponse = true;
        m_socket.write("GROUP " + request.group.toUtf8() + "\r\n");
        qCInfo(scoutNntpLog) << "Selecting group" << request.group << "for operation" << static_cast<int>(request.operation);
        m_requestTimer.start();
    }
}

void NntpClient::finishRequest()
{
    m_requestTimer.stop();
    m_operation = Operation::None;
    m_awaitingGroupResponse = false;
    m_awaitingMultilineStatus = false;
    m_postAwaitingReady = false;
    m_requestActive = false;
}

void NntpClient::recoverConnection(const QString &reason)
{
    if (m_recoveryInProgress) return;
    m_recoveryInProgress = true;
    qCWarning(scoutNntpLog) << reason;
    QString postFailure;
    bool uncertain = false;
    if (m_requestActive) {
        if (m_activeRequest.operation == Operation::Post && (!m_postAwaitingReady || m_activeRequest.postRetried)) {
            uncertain = !m_postAwaitingReady;
            postFailure = m_postAwaitingReady ? tr("Could not reconnect to post. Your draft was kept.")
                : tr("Connection lost after sending the article. Delivery is uncertain. Your draft was kept.");
            finishRequest();
        } else {
            if (m_activeRequest.operation == Operation::Post) m_activeRequest.postRetried = true;
            m_requests.prepend(m_activeRequest);
            finishRequest();
        }
    }
    m_socket.abort();
    if (!m_hasConnectionConfig || m_requests.isEmpty()) {
        m_recoveryInProgress = false;
        emit errorOccurred(postFailure.isEmpty() ? reason : postFailure);
        if (!postFailure.isEmpty()) emit postFailed(postFailure,uncertain);
        return;
    }
    if (!postFailure.isEmpty()) emit postFailed(postFailure,uncertain);
    emit statusMessage(tr("NNTP connection lost; reconnecting…"));
    QTimer::singleShot(150, this, [this, generation = m_connectionGeneration] {
        if (generation != m_connectionGeneration) return;
        if (!m_requests.isEmpty()) {
            connectToServer(m_host, m_port, m_user, m_password, m_tls, m_proxyType, m_proxyHost, m_proxyPort);
        } else {
            m_recoveryInProgress = false;
        }
    });
}

void NntpClient::listGroups()
{
    m_requests.enqueue(Request{Operation::List});
    startNextRequest();
}

void NntpClient::probeGroup(const QString &group)
{
    m_requests.enqueue(Request{Operation::GroupRange, group});
    startNextRequest();
}

void NntpClient::getHeaders(const QString &group, qint64 first, qint64 last)
{
    m_requests.enqueue(Request{Operation::Headers, group, first, last});
    startNextRequest();
}

void NntpClient::sampleHeadersByDate(const QString &group, QDate from, QDate through)
{
    if (!from.isValid() || !through.isValid() || through < from) return;
    Request request{Operation::Headers, group, 1};
    request.from = from;
    request.through = through;
    m_requests.enqueue(request);
    startNextRequest();
}

void NntpClient::requestDatePage(qint64 first)
{
    m_pageEnd = first + qMin<qint64>(4095, m_sampleEnd - first);
    sendCommand("XOVER " + QByteArray::number(first) + "-" + QByteArray::number(m_pageEnd), Operation::Headers);
}

void NntpClient::getArticle(const QString &group, qint64 number)
{
    m_requests.enqueue(Request{Operation::Article, group, 0, 0, number});
    startNextRequest();
}

void NntpClient::getArticleByMessageId(const QString &group, const QString &messageId)
{
    const auto normalized = normalizeMessageId(messageId);
    if (!isValidMessageId(normalized)) {
        emit errorOccurred(tr("Invalid Message-ID."));
        return;
    }
    m_requests.enqueue(Request{Operation::ArticleByMessageId, group, 0, 0, 0, normalized});
    startNextRequest();
}

void NntpClient::failQueuedPosts(const QString &reason)
{
    const auto removed = m_requests.removeIf([](const Request &r) { return r.operation == Operation::Post; });
    if (removed || (m_requestActive && m_activeRequest.operation == Operation::Post)) emit postFailed(reason,m_requestActive && m_activeRequest.operation==Operation::Post && !m_postAwaitingReady);
}

void NntpClient::post(const QByteArray &article)
{
    if (!m_hasConnectionConfig) { emit postFailed(tr("Configure a server before posting.")); return; }
    m_requests.prepend(Request{Operation::Post, {}, 0, 0, 0, {}, article});
    startNextRequest();
}

void NntpClient::finishResponse(QList<QByteArray> lines)
{
    // Parse bounded batches without nested processEvents(). UI input, repaint
    // and socket timers remain live even for a very large overview response.
    struct Response {
        QList<QByteArray> lines;
        qsizetype index = 0;
        QStringList groups;
        QHash<QString,qint64> counts;
        QVector<ArticleHeader> headers;
        Article article;
        bool inBody = false;
        int invalid = 0;
    };
    auto response = std::make_shared<Response>();
    response->lines = std::move(lines);
    const auto operation = m_operation;
    const auto group = m_group;
    const auto generation = m_connectionGeneration;
    auto *pump = new QTimer(this);
    pump->setInterval(0);
    connect(pump, &QTimer::timeout, this, [this, pump, response, operation, group, generation] {
        if (generation != m_connectionGeneration) { pump->stop(); pump->deleteLater(); return; }
        QElapsedTimer budget; budget.start();
        int processed = 0;
        while (response->index < response->lines.size() && processed++ < 256 && budget.elapsed() < 5) {
            const auto &line = response->lines.at(response->index++);
            if (operation == Operation::List) {
                const auto fields = line.simplified().split(' ');
                const auto groupName = QString::fromUtf8(fields.value(0));
                response->groups << groupName;
                bool highValid=false, lowValid=false;
                const qint64 high = fields.value(1).toLongLong(&highValid);
                const qint64 low = fields.value(2).toLongLong(&lowValid);
                if (highValid && lowValid && high>=0 && low>=0 && !groupName.isEmpty())
                    response->counts.insert(groupName, high ? qMax<qint64>(0,high-qMax<qint64>(1,low)+1) : 0);
            } else if (operation == Operation::Headers) {
                const auto header = parseOverviewLine(line);
                if (header.number == 0) ++response->invalid;
                else if (m_activeRequest.from.isValid()) {
                    const QDate day = header.date.toLocalTime().date();
                    if (day >= m_activeRequest.from && day <= m_activeRequest.through) m_dateMatches.append(header);
                } else response->headers.append(header);
            } else if (operation == Operation::Article || operation == Operation::ArticleByMessageId) {
                if (!response->inBody && line.isEmpty()) response->inBody = true;
                else if (response->inBody) { response->article.body += line; response->article.body += "\r\n"; }
                else response->article.rawHeaders << QString::fromUtf8(line);
            }
        }
        if (response->index < response->lines.size()) return;
        pump->stop(); pump->deleteLater();
        if (operation == Operation::Article || operation == Operation::ArticleByMessageId) {
            for (const auto &header : response->article.rawHeaders) {
                const auto separator = header.indexOf(':');
                if (separator < 0) continue;
                const auto name = header.left(separator).toLower();
                const auto value = header.mid(separator + 1).trimmed();
                const auto decodedValue = decodeHeaderValue(value.toUtf8());
                if (name == "subject") response->article.header.subject = decodedValue;
                else if (name == "from") response->article.header.author = decodedValue;
                else if (name == "message-id") response->article.header.messageId = value;
                else if (name == "references") response->article.header.references = value;
            }
        }
        const bool dateSample = operation == Operation::Headers && m_activeRequest.from.isValid();
        if (dateSample && m_pageEnd < m_sampleEnd) {
            m_finishingResponse = false;
            requestDatePage(m_pageEnd + 1);
            return;
        }
        finishRequest();
        // Keep subsequent requests paused while the receiver handles this one.
        if (operation == Operation::List) { emit directoryCounts(response->counts); emit groupsReceived(response->groups); }
        else if (dateSample) { emit dateSampleReceived(group, m_dateMatches); m_dateMatches.clear(); }
        else if (operation == Operation::Headers) emit headersReceived(group, response->headers);
        else if (operation == Operation::Article || operation == Operation::ArticleByMessageId) emit articleReceived(response->article);
        if (generation != m_connectionGeneration) return;
        m_finishingResponse = false;
        startNextRequest();
        if (!m_buffer.isEmpty() || m_socket.bytesAvailable() > 0) scheduleRead();
    });
    pump->start();
}
