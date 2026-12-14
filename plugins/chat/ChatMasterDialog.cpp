#include "ChatMasterDialog.h"
#include "ui_ChatMasterDialog.h"
#include "ChatPlugin.h"
#include <QDateTime>

ChatMasterDialog::ChatMasterDialog(ChatPlugin* plugin, const ComputerControlInterfaceList& interfaces, QWidget* parent) :
    QDialog(parent),
    ui(new Ui::ChatMasterDialog),
    m_plugin(plugin)
{
    ui->setupUi(this);
    setTargetInterfaces(interfaces);
    connect(ui->sendButton, &QPushButton::clicked, this, &ChatMasterDialog::onSendClicked);
    connect(ui->messageInput, &QLineEdit::returnPressed, this, &ChatMasterDialog::onSendClicked);
}

ChatMasterDialog::~ChatMasterDialog()
{
    delete ui;
}

void ChatMasterDialog::setTargetInterfaces(const ComputerControlInterfaceList& interfaces)
{
    m_interfaces = interfaces;

    if (m_interfaces.size() == 1) {
        setWindowTitle(tr("Chat privata con %1").arg(m_interfaces.first()->computerName()));
    } else {
        setWindowTitle(tr("Chat di gruppo - %1 computer selezionati").arg(m_interfaces.size()));
    }
}

void ChatMasterDialog::receiveMessage(const QString& from, const QString& msg)
{
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    ui->chatBrowser->append(QStringLiteral("<b>[%1] %2:</b> %3")
                                .arg(time.toHtmlEscaped(), from.toHtmlEscaped(), msg.toHtmlEscaped()));
}

void ChatMasterDialog::onSendClicked()
{
    const QString msg = ui->messageInput->text().trimmed();
    if (msg.isEmpty() || m_interfaces.isEmpty()) return;

    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    ui->chatBrowser->append(QStringLiteral("<b>[%1] Docente:</b> %2")
                                .arg(time.toHtmlEscaped(), msg.toHtmlEscaped()));

    m_plugin->sendMasterMessage(msg, m_interfaces);
    ui->messageInput->clear();
}
