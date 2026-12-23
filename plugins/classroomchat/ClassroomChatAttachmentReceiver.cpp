// SPDX-License-Identifier: GPL-2.0-or-later

#include "ClassroomChatAttachmentReceiver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

ClassroomChatAttachmentReceiver::ClassroomChatAttachmentReceiver(const QString& documentsDirectory) :
	m_documentsDirectoryOverride(documentsDirectory)
{
}


ClassroomChatAttachmentReceiver::~ClassroomChatAttachmentReceiver()
{
	cancelAll();
}


bool ClassroomChatAttachmentReceiver::isSafeFileName(const QString& fileName)
{
	if (fileName.isEmpty() || fileName.size() > 255 ||
		fileName == QStringLiteral(".") || fileName == QStringLiteral("..") ||
		fileName.contains(QLatin1Char('/')) || fileName.contains(QLatin1Char('\\')) ||
		fileName.contains(QChar::Null))
	{
		return false;
	}

	for (const auto character : fileName)
	{
		if (character.isNull() || character.category() == QChar::Other_Control)
		{
			return false;
		}
	}
	return QFileInfo(fileName).fileName() == fileName;
}


QString ClassroomChatAttachmentReceiver::collisionSafePath(const QString& directory, const QString& fileName)
{
	const QFileInfo info(fileName);
	const auto baseName = info.completeBaseName();
	const auto suffix = info.suffix();
	const auto extension = suffix.isEmpty() ? QString() : QStringLiteral(".") + suffix;

	auto candidate = QDir(directory).filePath(fileName);
	for (int index = 1; QFileInfo::exists(candidate); ++index)
	{
		candidate = QDir(directory).filePath(
			QStringLiteral("%1 (%2)%3").arg(baseName).arg(index).arg(extension));
	}
	return candidate;
}


ClassroomChatAttachmentReceiver::Result ClassroomChatAttachmentReceiver::begin(
	const QUuid& transferId, const QString& fileName, qint64 fileSize,
	const QByteArray& sha256, Destination destination, const QString& studentFolder)
{
	if (transferId.isNull() || m_transfers.contains(transferId) ||
		!isSafeFileName(fileName) || fileSize <= 0 || fileSize > MaximumFileSize ||
		sha256.size() != 32 || m_transfers.size() >= MaximumActiveTransfers)
	{
		return m_transfers.size() >= MaximumActiveTransfers
			? Result::TooManyTransfers : Result::InvalidMetadata;
	}

	QString relativeDirectory;
	QString legacyRelativeDirectory;
	if (destination == Destination::IncomingTeacherFiles)
	{
		relativeDirectory = QStringLiteral("File ricevuti dal docente");
		legacyRelativeDirectory = QStringLiteral("Incoming teacher files");
	}
	else
	{
		if (!isSafeFileName(studentFolder))
		{
			return Result::InvalidMetadata;
		}
		relativeDirectory = QDir(QStringLiteral("Consegne degli studenti")).filePath(studentFolder);
		legacyRelativeDirectory = QDir(QStringLiteral("Student submissions")).filePath(studentFolder);
	}

	const auto documents = m_documentsDirectoryOverride.isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
		: m_documentsDirectoryOverride;
	if (documents.isEmpty())
	{
		return Result::WriteFailed;
	}

	// Prefer the Italian root, but keep accepting files from installations
	// that still have the previous English root. If both roots exist, migrate
	// files from the matching legacy subfolders without overwriting collisions.
	const auto legacyRoot = QDir(documents).filePath(QStringLiteral("Veyon Plus/Classroom Chat"));
	const auto localizedRoot = QDir(documents).filePath(QStringLiteral("Veyon Plus/Chat Classroom"));
	if (!QFileInfo::exists(localizedRoot) && QFileInfo::exists(legacyRoot))
	{
		if (!QDir().mkpath(QFileInfo(localizedRoot).absolutePath()) ||
			!QDir().rename(legacyRoot, localizedRoot))
		{
			qWarning() << "Classroom Chat: cannot migrate legacy root" << legacyRoot
				<< "to" << localizedRoot;
			return Result::WriteFailed;
		}
	}

	const auto directoryPath = QDir(localizedRoot).filePath(relativeDirectory);
	if (!QDir().mkpath(directoryPath))
	{
		qWarning() << "Classroom Chat: cannot create attachment directory" << directoryPath;
		return Result::WriteFailed;
	}

	const auto migrateLegacyFiles = [&directoryPath](const QString& sourcePath) {
		if (!QFileInfo::exists(sourcePath) ||
			QDir::cleanPath(sourcePath) == QDir::cleanPath(directoryPath))
		{
			return true;
		}
		const QDir sourceDirectory(sourcePath);
		const auto files = sourceDirectory.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
		for (const auto& sourceFile : files)
		{
			const auto targetPath = collisionSafePath(directoryPath, sourceFile.fileName());
			if (!QFile::rename(sourceFile.absoluteFilePath(), targetPath))
			{
				qWarning() << "Classroom Chat: cannot migrate legacy attachment"
					<< sourceFile.absoluteFilePath() << "to" << targetPath;
				return false;
			}
		}
		return true;
	};

	const auto localizedLegacyDirectory = QDir(localizedRoot).filePath(legacyRelativeDirectory);
	const auto englishRootLegacyDirectory = QDir(legacyRoot).filePath(legacyRelativeDirectory);
	if (!migrateLegacyFiles(localizedLegacyDirectory) ||
		!migrateLegacyFiles(englishRootLegacyDirectory))
	{
		return Result::WriteFailed;
	}

	QDir directory;

	auto transfer = std::make_shared<Transfer>();
	transfer->expectedSize = fileSize;
	transfer->expectedSha256 = sha256;

	// Reserve the final name atomically before opening QSaveFile. This prevents
	// two concurrent transfers from selecting the same free name and avoids
	// silently replacing a file created between name selection and commit.
	for (int index = 0; ; ++index)
	{
		const QFileInfo info(fileName);
		const auto baseName = info.completeBaseName();
		const auto suffix = info.suffix();
		const auto extension = suffix.isEmpty() ? QString() : QStringLiteral(".") + suffix;
		const auto candidateName = index == 0 ? fileName
			: QStringLiteral("%1 (%2)%3").arg(baseName).arg(index).arg(extension);
		const auto candidatePath = QDir(directoryPath).filePath(candidateName);
		QFile reservation(candidatePath);
		if (reservation.open(QIODevice::WriteOnly | QIODevice::NewOnly))
		{
			reservation.close();
			transfer->targetPath = candidatePath;
			transfer->reservedTargetPath = true;
			break;
		}
		if (!QFileInfo::exists(candidatePath))
		{
			return Result::WriteFailed;
		}
	}

	transfer->file = std::make_unique<QSaveFile>(transfer->targetPath);
	transfer->file->setDirectWriteFallback(false);
	if (!transfer->file->open(QIODevice::WriteOnly))
	{
		QFile::remove(transfer->targetPath);
		return Result::WriteFailed;
	}

	m_transfers.insert(transferId, transfer);
	return Result::Success;
}


