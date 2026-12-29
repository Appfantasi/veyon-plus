// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QImage>
#include <QStringList>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

class TeacherWebcamDialog : public QWidget
{
	Q_OBJECT
public:
	explicit TeacherWebcamDialog(const QStringList& devices, QWidget* parent = nullptr);
	~TeacherWebcamDialog() override = default;

	void setPreviewFrame(const QImage& frame);
	void setConnectedStudents(int count);
	void setStatusMessage(const QString& message);

Q_SIGNALS:
	void cameraChanged(int deviceIndex);
	void micMuteToggled(bool muted);
	void stopRequested();

protected:
	void closeEvent(QCloseEvent* event) override;

private:
	QLabel* m_previewLabel{nullptr};
	QLabel* m_statusLabel{nullptr};
	QComboBox* m_cameraCombo{nullptr};
	QPushButton* m_muteMicButton{nullptr};
	QPushButton* m_stopButton{nullptr};
};
