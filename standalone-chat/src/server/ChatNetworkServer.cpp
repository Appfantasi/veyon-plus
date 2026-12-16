#include "ChatNetworkServer.h"

#include "common/ChatMessage.h"
#include "ChatGroupStore.h"

#include <QJsonArray>
#include <QStandardPaths>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslKey>
#include <QSslSocket>
#include <QDebug>

ChatNetworkServer::ChatNetworkServer(ChatPolicy* policy, QObject* parent)
    : QTcpServer(parent), m_policy(policy), m_groups(policy)
{
    m_router.setPolicy(m_policy);
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDir.isEmpty()) {
        qCritical().noquote() << "LAN Chat: impossibile determinare la cartella dati dell'applicazione.";
        return;
    }
    if (!QDir().mkpath(dataDir)) {
        qCritical().noquote() << "LAN Chat: impossibile creare la cartella dati:" << dataDir;
        return;
    }
    const QString databasePath = dataDir + QStringLiteral("/lan-chat-groups.sqlite");
    if (!m_groups.openDatabase(databasePath)) {
        qCritical().noquote() << "LAN Chat: apertura database SQLite non riuscita:"
                              << m_groups.databaseError() << "| percorso:" << databasePath;
    } else {
        qInfo().noquote() << "LAN Chat: database gruppi pronto:" << databasePath;
    }

    const QString policyDatabase = dataDir + QStringLiteral("/lan-chat-policy.sqlite");
    if (m_policyStore.openDatabase(policyDatabase) && m_policyStore.load(m_policy)) {
        m_policyStoreReady = true;
        qInfo().noquote() << "LAN Chat: policy persistente pronta:" << policyDatabase;
    } else {
        qCritical().noquote() << "LAN Chat: caricamento policy persistente non riuscito:"
                              << m_policyStore.databaseError() << "| percorso:" << policyDatabase;
    }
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
    if (!m_policy) {
        qCritical() << "LAN Chat: avvio rifiutato: ChatPolicy non configurata.";
        return false;
    }
    if (!m_groups.databaseReady()) {
        qCritical().noquote() << "LAN Chat: avvio rifiutato: database gruppi non disponibile:"
                              << m_groups.databaseError();
        return false;
    }
    if (!m_policyStoreReady) {
        qCritical().noquote() << "LAN Chat: avvio rifiutato: database policy non disponibile:"
                              << m_policyStore.databaseError();
        return false;
    }
    if (!m_authenticator) {
        qCritical() << "LAN Chat: avvio rifiutato: autenticatore account non configurato.";
        return false;
    }
    if (m_tlsConfiguration.localCertificate().isNull()
        || m_tlsConfiguration.privateKey().isNull()) {
        qCritical() << "LAN Chat: avvio rifiutato: certificato TLS o chiave privata mancanti.";
        return false;
    }
    if (!listen(address, port)) {
        qCritical().noquote() << "LAN Chat: impossibile aprire il listener:"
                              << errorString() << "| indirizzo:" << address.toString()
                              << "| porta:" << port;
        return false;
    }
    qInfo().noquote() << "LAN Chat: listener TLS attivo su" << serverAddress().toString()
                      << ":" << serverPort();
    return true;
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
        const AuthResult auth = m_authenticator(username, password);
        const QString userId = auth.userId;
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
        m_administrators.insert(socket, auth.administrator);
        m_router.registerSession(userId, [this, socket](const ChatMessage& message) {
            if (socket->isOpen() && socket->isEncrypted()) {
                QJsonObject outgoing = message.toJson();
                outgoing.insert(QStringLiteral("type"), QStringLiteral("student_message"));
                sendJson(socket, outgoing);
            }
        });
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("login_result")},
                          {QStringLiteral("ok"), true},
                          {QStringLiteral("user_id"), userId},
                          {QStringLiteral("role"), auth.administrator ? QStringLiteral("teacher") : QStringLiteral("student")}});

        QJsonArray onlineUsers;
        for (const QString& onlineId : m_router.onlineUserIds()) {
            onlineUsers.append(onlineId);
        }
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("presence_snapshot")},
                          {QStringLiteral("online_users"), onlineUsers}});
        QJsonArray groupIds;
        for (const QString& id : m_groups.groupIdsForUser(userId)) groupIds.append(id);
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("group_snapshot")},
                          {QStringLiteral("group_ids"), groupIds}});
        QJsonArray pendingInvitations;
        for (const QString& id : m_groups.pendingInvitationsForUser(userId)) {
            pendingInvitations.append(QJsonObject{
                {QStringLiteral("group_id"), id},
                {QStringLiteral("owner_id"), m_groups.ownerId(id)}});
        }
        sendJson(socket, {{QStringLiteral("type"), QStringLiteral("pending_group_invitations")},
                          {QStringLiteral("invitations"), pendingInvitations}});
        const QJsonObject joined{{QStringLiteral("type"), QStringLiteral("presence_changed")},
                                 {QStringLiteral("user_id"), userId},
                                 {QStringLiteral("online"), true}};
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
            if (it.key() != socket) {
                sendJson(it.key(), joined);
            }
        }
        return;
    }

    if (type.startsWith(QStringLiteral("admin_"))) {
        const auto reply = [this, socket, type](bool ok, const QString& detail) {
            sendJson(socket, {{QStringLiteral("type"), QStringLiteral("admin_result")},
                              {QStringLiteral("operation"), type},
                              {QStringLiteral("ok"), ok},
                              {QStringLiteral("detail"), detail}});
        };
        if (!m_administrators.value(socket, false)) { reply(false, QStringLiteral("teacher_only")); return; }
        const auto persistPolicyChange = [this](const QJsonObject& previous) {
            if (m_policyStore.save(*m_policy)) return true;
            QString ignored;
            m_policy->fromJson(previous, &ignored);
            return false;
        };
        if (type == QStringLiteral("admin_policy_set")) {
            const QString mode = object.value(QStringLiteral("mode")).toString();
            if (mode != QStringLiteral("free") && mode != QStringLiteral("controlled")
                && mode != QStringLiteral("blocked")) {
                reply(false, QStringLiteral("invalid_mode")); return;
            }
            const QJsonObject previous = m_policy->toJson();
            if (mode == QStringLiteral("free")) m_policy->setMode(ChatPolicy::Mode::Free);
            else if (mode == QStringLiteral("controlled")) m_policy->setMode(ChatPolicy::Mode::Controlled);
            else m_policy->setMode(ChatPolicy::Mode::Blocked);
            if (!persistPolicyChange(previous)) {
                reply(false, QStringLiteral("policy_persistence_failed")); return;
            }
            reply(true, QStringLiteral("mode_updated"));
        } else if (type == QStringLiteral("admin_pair_allow") || type == QStringLiteral("admin_pair_revoke") || type == QStringLiteral("admin_pair_deny")) {
            const QString first = object.value(QStringLiteral("first_user_id")).toString().trimmed();
            const QString second = object.value(QStringLiteral("second_user_id")).toString().trimmed();
            if (first.isEmpty() || second.isEmpty() || first == second) { reply(false, QStringLiteral("invalid_pair")); return; }
            const QJsonObject previous = m_policy->toJson();
            if (type == QStringLiteral("admin_pair_allow")) m_policy->allowPair(first, second);
            else if (type == QStringLiteral("admin_pair_deny")) m_policy->denyPair(first, second);
            else m_policy->revokePair(first, second);
            if (!persistPolicyChange(previous)) {
                reply(false, QStringLiteral("policy_persistence_failed")); return;
            }
            reply(true, QStringLiteral("pair_updated"));
        } else if (type == QStringLiteral("admin_user_block") || type == QStringLiteral("admin_user_unblock")) {
            const QString userId = object.value(QStringLiteral("user_id")).toString().trimmed();
            if (userId.isEmpty()) { reply(false, QStringLiteral("invalid_user")); return; }
            const QJsonObject previous = m_policy->toJson();
            if (type == QStringLiteral("admin_user_block")) m_policy->blockUser(userId);
            else m_policy->unblockUser(userId);
            if (!persistPolicyChange(previous)) {
                reply(false, QStringLiteral("policy_persistence_failed")); return;
            }
            reply(true, QStringLiteral("user_updated"));
        } else if (type == QStringLiteral("admin_groups_list")) {
            QJsonArray groups;
            for (const auto& group : m_groups.allGroups()) {
                QJsonArray members;
                for (const QString& member : m_groups.memberIds(group.id)) members.append(member);
                groups.append(QJsonObject{{QStringLiteral("group_id"), group.id},
                    {QStringLiteral("name"), group.name}, {QStringLiteral("owner_id"), group.ownerId},
                    {QStringLiteral("members"), members}});
            }
            sendJson(socket, {{QStringLiteral("type"), QStringLiteral("admin_groups_snapshot")},
                              {QStringLiteral("groups"), groups}});
            reply(true, QStringLiteral("groups_listed"));
        } else if (type == QStringLiteral("admin_group_member_remove")) {
            const QString groupId = object.value(QStringLiteral("group_id")).toString().trimmed();
            const QString memberId = object.value(QStringLiteral("member_id")).toString().trimmed();
            const bool ok = m_groups.removeMemberByAdministrator(groupId, memberId);
            reply(ok, ok ? QStringLiteral("group_member_removed") : QStringLiteral("group_member_remove_denied"));
            if (ok) {
                for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
                    if (it.value() == memberId) sendJson(it.key(), {{QStringLiteral("type"), QStringLiteral("group_removed_from_user")},
                        {QStringLiteral("group_id"), groupId}});
                }
            }
        } else if (type == QStringLiteral("admin_group_delete")) {
            const QString groupId = object.value(QStringLiteral("group_id")).toString().trimmed();
            const QString owner = m_groups.ownerId(groupId);
            const bool ok = !owner.isEmpty() && m_groups.deleteGroup(groupId, owner);
            reply(ok, ok ? QStringLiteral("group_deleted_by_teacher") : QStringLiteral("group_delete_denied"));
            if (ok) {
                for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it)
                    sendJson(it.key(), {{QStringLiteral("type"), QStringLiteral("group_removed_from_user")},
                                        {QStringLiteral("group_id"), groupId}});
            }
        } else if (type == QStringLiteral("admin_groups_set")) {
            if (!object.value(QStringLiteral("enabled")).isBool()) {
                reply(false, QStringLiteral("invalid_enabled_value")); return;
            }
            const QJsonObject previous = m_policy->toJson();
            m_policy->setGroupsEnabled(object.value(QStringLiteral("enabled")).toBool());
            if (!persistPolicyChange(previous)) {
                reply(false, QStringLiteral("policy_persistence_failed")); return;
            }
            reply(true, QStringLiteral("groups_updated"));
        } else { reply(false, QStringLiteral("unsupported_admin_command")); }
        return;
    }

    if (type == QStringLiteral("group_create")
        || type == QStringLiteral("group_invite")
        || type == QStringLiteral("group_leave")
        || type == QStringLiteral("group_delete")
        || type == QStringLiteral("group_invite_accept")
        || type == QStringLiteral("group_invite_decline")
        || type == QStringLiteral("group_message")) {
        const QString userId = m_sessions.value(socket);
        const QString groupId = object.value(QStringLiteral("group_id")).toString().trimmed();
        const auto reply = [this, socket, type](bool ok, const QString& detail,
                                                 const QString& id = QString(),
                                                 const QStringList& members = {}) {
            QJsonArray memberArray;
            for (const QString& member : members) memberArray.append(member);
            sendJson(socket, {{QStringLiteral("type"), QStringLiteral("group_result")},
                              {QStringLiteral("operation"), type},
                              {QStringLiteral("ok"), ok},
                              {QStringLiteral("detail"), detail},
                              {QStringLiteral("group_id"), id},
                              {QStringLiteral("members"), memberArray}});
        };

        if (!m_policy->groupsEnabled()) {
            reply(false, QStringLiteral("groups_disabled"), groupId);
            return;
        }

        if (type == QStringLiteral("group_create")) {
            const QString id = m_groups.createGroup(
                userId, object.value(QStringLiteral("name")).toString());
            if (id.isEmpty()) reply(false, QStringLiteral("invalid_group"), id);
            else reply(true, QStringLiteral("group_created"), id, m_groups.memberIds(id));
            return;
        }

        if (type == QStringLiteral("group_invite")) {
            const QString member = object.value(QStringLiteral("member_id")).toString().trimmed();
            const bool ok = m_groups.inviteMember(groupId, userId, member);
            reply(ok, ok ? QStringLiteral("member_invited") : QStringLiteral("invite_denied"),
                  groupId, m_groups.memberIds(groupId));
            if (ok) {
                for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
                    if (it.value() == member) {
                        sendJson(it.key(), {{QStringLiteral("type"), QStringLiteral("group_invitation")},
                                            {QStringLiteral("group_id"), groupId},
                                            {QStringLiteral("owner_id"), userId}});
                    }
                }
            }
            return;
        }

        if (type == QStringLiteral("group_invite_accept")) {
            const bool ok = m_groups.acceptInvitation(groupId, userId);
            reply(ok, ok ? QStringLiteral("invitation_accepted") : QStringLiteral("invitation_invalid"),
                  groupId, m_groups.memberIds(groupId));
            if (ok) {
                for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
                    if (it.value() == m_groups.ownerId(groupId)) {
                        sendJson(it.key(), {{QStringLiteral("type"), QStringLiteral("group_member_added")},
                                            {QStringLiteral("group_id"), groupId},
                                            {QStringLiteral("member_id"), userId}});
                    }
                }
            }
            return;
        }

        if (type == QStringLiteral("group_invite_decline")) {
            const bool ok = m_groups.declineInvitation(groupId, userId);
            reply(ok, ok ? QStringLiteral("invitation_declined") : QStringLiteral("invitation_invalid"),
                  groupId);
            return;
        }

        if (type == QStringLiteral("group_leave")) {
            const bool ok = m_groups.leaveGroup(groupId, userId);
            reply(ok, ok ? QStringLiteral("left_group") : QStringLiteral("leave_denied"),
                  groupId, m_groups.memberIds(groupId));
            return;
        }

        if (type == QStringLiteral("group_delete")) {
            const bool ok = m_groups.deleteGroup(groupId, userId);
            reply(ok, ok ? QStringLiteral("group_deleted") : QStringLiteral("delete_denied"),
                  groupId);
            return;
        }

        const QString messageId = object.value(QStringLiteral("message_id")).toString();
        const QString body = object.value(QStringLiteral("body")).toString();
        if (messageId.trimmed().isEmpty() || body.trimmed().isEmpty()
            || body.size() > ChatMessage::MaxBodyLength
            || !m_groups.isMember(groupId, userId)) {
            reply(false, QStringLiteral("invalid_or_not_member"), groupId);
            return;
        }

        const QStringList recipients = m_groups.eligibleRecipients(groupId, userId);
        int delivered = 0;
        for (const QString& recipient : recipients) {
            for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
                if (it.value() == recipient) {
                    sendJson(it.key(), {{QStringLiteral("type"), QStringLiteral("group_message")},
                                        {QStringLiteral("group_id"), groupId},
                                        {QStringLiteral("message_id"), messageId},
                                        {QStringLiteral("sender_id"), userId},
                                        {QStringLiteral("body"), body}});
                    ++delivered;
                    break;
                }
            }
        }
        reply(true, QStringLiteral("group_message_accepted:%1").arg(delivered), groupId);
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
    m_administrators.remove(socket);
    const QString userId = m_sessions.take(socket);
    if (!userId.isEmpty()) {
        m_router.unregisterSession(userId);
        const QJsonObject left{{QStringLiteral("type"), QStringLiteral("presence_changed")},
                               {QStringLiteral("user_id"), userId},
                               {QStringLiteral("online"), false}};
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
            sendJson(it.key(), left);
        }
    }
}
