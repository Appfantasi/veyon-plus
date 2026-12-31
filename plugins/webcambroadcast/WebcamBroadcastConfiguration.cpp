#include "WebcamBroadcastConfiguration.h"

#include <QRandomGenerator>
#include <QSettings>

namespace {
const QString kOrg = QStringLiteral("Veyon Solutions");
const QString kApp = QStringLiteral("Veyon");
const QString kGroup = QStringLiteral("webcambroadcast");
}

WebcamBroadcastConfiguration::WebcamBroadcastConfiguration(QObject* parent)
    : Configuration::Object(
          Configuration::Store::Backend::Local,
          Configuration::Store::Scope::System,
          QStringLiteral("WebcamBroadcast"))
{
    setParent(parent);
    loadFromSettings();
    if (m_srtpKeyBase64.isEmpty() && m_srtpEnabled) {
        m_srtpKeyBase64 = generateSrtpKeyBase64();
    }
}

QString WebcamBroadcastConfiguration::generateSrtpKeyBase64()
{
    // 16 byte master key + 14 byte master salt = 30 byte richiesti da AES_CM_128_HMAC_SHA1_80
    QByteArray keyBytes(30, 0);
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < keyBytes.size(); ++i) {
        keyBytes[i] = static_cast<char>(rng->bounded(256));
    }
    return QString::fromLatin1(keyBytes.toBase64());
}

void WebcamBroadcastConfiguration::rotateSrtpKey()
{
    m_srtpKeyBase64 = generateSrtpKeyBase64();
    saveToSettings();
    Q_EMIT configurationChanged();
}

void WebcamBroadcastConfiguration::loadFromSettings()
{
    QSettings s(kOrg, kApp);
    s.beginGroup(kGroup);
    m_videoDevice = s.value(QStringLiteral("VideoDevice"), m_videoDevice).toString();
    m_audioDevice = s.value(QStringLiteral("AudioDevice"), m_audioDevice).toString();
    m_resolution = s.value(QStringLiteral("Resolution"), m_resolution).toString();
    m_fps = s.value(QStringLiteral("Fps"), m_fps).toInt();
    m_videoBitrateKbps = s.value(QStringLiteral("VideoBitrateKbps"), m_videoBitrateKbps).toInt();
    m_hardwareAccel = s.value(QStringLiteral("HardwareAccel"), m_hardwareAccel).toString();
    m_enableVideo = s.value(QStringLiteral("EnableVideo"), m_enableVideo).toBool();
    m_enableAudio = s.value(QStringLiteral("EnableAudio"), m_enableAudio).toBool();
    m_micVolumePercent = s.value(QStringLiteral("MicVolumePercent"), m_micVolumePercent).toInt();
    m_noiseSuppression = s.value(QStringLiteral("NoiseSuppression"), m_noiseSuppression).toBool();
    m_echoCancellation = s.value(QStringLiteral("EchoCancellation"), m_echoCancellation).toBool();
    m_multicastAddress = s.value(QStringLiteral("MulticastAddress"), m_multicastAddress).toString();
    m_multicastTtl = qBound(1, s.value(QStringLiteral("MulticastTtl"), m_multicastTtl).toInt(), 32);
    m_videoPort = s.value(QStringLiteral("VideoPort"), m_videoPort).toInt();
    m_audioPort = s.value(QStringLiteral("AudioPort"), m_audioPort).toInt();
    m_srtpEnabled = s.value(QStringLiteral("SrtpEnabled"), m_srtpEnabled).toBool();
    m_srtpKeyBase64 = s.value(QStringLiteral("SrtpKeyBase64"), m_srtpKeyBase64).toString();
    m_requireStudentConsent = s.value(QStringLiteral("RequireStudentConsent"), m_requireStudentConsent).toBool();
    m_preventStudentClose = s.value(QStringLiteral("PreventStudentClose"), m_preventStudentClose).toBool();
    m_alwaysOnTop = s.value(QStringLiteral("AlwaysOnTop"), m_alwaysOnTop).toBool();
    m_displayMode = s.value(QStringLiteral("DisplayMode"), m_displayMode).toString();
    m_ffmpegBinaryPath = s.value(QStringLiteral("FfmpegBinaryPath"), m_ffmpegBinaryPath).toString();
    m_teacherMessage = s.value(QStringLiteral("TeacherMessage"), m_teacherMessage).toString();
    s.endGroup();
}

