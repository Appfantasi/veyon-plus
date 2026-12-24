// SPDX-FileCopyrightText: 2026 OpenAI
// SPDX-License-Identifier: GPL-2.0-or-later
#include "DemoAudioReceiver.h"
#include <QAbstractSocket>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QIODevice>
#include <QMediaDevices>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QDebug>
namespace {
constexpr int DemoAudioReceiveSampleRate = 48000;
QNetworkInterface selectDemoAudioReceiveInterface()
{
	QNetworkInterface best;
	int bestScore = -1;
	for (const auto& candidate : QNetworkInterface::allInterfaces())
	{
		const auto flags = candidate.flags();
		if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
			!flags.testFlag(QNetworkInterface::CanMulticast) || flags.testFlag(QNetworkInterface::IsLoopBack))
			continue;
		bool ipv4 = false;
		for (const auto& address : candidate.addressEntries())
			if (address.ip().protocol() == QAbstractSocket::IPv4Protocol &&
				!address.ip().isLoopback() && !address.ip().isNull()) { ipv4 = true; break; }
		if (!ipv4) continue;
		const int score = candidate.type() == QNetworkInterface::Ethernet ? 100 :
						  candidate.type() == QNetworkInterface::Wifi ? 80 : 10;
		if (score > bestScore) { bestScore = score; best = candidate; }
	}
	return best;
}
}
DemoAudioReceiver::DemoAudioReceiver(QObject* parent) : QObject(parent)
{
	connect(&m_receiver, &WebcamStreamReceiver::accessUnitReceived, this,
		[this](const QByteArray& packet, quint64 timestampUsec, bool keyFrame) {
			Q_UNUSED(timestampUsec); Q_UNUSED(keyFrame); m_decoder.decodePacket(packet);
		});
	connect(&m_receiver, &WebcamStreamReceiver::receiverError, this,
		[](const QString& message) { qWarning().noquote() << "Veyon native Demo audio receiver:" << message; });
	connect(&m_decoder, &WebcamOpusDecoder::pcmDecoded, this,
		[this](const QByteArray& pcm) { writePcm(pcm); });
	connect(&m_decoder, &WebcamOpusDecoder::decoderError, this,
		[](const QString& message) { qWarning().noquote() << "Veyon native Demo audio decoder:" << message; });
}
DemoAudioReceiver::~DemoAudioReceiver() { stop(); }
bool DemoAudioReceiver::start(const QHostAddress& group, quint16 port, const QUuid& session,
							  const QByteArray& key, QString* errorMessage)
{
	stop();
	const auto fail = [errorMessage](const QString& message) { if (errorMessage) *errorMessage = message; };
	if (group.protocol() != QAbstractSocket::IPv4Protocol || !group.isMulticast() ||
		port == 0 || session.isNull() || key.size() != 32)
		{ fail(tr("Parametri di ricezione audio non validi.")); return false; }
	const QNetworkInterface network = selectDemoAudioReceiveInterface();
	if (!network.isValid()) { fail(tr("Nessuna scheda LAN attiva compatibile con multicast.")); return false; }
	QString decoderError;
	if (!m_decoder.start(&decoderError)) { fail(decoderError); return false; }
	if (!m_receiver.start(group, port, session, key, network))
		{ fail(tr("Impossibile entrare nel gruppo multicast audio o aprire la porta UDP.")); stop(); return false; }
	const QAudioDevice output = QMediaDevices::defaultAudioOutput();
	if (output.isNull()) { fail(tr("Nessuna uscita audio disponibile sul computer studente.")); stop(); return false; }
	QAudioFormat format;
	format.setDemoAudioReceiveSampleRate(DemoAudioReceiveSampleRate);
	format.setSampleFormat(QAudioFormat::Int16);
	format.setChannelCount(1);
	if (!output.isFormatSupported(format))
	{
		format.setChannelCount(2);
		if (!output.isFormatSupported(format))
			{ fail(tr("L'uscita audio non supporta 48 kHz, 16 bit.")); stop(); return false; }
	}
	m_audioOutputChannels = format.channelCount();
	m_audioSink = new QAudioSink(output, format, this);
	m_audioSink->setBufferSize(DemoAudioReceiveSampleRate * m_audioOutputChannels * int(sizeof(qint16)) / 2);
	m_audioOutputDevice = m_audioSink->start();
	if (!m_audioOutputDevice) { fail(tr("Impossibile avviare l'uscita audio.")); stop(); return false; }
	return true;
}
void DemoAudioReceiver::stop()
{
	m_receiver.stop(); m_decoder.stop();
	if (m_audioSink) { m_audioSink->stop(); delete m_audioSink; m_audioSink = nullptr; }
	m_audioOutputDevice = nullptr;
}
bool DemoAudioReceiver::isRunning() const
{
	return m_receiver.isRunning() && m_decoder.isRunning() && m_audioSink && m_audioOutputDevice;
}
void DemoAudioReceiver::writePcm(const QByteArray& pcm)
{
	if (!m_audioOutputDevice || pcm.isEmpty()) return;
	QByteArray output;
	if (m_audioOutputChannels == 1) output = pcm;
	else
	{
		const qsizetype samples = pcm.size() / qsizetype(sizeof(qint16));
		output.resize(samples * 2 * qsizetype(sizeof(qint16)));
		const auto* input = reinterpret_cast<const qint16*>(pcm.constData());
		auto* destination = reinterpret_cast<qint16*>(output.data());
		for (qsizetype i = 0; i < samples; ++i)
		{
			destination[i * 2] = input[i];
			destination[i * 2 + 1] = input[i];
		}
	}
	qsizetype offset = 0;
	while (offset < output.size())
	{
		const qint64 written = m_audioOutputDevice->write(output.constData() + offset, output.size() - offset);
		if (written <= 0)
		{
			qWarning() << "Veyon native Demo audio playback dropped a PCM block:" << m_audioOutputDevice->errorString();
			return;
		}
		offset += written;
	}
}
