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
    void setPolicy(const ChatPolicy* policy) noexcept;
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
    const ChatPolicy* m_policy = nullptr;
    QHash<QString, Group> m_groups;
    QHash<QString, QSet<QString>> m_pendingInvitations;
};