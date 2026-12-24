// SPDX-License-Identifier: GPL-2.0-or-later

#include "DemoAudioPlayer.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QDebug>
#include <QMediaDevices>

#include <array>

namespace
{
constexpr int SampleRate = 48000;
constexpr int Channels = 2;
constexpr int MaximumSamplesPerPacket = 5760;
}

DemoAudioPlayer::DemoAudioPlayer(QObject* parent) :
	QObject(parent)
{
}

DemoAudioPlayer::~DemoAudioPlayer()
{
	stop();
}

bool DemoAudioPlayer::start(int stream)
{
	if (stream < 0 || stream > 1)
	{
		return false;
	}
	if (m_decoders[stream] && m_sinks[stream] && m_outputs[stream])
	{
		return true;
	}

	int opusError = OPUS_OK;
	m_decoders[stream] = opus_decoder_create(SampleRate, Channels, &opusError);
	if (m_decoders[stream] == nullptr || opusError != OPUS_OK)
	{
		qWarning() << "Veyon Demo: Opus decoder initialization failed:" << opus_strerror(opusError);
		return false;
	}

	const QAudioDevice device = QMediaDevices::defaultAudioOutput();
	if (device.isNull())
	{
		qWarning() << "Veyon Demo: no default audio output device is available";
		return false;
	}

	QAudioFormat format;
	format.setSampleRate(SampleRate);
	format.setChannelCount(Channels);
	format.setSampleFormat(QAudioFormat::Int16);
	if (!device.isFormatSupported(format))
	{
		qWarning() << "Veyon Demo: default output device does not support 48 kHz stereo PCM";
		return false;
	}

	m_sinks[stream] = new QAudioSink(device, format, this);
	m_sinks[stream]->setBufferSize(38400);
	m_outputs[stream] = m_sinks[stream]->start();
	if (m_outputs[stream] == nullptr)
	{
		qWarning() << "Veyon Demo: failed to start audio output:" << m_sinks[stream]->error();
		return false;
	}
	return true;
}

bool DemoAudioPlayer::playPacket(const QByteArray& packet, int stream)
{
	if (packet.isEmpty() || packet.size() > 4000 || !start(stream))
	{
		return false;
	}

	std::array<opus_int16, MaximumSamplesPerPacket * Channels> decoded{};
	const int samples = opus_decode(
		m_decoders[stream],
		reinterpret_cast<const unsigned char*>(packet.constData()),
		static_cast<opus_int32>(packet.size()),
		decoded.data(),
		MaximumSamplesPerPacket,
		0);

	if (samples <= 0)
	{
		qWarning() << "Veyon Demo: Opus packet decode failed:" << opus_strerror(samples);
		return false;
	}

	const auto byteCount = samples * Channels * static_cast<int>(sizeof(opus_int16));
	const char* bytes = reinterpret_cast<const char*>(decoded.data());
		if (m_outputs[stream]->write(bytes, byteCount) != byteCount)
	{
		qWarning() << "Veyon Demo: audio output buffer is full";
		return false;
	}

	return true;
}

void DemoAudioPlayer::stop()
{
	for (int stream = 0; stream < 2; ++stream)
	{
		if (m_sinks[stream])
		{
			m_sinks[stream]->stop();
			delete m_sinks[stream];
			m_sinks[stream] = nullptr;
			m_outputs[stream] = nullptr;
		}
		if (m_decoders[stream])
		{
			opus_decoder_destroy(m_decoders[stream]);
			m_decoders[stream] = nullptr;
		}
	}
}
