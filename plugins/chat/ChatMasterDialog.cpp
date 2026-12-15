#include "ChatMasterDialog.h"
#include "ui_ChatMasterDialog.h"
#include "ChatPlugin.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

ChatMasterDialog::ChatMasterDialog(ChatPlugin* plugin, const ComputerControlInterfaceList& interfaces, QWidget* parent) :
    QDialog(parent),
    ui(new Ui::ChatMasterDialog),
    m_plugin(plugin)
{
    ui->setupUi(this);
    setTargetInterfaces(interfaces);
    connect(ui->sendButton, &QPushButton::clicked, this, &ChatMasterDialog::onSendClicked);
    connect(ui->messageInput, &QLineEdit::returnPressed, this, &ChatMasterDialog::onSendClicked);
    connect(ui->minimizeButton, &QPushButton::clicked, this, &ChatMasterDialog::minimizeToIndicator);

    // Compact floating control stays visible while the teacher chat is minimized.
    m_miniWindow = new QWidget(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint);
    m_miniWindow->setWindowTitle(tr("Chat docente"));
    auto* layout = new QHBoxLayout(m_miniWindow);
    layout->setContentsMargins(8, 4, 8, 4);
    m_unreadIndicator = new QLabel(QStringLiteral("●"), m_miniWindow);
    m_unreadIndicator->setStyleSheet(QStringLiteral("QLabel { color: #1685ff; font-size: 19px; }"));
    m_unreadIndicator->setToolTip(tr("Nuovi messaggi"));
    m_unreadIndicator->hide();
    auto* restoreButton = new QPushButton(tr("Ripristina chat"), m_miniWindow);
    layout->addWidget(m_unreadIndicator);
    layout->addWidget(restoreButton);
    m_miniWindow->setFixedSize(165, 42);
    connect(restoreButton, &QPushButton::clicked, this, &ChatMasterDialog::restoreFromIndicator);
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const QRect area = screen->availableGeometry();
        m_miniWindow->move(area.right() - m_miniWindow->width() - 18,
                           area.bottom() - m_miniWindow->height() - 70);
    }
    m_miniWindow->hide();
}

ChatMasterDialog::~ChatMasterDialog()
{
    if (m_miniWindow) {
        delete m_miniWindow;
        m_miniWindow = nullptr;
    }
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
    if (isHidden() && m_miniWindow && m_miniWindow->isVisible()) {
        if (m_unreadIndicator) {
            m_unreadIndicator->show();
        }
        m_miniWindow->raise();
        return;
    }
    showNormal();
    raise();
    activateWindow();
}

void ChatMasterDialog::minimizeToIndicator()
{
    hide();
    if (m_miniWindow) {
        m_miniWindow->show();
        m_miniWindow->raise();
    }
}

void ChatMasterDialog::restoreFromIndicator()
{
    if (m_miniWindow) {
        m_miniWindow->hide();
    }
    if (m_unreadIndicator) {
        m_unreadIndicator->hide();
    }
    showNormal();
    raise();
    activateWindow();
    ui->messageInput->setFocus();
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
