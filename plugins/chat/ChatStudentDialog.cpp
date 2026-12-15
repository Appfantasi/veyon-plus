#include "ChatStudentDialog.h"
#include "ui_ChatStudentDialog.h"
#include "ChatPlugin.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

ChatStudentDialog::ChatStudentDialog(ChatPlugin* plugin, QWidget* parent) :
    QDialog(parent),
    ui(new Ui::ChatStudentDialog),
    m_plugin(plugin)
{
    ui->setupUi(this);
    setWindowFlags(Qt::Window | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_ShowWithoutActivating, false);
    connect(ui->sendButton, &QPushButton::clicked, this, &ChatStudentDialog::onSendClicked);
    connect(ui->messageInput, &QLineEdit::returnPressed, this, &ChatStudentDialog::onSendClicked);
    connect(ui->minimizeButton, &QPushButton::clicked, this, &ChatStudentDialog::minimizeToIndicator);

    // Compact floating chat control remains visible while the conversation is hidden.
    m_miniWindow = new QWidget(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint);
    m_miniWindow->setWindowTitle(tr("Chat"));
    auto* layout = new QHBoxLayout(m_miniWindow);
    layout->setContentsMargins(8, 4, 8, 4);
    m_unreadIndicator = new QLabel(QStringLiteral("●"), m_miniWindow);
    m_unreadIndicator->setStyleSheet(QStringLiteral("QLabel { color: #1685ff; font-size: 19px; }"));
    m_unreadIndicator->setToolTip(tr("Nuovi messaggi"));
    m_unreadIndicator->hide();
    auto* restoreButton = new QPushButton(tr("Apri chat"), m_miniWindow);
    layout->addWidget(m_unreadIndicator);
    layout->addWidget(restoreButton);
    m_miniWindow->setFixedSize(145, 42);
    connect(restoreButton, &QPushButton::clicked, this, &ChatStudentDialog::restoreFromIndicator);
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const QRect area = screen->availableGeometry();
        m_miniWindow->move(area.right() - m_miniWindow->width() - 18,
                           area.bottom() - m_miniWindow->height() - 70);
    }
    m_miniWindow->hide();
}

ChatStudentDialog::~ChatStudentDialog()
{
    if (m_miniWindow) {
        delete m_miniWindow;
        m_miniWindow = nullptr;
    }
    delete ui;
}

void ChatStudentDialog::minimizeToIndicator()
{
    hide();
    if (m_miniWindow) {
        m_miniWindow->show();
        m_miniWindow->raise();
    }
}

void ChatStudentDialog::restoreFromIndicator()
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

void ChatStudentDialog::receiveMessage(const QString& msg)
{
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    ui->chatBrowser->append(QStringLiteral("<b>[%1] Docente:</b> %2")
                                .arg(time.toHtmlEscaped(), msg.toHtmlEscaped()));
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
