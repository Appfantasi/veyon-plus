#include "ChatNetworkServer.h"

#include "common/ChatMessage.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSslKey>
#include <QSslSocket>

ChatNetworkServer::ChatNetworkServer(ChatPolicy* policy, QObject* parent)
    : QTcpServer(parent), m_policy(policy)
{
    m_router.setPolicy(m_policy);
}

void ChatNetworkServer::setAuthenticator(Authenticator authenticator)
{
    m_authenticator = std::move(authenticator);
}

void ChatNetworkServer::setTlsConfiguration(const QSslConfiguration& configuration)
{
    m_tlsConfiguration = configuration;
}

bool ChatNetworkServer::start(const QHostAddress& address, quint16 port)
{
    if (!m_policy || !m_authenticator || m_tlsConfiguration.localCertificate().isNull()
        || m_tlsConfiguration.privateKey().isNull()) {
        return false;
    }
    return listen(address, port);
}

void ChatNetworkServer::stop()
{
    close();
    const auto sockets = m_buffers.keys();
    for (QSslSocket* socket : sockets) {
        disconnectSession(socket);
        socket->disconnectFromHost();
        socket->deleteLater();
    }
}

void ChatNetworkServer::incomingConnection(qintptr socketDescriptor)
{
    auto* socket = new QSslSocket(this);
    if (!socket->setSocketDescriptor(socketDescriptor)) {
        socket->deleteLater();
        return;
    }

    socket->setSslConfiguration(m_tlsConfiguration);
    m_buffers.insert(socket, {});
    connect(socket, &QSslSocket::encrypted, this,
            [this, socket] { handleEncrypted(socket); });
    connect(socket, &QSslSocket::readyRead, this,
            [this, socket] { if (socket->isEncrypted()) readFrames(socket); });
    connect(socket, &QSslSocket::disconnected, this,
            [this, socket] {
                disconnectSession(socket);
                m_buffers.remove(socket);
                socket->deleteLater();
            });
    connect(socket, &QSslSocket::sslErrors, this,
            [socket](const QList<QSslError>&) { socket->abort(); });

    socket->startServerEncryption();
}

void ChatNetworkServer::handleEncrypted(QSslSocket* socket)
{
    if (socket->bytesAvailable() > 0) {
        readFrames(socket);
    }
}

void ChatNetworkServer::readFrames(QSslSocket* socket)
{
    auto it = m_buffers.find(socket);
    if (it == m_buffers.end()) {
        return;
    }
    it.value().append(socket->readAll());
    if (it.value().size() > MaxFrameLength && !it.value().contains('\n')) {
        socket->abort();
        return;
    }

    while (true) {
        const qsizetype newline = it.value().indexOf('\n');
        if (newline < 0) {
            if (it.value().size() > MaxFrameLength) {
                socket->abort();
            }
            return;
        }
        if (newline > MaxFrameLength) {
            socket->abort();
            return;
        }
        const QByteArray frame = it.value().left(newline).trimmed();
        it.value().remove(0, newline + 1);
        if (!frame.isEmpty()) {
            handleFrame(socket, frame);
            if (!socket->isOpen()) {
                return;
            }
        }
    }
}

void ChatNetworkServer::handleFrame(QSslSocket* socket, const QByteArray& frame)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(frame, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("error")},
                          {QStringLiteral("reason"), QStringLiteral("invalid_json")}});
        socket->disconnectFromHost();
        return;
    }

    const QJsonObject object = document.object();
    const QString type = object.value(QStringLiteral("type")).toString();

    if (!m_sessions.contains(socket)) {
        if (type != QStringLiteral("login")) {
            socket->disconnectFromHost();
            return;
        }
        const QString username = object.value(QStringLiteral("username")).toString().trimmed();
        const QString password = object.value(QStringLiteral("password")).toString();
        if (username.isEmpty() || password.isEmpty() || username.size() > 128
            || password.size() > 1024) {
            sendJson(socket, {{QStringLiteral("type"), QStringLiteral("login_result")},
                              {QStringLiteral("ok"), false}});
            socket->disconnectFromHost();
            return;
        }
        const QString userId = m_authenticator(username, password);
        if (userId.trimmed().isEmpty()) {
            sendJson(socket, {{QStringLiteral("type"), QStringLiteral("login_result")},
                              {QStringLiteral("ok"), false}});
            socket->disconnectFromHost();
            return;
        }

        // A single active session per account prevents ambiguous delivery.
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
            if (it.value() == userId) {
                sendJson(socket, {{QStringLiteral("type"), QStringLiteral("login_result")},
                                  {QStringLiteral("ok"), false}});
                socket->disconnectFromHost();
                return;
            }
        }
        m_sessions.insert(socket, userId);
        m_router.registerSession(userId, [this, socket](const ChatMessage& message) {
            if (socket->isOpen() && socket->isEncrypted()) {
                QJsonObject outgoing = message.toJson();
                outgoing.insert(QStringLiteral("type"), QStringLiteral("student_message"));
                sendJson(socket, outgoing);
            }
        });
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("login_result")},
                          {QStringLiteral("ok"), true},
                          {QStringLiteral("user_id"), userId}});
        return;
    }

    if (type == QStringLiteral("student_message")) {
        const QString userId = m_sessions.value(socket);
        const QString recipient = object.value(QStringLiteral("recipient_id")).toString();
        const QString messageId = object.value(QStringLiteral("message_id")).toString();
        const QString body = object.value(QStringLiteral("body")).toString();
        const ChatRouter::Result result =
            m_router.routeStudentMessage(userId, recipient, messageId, body);

        QString status;
        switch (result) {
        case ChatRouter::Result::Delivered: status = QStringLiteral("delivered"); break;
        case ChatRouter::Result::RecipientOffline: status = QStringLiteral("recipient_offline"); break;
        case ChatRouter::Result::NotAuthorized: status = QStringLiteral("not_authorized"); break;
        case ChatRouter::Result::InvalidMessage: status = QStringLiteral("invalid_message"); break;
        case ChatRouter::Result::SenderNotAuthenticated: status = QStringLiteral("not_authenticated"); break;
        }
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("message_result")},
                          {QStringLiteral("message_id"), messageId},
                          {QStringLiteral("status"), status}});
        return;
    }

    sendJson(socket, {{QStringLiteral("type"), QStringLiteral("error")},
                      {QStringLiteral("reason"), QStringLiteral("unsupported_type")}});
}

void ChatNetworkServer::sendJson(QSslSocket* socket, const QJsonObject& object)
{
    if (socket && socket->isOpen() && socket->isEncrypted()) {
        socket->write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
    }
}

void ChatNetworkServer::disconnectSession(QSslSocket* socket)
{
    const QString userId = m_sessions.take(socket);
    if (!userId.isEmpty()) {
        m_router.unregisterSession(userId);
    }
}
