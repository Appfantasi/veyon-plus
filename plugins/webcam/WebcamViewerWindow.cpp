// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamViewerWindow.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

WebcamViewerWindow::WebcamViewerWindow(bool fullscreen, QWidget* parent) :
	QWidget(parent, Qt::Window)
{
	setWindowTitle(tr("Teacher Webcam"));
	resize(960, 600);
	setMinimumSize(480, 320);

	auto* rootLayout = new QVBoxLayout(this);
	rootLayout->setContentsMargins(0, 0, 0, 0);

	auto* topBar = new QWidget(this);
	topBar->setStyleSheet(QStringLiteral("background-color: rgba(25, 28, 32, 210); color: white;"));
	auto* barLayout = new QHBoxLayout(topBar);
	barLayout->setContentsMargins(10, 6, 10, 6);

	m_statusLabel = new QLabel(tr("Connecting to teacher webcam..."), topBar);
	m_statusLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
	barLayout->addWidget(m_statusLabel, 1);

	m_muteButton = new QPushButton(tr("Mute Audio"), topBar);
	m_muteButton->setCheckable(true);
	barLayout->addWidget(m_muteButton);

	m_fullscreenButton = new QPushButton(tr("Fullscreen"), topBar);
	m_fullscreenButton->setCheckable(true);
	m_fullscreenButton->setChecked(fullscreen);
	barLayout->addWidget(m_fullscreenButton);

	rootLayout->addWidget(topBar);
	rootLayout->addStretch(1);

	connect(m_muteButton, &QPushButton::toggled, this, [this](bool checked) {
		m_muted = checked;
		m_muteButton->setText(checked ? tr("Unmute Audio") : tr("Mute Audio"));
		Q_EMIT muteToggled(checked);
	});

	connect(m_fullscreenButton, &QPushButton::toggled, this, [this](bool checked) {
		if (checked)
		{
			showFullScreen();
		}
		else
		{
			showNormal();
		}
	});

	if (fullscreen)
	{
		showFullScreen();
	}
}

void WebcamViewerWindow::setFrame(const QImage& frame)
{
	m_currentFrame = frame;
	if (!m_statusLabel->text().isEmpty())
	{
		m_statusLabel->setText(tr("Teacher Webcam (%1x%2)").arg(frame.width()).arg(frame.height()));
	}
	update();
}

void WebcamViewerWindow::setStatusText(const QString& status)
{
	m_statusLabel->setText(status);
}

void WebcamViewerWindow::paintEvent(QPaintEvent* event)
{
	Q_UNUSED(event)

	QPainter painter(this);
	painter.fillRect(rect(), Qt::black);

	if (m_currentFrame.isNull())
	{
		return;
	}

	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	const QSize targetSize = m_currentFrame.size().scaled(size(), Qt::KeepAspectRatio);
	const QPoint topLeft((width() - targetSize.width()) / 2,
						 (height() - targetSize.height()) / 2);
	painter.drawImage(QRect(topLeft, targetSize), m_currentFrame);
}
