#pragma once

#include <QString>

class ChatPolicy;

class ChatPolicyStore final
{
public:
    ChatPolicyStore() = default;
    ~ChatPolicyStore();
    ChatPolicyStore(const ChatPolicyStore&) = delete;
    ChatPolicyStore& operator=(const ChatPolicyStore&) = delete;

    [[nodiscard]] bool openDatabase(const QString& filePath);
    [[nodiscard]] bool load(ChatPolicy* policy);
    [[nodiscard]] bool save(const ChatPolicy& policy);
    [[nodiscard]] bool databaseReady() const noexcept;
    [[nodiscard]] QString databaseError() const;

private:
    void setDatabaseError(const QString& error);

    QString m_connectionName;
    QString m_databaseError;
    bool m_databaseReady = false;
};
