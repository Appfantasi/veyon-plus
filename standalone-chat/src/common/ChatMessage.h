#pragma once

#include <QJsonObject>
#include <QString>

struct ChatMessage final
{
    static constexpr int ProtocolVersion = 1;
    static constexpr qsizetype MaxBodyLength = 4096;

    QString messageId;
    QString senderId;
    QString recipientId;
    QString body;

    [[nodiscard]] bool isValid() const;
    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static bool fromJson(const QJsonObject& json,
                                       ChatMessage* message,
                                       QString* error = nullptr);
};