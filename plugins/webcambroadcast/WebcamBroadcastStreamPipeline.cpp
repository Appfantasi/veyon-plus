#include "WebcamBroadcastStreamPipeline.h"
#include "WebcamBroadcastConfiguration.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QUdpSocket>

namespace {
constexpr int kMaxReconnectAttempts = 5;
constexpr int kStartupWatchdogMs = 6000;
}

WebcamBroadcastStreamPipeline::WebcamBroadcastStreamPipeline(
    WebcamBroadcastConfiguration* config,
    QObject* parent)
    : QObject(parent)
    , m_config(config ? config : new WebcamBroadcastConfiguration(this))
    , m_videoProcess(new QProcess(this))
    , m_audioProcess(new QProcess(this))
    , m_startupWatchdog(new QTimer(this))
    , m_reconnectTimer(new QTimer(this))
{
    m_startupWatchdog->setSingleShot(true);
    m_startupWatchdog->setInterval(kStartupWatchdogMs);

    m_reconnectTimer->setSingleShot(true);

    connect(m_videoProcess, &QProcess::readyReadStandardError,
            this, &WebcamBroadcastStreamPipeline::onVideoStderrReady);
    connect(m_videoProcess, &QProcess::readyReadStandardOutput,
            this, &WebcamBroadcastStreamPipeline::onVideoStdoutFramePipe);
    connect(m_startupWatchdog, &QTimer::timeout,
            this, &WebcamBroadcastStreamPipeline::onStartupWatchdog);

    connect(m_videoProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        const QString msg = tr("Errore esecuzione FFmpeg: %1").arg(m_videoProcess->errorString());
        logDiagnostic(msg);
        Q_EMIT errorOccurred(msg);
    });

    connect(m_videoProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        m_startupWatchdog->stop();
        if (!m_running) return;

        const QString errTail = m_videoStderrBuffer + QString::fromUtf8(m_videoProcess->readAllStandardError());
        m_videoStderrBuffer.clear();

        if (m_previewOnly) {
            m_running = false;
            m_previewOnly = false;
            if (status == QProcess::CrashExit || exitCode != 0) {
                const QString readable = classifyFfmpegError(errTail);
                logDiagnostic(QStringLiteral("Anteprima webcam terminata (codice %1): %2").arg(exitCode).arg(readable));
                Q_EMIT errorOccurred(readable);
            }
            Q_EMIT streamStateChanged(false);
            return;
        }

        if (status == QProcess::CrashExit || exitCode != 0) {
            const QString readable = classifyFfmpegError(errTail);
            logDiagnostic(QStringLiteral("Processo video terminato (codice %1): %2").arg(exitCode).arg(readable));
            Q_EMIT errorOccurred(readable);

            if (m_retryCount < kMaxReconnectAttempts) {
                ++m_retryCount;
                const int delayMs = qMin(15000, 1500 * (1 << (m_retryCount - 1)));
                logDiagnostic(QStringLiteral("Riconnessione %1/%2 tra %3 ms").arg(m_retryCount).arg(kMaxReconnectAttempts).arg(delayMs));
                m_reconnectTimer->start(delayMs);
            } else {
                Q_EMIT errorOccurred(tr("Raggiunto il limite massimo di riconnessioni. Verificare rete o dispositivi."));
                stop();
            }
        }
    });

    connect(m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (!m_running) return;
        if (m_isSender) {
            startSender(m_lastTargetHost);
        } else {
            startReceiver(m_lastTargetHost, m_lastVideoPort, m_lastAudioPort,
                          m_lastEnableVideo, m_lastEnableAudio, m_lastSrtpKey);
        }
    });
}

WebcamBroadcastStreamPipeline::~WebcamBroadcastStreamPipeline()
{
    stop();
}

void WebcamBroadcastStreamPipeline::logDiagnostic(const QString& message)
{
    const QString logPath = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                .filePath(QStringLiteral("webcambroadcast-diag.log"));
    QFile f(logPath);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream ts(&f);
        ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " | " << message << "\n";
    }
    qInfo().noquote() << "[WebcamBroadcast]" << message;
}

QString WebcamBroadcastStreamPipeline::resolveExecutable(const QString& name, const QString& customPath)
{
#ifdef Q_OS_WIN
    const QString exeName = name.endsWith(QStringLiteral(".exe")) ? name : name + QStringLiteral(".exe");
#else
    const QString exeName = name;
#endif
    if (!customPath.isEmpty()) {
        QFileInfo fi(customPath);
        if (fi.isFile() && fi.isExecutable()) return fi.absoluteFilePath();
        const QString sibling = QDir(fi.absolutePath()).filePath(exeName);
        if (QFileInfo::exists(sibling)) return sibling;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    const QString programFilesX86 = qEnvironmentVariable("ProgramFiles(x86)");
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("ffmpeg/") + exeName),
        QDir(appDir).filePath(QStringLiteral("plugins/ffmpeg/") + exeName),
        QDir(appDir).filePath(exeName),
#ifdef Q_OS_WIN
        QDir(programFiles).filePath(QStringLiteral("Veyon/ffmpeg/") + exeName),
        QDir(programFilesX86).filePath(QStringLiteral("Veyon/ffmpeg/") + exeName),
#endif
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return QStandardPaths::findExecutable(exeName);
}

