#pragma once

#include "common/ChatPolicy.h"
#include "ChatRouter.h"
#include "ChatGroupStore.h"
#include "ChatPolicyStore.h"

#include <QSslConfiguration>
#include <QTcpServer>
#include <QHash>
#include <QJsonObject>
#include <QByteArray>
#include <functional>

class QSslSocket;

class ChatNetworkServer final : public QTcpServer
{
    Q_OBJECT
public:
    struct AuthResult { QString userId; bool administrator = false; };
    using Authenticator = std::function<AuthResult(const QString& username,
                                                   const QString& password)>;

    explicit ChatNetworkServer(ChatPolicy* policy, QObject* parent = nullptr);
    void setAuthenticator(Authenticator authenticator);
    void setTlsConfiguration(const QSslConfiguration& configuration);
    [[nodiscard]] bool start(const QHostAddress& address, quint16 port);
    void stop();

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private:
    static constexpr qsizetype MaxFrameLength = 16 * 1024;
    void handleEncrypted(QSslSocket* socket);
    void readFrames(QSslSocket* socket);
    void handleFrame(QSslSocket* socket, const QByteArray& frame);
    void sendJson(QSslSocket* socket, const QJsonObject& object);
    void disconnectSession(QSslSocket* socket);

    ChatPolicy* m_policy = nullptr;
    ChatRouter m_router;
    ChatGroupStore m_groups;
    ChatPolicyStore m_policyStore;
    bool m_policyStoreReady = false;
    Authenticator m_authenticator;
    QSslConfiguration m_tlsConfiguration;
    QHash<QSslSocket*, QByteArray> m_buffers;
    QHash<QSslSocket*, QString> m_sessions;
    QHash<QSslSocket*, bool> m_administrators;
};
