#include "ChatClient.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QJsonObject>
#include <QSslCertificate>
#include <QSslConfiguration>

ChatClient::ChatClient(QObject* parent)
    : QObject(parent)
{
    connect(&m_socket, &QSslSocket::encrypted, this, [this] {
        emit connected();
        if (m_loginPending) {
            // Credentials are sent only after TLS encryption is established.
        }
    });
    connect(&m_socket, &QSslSocket::readyRead, this, &ChatClient::readFrames);
    connect(&m_socket, &QSslSocket::sslErrors, this,
            [this](const QList<QSslError>& errors) {
                QStringList details;
                for (const auto& error : errors) details.append(error.errorString());
                m_socket.abort();
                emit connectionError(details.join(QStringLiteral("; ")));
            });
    connect(&m_socket, &QSslSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError) {
                if (m_socket.state() == QAbstractSocket::UnconnectedState)
                    emit connectionError(m_socket.errorString());
            });
    connect(&m_socket, &QSslSocket::disconnected, this, [this] {
        m_userId.clear();
        m_onlineUsers.clear();
        m_administrator = false;
        m_loginPending = false;
        emit presenceUpdated(m_onlineUsers);
    });
}

void ChatClient::connectToServer(const QString& host, quint16 port,
                                 const QString& caCertificatePath)
{
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();

    QList<QSslCertificate> authorities;
    if (!caCertificatePath.trimmed().isEmpty()) {
        authorities = QSslCertificate::fromPath(caCertificatePath, QSsl::Pem);
        if (authorities.isEmpty()) {
            emit connectionError(tr("Il certificato CA non è leggibile."));
            return;
        }
    } else {
        emit connectionError(tr("Selezionare il certificato CA del server per verificare la connessione TLS."));
        return;
    }

    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    config.setCaCertificates(authorities);
    config.setPeerVerifyMode(QSslSocket::VerifyPeer);
    m_socket.setSslConfiguration(config);
    m_socket.connectToHostEncrypted(host.trimmed(), port);
}

void ChatClient::login(const QString& username, const QString& password)
{
    if (!m_socket.isEncrypted()) {
        emit loginCompleted(false, {}, false, tr("Connessione TLS non attiva."));
        return;
    }
    m_loginPending = true;
    sendJson({{QStringLiteral("type"), QStringLiteral("login")},
              {QStringLiteral("username"), username.trimmed()},
              {QStringLiteral("password"), password}});
}

void ChatClient::sendPrivateMessage(const QString& recipientId, const QString& body)
{
    if (!isConnected() || recipientId.trimmed().isEmpty() || body.trimmed().isEmpty())
        return;
    sendJson({{QStringLiteral("type"), QStringLiteral("student_message")},
              {QStringLiteral("recipient_id"), recipientId.trimmed()},
              {QStringLiteral("message_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
              {QStringLiteral("body"), body}});
}

void ChatClient::createGroup(const QString& name)
{
    if (!isConnected() || name.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_create")},
              {QStringLiteral("name"), name.trimmed()}});
}

void ChatClient::inviteGroupMember(const QString& groupId, const QString& memberId)
{
    if (!isConnected() || groupId.trimmed().isEmpty() || memberId.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_invite")},
              {QStringLiteral("group_id"), groupId.trimmed()},
              {QStringLiteral("member_id"), memberId.trimmed()}});
}

void ChatClient::acceptGroupInvitation(const QString& groupId)
{
    if (!isConnected() || groupId.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_invite_accept")},
              {QStringLiteral("group_id"), groupId.trimmed()}});
}

void ChatClient::declineGroupInvitation(const QString& groupId)
{
    if (!isConnected() || groupId.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_invite_decline")},
              {QStringLiteral("group_id"), groupId.trimmed()}});
}

void ChatClient::leaveGroup(const QString& groupId)
{
    if (!isConnected() || groupId.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_leave")},
              {QStringLiteral("group_id"), groupId.trimmed()}});
}

void ChatClient::deleteGroup(const QString& groupId)
{
    if (!isConnected() || groupId.trimmed().isEmpty()) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_delete")},
              {QStringLiteral("group_id"), groupId.trimmed()}});
}

