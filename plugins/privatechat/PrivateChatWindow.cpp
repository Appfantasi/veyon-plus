// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "PrivateChatWindow.h"
#include "ChatAttachmentTransfer.h"

#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

PrivateChatWindow::PrivateChatWindow(Role role, QWidget* parent) :
	QWidget(parent, Qt::Window),
	m_role(role)
{
	setWindowTitle(m_role == Role::Teacher
					   ? tr("Private Chat (Teacher)")
					   : tr("Private Chat (Student)"));
	resize(760, 500);
	setMinimumSize(540, 360);

	auto* rootLayout = new QHBoxLayout(this);
	rootLayout->setContentsMargins(8, 8, 8, 8);

	auto* splitter = new QSplitter(Qt::Horizontal, this);
	rootLayout->addWidget(splitter);

	// Left sidebar: active conversations
	auto* sidebarWidget = new QWidget(splitter);
	auto* sidebarLayout = new QVBoxLayout(sidebarWidget);
	sidebarLayout->setContentsMargins(0, 0, 4, 0);

	auto* sidebarTitle = new QLabel(tr("Conversations"), sidebarWidget);
	sidebarTitle->setStyleSheet(QStringLiteral("font-weight: bold; padding: 4px;"));
	sidebarLayout->addWidget(sidebarTitle);

	m_conversationList = new QListWidget(sidebarWidget);
	m_conversationList->setMinimumWidth(180);
	sidebarLayout->addWidget(m_conversationList);

	// Right pane: header, history, input
	auto* chatPane = new QWidget(splitter);
	auto* chatLayout = new QVBoxLayout(chatPane);
	chatLayout->setContentsMargins(4, 0, 0, 0);

	auto* headerLayout = new QHBoxLayout();
	auto* titleBox = new QVBoxLayout();
	m_headerTitleLabel = new QLabel(tr("Select a conversation"), chatPane);
	m_headerTitleLabel->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: bold;"));
	m_headerParticipantsLabel = new QLabel(chatPane);
	m_headerParticipantsLabel->setStyleSheet(QStringLiteral("color: #606060; font-size: 11px;"));
	m_headerParticipantsLabel->setWordWrap(true);
	titleBox->addWidget(m_headerTitleLabel);
	titleBox->addWidget(m_headerParticipantsLabel);
	headerLayout->addLayout(titleBox, 1);

	m_closeChatButton = new QPushButton(tr("Close chat"), chatPane);
	m_closeChatButton->setVisible(m_role == Role::Teacher);
	m_closeChatButton->setEnabled(false);
	headerLayout->addWidget(m_closeChatButton);
	chatLayout->addLayout(headerLayout);

	m_historyView = new QTextBrowser(chatPane);
	m_historyView->setOpenExternalLinks(false);
	m_historyView->setStyleSheet(QStringLiteral(
		"QTextBrowser { background-color: #f7f9fc; border: 1px solid #d0d7de; border-radius: 6px; padding: 6px; }"));
	chatLayout->addWidget(m_historyView, 1);

	auto* inputLayout = new QHBoxLayout();
	m_inputEdit = new QLineEdit(chatPane);
	m_inputEdit->setPlaceholderText(tr("Type a message..."));
	m_inputEdit->setEnabled(false);
	m_attachButton = new QPushButton(tr("Attach file..."), chatPane);
	m_attachButton->setToolTip(tr("Send an attachment (max 2 GiB per file)"));
	m_attachButton->setEnabled(false);
	m_sendButton = new QPushButton(tr("Send"), chatPane);
	m_sendButton->setEnabled(false);
	m_sendButton->setDefault(true);

	inputLayout->addWidget(m_inputEdit, 1);
	inputLayout->addWidget(m_attachButton);
	inputLayout->addWidget(m_sendButton);
	chatLayout->addLayout(inputLayout);

	auto* transferLayout = new QHBoxLayout();
	m_transferStatusLabel = new QLabel(chatPane);
	m_transferStatusLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #555555;"));
	m_transferProgressBar = new QProgressBar(chatPane);
	m_transferProgressBar->setRange(0, 1000);
	m_transferProgressBar->setTextVisible(true);
	m_transferStatusLabel->setVisible(false);
	m_transferProgressBar->setVisible(false);
	transferLayout->addWidget(m_transferStatusLabel);
	transferLayout->addWidget(m_transferProgressBar, 1);
	chatLayout->addLayout(transferLayout);

	splitter->addWidget(sidebarWidget);
	splitter->addWidget(chatPane);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	splitter->setSizes({210, 530});

	connect(m_conversationList, &QListWidget::currentItemChanged,
			this, [this](QListWidgetItem*, QListWidgetItem*) { onConversationSelectionChanged(); });
	connect(m_sendButton, &QPushButton::clicked, this, &PrivateChatWindow::onSendClicked);
	connect(m_attachButton, &QPushButton::clicked, this, &PrivateChatWindow::onAttachClicked);
	connect(m_inputEdit, &QLineEdit::returnPressed, this, &PrivateChatWindow::onSendClicked);
	connect(m_historyView, &QTextBrowser::anchorClicked, this, &PrivateChatWindow::onAnchorClicked);
	connect(m_closeChatButton, &QPushButton::clicked, this, &PrivateChatWindow::onCloseConversationClicked);
}

