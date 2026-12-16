#pragma once

#include "ChatClient.h"

#include <QMainWindow>

class QStackedWidget;
class QLineEdit;
class QPlainTextEdit;
class QComboBox;
class QLabel;
class QComboBox;

class MainWindow final : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    QWidget* createLoginPage();
    QWidget* createChatPage();
    QWidget* createAdminPanel();
    void appendStatus(const QString& text);
    void login();
    void applyMode();
    void authorizePair(bool allow);
    void denyPair();
    void refreshRoster(const QStringList& onlineUsers);
    void addGroupToList(const QString& groupId);

    ChatClient m_client;
    QStackedWidget* m_pages = nullptr;
    QLineEdit* m_host = nullptr;
    QLineEdit* m_port = nullptr;
    QLineEdit* m_caPath = nullptr;
    QLineEdit* m_username = nullptr;
    QLineEdit* m_password = nullptr;
    QComboBox* m_recipient = nullptr;
    QLineEdit* m_message = nullptr;
    QPlainTextEdit* m_transcript = nullptr;
    QComboBox* m_group = nullptr;
    QLineEdit* m_groupName = nullptr;
    QComboBox* m_groupMember = nullptr;
    QLineEdit* m_groupMessage = nullptr;
    QComboBox* m_mode = nullptr;
    QLineEdit* m_pairFirst = nullptr;
    QLineEdit* m_pairSecond = nullptr;
    QLineEdit* m_blockUser = nullptr;
    QComboBox* m_adminGroup = nullptr;
    QComboBox* m_adminGroupMember = nullptr;
    QLabel* m_identity = nullptr;
};