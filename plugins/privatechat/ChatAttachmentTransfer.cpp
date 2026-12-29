// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ChatAttachmentTransfer.h"

#include <QDir>
#include <QFileInfo>
#include <QtEndian>

namespace ChatAttachmentProtocol
{
QString sanitizeFileName(const QString& rawName)
{
	QString name = QFileInfo(rawName).fileName();
	name.replace(QLatin1Char('/'), QLatin1Char('_'));
	name.replace(QLatin1Char('\\'), QLatin1Char('_'));
	name.replace(QStringLiteral(".."), QStringLiteral("_"));
	if (name.isEmpty())
	{
		name = QStringLiteral("attachment.bin");
	}
	return name;
}
}

namespace
{
QByteArray buildRequestHeader(ChatAttachmentProtocol::Mode mode,
							  const QByteArray& token,
							  const QString& attachmentId,
							  qint64 fileSize)
{
	const QByteArray idBytes = attachmentId.toUtf8();
	QByteArray buf;
	buf.resize(4 + 1 + 2 + token.size() + 2 + idBytes.size() + 8);
	auto* p = reinterpret_cast<uchar*>(buf.data());
	qToLittleEndian<quint32>(ChatAttachmentProtocol::Magic, p);
	p[4] = static_cast<uchar>(mode);
	p += 5;
	qToLittleEndian<quint16>(static_cast<quint16>(token.size()), p);
	p += 2;
	if (!token.isEmpty())
	{
		memcpy(p, token.constData(), static_cast<size_t>(token.size()));
		p += token.size();
	}
	qToLittleEndian<quint16>(static_cast<quint16>(idBytes.size()), p);
	p += 2;
	if (!idBytes.isEmpty())
	{
		memcpy(p, idBytes.constData(), static_cast<size_t>(idBytes.size()));
		p += idBytes.size();
	}
	qToLittleEndian<quint64>(static_cast<quint64>(fileSize), p);
	return buf;
}
}

ChatAttachmentServer::ChatAttachmentServer(QObject* parent) :
	QTcpServer(parent)
{
	connect(this, &QTcpServer::newConnection, this, &ChatAttachmentServer::onNewConnection);
}

ChatAttachmentServer::~ChatAttachmentServer()
{
	close();
	const auto sessions = m_sessions;
	for (auto* s : sessions)
	{
		cleanupSession(s);
	}
}

bool ChatAttachmentServer::ensureStarted()
{
	if (isListening())
	{
		return true;
	}
	return listen(QHostAddress::Any, 0);
}

void ChatAttachmentServer::registerDownload(const QString& attachmentId,
											const QString& filePath,
											qint64 fileSize,
											const QByteArray& token)
{
	if (fileSize < 0 || fileSize > ChatAttachmentProtocol::MaxAttachmentSize)
	{
		return;
	}
	m_downloads.insert(attachmentId, DownloadEntry{filePath, fileSize, token});
}

void ChatAttachmentServer::registerExpectedUpload(const QString& attachmentId,
												  const QString& saveFilePath,
												  qint64 expectedSize,
												  const QByteArray& token)
{
	if (expectedSize < 0 || expectedSize > ChatAttachmentProtocol::MaxAttachmentSize)
	{
		return;
	}
	m_uploads.insert(attachmentId, UploadEntry{saveFilePath, expectedSize, token});
}

void ChatAttachmentServer::onNewConnection()
{
	while (hasPendingConnections())
	{
		auto* socket = nextPendingConnection();
		if (!socket)
		{
			continue;
		}

		auto* session = new Session();
		session->socket = socket;
		m_sessions.append(session);

		connect(socket, &QTcpSocket::readyRead, this, [this, session]() {
			onReadyRead(session);
		});
		connect(socket, &QTcpSocket::bytesWritten, this, [this, session](qint64) {
			onBytesWritten(session);
		});
		connect(socket, &QTcpSocket::disconnected, this, [this, session]() {
			onDisconnected(session);
		});
	}
}

