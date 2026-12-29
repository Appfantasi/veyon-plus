// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QAtomicInteger>
#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QThread>

class WebcamCaptureEngine : public QObject
{
	Q_OBJECT
public:
	explicit WebcamCaptureEngine(QObject* parent = nullptr);
	~WebcamCaptureEngine() override;

	static QStringList availableVideoDevices();

	bool start(int videoDeviceIndex = 0);
	void stop();

	bool isRunning() const
	{
		return m_running.loadAcquire() != 0;
	}

	void setAudioMuted(bool muted);
	bool isAudioMuted() const
	{
		return m_audioMuted.loadAcquire() != 0;
	}

Q_SIGNALS:
	void videoFrameCaptured(const QByteArray& jpegData, int width, int height, quint64 timestampMs);
	void audioChunkCaptured(const QByteArray& pcmData, quint64 timestampMs);
	void previewFrameReady(const QImage& image);
	void captureError(const QString& message);

private:
	void runVideoCapture(int videoDeviceIndex);
	void runAudioCapture();

	QAtomicInt m_running{0};
	QAtomicInt m_audioMuted{0};

	QThread* m_videoThread{nullptr};
	QThread* m_audioThread{nullptr};
};
