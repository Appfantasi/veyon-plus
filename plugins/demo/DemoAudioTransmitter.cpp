// SPDX-FileCopyrightText: 2026 OpenAI
// SPDX-License-Identifier: GPL-2.0-or-later
#include "DemoAudioTransmitter.h"
#include <QAbstractSocket>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>
#include <QMediaDevices>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QDebug>
#include <algorithm>
#include <cstring>
namespace {
constexpr int DemoAudioTransmitSampleRate = 48000;
constexpr int DemoAudioTransmitSamplesPerPacket = 960;
QNetworkInterface selectDemoAudioTransmitInterface()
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
DemoAudioTransmitter::DemoAudioTransmitter(QObject* parent) : QObject(parent)
{
	connect(&m_encoder, &WebcamOpusEncoder::packetEncoded, this, [this](const QByteArray& packet) {
		if (m_sender.isRunning() && !m_sender.sendAccessUnit(packet, false))
			qWarning() << "Veyon native Demo audio packet could not be sent";
	});
	connect(&m_sender, &WebcamStreamSender::senderError, this,
			[](const QString& message) { qWarning().noquote() << "Veyon native Demo audio sender:" << message; });
}
DemoAudioTransmitter::~DemoAudioTransmitter() { stop(); }
QString DemoAudioTransmitter::multicastGroupAddress() { return QStringLiteral("239.192.0.3"); }
bool DemoAudioTransmitter::start(const QByteArray& audioInputId, const QUuid& sessionId,
								 const QByteArray& authenticationKey, QString* errorMessage)
{
	stop();
	const auto fail = [errorMessage](const QString& message) { if (errorMessage) *errorMessage = message; };
	if (audioInputId.isEmpty() || sessionId.isNull() || authenticationKey.size() != 32)
		{ fail(tr("Parametri della sessione audio non validi.")); return false; }
	const auto devices = QMediaDevices::audioInputs();
	const auto it = std::find_if(devices.cbegin(), devices.cend(),
		[&audioInputId](const QAudioDevice& device) { return device.id() == audioInputId; });
	if (it == devices.cend()) { fail(tr("Il microfono selezionato non è più disponibile.")); return false; }
	QAudioFormat format;
	format.setDemoAudioTransmitSampleRate(DemoAudioTransmitSampleRate);
	format.setSampleFormat(QAudioFormat::Int16);
	format.setChannelCount(1);
	if (!it->isFormatSupported(format))
	{
		format.setChannelCount(2);
		if (!it->isFormatSupported(format))
			{ fail(tr("Il microfono non supporta l'acquisizione a 48 kHz, 16 bit.")); return false; }
	}
	m_audioInputChannels = format.channelCount();
	const QNetworkInterface network = selectDemoAudioTransmitInterface();
	if (!network.isValid()) { fail(tr("Nessuna scheda LAN attiva compatibile con multicast.")); return false; }
	if (!m_sender.start(QHostAddress(multicastGroupAddress()), multicastPort(), sessionId, authenticationKey, network))
		{ fail(tr("Impossibile inizializzare il trasmettitore multicast UDP.")); return false; }
	QString encoderError;
	if (!m_encoder.start(&encoderError)) { fail(encoderError); stop(); return false; }
	m_audioSource = new QAudioSource(*it, format, this);
	m_audioSource->setBufferSize(DemoAudioTransmitSampleRate * m_audioInputChannels * int(sizeof(qint16)) / 10);
	m_audioInputDevice = m_audioSource->start();
	if (!m_audioInputDevice) { fail(tr("Impossibile aprire il microfono selezionato.")); stop(); return false; }
	connect(m_audioInputDevice, &QIODevice::readyRead, this, &DemoAudioTransmitter::readAudioInput);
	return true;
}
void DemoAudioTransmitter::stop()
{
	if (m_audioSource) { m_audioSource->stop(); delete m_audioSource; m_audioSource = nullptr; }
	m_audioInputDevice = nullptr;
	m_audioRawBuffer.clear();
	m_encoder.stop();
	m_sender.stop();
}
bool DemoAudioTransmitter::isRunning() const
{
	return m_audioSource && m_audioInputDevice && m_sender.isRunning() && m_encoder.isRunning();
}
void DemoAudioTransmitter::readAudioInput()
{
	if (!m_audioInputDevice) return;
	m_audioRawBuffer.append(m_audioInputDevice->readAll());
	const int frameBytes = m_audioInputChannels * int(sizeof(qint16));
	const int packetBytes = DemoAudioTransmitSamplesPerPacket * frameBytes;
	while (m_audioRawBuffer.size() >= packetBytes)
	{
		QByteArray mono(DemoAudioTransmitSamplesPerPacket * int(sizeof(qint16)), char(0));
		if (m_audioInputChannels == 1)
			std::memcpy(mono.data(), m_audioRawBuffer.constData(), size_t(mono.size()));
		else
		{
			for (int i = 0; i < DemoAudioTransmitSamplesPerPacket; ++i)
			{
				qint16 left = 0, right = 0;
				const char* sample = m_audioRawBuffer.constData() + i * frameBytes;
				std::memcpy(&left, sample, sizeof(qint16));
				std::memcpy(&right, sample + sizeof(qint16), sizeof(qint16));
				const qint16 mixed = static_cast<qint16>((static_cast<qint32>(left) + right) / 2);
				std::memcpy(mono.data() + i * int(sizeof(qint16)), &mixed, sizeof(qint16));
			}
		}
		m_encoder.encodePcm(mono);
		m_audioRawBuffer.remove(0, packetBytes);
	}
}