void ChatAttachmentServer::onReadyRead(Session* session)
{
	if (!session || !session->socket)
	{
		return;
	}

	if (!session->headerParsed)
	{
		session->readBuffer.append(session->socket->readAll());
		if (session->readBuffer.size() < 7)
		{
			return;
		}

		const auto* base = reinterpret_cast<const uchar*>(session->readBuffer.constData());
		if (qFromLittleEndian<quint32>(base) != ChatAttachmentProtocol::Magic)
		{
			cleanupSession(session);
			return;
		}

		const auto mode = static_cast<ChatAttachmentProtocol::Mode>(base[4]);
		const quint16 tokenLen = qFromLittleEndian<quint16>(base + 5);
		int offset = 7;
		if (session->readBuffer.size() < offset + tokenLen + 2)
		{
			return;
		}

		const QByteArray token = session->readBuffer.mid(offset, tokenLen);
		offset += tokenLen;
		const quint16 idLen = qFromLittleEndian<quint16>(reinterpret_cast<const uchar*>(session->readBuffer.constData() + offset));
		offset += 2;
		if (session->readBuffer.size() < offset + idLen + 8)
		{
			return;
		}

		const QString attachmentId = QString::fromUtf8(session->readBuffer.mid(offset, idLen));
		offset += idLen;
		const qint64 declaredSize = static_cast<qint64>(qFromLittleEndian<quint64>(
			reinterpret_cast<const uchar*>(session->readBuffer.constData() + offset)));
		offset += 8;

		session->readBuffer.remove(0, offset);
		session->headerParsed = true;
		session->mode = mode;
		session->attachmentId = attachmentId;

		if (mode == ChatAttachmentProtocol::Mode::Upload)
		{
			const auto it = m_uploads.constFind(attachmentId);
			if (it == m_uploads.constEnd() ||
				it->token != token ||
				declaredSize < 0 ||
				declaredSize > ChatAttachmentProtocol::MaxAttachmentSize ||
				declaredSize != it->expectedSize)
			{
				const char err = 1;
				session->socket->write(&err, 1);
				session->socket->flush();
				Q_EMIT uploadFailed(attachmentId, tr("Invalid or oversized upload request."));
				cleanupSession(session);
				return;
			}

			QDir().mkpath(QFileInfo(it->saveFilePath).absolutePath());
			session->file = new QFile(it->saveFilePath, session->socket);
			if (!session->file->open(QIODevice::WriteOnly | QIODevice::Truncate))
			{
				const char err = 1;
				session->socket->write(&err, 1);
				session->socket->flush();
				Q_EMIT uploadFailed(attachmentId, tr("Unable to open destination file."));
				cleanupSession(session);
				return;
			}

			session->totalBytes = declaredSize;
			session->transferredBytes = 0;

			const char ok = 0;
			session->socket->write(&ok, 1);

			if (!session->readBuffer.isEmpty())
			{
				const qint64 written = session->file->write(session->readBuffer);
				session->transferredBytes += written;
				session->readBuffer.clear();
			}

			if (session->transferredBytes >= session->totalBytes)
			{
				const QString savedPath = session->file->fileName();
				session->file->close();
				m_uploads.remove(attachmentId);
				Q_EMIT uploadCompleted(attachmentId, savedPath, session->totalBytes);
				cleanupSession(session);
			}
		}
		else if (mode == ChatAttachmentProtocol::Mode::Download)
		{
			const auto it = m_downloads.constFind(attachmentId);
			if (it == m_downloads.constEnd() || it->token != token)
			{
				const char err = 1;
				session->socket->write(&err, 1);
				session->socket->flush();
				cleanupSession(session);
				return;
			}

			session->file = new QFile(it->filePath, session->socket);
			if (!session->file->open(QIODevice::ReadOnly))
			{
				const char err = 1;
				session->socket->write(&err, 1);
				session->socket->flush();
				cleanupSession(session);
				return;
			}

			session->totalBytes = session->file->size();
			session->transferredBytes = 0;

			QByteArray resp(9, 0);
			resp[0] = 0;
			qToLittleEndian<quint64>(static_cast<quint64>(session->totalBytes),
									 reinterpret_cast<uchar*>(resp.data() + 1));
			session->socket->write(resp);
			pumpDownload(session);
		}
		else
		{
			cleanupSession(session);
		}
		return;
	}

	if (session->mode == ChatAttachmentProtocol::Mode::Upload && session->file)
	{
		const QByteArray chunk = session->socket->readAll();
		if (!chunk.isEmpty())
		{
			const qint64 remaining = session->totalBytes - session->transferredBytes;
			const qint64 toWrite = qMin<qint64>(chunk.size(), remaining);
			if (toWrite > 0)
			{
				session->file->write(chunk.constData(), toWrite);
				session->transferredBytes += toWrite;
			}
		}

		if (session->transferredBytes >= session->totalBytes)
		{
			const QString savedPath = session->file->fileName();
			const QString id = session->attachmentId;
			const qint64 total = session->totalBytes;
			session->file->close();
			m_uploads.remove(id);
			Q_EMIT uploadCompleted(id, savedPath, total);
			cleanupSession(session);
		}
	}
}

