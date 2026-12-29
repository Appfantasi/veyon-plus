// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDateTime>
#include <QHash>
#include <QStringList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QPushButton;
class QTextBrowser;
class QUrl;

class PrivateChatWindow : public QWidget
{
	Q_OBJECT
public:
	enum class Role {
		Teacher,
		Student
	};

	explicit PrivateChatWindow(Role role, QWidget* parent = nullptr);
	~PrivateChatWindow() override = default;

	void ensureConversation(const QString& chatId,
							const QString& title,
							bool isGroup,
							const QStringList& participants);

	void selectConversation(const QString& chatId);

	void appendMessage(const QString& chatId,
					   const QString& senderName,
					   const QString& text,
					   bool isOwnMessage,
					   const QDateTime& timestamp = QDateTime::currentDateTime());

	void appendAttachment(const QString& chatId,
						  const QString& senderName,
						  const QString& attachmentId,
						  const QString& fileName,
						  qint64 fileSize,
						  bool isOwnMessage,
						  const QDateTime& timestamp = QDateTime::currentDateTime());

	void setTransferProgress(const QString& label, qint64 transferred, qint64 total);
	void clearTransferProgress();

	void appendSystemNotice(const QString& chatId, const QString& notice);

	void markConversationClosed(const QString& chatId);

Q_SIGNALS:
	void messageSubmitted(const QString& chatId, const QString& text);
	void attachmentSelected(const QString& chatId, const QString& filePath);
	void attachmentClicked(const QString& chatId, const QString& attachmentId);
	void conversationClosed(const QString& chatId);

protected:
	void changeEvent(QEvent* event) override;

private:
	struct Conversation {
		QString chatId;
		QString title;
		bool isGroup{false};
		bool closed{false};
		QStringList participants;
		QString htmlHistory;
		int unreadCount{0};
		QListWidgetItem* listItem{nullptr};
	};

	void onConversationSelectionChanged();
	void onSendClicked();
	void onAttachClicked();
	void onAnchorClicked(const QUrl& url);
	void onCloseConversationClicked();
	void refreshCurrentConversationView();
	void updateListItemLabel(Conversation& conv);

	Role m_role;
	QListWidget* m_conversationList{nullptr};
	QLabel* m_headerTitleLabel{nullptr};
	QLabel* m_headerParticipantsLabel{nullptr};
	QPushButton* m_closeChatButton{nullptr};
	QTextBrowser* m_historyView{nullptr};
	QLineEdit* m_inputEdit{nullptr};
	QPushButton* m_attachButton{nullptr};
	QPushButton* m_sendButton{nullptr};
	QLabel* m_transferStatusLabel{nullptr};
	QProgressBar* m_transferProgressBar{nullptr};

	QHash<QString, Conversation> m_conversations;
	QString m_currentChatId;
};
