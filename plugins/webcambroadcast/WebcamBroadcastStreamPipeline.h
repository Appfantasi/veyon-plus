#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QProcess>
#include <QTimer>

class WebcamBroadcastConfiguration;

// Pipeline audio/video reale (FFmpeg (libavcodec))
// Trasporto: RTP Multicast (UDP) · Cifratura SRTP AES-128 reale
// Ricezione video integrata via pipe rawvideo rgb24 -> frameReady(QImage)
class WebcamBroadcastStreamPipeline : public QObject
{
    Q_OBJECT

public:
    explicit WebcamBroadcastStreamPipeline(WebcamBroadcastConfiguration* config = nullptr,
                                              QObject* parent = nullptr);
    ~WebcamBroadcastStreamPipeline() override;

    bool startPreview();
    bool startSender(const QString& targetHost);
    bool startReceiver(const QString& targetHost,
                       int videoPort,
                       int audioPort,
                       bool enableVideo,
                       bool enableAudio,
                       const QString& srtpKeyBase64 = QString());
    void setPaused(bool paused);
    void stop();

    bool isRunning() const { return m_running; }
    bool isVerifiedActive() const { return m_streamVerified; }
    QString activeEncoder() const { return m_activeEncoder; }

    // Ricerca affidabile di FFmpeg/FFplay (cartella Veyon -> plugins/ffmpeg -> path custom -> PATH)
    static QString resolveExecutable(const QString& name, const QString& customPath = QString());

    // Controllo conflitto porte UDP / binding multicast
    static bool checkUdpPortAvailable(const QString& host, int port, QString* errorOut = nullptr);

    // Verifica reale su 1 frame (NVENC -> QSV -> AMF -> VA-API -> libx264)
    static bool probeEncoderWorks(const QString& encoder, const QString& ffmpegExe);
    static QString detectBestH264Encoder(const QString& preferred, const QString& ffmpegExe);

    // Rilevamento reale webcam e microfoni (Windows DirectShow / Linux V4L2-Pulse)
    static QStringList detectVideoDevices(const QString& ffmpegExe = QString());
    static QStringList detectAudioDevices(const QString& ffmpegExe = QString());

    // Generazione file SDP (compatibile SRTP e RTP Multicast)
    static QString writeSdpFile(const QString& multicastHost,
                                int videoPort,
                                int audioPort,
                                bool enableVideo,
                                bool enableAudio,
                                bool srtpEnabled);

    static void logDiagnostic(const QString& message);

Q_SIGNALS:
    void frameReady(const QImage& frame);
    void streamVerified();
    void telemetryUpdated(double bitrateMbps, double fps, const QString& encoder);
    void encoderSelected(const QString& encoderName);
    void errorOccurred(const QString& userFriendlyMessage);
    void streamStateChanged(bool running);

private Q_SLOTS:
    void onVideoStderrReady();
    void onVideoStdoutFramePipe();
    void onStartupWatchdog();

private:
    QString classifyFfmpegError(const QString& stderrText) const;
    QStringList buildVideoSenderArgs(const QString& targetHost, const QString& encoder) const;
    QStringList buildAudioSenderArgs(const QString& targetHost) const;
    QStringList buildIntegratedVideoReceiverArgs(const QString& sdpPath, const QString& srtpKey) const;
    QStringList buildAudioReceiverArgs(const QString& sdpPath, const QString& srtpKey) const;
    static void stopProcessGracefully(QProcess* proc);

    WebcamBroadcastConfiguration* m_config{nullptr};
    QProcess* m_videoProcess{nullptr};
    QProcess* m_audioProcess{nullptr};
    QTimer* m_startupWatchdog{nullptr};
    QTimer* m_reconnectTimer{nullptr};
    QByteArray m_frameBuffer;
    int m_frameWidth{1280};
    int m_frameHeight{720};
    QString m_ffmpegExe;
    QString m_ffplayExe;
    QString m_activeEncoder;
    QString m_lastTargetHost;
    QString m_lastSrtpKey;
    int m_lastVideoPort{5004};
    int m_lastAudioPort{5006};
    int m_retryCount{0};
    bool m_lastEnableVideo{true};
    bool m_lastEnableAudio{true};
    bool m_isSender{false};
    bool m_previewOnly{false};
    QString m_videoStderrBuffer;
    bool m_paused{false};
    bool m_running{false};
    bool m_streamVerified{false};
};