void WebcamBroadcastConfiguration::saveToSettings() const
{
    QSettings s(kOrg, kApp);
    s.beginGroup(kGroup);
    s.setValue(QStringLiteral("VideoDevice"), m_videoDevice);
    s.setValue(QStringLiteral("AudioDevice"), m_audioDevice);
    s.setValue(QStringLiteral("Resolution"), m_resolution);
    s.setValue(QStringLiteral("Fps"), m_fps);
    s.setValue(QStringLiteral("VideoBitrateKbps"), m_videoBitrateKbps);
    s.setValue(QStringLiteral("HardwareAccel"), m_hardwareAccel);
    s.setValue(QStringLiteral("EnableVideo"), m_enableVideo);
    s.setValue(QStringLiteral("EnableAudio"), m_enableAudio);
    s.setValue(QStringLiteral("MicVolumePercent"), m_micVolumePercent);
    s.setValue(QStringLiteral("NoiseSuppression"), m_noiseSuppression);
    s.setValue(QStringLiteral("EchoCancellation"), m_echoCancellation);
    s.setValue(QStringLiteral("MulticastAddress"), m_multicastAddress);
    s.setValue(QStringLiteral("MulticastTtl"), m_multicastTtl);
    s.setValue(QStringLiteral("VideoPort"), m_videoPort);
    s.setValue(QStringLiteral("AudioPort"), m_audioPort);
    s.setValue(QStringLiteral("SrtpEnabled"), m_srtpEnabled);
    s.setValue(QStringLiteral("SrtpKeyBase64"), m_srtpKeyBase64);
    s.setValue(QStringLiteral("RequireStudentConsent"), m_requireStudentConsent);
    s.setValue(QStringLiteral("PreventStudentClose"), m_preventStudentClose);
    s.setValue(QStringLiteral("AlwaysOnTop"), m_alwaysOnTop);
    s.setValue(QStringLiteral("DisplayMode"), m_displayMode);
    s.setValue(QStringLiteral("FfmpegBinaryPath"), m_ffmpegBinaryPath);
    s.setValue(QStringLiteral("TeacherMessage"), m_teacherMessage);
    s.endGroup();
    s.sync();
}

#define SET_PROP(Name, Field, Type) \
void WebcamBroadcastConfiguration::set##Name(Type v) { \
    if (Field != v) { Field = v; Q_EMIT configurationChanged(); } \
}

SET_PROP(VideoDevice, m_videoDevice, const QString&)
SET_PROP(AudioDevice, m_audioDevice, const QString&)
SET_PROP(Resolution, m_resolution, const QString&)
SET_PROP(Fps, m_fps, int)
SET_PROP(VideoBitrateKbps, m_videoBitrateKbps, int)
SET_PROP(HardwareAccel, m_hardwareAccel, const QString&)
SET_PROP(EnableVideo, m_enableVideo, bool)
SET_PROP(EnableAudio, m_enableAudio, bool)
SET_PROP(MicVolumePercent, m_micVolumePercent, int)
SET_PROP(NoiseSuppression, m_noiseSuppression, bool)
SET_PROP(EchoCancellation, m_echoCancellation, bool)
SET_PROP(MulticastAddress, m_multicastAddress, const QString&)
SET_PROP(MulticastTtl, m_multicastTtl, int)
SET_PROP(VideoPort, m_videoPort, int)
SET_PROP(AudioPort, m_audioPort, int)
SET_PROP(SrtpEnabled, m_srtpEnabled, bool)
SET_PROP(SrtpKeyBase64, m_srtpKeyBase64, const QString&)
SET_PROP(RequireStudentConsent, m_requireStudentConsent, bool)
SET_PROP(PreventStudentClose, m_preventStudentClose, bool)
SET_PROP(AlwaysOnTop, m_alwaysOnTop, bool)
SET_PROP(DisplayMode, m_displayMode, const QString&)
SET_PROP(FfmpegBinaryPath, m_ffmpegBinaryPath, const QString&)
SET_PROP(TeacherMessage, m_teacherMessage, const QString&)

#undef SET_PROP