ClassroomChatAttachmentReceiver::Result ClassroomChatAttachmentReceiver::append(
	const QUuid& transferId, quint32 chunkIndex, const QByteArray& data)
{
	const auto it = m_transfers.find(transferId);
	if (it == m_transfers.end())
	{
		return Result::UnknownTransfer;
	}
	const auto& transfer = *it;
	if (data.isEmpty() || data.size() > ChunkSize ||
		chunkIndex != transfer->nextChunkIndex ||
		transfer->receivedSize + data.size() > transfer->expectedSize)
	{
		return Result::InvalidChunk;
	}
	if (transfer->file->write(data) != data.size())
	{
		cancel(transferId);
		return Result::WriteFailed;
	}

	transfer->hash.addData(data);
	transfer->receivedSize += data.size();
	++transfer->nextChunkIndex;
	return Result::Success;
}


ClassroomChatAttachmentReceiver::Result ClassroomChatAttachmentReceiver::finish(
	const QUuid& transferId, QString* savedPath)
{
	const auto it = m_transfers.find(transferId);
	if (it == m_transfers.end())
	{
		return Result::UnknownTransfer;
	}
	const auto transfer = it.value();
	if (transfer->receivedSize != transfer->expectedSize)
	{
		cancel(transferId);
		return Result::SizeMismatch;
	}
	if (transfer->hash.result() != transfer->expectedSha256)
	{
		cancel(transferId);
		return Result::HashMismatch;
	}
	if (!transfer->file->commit())
	{
		cancel(transferId);
		return Result::CommitFailed;
	}
	transfer->reservedTargetPath = false;

	if (savedPath)
	{
		*savedPath = transfer->targetPath;
	}
	m_transfers.remove(transferId);
	return Result::Success;
}


bool ClassroomChatAttachmentReceiver::cancel(const QUuid& transferId)
{
	const auto it = m_transfers.find(transferId);
	if (it == m_transfers.end())
	{
		return false;
	}
	if (it.value()->file)
	{
		it.value()->file->cancelWriting();
	}
	if (it.value()->reservedTargetPath)
	{
		QFile::remove(it.value()->targetPath);
	}
	m_transfers.erase(it);
	return true;
}


void ClassroomChatAttachmentReceiver::cancelAll()
{
	for (auto it = m_transfers.begin(); it != m_transfers.end(); ++it)
	{
		if (it.value()->file)
		{
			it.value()->file->cancelWriting();
		}
		if (it.value()->reservedTargetPath)
		{
			QFile::remove(it.value()->targetPath);
		}
	}
	m_transfers.clear();
}


int ClassroomChatAttachmentReceiver::activeTransferCount() const
{
	return m_transfers.size();
}


qint64 ClassroomChatAttachmentReceiver::receivedSize(const QUuid& transferId) const
{
	const auto it = m_transfers.constFind(transferId);
	return it == m_transfers.cend() ? -1 : it.value()->receivedSize;
}


qint64 ClassroomChatAttachmentReceiver::expectedSize(const QUuid& transferId) const
{
	const auto it = m_transfers.constFind(transferId);
	return it == m_transfers.cend() ? -1 : it.value()->expectedSize;
}