void PrivateChatWindow::ensureConversation(const QString& chatId,
										   const QString& title,
										   bool isGroup,
										   const QStringList& participants)
{
	auto it = m_conversations.find(chatId);
	if (it != m_conversations.end())
	{
		it->title = title;
		it->isGroup = isGroup;
		it->participants = participants;
		it->closed = false;
		updateListItemLabel(*it);
		if (m_currentChatId == chatId)
		{
			refreshCurrentConversationView();
		}
		return;
	}

	Conversation conv;
	conv.chatId = chatId;
	conv.title = title;
	conv.isGroup = isGroup;
	conv.participants = participants;
	conv.listItem = new QListWidgetItem(m_conversationList);
	conv.listItem->setData(Qt::UserRole, chatId);
	updateListItemLabel(conv);

	m_conversations.insert(chatId, conv);

	if (m_currentChatId.isEmpty())
	{
		selectConversation(chatId);
	}
}

void PrivateChatWindow::selectConversation(const QString& chatId)
{
	auto it = m_conversations.find(chatId);
	if (it == m_conversations.end())
	{
		return;
	}

	m_currentChatId = chatId;
	it->unreadCount = 0;
	updateListItemLabel(*it);
	m_conversationList->setCurrentItem(it->listItem);
	refreshCurrentConversationView();
	m_inputEdit->setFocus();
}

void PrivateChatWindow::appendMessage(const QString& chatId,
									  const QString& senderName,
									  const QString& text,
									  bool isOwnMessage,
									  const QDateTime& timestamp)
{
	auto it = m_conversations.find(chatId);
	if (it == m_conversations.end())
	{
		return;
	}

	const auto escapedSender = senderName.toHtmlEscaped();
	const auto escapedText = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
	const auto timeStr = timestamp.toString(QStringLiteral("HH:mm"));

	const QString bgColor = isOwnMessage ? QStringLiteral("#dcf8c6") : QStringLiteral("#ffffff");
	const QString align = isOwnMessage ? QStringLiteral("right") : QStringLiteral("left");
	const QString senderColor = isOwnMessage ? QStringLiteral("#1b5e20") : QStringLiteral("#0d47a1");

	const QString block = QStringLiteral(
		"<div style='margin: 6px 2px; text-align: %1;'>"
		"<div style='display: inline-block; background-color: %2; border: 1px solid #d0d7de; "
		"border-radius: 8px; padding: 6px 10px; max-width: 80%; text-align: left;'>"
		"<div style='font-size: 11px; font-weight: bold; color: %3;'>%4 "
		"<span style='font-weight: normal; color: #777777;'>%5</span></div>"
		"<div style='font-size: 13px; color: #111111; margin-top: 2px;'>%6</div>"
		"</div></div>")
							  .arg(align, bgColor, senderColor, escapedSender, timeStr, escapedText);

	it->htmlHistory.append(block);

	const bool windowActive = isVisible() && !isMinimized();
	if (m_currentChatId != chatId || !windowActive)
	{
		if (!isOwnMessage)
		{
			it->unreadCount++;
			updateListItemLabel(*it);
		}
	}

	if (m_currentChatId == chatId)
	{
		refreshCurrentConversationView();
	}
}

