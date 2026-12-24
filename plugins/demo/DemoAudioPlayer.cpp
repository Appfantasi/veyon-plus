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
constexpr int DecoderChannels = 1;
constexpr int OutputChannels = 2;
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

bool DemoAudioPlayer::start()
{
	if (m_decoder && m_sink && m_output)
	{
		return true;
	}

	stop();

	int opusError = OPUS_OK;
	m_decoder = opus_decoder_create(SampleRate, DecoderChannels, &opusError);
	if (m_decoder == nullptr || opusError != OPUS_OK)
	{
		qWarning() << "Veyon Demo: Opus decoder initialization failed:"
				   << opus_strerror(opusError);
		stop();
		return false;
	}

	const QAudioDevice device = QMediaDevices::defaultAudioOutput();
	if (device.isNull())
	{
		qWarning() << "Veyon Demo: no default audio output device is available";
		stop();
		return false;
	}

	QAudioFormat format;
	format.setSampleRate(SampleRate);
	format.setChannelCount(OutputChannels);
	format.setSampleFormat(QAudioFormat::Int16);
	if (!device.isFormatSupported(format))
	{
		qWarning() << "Veyon Demo: default output device does not support 48 kHz stereo PCM";
		stop();
		return false;
	}

	m_sink = new QAudioSink(device, format, this);
	m_sink->setBufferSize(38400);
	m_output = m_sink->start();
	if (m_output == nullptr)
	{
		qWarning() << "Veyon Demo: failed to start audio output:" << m_sink->error();
		stop();
		return false;
	}

	return true;
}

bool DemoAudioPlayer::playPacket(const QByteArray& packet)
{
	if (packet.isEmpty() || packet.size() > 4000 || !start())
	{
		return false;
	}

	std::array<opus_int16, MaximumSamplesPerPacket * DecoderChannels> decoded{};
	const int samples = opus_decode(
		m_decoder,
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

	std::array<opus_int16, MaximumSamplesPerPacket * OutputChannels> stereo{};
	for (int i = 0; i < samples; ++i)
	{
		stereo[i * OutputChannels] = decoded[i];
		stereo[i * OutputChannels + 1] = decoded[i];
	}

	const auto byteCount = samples * OutputChannels * static_cast<int>(sizeof(opus_int16));
	const char* bytes = reinterpret_cast<const char*>(stereo.data());
	if (m_output->write(bytes, byteCount) != byteCount)
	{
		qWarning() << "Veyon Demo: audio output buffer is full";
		return false;
	}

	return true;
}

void DemoAudioPlayer::stop()
{
	if (m_sink)
	{
		m_sink->stop();
		delete m_sink;
		m_sink = nullptr;
		m_output = nullptr;
	}

	if (m_decoder)
	{
		opus_decoder_destroy(m_decoder);
		m_decoder = nullptr;
	}
}