void ChatAttachmentServer::onBytesWritten(Session* session)
{
	if (!session || !session->headerParsed || session->mode != ChatAttachmentProtocol::Mode::Download)
	{
		return;
	}
	pumpDownload(session);
}

void ChatAttachmentServer::pumpDownload(Session* session)
{
	if (!session || !session->file || !session->socket)
	{
		return;
	}

	while (session->socket->bytesToWrite() < ChatAttachmentProtocol::MaxWriteBacklog && !session->file->atEnd())
	{
		const QByteArray chunk = session->file->read(ChatAttachmentProtocol::ChunkSize);
		if (chunk.isEmpty())
		{
			break;
		}
		session->socket->write(chunk);
		session->transferredBytes += chunk.size();
	}

	if (session->file->atEnd() && session->socket->bytesToWrite() == 0)
	{
		session->socket->disconnectFromHost();
	}
}

void ChatAttachmentServer::onDisconnected(Session* session)
{
	if (session && session->headerParsed && session->mode == ChatAttachmentProtocol::Mode::Upload)
	{
		if (session->transferredBytes < session->totalBytes)
		{
			m_uploads.remove(session->attachmentId);
			Q_EMIT uploadFailed(session->attachmentId, tr("Connection closed before upload completed."));
		}
	}
	cleanupSession(session);
}

void ChatAttachmentServer::cleanupSession(Session* session)
{
	if (!session)
	{
		return;
	}
	m_sessions.removeAll(session);
	if (session->file)
	{
		if (session->file->isOpen())
		{
			session->file->close();
		}
		session->file->deleteLater();
		session->file = nullptr;
	}
	if (session->socket)
	{
		session->socket->disconnect(this);
		session->socket->abort();
		session->socket->deleteLater();
		session->socket = nullptr;
	}
	delete session;
}

ChatAttachmentClient::ChatAttachmentClient(QObject* parent) :
	QObject(parent),
	m_socket(new QTcpSocket(this))
{
	connect(m_socket, &QTcpSocket::connected, this, &ChatAttachmentClient::onConnected);
	connect(m_socket, &QTcpSocket::readyRead, this, &ChatAttachmentClient::onReadyRead);
	connect(m_socket, &QTcpSocket::bytesWritten, this, [this](qint64) { onBytesWritten(); });
	connect(m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
		fail(m_socket->errorString());
	});
}

ChatAttachmentClient::~ChatAttachmentClient()
{
	cleanup();
}

void ChatAttachmentClient::startUpload(const QString& host,
									   int port,
									   const QByteArray& token,
									   const QString& attachmentId,
									   const QString& localFilePath)
{
	cleanup();

	m_mode = ChatAttachmentProtocol::Mode::Upload;
	m_token = token;
	m_attachmentId = attachmentId;
	m_handshakeDone = false;
	m_transferredBytes = 0;

	m_file = new QFile(localFilePath, this);
	if (!m_file->open(QIODevice::ReadOnly))
	{
		fail(tr("Unable to open file for upload."));
		return;
	}

	m_totalBytes = m_file->size();
	if (m_totalBytes > ChatAttachmentProtocol::MaxAttachmentSize)
	{
		fail(tr("File exceeds the 2 GiB maximum size limit."));
		return;
	}

	m_socket->connectToHost(host, static_cast<quint16>(port));
}

void ChatAttachmentClient::startDownload(const QString& host,
										 int port,
										 const QByteArray& token,
										 const QString& attachmentId,
										 const QString& destinationFilePath)
{
	cleanup();

	m_mode = ChatAttachmentProtocol::Mode::Download;
	m_token = token;
	m_attachmentId = attachmentId;
	m_handshakeDone = false;
	m_totalBytes = 0;
	m_transferredBytes = 0;

	m_file = new QFile(destinationFilePath, this);
	if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		fail(tr("Unable to open destination file."));
		return;
	}

	m_socket->connectToHost(host, static_cast<quint16>(port));
}

