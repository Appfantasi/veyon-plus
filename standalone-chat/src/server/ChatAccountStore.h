#pragma once

#include <QSqlDatabase>
#include <QString>

class ChatAccountStore final
{
public:
    struct Account {
        QString userId;
        bool administrator = false;
    };

    ChatAccountStore() = default;
    ~ChatAccountStore();

    ChatAccountStore(const ChatAccountStore&) = delete;
    ChatAccountStore& operator=(const ChatAccountStore&) = delete;

    [[nodiscard]] bool openDatabase(const QString& path);
    [[nodiscard]] bool databaseReady() const;
    [[nodiscard]] QString databaseError() const;
    [[nodiscard]] bool addAccount(const QString& username, const QString& password,
                                  bool administrator);
    [[nodiscard]] Account authenticate(const QString& username,
                                        const QString& password) const;

private:
    static constexpr int Pbkdf2Iterations = 310000;
    static constexpr int SaltLength = 16;
    static constexpr int HashLength = 32;

    static QString normalizedUserId(const QString& username);
    static QByteArray derivePasswordHash(const QString& password, const QByteArray& salt);
    static bool constantTimeEqual(const QByteArray& left, const QByteArray& right);

    QString m_connectionName;
    QString m_error;
    QSqlDatabase m_database;
};
