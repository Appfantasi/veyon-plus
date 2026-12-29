// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

namespace ChatAttachmentProtocol
{
static constexpr qint64 MaxAttachmentSize = 2LL * 1024LL * 1024LL * 1024LL; // 2 GiB
static constexpr quint32 Magic = 0x56434154; // 'VCAT'
static constexpr qint64 ChunkSize = 256 * 1024;
static constexpr qint64 MaxWriteBacklog = 1024 * 1024;

enum class Mode : quint8 {
	Upload = 1,
	Download = 2
};

inline QString formatFileSize(qint64 bytes)
{
	if (bytes < 1024)
	{
		return QStringLiteral("%1 B").arg(bytes);
	}
	if (bytes < 1024 * 1024)
	{
		return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
	}
	if (bytes < 1024LL * 1024LL * 1024LL)
	{
		return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
	}
	return QStringLiteral("%1 GiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString sanitizeFileName(const QString& rawName);
}

class ChatAttachmentServer : public QTcpServer
{
	Q_OBJECT
public:
	explicit ChatAttachmentServer(QObject* parent = nullptr);
	~ChatAttachmentServer() override;

	bool ensureStarted();

	void registerDownload(const QString& attachmentId,
						  const QString& filePath,
						  qint64 fileSize,
						  const QByteArray& token);

	void registerExpectedUpload(const QString& attachmentId,
								const QString& saveFilePath,
								qint64 expectedSize,
								const QByteArray& token);

Q_SIGNALS:
	void uploadCompleted(const QString& attachmentId, const QString& savedFilePath, qint64 fileSize);
	void uploadFailed(const QString& attachmentId, const QString& reason);

private:
	struct DownloadEntry {
		QString filePath;
		qint64 fileSize{0};
		QByteArray token;
	};

	struct UploadEntry {
		QString saveFilePath;
		qint64 expectedSize{0};
		QByteArray token;
	};

	struct Session {
		QTcpSocket* socket{nullptr};
		bool headerParsed{false};
		ChatAttachmentProtocol::Mode mode{ChatAttachmentProtocol::Mode::Download};
		QString attachmentId;
		QFile* file{nullptr};
		qint64 totalBytes{0};
		qint64 transferredBytes{0};
		QByteArray readBuffer;
	};

	void onNewConnection();
	void onReadyRead(Session* session);
	void onBytesWritten(Session* session);
	void onDisconnected(Session* session);
	void pumpDownload(Session* session);
	void cleanupSession(Session* session);

	QHash<QString, DownloadEntry> m_downloads;
	QHash<QString, UploadEntry> m_uploads;
	QList<Session*> m_sessions;
};

class ChatAttachmentClient : public QObject
{
	Q_OBJECT
public:
	explicit ChatAttachmentClient(QObject* parent = nullptr);
	~ChatAttachmentClient() override;

	void startUpload(const QString& host,
					 int port,
					 const QByteArray& token,
					 const QString& attachmentId,
					 const QString& localFilePath);

	void startDownload(const QString& host,
					   int port,
					   const QByteArray& token,
					   const QString& attachmentId,
					   const QString& destinationFilePath);

Q_SIGNALS:
	void progressChanged(const QString& attachmentId, qint64 transferred, qint64 total);
	void finished(const QString& attachmentId, bool success, const QString& errorMessage);

private:
	void onConnected();
	void onReadyRead();
	void onBytesWritten();
	void pumpUpload();
	void fail(const QString& reason);
	void cleanup();

	QTcpSocket* m_socket{nullptr};
	QFile* m_file{nullptr};
	ChatAttachmentProtocol::Mode m_mode{ChatAttachmentProtocol::Mode::Download};
	QString m_attachmentId;
	QByteArray m_token;
	qint64 m_totalBytes{0};
	qint64 m_transferredBytes{0};
	bool m_handshakeDone{false};
	QByteArray m_readBuffer;
};
