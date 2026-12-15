#pragma once

#include <QObject>
#include <QJsonObject>
#include <QSslSocket>
#include <QByteArray>
#include <QString>

class ChatClient final : public QObject
{
    Q_OBJECT
public:
    explicit ChatClient(QObject* parent = nullptr);
    void connectToServer(const QString& host, quint16 port, const QString& caCertificatePath);
    void login(const QString& username, const QString& password);
    void sendPrivateMessage(const QString& recipientId, const QString& body);
    void sendAdminCommand(const QString& command, const QJsonObject& payload = {});
    void disconnectFromServer();
    [[nodiscard]] bool isConnected() const noexcept;
    [[nodiscard]] bool isAdministrator() const noexcept;
    [[nodiscard]] QString userId() const;

signals:
    void connected();
    void loginCompleted(bool ok, const QString& userId, bool administrator, const QString& error);
    void messageReceived(const QString& senderId, const QString& body);
    void operationCompleted(const QString& operation, bool ok, const QString& detail);
    void connectionError(const QString& error);

private:
    void sendJson(const QJsonObject& object);
    void readFrames();

    QSslSocket m_socket;
    QByteArray m_buffer;
    QString m_userId;
    bool m_administrator = false;
    bool m_loginPending = false;
    static constexpr qsizetype MaxFrameLength = 16 * 1024;
};
