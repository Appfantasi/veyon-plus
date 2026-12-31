#pragma once

#include "ConfigurationPage.h"

class WebcamBroadcastConfiguration;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;

class WebcamBroadcastConfigPage : public ConfigurationPage
{
    Q_OBJECT

public:
    explicit WebcamBroadcastConfigPage(WebcamBroadcastConfiguration* config,
                                            QWidget* parent = nullptr);

    void resetWidgets() override;
    void connectWidgetsToProperties() override;
    void applyConfiguration() override;

private Q_SLOTS:
    void refreshDevices();
    void checkNetworkPorts();
    void browseFfmpeg();
    void regenerateSrtpKey();

private:
    WebcamBroadcastConfiguration* m_config{nullptr};
    QComboBox* m_videoDeviceCombo{nullptr};
    QComboBox* m_audioDeviceCombo{nullptr};
    QLineEdit* m_multicastEdit{nullptr};
    QSpinBox* m_ttlSpin{nullptr};
    QSpinBox* m_videoPortSpin{nullptr};
    QSpinBox* m_audioPortSpin{nullptr};
    QComboBox* m_resolutionCombo{nullptr};
    QComboBox* m_fpsCombo{nullptr};
    QSpinBox* m_bitrateSpin{nullptr};
    QComboBox* m_hwAccelCombo{nullptr};
    QSlider* m_micVolumeSlider{nullptr};
    QCheckBox* m_enableVideoCheck{nullptr};
    QCheckBox* m_enableAudioCheck{nullptr};
    QCheckBox* m_noiseSuppCheck{nullptr};
    QCheckBox* m_echoCancelCheck{nullptr};
    QCheckBox* m_srtpCheck{nullptr};
    QLineEdit* m_srtpKeyEdit{nullptr};
    QCheckBox* m_consentCheck{nullptr};
    QCheckBox* m_preventCloseCheck{nullptr};
    QCheckBox* m_alwaysOnTopCheck{nullptr};
    QComboBox* m_displayModeCombo{nullptr};
    QLineEdit* m_ffmpegPathEdit{nullptr};
    QLineEdit* m_teacherMsgEdit{nullptr};
    QPushButton* m_refreshBtn{nullptr};
    QPushButton* m_testNetBtn{nullptr};
};
