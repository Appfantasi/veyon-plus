// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QMutex>
#include <QObject>
#include <QQueue>

class WebcamAudioPlayer : public QObject
{
	Q_OBJECT
public:
	explicit WebcamAudioPlayer(QObject* parent = nullptr);
	~WebcamAudioPlayer() override;

	bool start();
	void stop();

	void enqueuePcm(const QByteArray& pcmData);

	void setMuted(bool muted);
	bool isMuted() const
	{
		return m_muted;
	}

private:
	struct Impl;
	Impl* m_impl{nullptr};
	bool m_muted{false};
};
