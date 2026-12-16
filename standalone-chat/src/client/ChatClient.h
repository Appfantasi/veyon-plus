#pragma once

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QSslSocket>
#include <QByteArray>
#include <QString>
#include <QStringList>

class ChatClient final : public QObject
{
    Q_OBJECT
public:
    explicit ChatClient(QObject* parent = nullptr);
    void connectToServer(const QString& host, quint16 port, const QString& caCertificatePath);
    void login(const QString& username, const QString& password);
    void sendPrivateMessage(const QString& recipientId, const QString& body);
    void createGroup(const QString& name);
    void inviteGroupMember(const QString& groupId, const QString& memberId);
    void acceptGroupInvitation(const QString& groupId);
    void declineGroupInvitation(const QString& groupId);
    void leaveGroup(const QString& groupId);
    void deleteGroup(const QString& groupId);
    void sendGroupMessage(const QString& groupId, const QString& body);
    void sendAdminCommand(const QString& command, const QJsonObject& payload = {});
    void disconnectFromServer();
    [[nodiscard]] bool isConnected() const noexcept;
    [[nodiscard]] bool isAdministrator() const noexcept;
    [[nodiscard]] QString userId() const;
    [[nodiscard]] QStringList onlineUsers() const;

signals:
    void connected();
    void loginCompleted(bool ok, const QString& userId, bool administrator, const QString& error);
    void messageReceived(const QString& senderId, const QString& body);
    void groupMessageReceived(const QString& groupId, const QString& senderId, const QString& body);
    void groupInvitationReceived(const QString& groupId, const QString& ownerId);
    void groupSnapshotReceived(const QStringList& groupIds);
    void groupMemberAdded(const QString& groupId, const QString& memberId);
    void groupOperationCompleted(const QString& operation, bool ok, const QString& detail,
                                 const QString& groupId, const QStringList& members);
    void presenceUpdated(const QStringList& onlineUsers);
    void operationCompleted(const QString& operation, bool ok, const QString& detail);
    void administratorGroupsReceived(const QJsonArray& groups);
    void groupRemovedByAdministrator(const QString& groupId);
    void connectionError(const QString& error);

private:
    void sendJson(const QJsonObject& object);
    void readFrames();

    QSslSocket m_socket;
    QByteArray m_buffer;
    QString m_userId;
    QStringList m_onlineUsers;
    bool m_administrator = false;
    bool m_loginPending = false;
    static constexpr qsizetype MaxFrameLength = 16 * 1024;
};