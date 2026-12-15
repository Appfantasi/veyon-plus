#pragma once

#include "common/ChatMessage.h"
#include "common/ChatPolicy.h"

#include <QHash>
#include <QString>
#include <QStringList>
#include <functional>

class ChatRouter final
{
public:
    using Delivery = std::function<void(const ChatMessage&)>;

    enum class Result {
        Delivered,
        SenderNotAuthenticated,
        RecipientOffline,
        NotAuthorized,
        InvalidMessage
    };

    void setPolicy(const ChatPolicy* policy) noexcept;
    void registerSession(const QString& authenticatedUserId, Delivery delivery);
    void unregisterSession(const QString& authenticatedUserId);
    [[nodiscard]] bool isOnline(const QString& userId) const;
    [[nodiscard]] QStringList onlineUserIds() const;

    // The sender identity comes from the authenticated server session, never
    // from a client-supplied sender_id field.
    [[nodiscard]] Result routeStudentMessage(const QString& authenticatedSenderId,
                                             const QString& recipientId,
                                             const QString& messageId,
                                             const QString& body) const;

private:
    const ChatPolicy* m_policy = nullptr;
    QHash<QString, Delivery> m_onlineUsers;
};