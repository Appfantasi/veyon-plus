#pragma once

#include "common/ChatPolicy.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QSet>

class ChatGroupStore final
{
public:
    struct Group {
        QString id;
        QString name;
        QString ownerId;
        QSet<QString> members;
    };

    explicit ChatGroupStore(const ChatPolicy* policy = nullptr);
    ~ChatGroupStore();
    ChatGroupStore(const ChatGroupStore&) = delete;
    ChatGroupStore& operator=(const ChatGroupStore&) = delete;

    void setPolicy(const ChatPolicy* policy) noexcept;
    [[nodiscard]] bool openDatabase(const QString& filePath);
    [[nodiscard]] bool databaseReady() const noexcept;
    [[nodiscard]] QString databaseError() const;

    [[nodiscard]] QString createGroup(const QString& ownerId, const QString& name);
    [[nodiscard]] bool inviteMember(const QString& groupId, const QString& requesterId,
                                   const QString& memberId);
    [[nodiscard]] bool acceptInvitation(const QString& groupId, const QString& userId);
    [[nodiscard]] bool declineInvitation(const QString& groupId, const QString& userId);
    [[nodiscard]] QStringList pendingInvitationsForUser(const QString& userId) const;
    [[nodiscard]] QString ownerId(const QString& groupId) const;
    [[nodiscard]] bool leaveGroup(const QString& groupId, const QString& userId);
    [[nodiscard]] bool deleteGroup(const QString& groupId, const QString& requesterId);
    [[nodiscard]] bool contains(const QString& groupId) const;
    [[nodiscard]] bool isMember(const QString& groupId, const QString& userId) const;
    [[nodiscard]] QStringList memberIds(const QString& groupId) const;
    [[nodiscard]] QList<Group> allGroups() const;
    [[nodiscard]] bool removeMemberByAdministrator(const QString& groupId, const QString& memberId);
    [[nodiscard]] QStringList groupIdsForUser(const QString& userId) const;
    [[nodiscard]] QStringList eligibleRecipients(const QString& groupId,
                                                 const QString& authenticatedSenderId) const;

private:
    [[nodiscard]] bool persist();
    [[nodiscard]] bool load();
    void setDatabaseError(const QString& error);

    const ChatPolicy* m_policy = nullptr;
    QHash<QString, Group> m_groups;
    QHash<QString, QSet<QString>> m_pendingInvitations;
    QString m_connectionName;
    QString m_databaseError;
    bool m_databaseReady = false;
};