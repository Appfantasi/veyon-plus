// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QtEndian>

namespace WebcamProtocol
{
static constexpr quint32 Magic = 0x5657434D; // 'VWCM'
static constexpr int HeaderSize = 9;         // magic (4) + type (1) + payloadSize (4)

static constexpr int AudioSampleRate = 48000;
static constexpr int AudioChannels = 2;
static constexpr int AudioBitsPerSample = 16;

// High quality JPEG (92/100) with zero bandwidth throttling
static constexpr int DefaultJpegQuality = 92;

enum class PacketType : quint8
{
	AuthRequest = 0x01,
	AuthOk = 0x02,
	VideoFrame = 0x03,
	AudioChunk = 0x04
};

inline QByteArray buildPacket(PacketType type, const QByteArray& payload)
{
	QByteArray packet;
	packet.resize(HeaderSize + payload.size());
	auto* dst = reinterpret_cast<uchar*>(packet.data());
	qToLittleEndian<quint32>(Magic, dst);
	dst[4] = static_cast<uchar>(type);
	qToLittleEndian<quint32>(static_cast<quint32>(payload.size()), dst + 5);
	if (!payload.isEmpty())
	{
		memcpy(dst + HeaderSize, payload.constData(), static_cast<size_t>(payload.size()));
	}
	return packet;
}

inline QByteArray buildVideoPayload(quint64 timestampMs, quint32 width, quint32 height, const QByteArray& jpegBytes)
{
	QByteArray payload;
	payload.resize(16 + jpegBytes.size());
	auto* dst = reinterpret_cast<uchar*>(payload.data());
	qToLittleEndian<quint64>(timestampMs, dst);
	qToLittleEndian<quint32>(width, dst + 8);
	qToLittleEndian<quint32>(height, dst + 12);
	if (!jpegBytes.isEmpty())
	{
		memcpy(dst + 16, jpegBytes.constData(), static_cast<size_t>(jpegBytes.size()));
	}
	return payload;
}

inline QByteArray buildAudioPayload(quint64 timestampMs, const QByteArray& pcmBytes)
{
	QByteArray payload;
	payload.resize(8 + pcmBytes.size());
	auto* dst = reinterpret_cast<uchar*>(payload.data());
	qToLittleEndian<quint64>(timestampMs, dst);
	if (!pcmBytes.isEmpty())
	{
		memcpy(dst + 8, pcmBytes.constData(), static_cast<size_t>(pcmBytes.size()));
	}
	return payload;
}
}
