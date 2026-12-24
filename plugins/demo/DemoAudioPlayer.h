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

	bool playPacket(const QByteArray& packet, int stream);
	void stop();

private:
	bool start(int stream);

	OpusDecoder* m_decoders[2]{nullptr, nullptr};
	QAudioSink* m_sinks[2]{nullptr, nullptr};
	QIODevice* m_outputs[2]{nullptr, nullptr};
};
