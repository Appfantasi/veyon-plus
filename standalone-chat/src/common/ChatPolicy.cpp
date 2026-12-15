#include "ChatPolicy.h"

void ChatPolicy::setMode(Mode mode) noexcept
{
    m_mode = mode;
}

ChatPolicy::Mode ChatPolicy::mode() const noexcept
{
    return m_mode;
}

void ChatPolicy::setGroupsEnabled(bool enabled) noexcept
{
    m_groupsEnabled = enabled;
}

bool ChatPolicy::groupsEnabled() const noexcept
{
    return m_groupsEnabled;
}

QString ChatPolicy::pairKey(const QString& firstUserId, const QString& secondUserId)
{
    // Length-prefixing avoids ambiguous keys if an ID contains punctuation.
    const QString* left = &firstUserId;
    const QString* right = &secondUserId;
    if (*right < *left) {
        const QString* temporary = left;
        left = right;
        right = temporary;
    }
    return QString::number(left->size()) + QLatin1Char(':') + *left
        + QString::number(right->size()) + QLatin1Char(':') + *right;
}

void ChatPolicy::allowPair(const QString& firstUserId, const QString& secondUserId)
{
    if (firstUserId.isEmpty() || secondUserId.isEmpty() || firstUserId == secondUserId) {
        return;
    }
    const QString key = pairKey(firstUserId, secondUserId);
    m_deniedPairs.remove(key);
    m_allowedPairs.insert(key);
}

void ChatPolicy::revokePair(const QString& firstUserId, const QString& secondUserId)
{
    const QString key = pairKey(firstUserId, secondUserId);
    m_allowedPairs.remove(key);
    m_deniedPairs.remove(key);
}

void ChatPolicy::denyPair(const QString& firstUserId, const QString& secondUserId)
{
    if (firstUserId.isEmpty() || secondUserId.isEmpty() || firstUserId == secondUserId) {
        return;
    }
    const QString key = pairKey(firstUserId, secondUserId);
    m_allowedPairs.remove(key);
    m_deniedPairs.insert(key);
}

void ChatPolicy::blockUser(const QString& userId)
{
    if (!userId.isEmpty()) {
        m_blockedUsers.insert(userId);
    }
}

void ChatPolicy::unblockUser(const QString& userId)
{
    m_blockedUsers.remove(userId);
}

bool ChatPolicy::isUserBlocked(const QString& userId) const
{
    return m_blockedUsers.contains(userId);
}

bool ChatPolicy::canStudentsChat(const QString& senderId, const QString& recipientId) const
{
    if (senderId.isEmpty() || recipientId.isEmpty() || senderId == recipientId) {
        return false;
    }
    if (m_blockedUsers.contains(senderId) || m_blockedUsers.contains(recipientId)) {
        return false;
    }

    const QString key = pairKey(senderId, recipientId);
    if (m_deniedPairs.contains(key)) {
        return false;
    }

    switch (m_mode) {
    case Mode::Free:
        return true;
    case Mode::Controlled:
        return m_allowedPairs.contains(key);
    case Mode::Blocked:
        return false;
    }
    return false;
}
