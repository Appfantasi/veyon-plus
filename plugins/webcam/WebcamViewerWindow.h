// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QImage>
#include <QWidget>

class QLabel;
class QPushButton;

class WebcamViewerWindow : public QWidget
{
	Q_OBJECT
public:
	explicit WebcamViewerWindow(bool fullscreen, QWidget* parent = nullptr);
	~WebcamViewerWindow() override = default;

	void setFrame(const QImage& frame);
	void setStatusText(const QString& status);

Q_SIGNALS:
	void muteToggled(bool muted);

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	QImage m_currentFrame;
	QLabel* m_statusLabel{nullptr};
	QPushButton* m_muteButton{nullptr};
	QPushButton* m_fullscreenButton{nullptr};
	bool m_muted{false};
};
