#pragma once

#include "Configuration/Object.h"
#include "Configuration/Store.h"

#include <QObject>
#include <QString>

// Oggetto di configurazione reale e persistente del plugin Webcam Broadcast Docente
// Compatibile con Veyon Master 4.11.7+ (separato da webcam.dll)
class WebcamBroadcastConfiguration : public Configuration::Object
{
    Q_OBJECT

public:
    explicit WebcamBroadcastConfiguration(QObject* parent = nullptr);

    void loadFromSettings();
    void saveToSettings() const;

    // Genera una nuova chiave SRTP AES-128 casuale (30 byte master key + salt in Base64)
    static QString generateSrtpKeyBase64();
    void rotateSrtpKey();

    // Getter / Setter espliciti
    QString videoDevice() const { return m_videoDevice; }
    void setVideoDevice(const QString& v);

    QString audioDevice() const { return m_audioDevice; }
    void setAudioDevice(const QString& v);

    QString resolution() const { return m_resolution; }
    void setResolution(const QString& v);

    int fps() const { return m_fps; }
    void setFps(int v);

    int videoBitrateKbps() const { return m_videoBitrateKbps; }
    void setVideoBitrateKbps(int v);

    QString hardwareAccel() const { return m_hardwareAccel; }
    void setHardwareAccel(const QString& v);

    bool enableVideo() const { return m_enableVideo; }
    void setEnableVideo(bool v);

    bool enableAudio() const { return m_enableAudio; }
    void setEnableAudio(bool v);

    int micVolumePercent() const { return m_micVolumePercent; }
    void setMicVolumePercent(int v);

    bool noiseSuppression() const { return m_noiseSuppression; }
    void setNoiseSuppression(bool v);

    bool echoCancellation() const { return m_echoCancellation; }
    void setEchoCancellation(bool v);

    QString multicastAddress() const { return m_multicastAddress; }
    void setMulticastAddress(const QString& v);

    int multicastTtl() const { return m_multicastTtl; }
    void setMulticastTtl(int v);

    int videoPort() const { return m_videoPort; }
    void setVideoPort(int v);

    int audioPort() const { return m_audioPort; }
    void setAudioPort(int v);

    bool srtpEnabled() const { return m_srtpEnabled; }
    void setSrtpEnabled(bool v);

    QString srtpKeyBase64() const { return m_srtpKeyBase64; }
    void setSrtpKeyBase64(const QString& v);

    bool requireStudentConsent() const { return m_requireStudentConsent; }
    void setRequireStudentConsent(bool v);

    bool preventStudentClose() const { return m_preventStudentClose; }
    void setPreventStudentClose(bool v);

    bool alwaysOnTop() const { return m_alwaysOnTop; }
    void setAlwaysOnTop(bool v);

    QString displayMode() const { return m_displayMode; }
    void setDisplayMode(const QString& v);

    QString ffmpegBinaryPath() const { return m_ffmpegBinaryPath; }
    void setFfmpegBinaryPath(const QString& v);

    QString teacherMessage() const { return m_teacherMessage; }
    void setTeacherMessage(const QString& v);

Q_SIGNALS:
    void configurationChanged();

private:
    QString m_videoDevice;
    QString m_audioDevice;
    QString m_resolution{QStringLiteral("1280x720")};
    int m_fps{30};
    int m_videoBitrateKbps{2200};
    QString m_hardwareAccel{QStringLiteral("auto")};
    bool m_enableVideo{true};
    bool m_enableAudio{true};
    int m_micVolumePercent{100};
    bool m_noiseSuppression{true};
    bool m_echoCancellation{true};
    QString m_multicastAddress{QStringLiteral("239.255.42.10")};
    int m_multicastTtl{1};
    int m_videoPort{5004};
    int m_audioPort{5006};
    bool m_srtpEnabled{true};
    QString m_srtpKeyBase64;
    bool m_requireStudentConsent{false};
    bool m_preventStudentClose{true};
    bool m_alwaysOnTop{true};
    QString m_displayMode{QStringLiteral("floating_ontop")};
    QString m_ffmpegBinaryPath;
    QString m_teacherMessage{QStringLiteral("In attesa della lezione del docente...")};
};
