// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QObject>

#include <opus/opus.h>

class QAudioSink;
class QIODevice;

class DemoAudioPlayer final : public QObject
{
	Q_OBJECT

public:
	explicit DemoAudioPlayer(QObject* parent = nullptr);
	~DemoAudioPlayer() override;

	bool playPacket(const QByteArray& packet);
	void stop();

private:
	bool start();

	OpusDecoder* m_decoder{nullptr};
	QAudioSink* m_sink{nullptr};
	QIODevice* m_output{nullptr};
};
