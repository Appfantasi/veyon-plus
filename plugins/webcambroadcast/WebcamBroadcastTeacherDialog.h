#pragma once

#include <QDialog>
#include <QImage>
#include <QStringList>

class WebcamBroadcastConfiguration;
class WebcamBroadcastStreamPipeline;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSlider;

// Finestra di controllo moderna lato docente (fino a 28 PC studenti)
class WebcamBroadcastTeacherDialog : public QDialog
{
    Q_OBJECT

public:
    explicit WebcamBroadcastTeacherDialog(WebcamBroadcastConfiguration* config,
                                               WebcamBroadcastStreamPipeline* pipeline,
                                               int targetStudentCount,
                                               QWidget* parent = nullptr);

    void updateConnectedCount(int count);
    void updateTelemetry(double bitrateMbps, double fps, const QString& encoder);
    void setStreamingState(bool streaming, bool paused);
    void showError(const QString& message);
    void setPreviewFrame(const QImage& frame);

Q_SIGNALS:
    void startRequested();
    void pauseToggled(bool paused);
    void stopRequested();
    void micToggled(bool enabled);
    void camToggled(bool enabled);
    void fullscreenToggled(bool fullscreen);
    void messageBroadcastRequested(const QString& text);

private:
    WebcamBroadcastConfiguration* m_config{nullptr};
    WebcamBroadcastStreamPipeline* m_pipeline{nullptr};
    QLabel* m_statusLabel{nullptr};
    QLabel* m_statsLabel{nullptr};
    QLabel* m_previewLabel{nullptr};
    QComboBox* m_camCombo{nullptr};
    QComboBox* m_micCombo{nullptr};
    QSlider* m_volSlider{nullptr};
    QProgressBar* m_vuBar{nullptr};
    QLineEdit* m_msgEdit{nullptr};
    QPushButton* m_startBtn{nullptr};
    QPushButton* m_pauseBtn{nullptr};
    QPushButton* m_stopBtn{nullptr};
    QCheckBox* m_micCheck{nullptr};
    QCheckBox* m_camCheck{nullptr};
    QCheckBox* m_fullscreenCheck{nullptr};
    int m_targetCount{0};
    int m_connectedCount{0};
    bool m_streaming{false};
};