void PrivateChatWindow::appendAttachment(const QString& chatId,
										 const QString& senderName,
										 const QString& attachmentId,
										 const QString& fileName,
										 qint64 fileSize,
										 bool isOwnMessage,
										 const QDateTime& timestamp)
{
	auto it = m_conversations.find(chatId);
	if (it == m_conversations.end())
	{
		return;
	}

	const auto escapedSender = senderName.toHtmlEscaped();
	const auto escapedFile = fileName.toHtmlEscaped();
	const auto sizeStr = ChatAttachmentProtocol::formatFileSize(fileSize).toHtmlEscaped();
	const auto timeStr = timestamp.toString(QStringLiteral("HH:mm"));
	const auto linkUrl = QStringLiteral("veyon-attach://%1").arg(attachmentId.toHtmlEscaped());

	const QString bgColor = isOwnMessage ? QStringLiteral("#dcf8c6") : QStringLiteral("#ffffff");
	const QString align = isOwnMessage ? QStringLiteral("right") : QStringLiteral("left");
	const QString senderColor = isOwnMessage ? QStringLiteral("#1b5e20") : QStringLiteral("#0d47a1");
	const QString actionLabel = isOwnMessage ? tr("Open / Save") : tr("Download");

	const QString block = QStringLiteral(
		"<div style='margin: 6px 2px; text-align: %1;'>"
		"<div style='display: inline-block; background-color: %2; border: 1px solid #90caf9; "
		"border-radius: 8px; padding: 8px 12px; max-width: 80%; text-align: left;'>"
		"<div style='font-size: 11px; font-weight: bold; color: %3;'>%4 "
		"<span style='font-weight: normal; color: #777777;'>%5</span></div>"
		"<div style='font-size: 13px; color: #111111; margin-top: 4px;'>"
		"&#128206; <b>%6</b> <span style='color: #555555;'>(%7)</span> &mdash; "
		"<a href='%8' style='color: #1565c0; font-weight: bold;'>%9</a>"
		"</div></div></div>")
							  .arg(align, bgColor, senderColor, escapedSender, timeStr,
								   escapedFile, sizeStr, linkUrl, actionLabel.toHtmlEscaped());

	it->htmlHistory.append(block);

	const bool windowActive = isVisible() && !isMinimized();
	if (m_currentChatId != chatId || !windowActive)
	{
		if (!isOwnMessage)
		{
			it->unreadCount++;
			updateListItemLabel(*it);
		}
	}

	if (m_currentChatId == chatId)
	{
		refreshCurrentConversationView();
	}
}

void PrivateChatWindow::setTransferProgress(const QString& label, qint64 transferred, qint64 total)
{
	m_transferStatusLabel->setText(label);
	m_transferStatusLabel->setVisible(true);
	m_transferProgressBar->setVisible(true);
	if (total > 0)
	{
		const int permille = static_cast<int>((transferred * 1000LL) / total);
		m_transferProgressBar->setValue(qBound(0, permille, 1000));
	}
	else
	{
		m_transferProgressBar->setValue(1000);
	}
}

void PrivateChatWindow::clearTransferProgress()
{
	m_transferStatusLabel->setVisible(false);
	m_transferProgressBar->setVisible(false);
	m_transferStatusLabel->clear();
	m_transferProgressBar->setValue(0);
}

void PrivateChatWindow::appendSystemNotice(const QString& chatId, const QString& notice)
{
	auto it = m_conversations.find(chatId);
	if (it == m_conversations.end())
	{
		return;
	}

	const QString block = QStringLiteral(
		"<div style='margin: 6px 0; text-align: center; color: #666666; font-size: 11px; font-style: italic;'>%1</div>")
							  .arg(notice.toHtmlEscaped());
	it->htmlHistory.append(block);

	if (m_currentChatId == chatId)
	{
		refreshCurrentConversationView();
	}
}

void PrivateChatWindow::markConversationClosed(const QString& chatId)
{
	auto it = m_conversations.find(chatId);
	if (it == m_conversations.end())
	{
		return;
	}

	it->closed = true;
	appendSystemNotice(chatId, tr("This chat has been closed."));
	updateListItemLabel(*it);

	if (m_currentChatId == chatId)
	{
		refreshCurrentConversationView();
	}
}

void PrivateChatWindow::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);

	if (event->type() == QEvent::ActivationChange && isActiveWindow() && !m_currentChatId.isEmpty())
	{
		auto it = m_conversations.find(m_currentChatId);
		if (it != m_conversations.end() && it->unreadCount > 0)
		{
			it->unreadCount = 0;
			updateListItemLabel(*it);
		}
	}
}

void PrivateChatWindow::onConversationSelectionChanged()
{
	auto* item = m_conversationList->currentItem();
	if (!item)
	{
		m_currentChatId.clear();
		refreshCurrentConversationView();
		return;
	}

	const auto chatId = item->data(Qt::UserRole).toString();
	m_currentChatId = chatId;

	auto it = m_conversations.find(chatId);
	if (it != m_conversations.end())
	{
		it->unreadCount = 0;
		updateListItemLabel(*it);
	}

	refreshCurrentConversationView();
}

