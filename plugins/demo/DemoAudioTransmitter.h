// SPDX-FileCopyrightText: 2026 OpenAI
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QObject>
#include <QUuid>
#include "../webcam/WebcamOpusEncoder.h"
#include "../webcam/WebcamStreamSender.h"
class QAudioSource;
class QIODevice;
class DemoAudioTransmitter final : public QObject
{
public:
	explicit DemoAudioTransmitter(QObject* parent = nullptr);
	~DemoAudioTransmitter() override;
	bool start(const QByteArray& audioInputId, const QUuid& sessionId,
			   const QByteArray& authenticationKey, QString* errorMessage = nullptr);
	void stop();
	bool isRunning() const;
	static QString multicastGroupAddress();
	static constexpr quint16 multicastPort() { return 50004; }
private:
	void readAudioInput();
	QAudioSource* m_audioSource{nullptr};
	QIODevice* m_audioInputDevice{nullptr};
	QByteArray m_audioRawBuffer;
	int m_audioInputChannels{1};
	WebcamOpusEncoder m_encoder;
	WebcamStreamSender m_sender;
};