void ChatAttachmentClient::onConnected()
{
	m_socket->write(buildRequestHeader(m_mode, m_token, m_attachmentId, m_totalBytes));
}

void ChatAttachmentClient::onReadyRead()
{
	if (!m_handshakeDone)
	{
		m_readBuffer.append(m_socket->readAll());
		if (m_mode == ChatAttachmentProtocol::Mode::Upload)
		{
			if (m_readBuffer.isEmpty())
			{
				return;
			}
			const char status = m_readBuffer.at(0);
			m_readBuffer.remove(0, 1);
			if (status != 0)
			{
				fail(tr("Upload rejected by server."));
				return;
			}
			m_handshakeDone = true;
			if (m_totalBytes == 0)
			{
				const QString id = m_attachmentId;
				cleanup();
				Q_EMIT finished(id, true, {});
				return;
			}
			pumpUpload();
		}
		else
		{
			if (m_readBuffer.isEmpty())
			{
				return;
			}
			if (m_readBuffer.at(0) != 0)
			{
				fail(tr("Attachment not available on server."));
				return;
			}
			if (m_readBuffer.size() < 9)
			{
				return;
			}
			m_totalBytes = static_cast<qint64>(qFromLittleEndian<quint64>(
				reinterpret_cast<const uchar*>(m_readBuffer.constData() + 1)));
			m_readBuffer.remove(0, 9);
			m_handshakeDone = true;

			if (!m_readBuffer.isEmpty())
			{
				const qint64 written = m_file->write(m_readBuffer);
				m_transferredBytes += written;
				m_readBuffer.clear();
				Q_EMIT progressChanged(m_attachmentId, m_transferredBytes, m_totalBytes);
			}

			if (m_transferredBytes >= m_totalBytes)
			{
				const QString id = m_attachmentId;
				cleanup();
				Q_EMIT finished(id, true, {});
			}
		}
		return;
	}

	if (m_mode == ChatAttachmentProtocol::Mode::Download && m_file)
	{
		const QByteArray chunk = m_socket->readAll();
		if (!chunk.isEmpty())
		{
			const qint64 remaining = m_totalBytes - m_transferredBytes;
			const qint64 toWrite = qMin<qint64>(chunk.size(), remaining);
			if (toWrite > 0)
			{
				m_file->write(chunk.constData(), toWrite);
				m_transferredBytes += toWrite;
				Q_EMIT progressChanged(m_attachmentId, m_transferredBytes, m_totalBytes);
			}
		}

		if (m_transferredBytes >= m_totalBytes)
		{
			const QString id = m_attachmentId;
			cleanup();
			Q_EMIT finished(id, true, {});
		}
	}
}

void ChatAttachmentClient::onBytesWritten()
{
	if (!m_handshakeDone || m_mode != ChatAttachmentProtocol::Mode::Upload)
	{
		return;
	}
	pumpUpload();
}

void ChatAttachmentClient::pumpUpload()
{
	if (!m_file || !m_socket)
	{
		return;
	}

	while (m_socket->bytesToWrite() < ChatAttachmentProtocol::MaxWriteBacklog && !m_file->atEnd())
	{
		const QByteArray chunk = m_file->read(ChatAttachmentProtocol::ChunkSize);
		if (chunk.isEmpty())
		{
			break;
		}
		m_socket->write(chunk);
		m_transferredBytes += chunk.size();
		Q_EMIT progressChanged(m_attachmentId, m_transferredBytes, m_totalBytes);
	}

	if (m_file->atEnd() && m_socket->bytesToWrite() == 0)
	{
		const QString id = m_attachmentId;
		cleanup();
		Q_EMIT finished(id, true, {});
	}
}

void ChatAttachmentClient::fail(const QString& reason)
{
	const QString id = m_attachmentId;
	cleanup();
	Q_EMIT finished(id, false, reason);
}

void ChatAttachmentClient::cleanup()
{
	if (m_file)
	{
		if (m_file->isOpen())
		{
			m_file->close();
		}
		m_file->deleteLater();
		m_file = nullptr;
	}
	if (m_socket)
	{
		m_socket->abort();
	}
	m_readBuffer.clear();
}
