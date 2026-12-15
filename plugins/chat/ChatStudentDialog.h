#pragma once

#include <QDialog>

class QWidget;
class QLabel;
namespace Ui { class ChatStudentDialog; }
class ChatPlugin;

class ChatStudentDialog : public QDialog {
    Q_OBJECT
public:
    explicit ChatStudentDialog(ChatPlugin* plugin, QWidget* parent = nullptr);
    ~ChatStudentDialog() override;
    void receiveMessage(const QString& msg);

private Q_SLOTS:
    void onSendClicked();
    void minimizeToIndicator();
    void restoreFromIndicator();

private:
    Ui::ChatStudentDialog* ui;
    ChatPlugin* m_plugin;
    QWidget* m_miniWindow = nullptr;
    QLabel* m_unreadIndicator = nullptr;
};
