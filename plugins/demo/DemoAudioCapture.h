// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QString>
#include <QThread>

#include <atomic>

class DemoAudioCapture final : public QThread
{
	Q_OBJECT

public:
	explicit DemoAudioCapture(bool systemAudio, const QString& deviceId = {}, QObject* parent = nullptr);
	~DemoAudioCapture() override;

	void startCapture();
	void stopCapture();

Q_SIGNALS:
	void packetCaptured(int stream, const QByteArray& packet);
	void captureError(const QString& message);

protected:
	void run() override;

private:
	std::atomic_bool m_stopRequested{false};
	bool m_systemAudio{true};
	QString m_deviceId;
};
