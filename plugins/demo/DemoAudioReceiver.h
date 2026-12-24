// SPDX-FileCopyrightText: 2026 OpenAI
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QObject>
#include <QHostAddress>
#include <QUuid>
#include "../webcam/WebcamOpusDecoder.h"
#include "../webcam/WebcamStreamReceiver.h"
class QAudioSink;
class QIODevice;
class DemoAudioReceiver final : public QObject
{
public:
	explicit DemoAudioReceiver(QObject* parent = nullptr);
	~DemoAudioReceiver() override;
	bool start(const QHostAddress& groupAddress, quint16 port, const QUuid& sessionId,
			   const QByteArray& authenticationKey, QString* errorMessage = nullptr);
	void stop();
	bool isRunning() const;
private:
	void writePcm(const QByteArray& pcm);
	WebcamStreamReceiver m_receiver;
	WebcamOpusDecoder m_decoder;
	QAudioSink* m_audioSink{nullptr};
	QIODevice* m_audioOutputDevice{nullptr};
	int m_audioOutputChannels{1};
};
