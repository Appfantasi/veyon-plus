#include "ChatMessage.h"

#include <QJsonValue>

bool ChatMessage::isValid() const
{
    return !messageId.trimmed().isEmpty()
        && !senderId.trimmed().isEmpty()
        && !recipientId.trimmed().isEmpty()
        && senderId != recipientId
        && !body.trimmed().isEmpty()
        && body.size() <= MaxBodyLength;
}

QJsonObject ChatMessage::toJson() const
{
    return {
        {QStringLiteral("version"), ProtocolVersion},
        {QStringLiteral("type"), QStringLiteral("student_message")},
        {QStringLiteral("message_id"), messageId},
        {QStringLiteral("sender_id"), senderId},
        {QStringLiteral("recipient_id"), recipientId},
        {QStringLiteral("body"), body}
    };
}

bool ChatMessage::fromJson(const QJsonObject& json, ChatMessage* message, QString* error)
{
    const auto fail = [error](const QString& reason) {
        if (error) {
            *error = reason;
        }
        return false;
    };

    if (!message) {
        return fail(QStringLiteral("Output message pointer is null"));
    }
    if (json.value(QStringLiteral("version")).toInt(-1) != ProtocolVersion) {
        return fail(QStringLiteral("Unsupported protocol version"));
    }
    if (json.value(QStringLiteral("type")).toString() != QStringLiteral("student_message")) {
        return fail(QStringLiteral("Unsupported message type"));
    }

    ChatMessage parsed;
    parsed.messageId = json.value(QStringLiteral("message_id")).toString();
    parsed.senderId = json.value(QStringLiteral("sender_id")).toString();
    parsed.recipientId = json.value(QStringLiteral("recipient_id")).toString();
    parsed.body = json.value(QStringLiteral("body")).toString();

    if (!parsed.isValid()) {
        return fail(QStringLiteral("Invalid message fields or body length"));
    }

    *message = parsed;
    if (error) {
        error->clear();
    }
    return true;
}