void ChatClient::sendGroupMessage(const QString& groupId, const QString& body)
{
    if (!isConnected() || groupId.trimmed().isEmpty() || body.trimmed().isEmpty()
        || body.size() > 4096) return;
    sendJson({{QStringLiteral("type"), QStringLiteral("group_message")},
              {QStringLiteral("group_id"), groupId.trimmed()},
              {QStringLiteral("message_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
              {QStringLiteral("body"), body}});
}

void ChatClient::sendAdminCommand(const QString& command, const QJsonObject& payload)
{
    if (!isConnected() || !m_administrator)
        return;
    QJsonObject request = payload;
    request.insert(QStringLiteral("type"), command);
    sendJson(request);
}

void ChatClient::disconnectFromServer()
{
    m_socket.disconnectFromHost();
}

bool ChatClient::isConnected() const noexcept { return m_socket.isEncrypted() && !m_userId.isEmpty(); }
bool ChatClient::isAdministrator() const noexcept { return m_administrator; }
QString ChatClient::userId() const { return m_userId; }
QStringList ChatClient::onlineUsers() const { return m_onlineUsers; }

void ChatClient::sendJson(const QJsonObject& object)
{
    if (m_socket.isEncrypted())
        m_socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
}

void ChatClient::readFrames()
{
    m_buffer.append(m_socket.readAll());
    if (m_buffer.size() > MaxFrameLength && !m_buffer.contains('\n')) {
        m_socket.abort();
        emit connectionError(tr("Frame di rete troppo grande."));
        return;
    }

    while (true) {
        const qsizetype newline = m_buffer.indexOf('\n');
        if (newline < 0) return;
        if (newline > MaxFrameLength) {
            m_socket.abort();
            emit connectionError(tr("Frame di rete troppo grande."));
            return;
        }
        const QByteArray frame = m_buffer.left(newline).trimmed();
        m_buffer.remove(0, newline + 1);
        const QJsonDocument doc = QJsonDocument::fromJson(frame);
        if (!doc.isObject()) {
            emit connectionError(tr("Risposta del server non valida."));
            continue;
        }
        const QJsonObject obj = doc.object();
        const QString type = obj.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("login_result")) {
            const bool ok = obj.value(QStringLiteral("ok")).toBool();
            m_userId = ok ? obj.value(QStringLiteral("user_id")).toString() : QString();
            m_administrator = ok && obj.value(QStringLiteral("role")).toString() == QStringLiteral("teacher");
            m_loginPending = false;
            emit loginCompleted(ok, m_userId, m_administrator,
                                ok ? QString() : tr("Credenziali non valide o accesso negato."));
        } else if (type == QStringLiteral("presence_snapshot")) {
            m_onlineUsers.clear();
            const QJsonArray users = obj.value(QStringLiteral("online_users")).toArray();
            for (const QJsonValue& value : users) {
                const QString id = value.toString().trimmed();
                if (!id.isEmpty() && !m_onlineUsers.contains(id)) m_onlineUsers.append(id);
            }
            emit presenceUpdated(m_onlineUsers);
        } else if (type == QStringLiteral("presence_changed")) {
            const QString id = obj.value(QStringLiteral("user_id")).toString().trimmed();
            if (!id.isEmpty()) {
                if (obj.value(QStringLiteral("online")).toBool()) {
                    if (!m_onlineUsers.contains(id)) m_onlineUsers.append(id);
                } else {
                    m_onlineUsers.removeAll(id);
                }
                m_onlineUsers.sort(Qt::CaseInsensitive);
                emit presenceUpdated(m_onlineUsers);
            }
        } else if (type == QStringLiteral("student_message")) {
            emit messageReceived(obj.value(QStringLiteral("sender_id")).toString(),
                                 obj.value(QStringLiteral("body")).toString());
        } else if (type == QStringLiteral("message_result")) {
            emit operationCompleted(QStringLiteral("message"),
                                    obj.value(QStringLiteral("status")).toString() == QStringLiteral("delivered"),
                                    obj.value(QStringLiteral("status")).toString());
        } else if (type == QStringLiteral("group_snapshot")) {
            QStringList ids;
            const QJsonArray values = obj.value(QStringLiteral("group_ids")).toArray();
            for (const QJsonValue& value : values) {
                const QString id = value.toString().trimmed();
                if (!id.isEmpty() && !ids.contains(id)) ids.append(id);
            }
            emit groupSnapshotReceived(ids);
        } else if (type == QStringLiteral("pending_group_invitations")) {
            const QJsonArray values = obj.value(QStringLiteral("invitations")).toArray();
            for (const QJsonValue& value : values) {
                const QJsonObject invitation = value.toObject();
                emit groupInvitationReceived(invitation.value(QStringLiteral("group_id")).toString(),
                                             invitation.value(QStringLiteral("owner_id")).toString());
            }
        } else if (type == QStringLiteral("group_member_added")) {
            emit groupMemberAdded(obj.value(QStringLiteral("group_id")).toString(),
                                  obj.value(QStringLiteral("member_id")).toString());
        } else if (type == QStringLiteral("group_result")) {
            QStringList members;
            const QJsonArray values = obj.value(QStringLiteral("members")).toArray();
            for (const QJsonValue& value : values) {
                const QString id = value.toString().trimmed();
                if (!id.isEmpty() && !members.contains(id)) members.append(id);
            }
            emit groupOperationCompleted(obj.value(QStringLiteral("operation")).toString(),
                                         obj.value(QStringLiteral("ok")).toBool(),
                                         obj.value(QStringLiteral("detail")).toString(),
                                         obj.value(QStringLiteral("group_id")).toString(),
                                         members);
        } else if (type == QStringLiteral("group_message")) {
            emit groupMessageReceived(obj.value(QStringLiteral("group_id")).toString(),
                                      obj.value(QStringLiteral("sender_id")).toString(),
                                      obj.value(QStringLiteral("body")).toString());
        } else if (type == QStringLiteral("group_invitation")) {
            emit groupInvitationReceived(obj.value(QStringLiteral("group_id")).toString(),
                                         obj.value(QStringLiteral("owner_id")).toString());
        } else if (type == QStringLiteral("admin_groups_snapshot")) {
            emit administratorGroupsReceived(obj.value(QStringLiteral("groups")).toArray());
        } else if (type == QStringLiteral("group_removed_from_user")) {
            emit groupRemovedByAdministrator(obj.value(QStringLiteral("group_id")).toString());
        } else if (type == QStringLiteral("admin_result")) {
            emit operationCompleted(obj.value(QStringLiteral("operation")).toString(),
                                    obj.value(QStringLiteral("ok")).toBool(),
                                    obj.value(QStringLiteral("detail")).toString());
        } else if (type == QStringLiteral("error")) {
            emit connectionError(obj.value(QStringLiteral("reason")).toString());
        }
    }
}
