#pragma once

#include <QDialog>

#include "ComputerControlInterface.h"

class QWidget;
class QLabel;
namespace Ui { class ChatMasterDialog; }
class ChatPlugin;

class ChatMasterDialog : public QDialog {
    Q_OBJECT
public:
    explicit ChatMasterDialog(ChatPlugin* plugin, const ComputerControlInterfaceList& interfaces, QWidget* parent = nullptr);
    ~ChatMasterDialog() override;

    void receiveMessage(const QString& from, const QString& msg);
    void setTargetInterfaces(const ComputerControlInterfaceList& interfaces);

private Q_SLOTS:
    void onSendClicked();
    void minimizeToIndicator();
    void restoreFromIndicator();

private:
    Ui::ChatMasterDialog* ui;
    ChatPlugin* m_plugin;
    ComputerControlInterfaceList m_interfaces;
    QWidget* m_miniWindow = nullptr;
    QLabel* m_unreadIndicator = nullptr;
};