bool WebcamBroadcastStreamPipeline::checkUdpPortAvailable(const QString& host, int port, QString* errorOut)
{
    QUdpSocket sock;
    const QHostAddress addr(host);
    const bool ok = sock.bind(QHostAddress::AnyIPv4, static_cast<quint16>(port), QUdpSocket::ShareAddress);
    if (!ok) {
        if (errorOut) *errorOut = tr("Porta UDP %1 già in uso: %2").arg(port).arg(sock.errorString());
        return false;
    }
    if (addr.isMulticast()) {
        if (!sock.joinMulticastGroup(addr)) {
            if (errorOut) {
                *errorOut = tr("La rete corrente o lo switch VLAN non accetta il gruppo multicast %1 (%2).")
                                .arg(host, sock.errorString());
            }
            return false;
        }
        sock.leaveMulticastGroup(addr);
    }
    return true;
}

bool WebcamBroadcastStreamPipeline::probeEncoderWorks(const QString& encoder, const QString& ffmpegExe)
{
    if (encoder == QStringLiteral("libx264")) return true;
    if (ffmpegExe.isEmpty()) return false;

    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("error");
    if (encoder == QStringLiteral("h264_vaapi")) {
        if (!QFile::exists(QStringLiteral("/dev/dri/renderD128"))) return false;
        args << QStringLiteral("-vaapi_device") << QStringLiteral("/dev/dri/renderD128");
    }
    args << QStringLiteral("-f") << QStringLiteral("lavfi")
         << QStringLiteral("-i") << QStringLiteral("testsrc2=duration=0.1:size=320x240:rate=10")
         << QStringLiteral("-frames:v") << QStringLiteral("1");
    if (encoder == QStringLiteral("h264_vaapi")) {
        args << QStringLiteral("-vf") << QStringLiteral("format=nv12,hwupload");
    } else {
        args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
    }
    args << QStringLiteral("-c:v") << encoder << QStringLiteral("-f") << QStringLiteral("null") << QStringLiteral("-");

    QProcess testProc;
    testProc.start(ffmpegExe, args);
    if (!testProc.waitForFinished(4500)) {
        testProc.kill();
        return false;
    }
    return testProc.exitStatus() == QProcess::NormalExit && testProc.exitCode() == 0;
}

QString WebcamBroadcastStreamPipeline::detectBestH264Encoder(const QString& preferred, const QString& ffmpegExe)
{
    if (preferred == QStringLiteral("nvenc") && probeEncoderWorks(QStringLiteral("h264_nvenc"), ffmpegExe))
        return QStringLiteral("h264_nvenc");
    if (preferred == QStringLiteral("qsv") && probeEncoderWorks(QStringLiteral("h264_qsv"), ffmpegExe))
        return QStringLiteral("h264_qsv");
    if (preferred == QStringLiteral("amf") && probeEncoderWorks(QStringLiteral("h264_amf"), ffmpegExe))
        return QStringLiteral("h264_amf");
    if (preferred == QStringLiteral("vaapi") && probeEncoderWorks(QStringLiteral("h264_vaapi"), ffmpegExe))
        return QStringLiteral("h264_vaapi");
    if (preferred == QStringLiteral("software"))
        return QStringLiteral("libx264");

    const QStringList candidates = {
#ifdef Q_OS_WIN
        QStringLiteral("h264_nvenc"),
        QStringLiteral("h264_qsv"),
        QStringLiteral("h264_amf"),
        QStringLiteral("libx264"),
#elif defined(Q_OS_LINUX)
        QStringLiteral("h264_nvenc"),
        QStringLiteral("h264_qsv"),
        QStringLiteral("h264_vaapi"),
        QStringLiteral("libx264"),
#else
        QStringLiteral("libx264"),
#endif
    };
    for (const auto& c : candidates) {
        if (probeEncoderWorks(c, ffmpegExe)) {
            logDiagnostic(QStringLiteral("Encoder hardware selezionato e verificato: ") + c);
            return c;
        }
    }
    return QStringLiteral("libx264");
}

