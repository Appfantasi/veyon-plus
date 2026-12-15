#include "ChatRouter.h"

void ChatRouter::setPolicy(const ChatPolicy* policy) noexcept
{
    m_policy = policy;
}

void ChatRouter::registerSession(const QString& authenticatedUserId, Delivery delivery)
{
    if (!authenticatedUserId.trimmed().isEmpty() && delivery) {
        m_onlineUsers.insert(authenticatedUserId, std::move(delivery));
    }
}

void ChatRouter::unregisterSession(const QString& authenticatedUserId)
{
    m_onlineUsers.remove(authenticatedUserId);
}

bool ChatRouter::isOnline(const QString& userId) const
{
    return m_onlineUsers.contains(userId);
}

ChatRouter::Result ChatRouter::routeStudentMessage(const QString& authenticatedSenderId,
                                                    const QString& recipientId,
                                                    const QString& messageId,
                                                    const QString& body) const
{
    if (authenticatedSenderId.trimmed().isEmpty()) {
        return Result::SenderNotAuthenticated;
    }
    if (messageId.trimmed().isEmpty() || recipientId.trimmed().isEmpty()
        || body.trimmed().isEmpty() || body.size() > ChatMessage::MaxBodyLength
        || authenticatedSenderId == recipientId) {
        return Result::InvalidMessage;
    }
    if (!m_policy || !m_policy->canStudentsChat(authenticatedSenderId, recipientId)) {
        return Result::NotAuthorized;
    }

    const auto recipient = m_onlineUsers.constFind(recipientId);
    if (recipient == m_onlineUsers.cend()) {
        return Result::RecipientOffline;
    }

    ChatMessage message;
    message.messageId = messageId;
    message.senderId = authenticatedSenderId;
    message.recipientId = recipientId;
    message.body = body;
    if (!message.isValid()) {
        return Result::InvalidMessage;
    }

    recipient.value()(message);
    return Result::Delivered;
}