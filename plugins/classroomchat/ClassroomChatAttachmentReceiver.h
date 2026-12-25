// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QCryptographicHash>
#include <QMap>
#include <QSaveFile>
#include <QString>
#include <QUuid>

#include <memory>

class ClassroomChatAttachmentReceiver final
{
public:
	enum class Destination
	{
		IncomingTeacherFiles,
		StudentSubmissions
	};

	enum class Result
	{
		Success,
		InvalidMetadata,
		TooManyTransfers,
		UnknownTransfer,
		InvalidChunk,
		WriteFailed,
		SizeMismatch,
		HashMismatch,
		CommitFailed
	};

	static constexpr qint64 MaximumFileSize = 2LL * 1024 * 1024 * 1024;
	static constexpr int ChunkSize = 64 * 1024;
	static constexpr int MaximumActiveTransfers = 2;

	explicit ClassroomChatAttachmentReceiver(const QString& documentsDirectory = QString());
	~ClassroomChatAttachmentReceiver();

	Result begin(const QUuid& transferId, const QString& fileName, qint64 fileSize,
				 const QByteArray& sha256, Destination destination,
				 const QString& studentFolder = QString());
	Result append(const QUuid& transferId, quint32 chunkIndex, const QByteArray& data);
	Result finish(const QUuid& transferId, QString* savedPath = nullptr);
	bool cancel(const QUuid& transferId);
	void cancelAll();
	int activeTransferCount() const;
	qint64 receivedSize(const QUuid& transferId) const;
	qint64 expectedSize(const QUuid& transferId) const;

private:
	struct Transfer
	{
		QString targetPath;
		bool reservedTargetPath{false};
		qint64 expectedSize{0};
		qint64 receivedSize{0};
		quint32 nextChunkIndex{0};
		QByteArray expectedSha256;
		QCryptographicHash hash{QCryptographicHash::Sha256};
		std::unique_ptr<QSaveFile> file;
	};

	static bool isSafeFileName(const QString& fileName);
	static QString collisionSafePath(const QString& directory, const QString& fileName);

	QString m_documentsDirectoryOverride;
	QMap<QUuid, std::shared_ptr<Transfer>> m_transfers;
};
