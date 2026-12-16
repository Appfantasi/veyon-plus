#include "ChatGroupStore.h"

#include <QUuid>
#include <algorithm>

ChatGroupStore::ChatGroupStore(const ChatPolicy* policy)
    : m_policy(policy)
{
}

void ChatGroupStore::setPolicy(const ChatPolicy* policy) noexcept
{
    m_policy = policy;
}

QString ChatGroupStore::createGroup(const QString& ownerId, const QString& name)
{
    const QString owner = ownerId.trimmed();
    const QString cleanName = name.trimmed();
    if (!m_policy || !m_policy->groupsEnabled() || owner.isEmpty()
        || m_policy->isUserBlocked(owner) || cleanName.isEmpty() || cleanName.size() > 64) {
        return {};
    }

    Group group;
    group.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    group.name = cleanName;
    group.ownerId = owner;
    group.members.insert(owner);
    m_groups.insert(group.id, group);
    return group.id;
}

bool ChatGroupStore::inviteMember(const QString& groupId, const QString& requesterId,
                                  const QString& memberId)
{
    auto it = m_groups.find(groupId);
    const QString member = memberId.trimmed();
    if (it == m_groups.end() || it->ownerId != requesterId || member.isEmpty()
        || member == requesterId || !m_policy || !m_policy->groupsEnabled()
        || m_policy->isUserBlocked(member)) {
        return false;
    }
    if (it->members.contains(member) || m_pendingInvitations[groupId].contains(member))
        return false;
    m_pendingInvitations[groupId].insert(member);
    return true;
}

bool ChatGroupStore::acceptInvitation(const QString& groupId, const QString& userId)
{
    auto it = m_groups.find(groupId);
    auto pending = m_pendingInvitations.find(groupId);
    if (!m_policy || !m_policy->groupsEnabled() || it == m_groups.end()
        || pending == m_pendingInvitations.end() || userId.trimmed().isEmpty()
        || !pending->contains(userId) || m_policy->isUserBlocked(userId)) {
        return false;
    }
    pending->remove(userId);
    if (pending->isEmpty()) m_pendingInvitations.erase(pending);
    it->members.insert(userId);
    return true;
}

bool ChatGroupStore::declineInvitation(const QString& groupId, const QString& userId)
{
    auto pending = m_pendingInvitations.find(groupId);
    if (pending == m_pendingInvitations.end() || !pending->remove(userId))
        return false;
    if (pending->isEmpty()) m_pendingInvitations.erase(pending);
    return true;
}

QStringList ChatGroupStore::pendingInvitationsForUser(const QString& userId) const
{
    QStringList ids;
    for (auto it = m_pendingInvitations.cbegin(); it != m_pendingInvitations.cend(); ++it) {
        if (it->contains(userId) && m_groups.contains(it.key())) ids.append(it.key());
    }
    ids.sort();
    return ids;
}

QString ChatGroupStore::ownerId(const QString& groupId) const
{
    const auto it = m_groups.constFind(groupId);
    return it == m_groups.cend() ? QString() : it->ownerId;
}

bool ChatGroupStore::leaveGroup(const QString& groupId, const QString& userId)
{
    auto it = m_groups.find(groupId);
    if (it == m_groups.end() || userId.isEmpty() || !it->members.contains(userId)
        || it->ownerId == userId) {
        return false;
    }
    it->members.remove(userId);
    return true;
}

bool ChatGroupStore::deleteGroup(const QString& groupId, const QString& requesterId)
{
    const auto it = m_groups.constFind(groupId);
    if (it == m_groups.cend() || it->ownerId != requesterId) {
        return false;
    }
    m_pendingInvitations.remove(groupId);
    m_groups.remove(groupId);
    return true;
}

bool ChatGroupStore::contains(const QString& groupId) const
{
    return m_groups.contains(groupId);
}

bool ChatGroupStore::isMember(const QString& groupId, const QString& userId) const
{
    const auto it = m_groups.constFind(groupId);
    return it != m_groups.cend() && it->members.contains(userId);
}

QStringList ChatGroupStore::memberIds(const QString& groupId) const
{
    const auto it = m_groups.constFind(groupId);
    if (it == m_groups.cend()) return {};
    QStringList members = it->members.values();
    std::sort(members.begin(), members.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return members;
}

QList<ChatGroupStore::Group> ChatGroupStore::allGroups() const
{
    QList<Group> result = m_groups.values();
    std::sort(result.begin(), result.end(), [](const Group& a, const Group& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return result;
}

bool ChatGroupStore::removeMemberByAdministrator(const QString& groupId, const QString& memberId)
{
    auto it = m_groups.find(groupId);
    if (it == m_groups.end() || memberId.trimmed().isEmpty()
        || memberId == it->ownerId || !it->members.contains(memberId)) return false;
    it->members.remove(memberId);
    return true;
}

QStringList ChatGroupStore::groupIdsForUser(const QString& userId) const
{
    QStringList ids;
    for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it) {
        if (it->members.contains(userId)) ids.append(it.key());
    }
    ids.sort();
    return ids;
}

QStringList ChatGroupStore::eligibleRecipients(const QString& groupId,
                                               const QString& authenticatedSenderId) const
{
    const auto it = m_groups.constFind(groupId);
    if (it == m_groups.cend() || !m_policy || !m_policy->groupsEnabled()
        || !it->members.contains(authenticatedSenderId)
        || m_policy->isUserBlocked(authenticatedSenderId)) {
        return {};
    }

    QStringList recipients;
    for (const QString& member : it->members) {
        if (member != authenticatedSenderId
            && m_policy->canStudentsChat(authenticatedSenderId, member)) {
            recipients.append(member);
        }
    }
    std::sort(recipients.begin(), recipients.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return recipients;
}