QStringList WebcamBroadcastStreamPipeline::detectVideoDevices(const QString& ffmpegExe)
{
    QStringList devices;
    const QString exe = ffmpegExe.isEmpty() ? resolveExecutable(QStringLiteral("ffmpeg")) : ffmpegExe;
#ifdef Q_OS_WIN
    if (exe.isEmpty()) return devices;
    QProcess p;
    p.start(exe, {QStringLiteral("-hide_banner"), QStringLiteral("-list_devices"), QStringLiteral("true"),
                  QStringLiteral("-f"), QStringLiteral("dshow"), QStringLiteral("-i"), QStringLiteral("dummy")});
    if (!p.waitForFinished(3500)) {
        p.kill();
        p.waitForFinished(500);
        logDiagnostic(QStringLiteral("Timeout durante il rilevamento webcam DirectShow."));
    } else {
        const QString out = QString::fromUtf8(p.readAllStandardError())
                          + QString::fromUtf8(p.readAllStandardOutput());
        const QRegularExpression re(QStringLiteral(R"re("([^"]+)"\s*\(video\))re"));
        auto it = re.globalMatch(out);
        while (it.hasNext()) devices << it.next().captured(1);
        logDiagnostic(QStringLiteral("Rilevamento DirectShow: %1 webcam trovate.").arg(devices.size()));
        if (devices.isEmpty()) {
            logDiagnostic(QStringLiteral("Output FFmpeg rilevamento webcam: ") + out.right(1800));
        }
    }
#elif defined(Q_OS_LINUX)
    Q_UNUSED(exe)
    const QDir devDir(QStringLiteral("/dev"));
    for (const auto& n : devDir.entryList({QStringLiteral("video*")}, QDir::System, QDir::Name)) {
        devices << devDir.filePath(n);
    }
#endif
    return devices;
}

QStringList WebcamBroadcastStreamPipeline::detectAudioDevices(const QString& ffmpegExe)
{
    QStringList devices;
    const QString exe = ffmpegExe.isEmpty() ? resolveExecutable(QStringLiteral("ffmpeg")) : ffmpegExe;
#ifdef Q_OS_WIN
    if (exe.isEmpty()) return devices;
    QProcess p;
    p.start(exe, {QStringLiteral("-hide_banner"), QStringLiteral("-list_devices"), QStringLiteral("true"),
                  QStringLiteral("-f"), QStringLiteral("dshow"), QStringLiteral("-i"), QStringLiteral("dummy")});
    if (!p.waitForFinished(3500)) {
        p.kill();
        p.waitForFinished(500);
        logDiagnostic(QStringLiteral("Timeout durante il rilevamento microfono DirectShow."));
    } else {
        const QString out = QString::fromUtf8(p.readAllStandardError())
                          + QString::fromUtf8(p.readAllStandardOutput());
        const QRegularExpression re(QStringLiteral(R"re("([^"]+)"\s*\(audio\))re"));
        auto it = re.globalMatch(out);
        while (it.hasNext()) devices << it.next().captured(1);
        logDiagnostic(QStringLiteral("Rilevamento DirectShow: %1 microfoni trovati.").arg(devices.size()));
        if (devices.isEmpty()) {
            logDiagnostic(QStringLiteral("Output FFmpeg rilevamento microfono: ") + out.right(1800));
        }
    }
#elif defined(Q_OS_LINUX)
    Q_UNUSED(exe)
    QProcess p;
    p.start(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sources")});
    if (p.waitForFinished(2500)) {
        for (const auto& line : QString::fromUtf8(p.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QStringList cols = line.split(QLatin1Char('\t'));
            if (cols.size() >= 2 && !cols[1].endsWith(QStringLiteral(".monitor"))) devices << cols[1];
        }
    }
#endif
    return devices;
}

QString WebcamBroadcastStreamPipeline::writeSdpFile(
    const QString& multicastHost, int videoPort, int audioPort,
    bool enableVideo, bool enableAudio, bool srtpEnabled)
{
    const QString sdpPath = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                .filePath(QStringLiteral("webcambroadcast.sdp"));
    QFile file(sdpPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return QString();

    const QString proto = srtpEnabled ? QStringLiteral("RTP/SAVP") : QStringLiteral("RTP/AVP");
    QTextStream out(&file);
    out << "v=0\no=- 0 0 IN IP4 127.0.0.1\ns=Webcam Broadcast Docente\n"
        << "c=IN IP4 " << multicastHost << "/1\nt=0 0\n";
    if (enableVideo) {
        out << "m=video " << videoPort << " " << proto << " 96\n"
            << "a=rtpmap:96 H264/90000\n"
            << "a=fmtp:96 packetization-mode=1;profile-level-id=42e01f\n"
            << "a=framerate:30\nb=AS:2200\n";
    }
    if (enableAudio) {
        out << "m=audio " << audioPort << " " << proto << " 97\n"
            << "a=rtpmap:97 opus/48000/1\n"
            << "a=fmtp:97 minptime=10;useinbandfec=1\nb=AS:64\n";
    }
    return sdpPath;
}

QString WebcamBroadcastStreamPipeline::classifyFfmpegError(const QString& stderrText) const
{
    const QString lower = stderrText.toLower();
    if (lower.contains(QStringLiteral("could not run graph")) || lower.contains(QStringLiteral("device or resource busy")) || lower.contains(QStringLiteral("busy")))
        return tr("La webcam o il microfono è già occupato da un'altra applicazione.");
    if (lower.contains(QStringLiteral("could not find video device")) || lower.contains(QStringLiteral("no such file")))
        return tr("Webcam non trovata: controlla il collegamento USB e le autorizzazioni di Windows.");
    if (lower.contains(QStringLiteral("could not find audio device")))
        return tr("Microfono non disponibile: verifica il dispositivo audio selezionato.");
    if (lower.contains(QStringLiteral("address already in use")) || lower.contains(QStringLiteral("bind failed")))
        return tr("Porta di rete già utilizzata da un'altra trasmissione.");
    if (lower.contains(QStringLiteral("network is unreachable")) || lower.contains(QStringLiteral("cannot assign requested address")))
        return tr("Errore di rete multicast: verifica LAN, VLAN e impostazioni IGMP snooping dello switch.");
    return tr("Errore trasmissione audio/video: %1").arg(stderrText.right(220).trimmed());
}

void WebcamBroadcastStreamPipeline::onVideoStderrReady()
{
    const QString chunk = QString::fromUtf8(m_videoProcess->readAllStandardError());
    if (!chunk.isEmpty()) {
        m_videoStderrBuffer += chunk;
        if (m_videoStderrBuffer.size() > 12000) {
            m_videoStderrBuffer.remove(0, m_videoStderrBuffer.size() - 12000);
        }
    }

    if (!m_previewOnly && (chunk.contains(QStringLiteral("frame=")) || chunk.contains(QStringLiteral("time=")))) {
        if (!m_streamVerified) {
            m_streamVerified = true;
            m_retryCount = 0;
            m_startupWatchdog->stop();
            logDiagnostic(QStringLiteral("Flusso video verificato attivo con dati reali."));
            Q_EMIT streamVerified();
        }
        static const QRegularExpression reBr(QStringLiteral(R"(bitrate=\s*([0-9.]+)kbits/s)"));
        static const QRegularExpression reFps(QStringLiteral(R"(fps=\s*([0-9.]+))"));
        const auto brMatch = reBr.match(chunk);
        const auto fpsMatch = reFps.match(chunk);
        const double mbps = brMatch.hasMatch() ? brMatch.captured(1).toDouble() / 1000.0 : 0.0;
        const double fps = fpsMatch.hasMatch() ? fpsMatch.captured(1).toDouble() : 0.0;
        Q_EMIT telemetryUpdated(mbps, fps, m_activeEncoder);
    }
}

void WebcamBroadcastStreamPipeline::onVideoStdoutFramePipe()
{
    if (m_paused) {
        m_videoProcess->readAllStandardOutput();
        return;
    }

    const int frameBytes = m_frameWidth * m_frameHeight * 3;
    if (frameBytes <= 0) return;

    m_frameBuffer.append(m_videoProcess->readAllStandardOutput());
    while (m_frameBuffer.size() >= frameBytes) {
        QImage frame(reinterpret_cast<const uchar*>(m_frameBuffer.constData()),
                     m_frameWidth, m_frameHeight, m_frameWidth * 3, QImage::Format_RGB888);
        Q_EMIT frameReady(frame.copy());
        m_frameBuffer.remove(0, frameBytes);
        if (!m_streamVerified) {
            m_streamVerified = true;
            m_retryCount = 0;
            m_startupWatchdog->stop();
            if (!m_previewOnly) {
                Q_EMIT streamVerified();
            }
            logDiagnostic(m_previewOnly
                ? QStringLiteral("Anteprima locale webcam attiva.")
                : QStringLiteral("Fotogrammi video ricevuti dal flusso di trasmissione."));
        }
    }
}

void WebcamBroadcastStreamPipeline::onStartupWatchdog()
{
    if (m_running && !m_streamVerified) {
        const QString msg = m_previewOnly
            ? tr("FFmpeg si è avviato, ma non arrivano fotogrammi dalla webcam entro 6 secondi. Verifica il dispositivo DirectShow selezionato.")
            : tr("Avvio processo riuscito ma nessun fotogramma trasmesso entro 6 secondi. Verifica webcam, firewall o rete multicast.");
        const QString details = m_videoStderrBuffer.right(1400).trimmed();
        const QString diagnosticMessage = details.isEmpty()
            ? msg
            : msg + QStringLiteral("\nFFmpeg: ") + details;
        logDiagnostic(diagnosticMessage);
        Q_EMIT errorOccurred(diagnosticMessage);
        if (m_previewOnly) {
            stop();
        }
    }
}

QStringList WebcamBroadcastStreamPipeline::buildVideoSenderArgs(const QString& targetHost, const QString& encoder) const
{
    const QString res = m_config ? m_config->resolution() : QStringLiteral("1280x720");
    const int fps = m_config ? m_config->fps() : 30;
    const int bitrate = m_config ? m_config->videoBitrateKbps() : 2200;
    const int ttl = m_config ? m_config->multicastTtl() : 1;
    const bool srtp = m_config && m_config->srtpEnabled() && !m_config->srtpKeyBase64().isEmpty();

    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("info")
         << QStringLiteral("-stats_period") << QStringLiteral("1")
         << QStringLiteral("-fflags") << QStringLiteral("nobuffer")
         << QStringLiteral("-flags") << QStringLiteral("low_delay");

    QString chosenCam = m_config ? m_config->videoDevice() : QString();
    if (chosenCam.isEmpty()) {
        const auto devs = detectVideoDevices(m_ffmpegExe);
        if (!devs.isEmpty()) chosenCam = devs.first();
    }

#ifdef Q_OS_WIN
    args << QStringLiteral("-f") << QStringLiteral("dshow")
         << QStringLiteral("-rtbufsize") << QStringLiteral("64M")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << res
         << QStringLiteral("-i") << QStringLiteral("video=%1").arg(chosenCam.isEmpty() ? QStringLiteral("Integrated Camera") : chosenCam);
#elif defined(Q_OS_LINUX)
    if (encoder == QStringLiteral("h264_vaapi"))
        args << QStringLiteral("-vaapi_device") << QStringLiteral("/dev/dri/renderD128");
    args << QStringLiteral("-f") << QStringLiteral("v4l2")
         << QStringLiteral("-input_format") << QStringLiteral("mjpeg")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << res
         << QStringLiteral("-i") << (chosenCam.isEmpty() ? QStringLiteral("/dev/video0") : chosenCam);
#else
    args << QStringLiteral("-f") << QStringLiteral("avfoundation")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << res
         << QStringLiteral("-i") << QStringLiteral("0");
#endif

    // Un'unica acquisizione webcam viene divisa in due uscite:
    // H.264/RTP verso gli studenti e rawvideo RGB24 verso la preview locale Qt.
    QString streamLabel = QStringLiteral("[streamsrc]");
    QString filterGraph = QStringLiteral(
        "[0:v]split=2[streamsrc][preview_src];"
        "[preview_src]scale=640:360:force_original_aspect_ratio=decrease,"
        "pad=640:360:(ow-iw)/2:(oh-ih)/2,format=rgb24[preview_out]");
    if (encoder == QStringLiteral("h264_vaapi")) {
        streamLabel = QStringLiteral("[stream_hw]");
        filterGraph = QStringLiteral(
            "[0:v]split=2[streamsrc][preview_src];"
            "[streamsrc]format=nv12,hwupload[stream_hw];"
            "[preview_src]scale=640:360:force_original_aspect_ratio=decrease,"
            "pad=640:360:(ow-iw)/2:(oh-ih)/2,format=rgb24[preview_out]");
    }
    args << QStringLiteral("-filter_complex") << filterGraph
         << QStringLiteral("-map") << streamLabel;

    if (encoder == QStringLiteral("h264_nvenc")) {
        args << QStringLiteral("-c:v") << QStringLiteral("h264_nvenc")
             << QStringLiteral("-preset") << QStringLiteral("p1")
             << QStringLiteral("-tune") << QStringLiteral("ull")
             << QStringLiteral("-rc") << QStringLiteral("cbr")
             << QStringLiteral("-zerolatency") << QStringLiteral("1")
             << QStringLiteral("-bf") << QStringLiteral("0");
    } else if (encoder == QStringLiteral("h264_qsv")) {
        args << QStringLiteral("-c:v") << QStringLiteral("h264_qsv")
             << QStringLiteral("-preset") << QStringLiteral("veryfast")
             << QStringLiteral("-look_ahead") << QStringLiteral("0")
             << QStringLiteral("-async_depth") << QStringLiteral("1")
             << QStringLiteral("-bf") << QStringLiteral("0");
    } else if (encoder == QStringLiteral("h264_amf")) {
        args << QStringLiteral("-c:v") << QStringLiteral("h264_amf")
             << QStringLiteral("-usage") << QStringLiteral("ultralowlatency")
             << QStringLiteral("-rc") << QStringLiteral("cbr")
             << QStringLiteral("-bf") << QStringLiteral("0");
    } else if (encoder == QStringLiteral("h264_vaapi")) {
        args << QStringLiteral("-c:v") << QStringLiteral("h264_vaapi")
             << QStringLiteral("-bf") << QStringLiteral("0");
    } else {
        args << QStringLiteral("-c:v") << QStringLiteral("libx264")
             << QStringLiteral("-preset") << QStringLiteral("ultrafast")
             << QStringLiteral("-tune") << QStringLiteral("zerolatency")
             << QStringLiteral("-profile:v") << QStringLiteral("baseline")
             << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
             << QStringLiteral("-bf") << QStringLiteral("0");
    }

    args << QStringLiteral("-b:v") << QStringLiteral("%1k").arg(bitrate)
         << QStringLiteral("-maxrate") << QStringLiteral("%1k").arg(qRound(bitrate * 1.15))
         << QStringLiteral("-bufsize") << QStringLiteral("%1k").arg(qRound(bitrate * 0.5))
         << QStringLiteral("-g") << QString::number(fps * 1)
         << QStringLiteral("-keyint_min") << QString::number(fps * 1)
         << QStringLiteral("-sc_threshold") << QStringLiteral("0")
         << QStringLiteral("-an");

    if (srtp) {
        args << QStringLiteral("-srtp_out_suite") << QStringLiteral("AES_CM_128_HMAC_SHA1_80")
             << QStringLiteral("-srtp_out_params") << m_config->srtpKeyBase64();
    }

    const QString scheme = srtp ? QStringLiteral("srtp") : QStringLiteral("rtp");
    args << QStringLiteral("-f") << QStringLiteral("rtp")
         << QStringLiteral("%1://%2:%3?ttl=%4&pkt_size=1316&qos=46")
                .arg(scheme, targetHost).arg(m_lastVideoPort).arg(ttl);

    // Seconda uscita: anteprima locale RGB24 letta da QProcess::readyReadStandardOutput.
    args << QStringLiteral("-map") << QStringLiteral("[preview_out]")
         << QStringLiteral("-an")
         << QStringLiteral("-c:v") << QStringLiteral("rawvideo")
         << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24")
         << QStringLiteral("-f") << QStringLiteral("rawvideo")
         << QStringLiteral("pipe:1");
    return args;
}

QStringList WebcamBroadcastStreamPipeline::buildAudioSenderArgs(const QString& targetHost) const
{
    const int ttl = m_config ? m_config->multicastTtl() : 1;
    const double volFactor = (m_config ? m_config->micVolumePercent() : 100) / 100.0;
    const bool srtp = m_config && m_config->srtpEnabled() && !m_config->srtpKeyBase64().isEmpty();

    QString chosenMic = m_config ? m_config->audioDevice() : QString();
    if (chosenMic.isEmpty()) {
        const auto devs = detectAudioDevices(m_ffmpegExe);
        if (!devs.isEmpty()) chosenMic = devs.first();
    }

    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("warning")
         << QStringLiteral("-fflags") << QStringLiteral("nobuffer");
#ifdef Q_OS_WIN
    args << QStringLiteral("-f") << QStringLiteral("dshow")
         << QStringLiteral("-i") << QStringLiteral("audio=%1").arg(chosenMic.isEmpty() ? QStringLiteral("Microphone") : chosenMic);
#else
    args << QStringLiteral("-f") << QStringLiteral("pulse")
         << QStringLiteral("-i") << (chosenMic.isEmpty() ? QStringLiteral("default") : chosenMic);
#endif

    QStringList filters;
    filters << QStringLiteral("volume=%1").arg(QString::number(volFactor, 'f', 2));
    if (m_config && m_config->noiseSuppression()) filters << QStringLiteral("afftdn=nf=-25");
    if (m_config && m_config->echoCancellation()) filters << QStringLiteral("highpass=f=85,lowpass=f=12000");

    args << QStringLiteral("-af") << filters.join(QLatin1Char(','))
         << QStringLiteral("-ar") << QStringLiteral("48000")
         << QStringLiteral("-ac") << QStringLiteral("1")
         << QStringLiteral("-vn")
         << QStringLiteral("-c:a") << QStringLiteral("libopus")
         << QStringLiteral("-b:a") << QStringLiteral("64k")
         << QStringLiteral("-application") << QStringLiteral("lowdelay")
         << QStringLiteral("-frame_duration") << QStringLiteral("10");

    if (srtp) {
        args << QStringLiteral("-srtp_out_suite") << QStringLiteral("AES_CM_128_HMAC_SHA1_80")
             << QStringLiteral("-srtp_out_params") << m_config->srtpKeyBase64();
    }

    const QString scheme = srtp ? QStringLiteral("srtp") : QStringLiteral("rtp");
    args << QStringLiteral("-f") << QStringLiteral("rtp")
         << QStringLiteral("%1://%2:%3?ttl=%4&pkt_size=1200&qos=46")
                .arg(scheme, targetHost).arg(m_lastAudioPort).arg(ttl);
    return args;
}

QStringList WebcamBroadcastStreamPipeline::buildIntegratedVideoReceiverArgs(
    const QString& sdpPath,
    const QString& srtpKey) const
{
    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("info")
         << QStringLiteral("-protocol_whitelist") << QStringLiteral("file,udp,rtp,srtp,crypto")
         << QStringLiteral("-fflags") << QStringLiteral("nobuffer")
         << QStringLiteral("-flags") << QStringLiteral("low_delay");
    if (!srtpKey.isEmpty()) {
        args << QStringLiteral("-srtp_in_suite") << QStringLiteral("AES_CM_128_HMAC_SHA1_80")
             << QStringLiteral("-srtp_in_params") << srtpKey;
    }
    args << QStringLiteral("-i") << sdpPath
         << QStringLiteral("-an")
         << QStringLiteral("-vf") << QStringLiteral("scale=%1:%2").arg(m_frameWidth).arg(m_frameHeight)
         << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24")
         << QStringLiteral("-f") << QStringLiteral("rawvideo")
         << QStringLiteral("pipe:1");
    return args;
}

QStringList WebcamBroadcastStreamPipeline::buildAudioReceiverArgs(
    const QString& sdpPath,
    const QString& srtpKey) const
{
    QStringList args;
    args << QStringLiteral("-nodisp") << QStringLiteral("-loglevel") << QStringLiteral("warning")
         << QStringLiteral("-protocol_whitelist") << QStringLiteral("file,udp,rtp,srtp,crypto")
         << QStringLiteral("-fflags") << QStringLiteral("nobuffer")
         << QStringLiteral("-flags") << QStringLiteral("low_delay")
         << QStringLiteral("-vn");
    if (!srtpKey.isEmpty()) {
        args << QStringLiteral("-srtp_in_suite") << QStringLiteral("AES_CM_128_HMAC_SHA1_80")
             << QStringLiteral("-srtp_in_params") << srtpKey;
    }
    args << QStringLiteral("-i") << sdpPath;
    return args;
}

bool WebcamBroadcastStreamPipeline::startPreview()
{
    stop();
    m_isSender = true;
    m_previewOnly = true;
    m_streamVerified = false;
    m_frameBuffer.clear();
    m_videoStderrBuffer.clear();
    m_frameWidth = 640;
    m_frameHeight = 360;

    m_ffmpegExe = resolveExecutable(
        QStringLiteral("ffmpeg"),
        m_config ? m_config->ffmpegBinaryPath() : QString());
    if (m_ffmpegExe.isEmpty()) {
        const QString msg = tr("FFmpeg non trovato in C:\\Program Files\\Veyon\\ffmpeg.");
        logDiagnostic(msg);
        m_previewOnly = false;
        Q_EMIT errorOccurred(msg);
        return false;
    }

    if (m_config && !m_config->enableVideo()) {
        const QString msg = tr("La webcam è disattivata nelle impostazioni di Webcam Broadcast.");
        m_previewOnly = false;
        Q_EMIT errorOccurred(msg);
        return false;
    }

    const QStringList detectedDevices = detectVideoDevices(m_ffmpegExe);
    QString chosenCam = m_config ? m_config->videoDevice().trimmed() : QString();
    if (detectedDevices.isEmpty()) {
        const QString msg = tr("Nessuna webcam DirectShow rilevata da FFmpeg. Controlla che Windows riconosca la videocamera.");
        logDiagnostic(msg);
        m_previewOnly = false;
        Q_EMIT errorOccurred(msg);
        return false;
    }
    if (chosenCam.isEmpty() || !detectedDevices.contains(chosenCam)) {
        if (!chosenCam.isEmpty()) {
            logDiagnostic(QStringLiteral("Webcam configurata non presente ('%1'): seleziono '%2'.")
                              .arg(chosenCam, detectedDevices.first()));
        }
        chosenCam = detectedDevices.first();
    }

    const QString resolution = m_config ? m_config->resolution() : QStringLiteral("1280x720");
    const int fps = m_config ? qBound(10, m_config->fps(), 30) : 15;
    QStringList args;
    args << QStringLiteral("-hide_banner")
         << QStringLiteral("-loglevel") << QStringLiteral("warning")
         << QStringLiteral("-nostdin");

#ifdef Q_OS_WIN
    args << QStringLiteral("-f") << QStringLiteral("dshow")
         << QStringLiteral("-rtbufsize") << QStringLiteral("64M")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << resolution
         << QStringLiteral("-i") << QStringLiteral("video=%1").arg(chosenCam);
#elif defined(Q_OS_LINUX)
    args << QStringLiteral("-f") << QStringLiteral("v4l2")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << resolution
         << QStringLiteral("-i") << chosenCam;
#else
    args << QStringLiteral("-f") << QStringLiteral("avfoundation")
         << QStringLiteral("-framerate") << QString::number(fps)
         << QStringLiteral("-video_size") << resolution
         << QStringLiteral("-i") << (chosenCam.isEmpty() ? QStringLiteral("0") : chosenCam);
#endif

    args << QStringLiteral("-an")
         << QStringLiteral("-sn")
         << QStringLiteral("-dn")
         << QStringLiteral("-vf")
         << QStringLiteral("scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2,format=rgb24")
         << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24")
         << QStringLiteral("-f") << QStringLiteral("rawvideo")
         << QStringLiteral("pipe:1");

    m_videoProcess->setProcessChannelMode(QProcess::SeparateChannels);
    logDiagnostic(QStringLiteral("Avvio preview FFmpeg: %1 %2")
                      .arg(m_ffmpegExe, args.join(QLatin1Char(' '))));
    m_videoProcess->start(m_ffmpegExe, args);
    if (!m_videoProcess->waitForStarted(5000)) {
        const QString msg = tr("Impossibile avviare FFmpeg per l'anteprima: %1").arg(m_videoProcess->errorString());
        logDiagnostic(msg);
        m_previewOnly = false;
        Q_EMIT errorOccurred(msg);
        return false;
    }

    m_running = true;
    m_startupWatchdog->start();
    logDiagnostic(QStringLiteral("Anteprima locale avviata con webcam: ") + chosenCam);
    Q_EMIT streamStateChanged(true);
    return true;
}

bool WebcamBroadcastStreamPipeline::startSender(const QString& targetHost)
{
    stop();
    m_isSender = true;
    m_previewOnly = false;
    m_streamVerified = false;
    m_videoStderrBuffer.clear();
    m_frameWidth = 640;
    m_frameHeight = 360;
    m_lastTargetHost = targetHost;
    m_lastVideoPort = m_config ? m_config->videoPort() : 5004;
    m_lastAudioPort = m_config ? m_config->audioPort() : 5006;
    m_ffmpegExe = resolveExecutable(QStringLiteral("ffmpeg"), m_config ? m_config->ffmpegBinaryPath() : QString());

    if (m_ffmpegExe.isEmpty()) {
        const QString msg = tr("FFmpeg non trovato: installalo in <Veyon>/ffmpeg/ oppure indica il percorso nelle impostazioni.");
        logDiagnostic(msg);
        Q_EMIT errorOccurred(msg);
        return false;
    }

    QString portErr;
    if (!checkUdpPortAvailable(targetHost, m_lastVideoPort, &portErr)) {
        logDiagnostic(portErr);
        Q_EMIT errorOccurred(portErr);
        return false;
    }

    const bool doVideo = m_config ? m_config->enableVideo() : true;
    const bool doAudio = m_config ? m_config->enableAudio() : true;
    const bool srtp = m_config && m_config->srtpEnabled() && !m_config->srtpKeyBase64().isEmpty();

    writeSdpFile(targetHost, m_lastVideoPort, m_lastAudioPort, doVideo, doAudio, srtp);

    bool ok = false;
    if (doVideo) {
        m_activeEncoder = detectBestH264Encoder(m_config ? m_config->hardwareAccel() : QStringLiteral("auto"), m_ffmpegExe);
        Q_EMIT encoderSelected(m_activeEncoder);
        m_videoProcess->start(m_ffmpegExe, buildVideoSenderArgs(targetHost, m_activeEncoder));
        ok = m_videoProcess->waitForStarted(3000);
    }
    if (doAudio) {
        m_audioProcess->start(m_ffmpegExe, buildAudioSenderArgs(targetHost));
        ok = m_audioProcess->waitForStarted(3000) || ok;
    }

    m_running = ok;
    if (m_running) {
        m_startupWatchdog->start();
    }
    Q_EMIT streamStateChanged(m_running);
    return m_running;
}

bool WebcamBroadcastStreamPipeline::startReceiver(
    const QString& targetHost, int videoPort, int audioPort,
    bool enableVideo, bool enableAudio, const QString& srtpKeyBase64)
{
    stop();
    m_isSender = false;
    m_streamVerified = false;
    m_frameBuffer.clear();
    m_lastTargetHost = targetHost;
    m_lastVideoPort = videoPort;
    m_lastAudioPort = audioPort;
    m_lastEnableVideo = enableVideo;
    m_lastEnableAudio = enableAudio;
    m_lastSrtpKey = srtpKeyBase64;

    if (m_config) {
        const auto parts = m_config->resolution().split(QLatin1Char('x'));
        if (parts.size() == 2) {
            m_frameWidth = qMax(320, parts[0].toInt());
            m_frameHeight = qMax(240, parts[1].toInt());
        }
    }

    m_ffmpegExe = resolveExecutable(QStringLiteral("ffmpeg"), m_config ? m_config->ffmpegBinaryPath() : QString());
    m_ffplayExe = resolveExecutable(QStringLiteral("ffplay"), m_config ? m_config->ffmpegBinaryPath() : QString());

    const QString sdpPath = writeSdpFile(targetHost, videoPort, audioPort, enableVideo, enableAudio, !srtpKeyBase64.isEmpty());
    if (sdpPath.isEmpty()) return false;

    bool ok = false;
    if (enableVideo && !m_ffmpegExe.isEmpty()) {
        // Video ricevuto in pipe RGB24 e mostrato direttamente dentro la finestra Qt (frameReady)
        m_videoProcess->start(m_ffmpegExe, buildIntegratedVideoReceiverArgs(sdpPath, srtpKeyBase64));
        ok = m_videoProcess->waitForStarted(3000);
    }
    if (enableAudio && !m_ffplayExe.isEmpty()) {
        // Audio senza finestra esterna (-nodisp)
        m_audioProcess->start(m_ffplayExe, buildAudioReceiverArgs(sdpPath, srtpKeyBase64));
        ok = m_audioProcess->waitForStarted(3000) || ok;
    }

    m_running = ok;
    if (m_running) m_startupWatchdog->start();
    Q_EMIT streamStateChanged(m_running);
    return m_running;
}

void WebcamBroadcastStreamPipeline::setPaused(bool paused)
{
    m_paused = paused;
}

void WebcamBroadcastStreamPipeline::stopProcessGracefully(QProcess* proc)
{
    if (!proc || proc->state() == QProcess::NotRunning) return;
    proc->terminate();
    if (!proc->waitForFinished(1500)) {
        proc->kill();
        proc->waitForFinished(500);
    }
}

void WebcamBroadcastStreamPipeline::stop()
{
    m_startupWatchdog->stop();
    m_reconnectTimer->stop();
    m_running = false;
    m_streamVerified = false;
    m_previewOnly = false;
    m_retryCount = 0;
    m_frameBuffer.clear();
    m_videoStderrBuffer.clear();

    stopProcessGracefully(m_videoProcess);
    stopProcessGracefully(m_audioProcess);
    Q_EMIT streamStateChanged(false);
}