void PrivateChatWindow::onSendClicked()
{
	if (m_currentChatId.isEmpty())
	{
		return;
	}

	auto it = m_conversations.find(m_currentChatId);
	if (it == m_conversations.end() || it->closed)
	{
		return;
	}

	const auto text = m_inputEdit->text().trimmed();
	if (text.isEmpty())
	{
		return;
	}

	m_inputEdit->clear();
	Q_EMIT messageSubmitted(m_currentChatId, text);
}

void PrivateChatWindow::onAttachClicked()
{
	if (m_currentChatId.isEmpty())
	{
		return;
	}

	auto it = m_conversations.find(m_currentChatId);
	if (it == m_conversations.end() || it->closed)
	{
		return;
	}

	const QString filePath = QFileDialog::getOpenFileName(this, tr("Select attachment (max 2 GiB)"));
	if (filePath.isEmpty())
	{
		return;
	}

	const QFileInfo info(filePath);
	if (!info.exists() || !info.isFile())
	{
		QMessageBox::warning(this, tr("Attachment"), tr("Selected path is not a valid file."));
		return;
	}

	if (info.size() > ChatAttachmentProtocol::MaxAttachmentSize)
	{
		QMessageBox::warning(this,
							 tr("File too large"),
							 tr("The selected file (%1) exceeds the maximum allowed size of 2 GiB.")
								 .arg(ChatAttachmentProtocol::formatFileSize(info.size())));
		return;
	}

	Q_EMIT attachmentSelected(m_currentChatId, filePath);
}

void PrivateChatWindow::onAnchorClicked(const QUrl& url)
{
	if (m_currentChatId.isEmpty() || url.scheme() != QStringLiteral("veyon-attach"))
	{
		return;
	}

	const QString attachmentId = url.host().isEmpty() ? url.path() : url.host();
	if (!attachmentId.isEmpty())
	{
		Q_EMIT attachmentClicked(m_currentChatId, attachmentId);
	}
}

void PrivateChatWindow::onCloseConversationClicked()
{
	if (m_currentChatId.isEmpty())
	{
		return;
	}

	const auto chatId = m_currentChatId;
	auto it = m_conversations.find(chatId);
	if (it != m_conversations.end())
	{
		delete it->listItem;
		m_conversations.erase(it);
	}

	m_currentChatId.clear();
	if (m_conversationList->count() > 0)
	{
		m_conversationList->setCurrentRow(0);
	}
	else
	{
		refreshCurrentConversationView();
	}

	Q_EMIT conversationClosed(chatId);
}

void PrivateChatWindow::refreshCurrentConversationView()
{
	auto it = m_conversations.find(m_currentChatId);
	if (it == m_conversations.end())
	{
		m_headerTitleLabel->setText(tr("Select a conversation"));
		m_headerParticipantsLabel->clear();
		m_historyView->clear();
		m_inputEdit->setEnabled(false);
		m_attachButton->setEnabled(false);
		m_sendButton->setEnabled(false);
		m_closeChatButton->setEnabled(false);
		return;
	}

	m_headerTitleLabel->setText(it->title);
	if (it->isGroup && !it->participants.isEmpty())
	{
		m_headerParticipantsLabel->setText(tr("Participants: %1").arg(it->participants.join(QStringLiteral(", "))));
		m_headerParticipantsLabel->setVisible(true);
	}
	else
	{
		m_headerParticipantsLabel->clear();
		m_headerParticipantsLabel->setVisible(false);
	}

	m_historyView->setHtml(it->htmlHistory);
	if (auto* sb = m_historyView->verticalScrollBar())
	{
		sb->setValue(sb->maximum());
	}

	const bool canSend = !it->closed;
	m_inputEdit->setEnabled(canSend);
	m_attachButton->setEnabled(canSend);
	m_sendButton->setEnabled(canSend);
	m_closeChatButton->setEnabled(true);
}

void PrivateChatWindow::updateListItemLabel(Conversation& conv)
{
	if (!conv.listItem)
	{
		return;
	}

	QString prefix = conv.isGroup ? QStringLiteral("[Group] ") : QStringLiteral("[1:1] ");
	QString suffix = conv.unreadCount > 0 ? QStringLiteral(" (%1)").arg(conv.unreadCount) : QString();
	if (conv.closed)
	{
		suffix.append(tr(" [closed]"));
	}
	conv.listItem->setText(prefix + conv.title + suffix);
}
