#include "ChatStudentDialog.h"
#include "ui_ChatStudentDialog.h"
#include "ChatPlugin.h"
#include <QDateTime>

ChatStudentDialog::ChatStudentDialog(ChatPlugin* plugin, QWidget* parent) :
    QDialog(parent),
    ui(new Ui::ChatStudentDialog),
    m_plugin(plugin)
{
    ui->setupUi(this);
    setWindowFlags(Qt::WindowStaysOnTopHint | Qt::Tool);
    connect(ui->sendButton, &QPushButton::clicked, this, &ChatStudentDialog::onSendClicked);
    connect(ui->messageInput, &QLineEdit::returnPressed, this, &ChatStudentDialog::onSendClicked);
}

ChatStudentDialog::~ChatStudentDialog()
{
    delete ui;
}

void ChatStudentDialog::receiveMessage(const QString& msg)
{
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    ui->chatBrowser->append(QStringLiteral("<b>[%1] Docente:</b> %2")
                                .arg(time.toHtmlEscaped(), msg.toHtmlEscaped()));
    // Restore the conversation window even if it was minimized or hidden.
    showNormal();
    raise();
    activateWindow();
    ui->messageInput->setFocus();
}

void ChatStudentDialog::onSendClicked()
{
    const QString msg = ui->messageInput->text().trimmed();
    if (msg.isEmpty()) return;

    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    ui->chatBrowser->append(QStringLiteral("<b>[%1] Tu:</b> %2")
                                .arg(time.toHtmlEscaped(), msg.toHtmlEscaped()));

    m_plugin->sendStudentMessage(msg);
    ui->messageInput->clear();
}
