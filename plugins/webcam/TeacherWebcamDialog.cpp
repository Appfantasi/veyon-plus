// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "TeacherWebcamDialog.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

TeacherWebcamDialog::TeacherWebcamDialog(const QStringList& devices, QWidget* parent) :
	QWidget(parent, Qt::Window)
{
	setWindowTitle(tr("Teacher Webcam Broadcast"));
	resize(520, 420);
	setMinimumSize(400, 320);

	auto* layout = new QVBoxLayout(this);

	auto* topRow = new QHBoxLayout();
	topRow->addWidget(new QLabel(tr("Camera:"), this));
	m_cameraCombo = new QComboBox(this);
	if (devices.isEmpty())
	{
		m_cameraCombo->addItem(tr("Default Camera"));
	}
	else
	{
		m_cameraCombo->addItems(devices);
	}
	topRow->addWidget(m_cameraCombo, 1);
	layout->addLayout(topRow);

	m_previewLabel = new QLabel(tr("Starting webcam & audio..."), this);
	m_previewLabel->setAlignment(Qt::AlignCenter);
	m_previewLabel->setMinimumHeight(240);
	m_previewLabel->setStyleSheet(QStringLiteral("background-color: #111111; color: #cccccc; border-radius: 6px;"));
	layout->addWidget(m_previewLabel, 1);

	m_statusLabel = new QLabel(tr("Connected students: 0"), this);
	layout->addWidget(m_statusLabel);

	auto* btnRow = new QHBoxLayout();
	m_muteMicButton = new QPushButton(tr("Mute Microphone"), this);
	m_muteMicButton->setCheckable(true);
	btnRow->addWidget(m_muteMicButton);

	btnRow->addStretch(1);

	m_stopButton = new QPushButton(tr("Stop Broadcast"), this);
	m_stopButton->setStyleSheet(QStringLiteral("background-color: #c62828; color: white; font-weight: bold; padding: 6px 14px;"));
	btnRow->addWidget(m_stopButton);
	layout->addLayout(btnRow);

	connect(m_cameraCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, &TeacherWebcamDialog::cameraChanged);
	connect(m_muteMicButton, &QPushButton::toggled, this, [this](bool checked) {
		m_muteMicButton->setText(checked ? tr("Unmute Microphone") : tr("Mute Microphone"));
		Q_EMIT micMuteToggled(checked);
	});
	connect(m_stopButton, &QPushButton::clicked, this, &TeacherWebcamDialog::stopRequested);
}

void TeacherWebcamDialog::setPreviewFrame(const QImage& frame)
{
	if (frame.isNull())
	{
		return;
	}
	const auto pixmap = QPixmap::fromImage(frame).scaled(
		m_previewLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
	m_previewLabel->setPixmap(pixmap);
}

void TeacherWebcamDialog::setConnectedStudents(int count)
{
	m_statusLabel->setText(tr("Connected students: %1 (High Quality, Unlimited Bandwidth)").arg(count));
}

void TeacherWebcamDialog::setStatusMessage(const QString& message)
{
	m_statusLabel->setText(message);
}

void TeacherWebcamDialog::closeEvent(QCloseEvent* event)
{
	Q_EMIT stopRequested();
	QWidget::closeEvent(event);
}
