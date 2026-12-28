// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QString>

class ClassroomChatAttachmentSender final
{
public:
	static constexpr qint64 MaximumFileSize = 2LL * 1024 * 1024 * 1024;
	static constexpr int ChunkSize = 64 * 1024;

	bool open(const QString& path);
	bool readNextChunk(QByteArray* data, quint32* chunkIndex, bool* isLastChunk);
	void close();

	bool isOpen() const { return m_file.isOpen(); }
	QString fileName() const { return m_file.fileName().isEmpty() ? QString() : QFileInfo(m_file.fileName()).fileName(); }
	qint64 fileSize() const { return m_fileSize; }
	qint64 bytesRead() const { return m_bytesRead; }
	QByteArray sha256() const { return m_sha256; }
	QString errorString() const { return m_error; }

private:
	QFile m_file;
	qint64 m_fileSize{0};
	qint64 m_bytesRead{0};
	quint32 m_nextChunkIndex{0};
	QByteArray m_sha256;
	QCryptographicHash m_streamHash{QCryptographicHash::Sha256};
	QString m_error;
	bool m_finished{false};
};
