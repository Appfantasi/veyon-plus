#pragma once

#include <QSet>
#include <QString>
#include <QJsonObject>

class ChatPolicy final
{
public:
    enum class Mode {
        Free,
        Controlled,
        Blocked
    };

    void setMode(Mode mode) noexcept;
    [[nodiscard]] Mode mode() const noexcept;

    void setGroupsEnabled(bool enabled) noexcept;
    [[nodiscard]] bool groupsEnabled() const noexcept;

    void allowPair(const QString& firstUserId, const QString& secondUserId);
    void revokePair(const QString& firstUserId, const QString& secondUserId);
    void denyPair(const QString& firstUserId, const QString& secondUserId);

    void blockUser(const QString& userId);
    void unblockUser(const QString& userId);
    [[nodiscard]] bool isUserBlocked(const QString& userId) const;

    // Pair rules are symmetric: A -> B and B -> A share the same authorization.
    // An explicit denied pair takes precedence over Free mode.
    [[nodiscard]] bool canStudentsChat(const QString& senderId,
                                       const QString& recipientId) const;

    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] bool fromJson(const QJsonObject& object, QString* error = nullptr);

private:
    [[nodiscard]] static QString pairKey(const QString& firstUserId,
                                         const QString& secondUserId);

    Mode m_mode = Mode::Free;
    bool m_groupsEnabled = true;
    QSet<QString> m_allowedPairs;
    QSet<QString> m_deniedPairs;
    QSet<QString> m_blockedUsers;
};
