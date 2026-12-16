#include "ChatAccountStore.h"

#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

ChatAccountStore::~ChatAccountStore()
{
    if (m_database.isValid()) {
        m_database.close();
    }
    m_database = QSqlDatabase();
    if (!m_connectionName.isEmpty()) {
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

QString ChatAccountStore::normalizedUserId(const QString& username)
{
    return username.trimmed().toCaseFolded();
}

QByteArray ChatAccountStore::derivePasswordHash(const QString& password,
                                                 const QByteArray& salt)
{
    return QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt,
        Pbkdf2Iterations, HashLength);
}

bool ChatAccountStore::constantTimeEqual(const QByteArray& left,
                                         const QByteArray& right)
{
    if (left.size() != right.size() || left.isEmpty()) {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype i = 0; i < left.size(); ++i) {
        difference |= static_cast<unsigned char>(left.at(i) ^ right.at(i));
    }
    return difference == 0;
}

bool ChatAccountStore::openDatabase(const QString& path)
{
    if (databaseReady()) {
        m_error = QStringLiteral("database_already_open");
        return false;
    }

    m_connectionName = QStringLiteral("lan-chat-accounts-%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(path);
    if (!m_database.open()) {
        m_error = m_database.lastError().text();
        return false;
    }

    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS chat_accounts ("
            "user_id TEXT PRIMARY KEY COLLATE NOCASE,"
            "salt BLOB NOT NULL,"
            "password_hash BLOB NOT NULL,"
            "administrator INTEGER NOT NULL CHECK(administrator IN (0,1)),"
            "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)"))) {
        m_error = query.lastError().text();
        return false;
    }
    m_error.clear();
    return true;
}

bool ChatAccountStore::databaseReady() const
{
    return m_database.isValid() && m_database.isOpen();
}

QString ChatAccountStore::databaseError() const
{
    return m_error;
}

bool ChatAccountStore::addAccount(const QString& username, const QString& password,
                                  bool administrator)
{
    const QString userId = normalizedUserId(username);
    if (!databaseReady() || userId.isEmpty() || userId.size() > 128
        || password.size() < 12 || password.size() > 1024) {
        m_error = QStringLiteral("invalid_account_or_password_policy");
        return false;
    }

    QByteArray salt;
    salt.reserve(SaltLength);
    for (int i = 0; i < SaltLength / 4; ++i) {
        const quint32 value = QRandomGenerator::system()->generate();
        salt.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    const QByteArray hash = derivePasswordHash(password, salt);
    if (hash.size() != HashLength) {
        m_error = QStringLiteral("password_hash_derivation_failed");
        return false;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO chat_accounts(user_id,salt,password_hash,administrator) "
        "VALUES(:user_id,:salt,:password_hash,:administrator)"));
    query.bindValue(QStringLiteral(":user_id"), userId);
    query.bindValue(QStringLiteral(":salt"), salt);
    query.bindValue(QStringLiteral(":password_hash"), hash);
    query.bindValue(QStringLiteral(":administrator"), administrator ? 1 : 0);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    m_error.clear();
    return true;
}

ChatAccountStore::Account ChatAccountStore::authenticate(const QString& username,
                                                          const QString& password) const
{
    Account account;
    const QString userId = normalizedUserId(username);
    if (!databaseReady() || userId.isEmpty() || password.isEmpty()
        || password.size() > 1024) {
        return account;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT salt,password_hash,administrator FROM chat_accounts "
        "WHERE user_id=:user_id COLLATE NOCASE"));
    query.bindValue(QStringLiteral(":user_id"), userId);
    if (!query.exec() || !query.next()) {
        return account;
    }

    const QByteArray salt = query.value(0).toByteArray();
    const QByteArray expected = query.value(1).toByteArray();
    const QByteArray actual = derivePasswordHash(password, salt);
    if (!constantTimeEqual(actual, expected)) {
        return account;
    }

    account.userId = userId;
    account.administrator = query.value(2).toInt() == 1;
    return account;
}
