#include "ChatPolicy.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>
#include <algorithm>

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

QJsonObject ChatPolicy::toJson() const
{
    QJsonArray allowed;
    QStringList allowedKeys = m_allowedPairs.values();
    std::sort(allowedKeys.begin(), allowedKeys.end());
    for (const QString& key : allowedKeys) allowed.append(key);

    QJsonArray denied;
    QStringList deniedKeys = m_deniedPairs.values();
    std::sort(deniedKeys.begin(), deniedKeys.end());
    for (const QString& key : deniedKeys) denied.append(key);

    QJsonArray blocked;
    QStringList blockedUsers = m_blockedUsers.values();
    std::sort(blockedUsers.begin(), blockedUsers.end());
    for (const QString& user : blockedUsers) blocked.append(user);

    QString modeName;
    switch (m_mode) {
    case Mode::Free: modeName = QStringLiteral("free"); break;
    case Mode::Controlled: modeName = QStringLiteral("controlled"); break;
    case Mode::Blocked: modeName = QStringLiteral("blocked"); break;
    }

    return {{QStringLiteral("schema_version"), 1},
            {QStringLiteral("mode"), modeName},
            {QStringLiteral("groups_enabled"), m_groupsEnabled},
            {QStringLiteral("allowed_pairs"), allowed},
            {QStringLiteral("denied_pairs"), denied},
            {QStringLiteral("blocked_users"), blocked}};
}

bool ChatPolicy::fromJson(const QJsonObject& object, QString* error)
{
    const auto fail = [error](const QString& reason) {
        if (error) *error = reason;
        return false;
    };
    if (object.value(QStringLiteral("schema_version")).toInt(-1) != 1
        || !object.value(QStringLiteral("mode")).isString()
        || !object.value(QStringLiteral("groups_enabled")).isBool()
        || !object.value(QStringLiteral("allowed_pairs")).isArray()
        || !object.value(QStringLiteral("denied_pairs")).isArray()
        || !object.value(QStringLiteral("blocked_users")).isArray()) {
        return fail(QStringLiteral("campi mancanti o versione schema non supportata"));
    }

    Mode parsedMode;
    const QString modeName = object.value(QStringLiteral("mode")).toString();
    if (modeName == QStringLiteral("free")) parsedMode = Mode::Free;
    else if (modeName == QStringLiteral("controlled")) parsedMode = Mode::Controlled;
    else if (modeName == QStringLiteral("blocked")) parsedMode = Mode::Blocked;
    else return fail(QStringLiteral("modalità sconosciuta"));

    QSet<QString> allowed;
    QSet<QString> denied;
    QSet<QString> blocked;
    const auto readSet = [&fail](const QJsonArray& array, QSet<QString>& target,
                                 qsizetype maxItems, qsizetype maxLength) {
        if (array.size() > maxItems) return fail(QStringLiteral("troppi elementi nella policy"));
        for (const QJsonValue& value : array) {
            if (!value.isString()) return fail(QStringLiteral("elemento policy non testuale"));
            const QString item = value.toString();
            if (item.isEmpty() || item.size() > maxLength)
                return fail(QStringLiteral("elemento policy vuoto o troppo lungo"));
            target.insert(item);
        }
        return true;
    };
    if (!readSet(object.value(QStringLiteral("allowed_pairs")).toArray(), allowed, 10000, 8192)
        || !readSet(object.value(QStringLiteral("denied_pairs")).toArray(), denied, 10000, 8192)
        || !readSet(object.value(QStringLiteral("blocked_users")).toArray(), blocked, 10000, 256)) {
        return false;
    }

    m_mode = parsedMode;
    m_groupsEnabled = object.value(QStringLiteral("groups_enabled")).toBool();
    m_allowedPairs = std::move(allowed);
    m_deniedPairs = std::move(denied);
    m_blockedUsers = std::move(blocked);
    if (error) error->clear();
    return true;
}
