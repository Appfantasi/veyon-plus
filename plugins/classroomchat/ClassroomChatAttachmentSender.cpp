// SPDX-License-Identifier: GPL-2.0-or-later

#include "ClassroomChatAttachmentSender.h"

#include <QFileInfo>

bool ClassroomChatAttachmentSender::open(const QString& path)
{
	close();
	if (path.isEmpty())
	{
		m_error = QStringLiteral("Nessun file selezionato.");
		return false;
	}

	const QFileInfo info(path);
	if (!info.exists() || !info.isFile())
	{
		m_error = QStringLiteral("Il file selezionato non esiste oppure non è un file regolare: %1").arg(path);
		return false;
	}
	if (info.size() <= 0)
	{
		m_error = QStringLiteral("Il file è vuoto: %1").arg(info.fileName());
		return false;
	}
	if (info.size() > MaximumFileSize)
	{
		m_error = QStringLiteral("Il file supera il limite massimo di 2 GiB: %1").arg(info.fileName());
		return false;
	}

	// Let QFile perform the authoritative Windows ACL/share-mode check;
	// QFileInfo::isReadable() can disagree with the actual open result.
	m_file.setFileName(info.absoluteFilePath());
	if (!m_file.open(QIODevice::ReadOnly))
	{
		m_error = QStringLiteral("Impossibile aprire %1: %2").arg(info.fileName(), m_file.errorString());
		return false;
	}
	m_fileSize = m_file.size();
	if (m_fileSize <= 0 || m_fileSize > MaximumFileSize)
	{
		close();
		m_error = QStringLiteral("Dimensione file non valida o superiore a 2 GiB: %1").arg(info.fileName());
		return false;
	}

	QCryptographicHash hash(QCryptographicHash::Sha256);
	qint64 hashedBytes = 0;
	while (m_file.atEnd() == false)
	{
		const auto block = m_file.read(ChunkSize);
		if (block.isEmpty())
		{
			const auto error = m_file.errorString().isEmpty()
				? QStringLiteral("Impossibile leggere il file selezionato.") : m_file.errorString();
			close();
			m_error = QStringLiteral("Errore durante la lettura di %1: %2").arg(info.fileName(), error);
			return false;
		}
		hash.addData(block);
		hashedBytes += block.size();
	}
	if (m_file.error() != QFileDevice::NoError || hashedBytes != m_fileSize || m_file.seek(0) == false)
	{
		close();
		m_error = QStringLiteral("Il file %1 è cambiato oppure non è stato letto completamente.").arg(info.fileName());
		return false;
	}

	m_sha256 = hash.result();
	m_bytesRead = 0;
	m_nextChunkIndex = 0;
	m_streamHash.reset();
	m_finished = false;
	m_error.clear();
	return true;
}

bool ClassroomChatAttachmentSender::readNextChunk(QByteArray* data, quint32* chunkIndex, bool* isLastChunk)
{
	if (data == nullptr || chunkIndex == nullptr || isLastChunk == nullptr ||
		m_file.isOpen() == false || m_finished)
	{
		m_error = QStringLiteral("Attachment sender is not ready.");
		return false;
	}

	const auto remaining = m_fileSize - m_bytesRead;
	const auto requested = static_cast<qint64>(ChunkSize) < remaining
		? static_cast<qint64>(ChunkSize) : remaining;
	const auto block = requested > 0 ? m_file.read(requested) : QByteArray{};
	if (requested > 0 && block.size() != requested)
	{
		m_error = m_file.errorString().isEmpty()
			? QStringLiteral("Attachment file changed during transfer.") : m_file.errorString();
		return false;
	}

	*chunkIndex = m_nextChunkIndex++;
	*data = block;
	m_bytesRead += block.size();
	m_streamHash.addData(block);
	*isLastChunk = m_bytesRead == m_fileSize;
	if (*isLastChunk)
	{
		if (m_file.error() != QFileDevice::NoError || m_streamHash.result() != m_sha256)
		{
			m_error = QStringLiteral("Attachment file changed during transfer.");
			return false;
		}
		m_finished = true;
	}
	return true;
}

void ClassroomChatAttachmentSender::close()
{
	if (m_file.isOpen())
	{
		m_file.close();
	}
	m_file.setFileName(QString());
	m_fileSize = 0;
	m_bytesRead = 0;
	m_nextChunkIndex = 0;
	m_sha256.clear();
	m_streamHash.reset();
	m_error.clear();
	m_finished = false;
}
