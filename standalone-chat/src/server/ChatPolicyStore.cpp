#include "ChatPolicyStore.h"

#include "common/ChatPolicy.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

ChatPolicyStore::~ChatPolicyStore()
{
    if (m_connectionName.isEmpty()) return;
    {
        QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
        if (database.isValid()) database.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

void ChatPolicyStore::setDatabaseError(const QString& error)
{
    m_databaseError = error;
}

bool ChatPolicyStore::openDatabase(const QString& filePath)
{
    if (m_databaseReady) return true;
    if (filePath.trimmed().isEmpty()) {
        setDatabaseError(QStringLiteral("Percorso database policy vuoto."));
        return false;
    }

    m_connectionName = QStringLiteral("lan-chat-policy-%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    database.setDatabaseName(filePath);
    if (!database.open()) {
        setDatabaseError(database.lastError().text());
        return false;
    }

    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS policy_state ("
            "id INTEGER PRIMARY KEY CHECK(id = 1), "
            "payload TEXT NOT NULL, "
            "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)"))) {
        setDatabaseError(query.lastError().text());
        return false;
    }
    m_databaseReady = true;
    m_databaseError.clear();
    return true;
}

bool ChatPolicyStore::load(ChatPolicy* policy)
{
    if (!m_databaseReady || !policy) {
        setDatabaseError(QStringLiteral("Database policy non pronto o policy non valida."));
        return false;
    }
    QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT payload FROM policy_state WHERE id = 1"))) {
        setDatabaseError(query.lastError().text());
        return false;
    }
    if (!query.next()) {
        // A new installation starts with the documented safe defaults.
        if (!save(*policy)) return false;
        return true;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        query.value(0).toByteArray(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setDatabaseError(QStringLiteral("Configurazione policy JSON non valida: %1")
                             .arg(parseError.errorString()));
        return false;
    }
    QString validationError;
    if (!policy->fromJson(document.object(), &validationError)) {
        setDatabaseError(QStringLiteral("Configurazione policy non valida: %1")
                             .arg(validationError));
        return false;
    }
    m_databaseError.clear();
    return true;
}

bool ChatPolicyStore::save(const ChatPolicy& policy)
{
    if (!m_databaseReady) {
        setDatabaseError(QStringLiteral("Database policy non pronto."));
        return false;
    }
    QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
    if (!database.transaction()) {
        setDatabaseError(database.lastError().text());
        return false;
    }

    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO policy_state (id, payload, updated_at) "
        "VALUES (1, ?, CURRENT_TIMESTAMP) "
        "ON CONFLICT(id) DO UPDATE SET "
        "payload = excluded.payload, updated_at = CURRENT_TIMESTAMP"));
    query.addBindValue(QJsonDocument(policy.toJson()).toJson(QJsonDocument::Compact));
    if (!query.exec()) {
        setDatabaseError(query.lastError().text());
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        setDatabaseError(database.lastError().text());
        database.rollback();
        return false;
    }
    m_databaseError.clear();
    return true;
}

bool ChatPolicyStore::databaseReady() const noexcept
{
    return m_databaseReady;
}

QString ChatPolicyStore::databaseError() const
{
    return m_databaseError;
}
