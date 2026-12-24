#include "WebcamPlugin.h"
#include "WebcamH264Encoder.h"
#include "WebcamOpusEncoder.h"
#include "WebcamStreamProtocol.h"
#include "VeyonWorkerInterface.h"
#include "VeyonServerInterface.h"
#include "FeatureWorkerManager.h"

#include <QCamera>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QCheckBox>
#include <QIODevice>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QCameraDevice>
#include <QCameraFormat>
#include <QComboBox>
#include <QDialog>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHostAddress>
#include <QLabel>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScreen>
#include <QVideoFrame>
#include <QVideoSink>
#include <QWindowCapture>
#include <QCapturableWindow>
#include <QWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <string>
#endif
#include <QPainter>
#include <QPixmap>
#include <QWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cstring>
#include <functional>
#include <utility>

namespace
{

constexpr auto WebcamMulticastGroup = "239.192.0.1";
constexpr quint16 WebcamMulticastPort = 50000;
constexpr auto WebcamAudioMulticastGroup = "239.192.0.2";
constexpr quint16 WebcamAudioMulticastPort = 50002;
constexpr int AudioSampleRate = 48000;
constexpr int AudioSamplesPerPacket = 960;


QNetworkInterface selectMulticastLanInterface()
{
    const auto interfaces = QNetworkInterface::allInterfaces();
    QNetworkInterface bestInterface;
    int bestScore = -1;

    for (const QNetworkInterface& candidate : interfaces)
    {
        const auto flags = candidate.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            !flags.testFlag(QNetworkInterface::CanMulticast) ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
        {
            continue;
        }

        bool hasUsableIpv4 = false;
        for (const QNetworkAddressEntry& address : candidate.addressEntries())
        {
            if (address.ip().protocol() == QAbstractSocket::IPv4Protocol &&
                !address.ip().isLoopback() && !address.ip().isNull())
            {
                hasUsableIpv4 = true;
                break;
            }
        }
        if (!hasUsableIpv4)
        {
            continue;
        }

        int score = 0;
        if (candidate.type() == QNetworkInterface::Ethernet)
        {
            score += 100;
        }
        else if (candidate.type() == QNetworkInterface::Wifi)
        {
            score += 80;
        }
        else
        {
            score += 10;
        }

        if (score > bestScore)
        {
            bestScore = score;
            bestInterface = candidate;
        }
    }

    if (bestInterface.isValid())
    {
        qInfo().noquote() << "Veyon Plus webcam multicast interface selected:"
                          << bestInterface.name()
                          << bestInterface.humanReadableName()
                          << "index" << bestInterface.index();
    }
    else
    {
        qWarning() << "Veyon Plus webcam: no active multicast-capable IPv4 interface found";
    }
    return bestInterface;
}

QByteArray createAuthenticationKey()
{
    QByteArray key;
    key.reserve(WebcamStreamProtocol::AuthenticationKeySize);
    for (int i = 0; i < WebcamStreamProtocol::AuthenticationKeySize / 4; ++i)
    {
        const quint32 value = QRandomGenerator::system()->generate();
        for (int byte = 0; byte < 4; ++byte)
        {
            key.append(static_cast<char>((value >> (byte * 8)) & 0xff));
        }
    }
    return key;
}

class WebcamStudentDisplay final : public QWidget
{
public:
    explicit WebcamStudentDisplay(int displayMode) :
        QWidget(nullptr),
        m_label(new QLabel(this))
    {
        const Qt::WindowFlags flags = displayMode == 1
            ? Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
            : Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;
        setWindowFlags(flags);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setStyleSheet(QStringLiteral("QWidget { background: black; border: 1px solid #444; }"));
        m_label->setAlignment(Qt::AlignCenter);
        m_label->setStyleSheet(QStringLiteral("QLabel { background: black; }"));
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(m_label);
        if (displayMode == 1)
        {
            showFullScreen();
        }
        else
        {
            const QSize size(480, 270);
            setFixedSize(size);
            if (QScreen* screen = QGuiApplication::primaryScreen())
            {
                const QRect area = screen->availableGeometry();
                move(area.right() - size.width() - 20, area.top() + 20);
            }
            show();
        }
        raise();
    }

    void setFrame(const QImage& image)
    {
        if (!image.isNull())
        {
            m_label->setPixmap(QPixmap::fromImage(image).scaled(
                m_label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    void setStatus(const QString& message)
    {
        m_label->setPixmap(QPixmap());
        m_label->setText(message);
        m_label->setStyleSheet(QStringLiteral("QLabel { background: black; color: white; padding: 18px; }"));
    }

private:
    QLabel* m_label;
};

class WebcamPreviewDialog final : public QDialog
{
public:
    using StartSession = std::function<bool(int, bool, bool)>;
    using StopSession = std::function<void()>;

    explicit WebcamPreviewDialog(WebcamStreamSender* sender,
                                 WebcamStreamSender* audioSender,
                                 StartSession startSession,
                                 StopSession stopSession,
                                 QWidget* parent = nullptr) :
        QDialog(parent),
        m_sender(sender),
        m_audioSender(audioSender),
        m_startSession(std::move(startSession)),
        m_stopSession(std::move(stopSession)),
        m_encoder(),
        m_cameraSelector(new QComboBox(this)),
        m_resolutionSelector(new QComboBox(this)),
        m_displayModeSelector(new QComboBox(this)),
        m_modeSelector(new QComboBox(this)),
        m_audioInputSelector(new QComboBox(this)),
        m_preview(new QLabel(tr("Seleziona una webcam e premi Avvia webcam."), this)),
        m_startButton(new QPushButton(tr("Avvia webcam e trasmissione"), this)),
        m_stopButton(new QPushButton(tr("Ferma"), this)),
        m_status(new QLabel(this)),
        m_videoSink(new QVideoSink(this)),
        m_captureSession()
    {
        m_cameraLabel = new QLabel(tr("Webcam:"), this);
        m_resolutionLabel = new QLabel(tr("Risoluzione:"), this);
        m_windowControlsWidget = new QWidget(this);
        auto* windowControls = new QHBoxLayout(m_windowControlsWidget);
        m_windowLabel = new QLabel(tr("Finestra da condividere:"), m_windowControlsWidget);
        m_windowSelector = new QComboBox(m_windowControlsWidget);
        m_windowSelector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_windowSelector->setMinimumContentsLength(12);
        m_windowSelector->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_refreshWindowsButton = new QPushButton(tr("Aggiorna elenco"), m_windowControlsWidget);
        m_windowCapture = new QWindowCapture(this);

        setWindowTitle(tr("Veyon Plus - Webcam docente"));
        Qt::WindowFlags windowFlags = Qt::Window | Qt::CustomizeWindowHint |
            Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
            Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint |
            Qt::WindowCloseButtonHint;
        windowFlags.setFlag(Qt::MSWindowsFixedSizeDialogHint, false);
        setWindowFlags(windowFlags);
        setMinimumSize(680, 420);
        resize(960, 620);
        setSizeGripEnabled(true);

        // A multi-row grid keeps the dialog horizontally resizable. A single
        // long horizontal row made Qt calculate an unnecessarily large
        // minimum width from all selectors and button captions.
        auto* layout = new QVBoxLayout(this);
        auto* controls = new QGridLayout();
        controls->setContentsMargins(0, 0, 0, 0);
        controls->setHorizontalSpacing(8);
        controls->setVerticalSpacing(6);

        controls->addWidget(new QLabel(tr("Modalità:"), this), 0, 0);
        m_modeSelector->addItem(tr("Solo audio"), 0);
        m_modeSelector->addItem(tr("Webcam + audio"), 1);
        m_modeSelector->addItem(tr("Webcam solo video"), 2);
        m_modeSelector->addItem(tr("Demo a finestra + audio"), 3);
        m_modeSelector->addItem(tr("Demo a finestra senza audio"), 4);
        controls->addWidget(m_modeSelector, 0, 1);
        controls->addWidget(new QLabel(tr("Ingresso audio:"), this), 0, 2);
        controls->addWidget(m_audioInputSelector, 0, 3);

        controls->addWidget(m_cameraLabel, 1, 0);
        controls->addWidget(m_cameraSelector, 1, 1);
        controls->addWidget(m_resolutionLabel, 1, 2);
        controls->addWidget(m_resolutionSelector, 1, 3);

        controls->addWidget(new QLabel(tr("Visualizzazione studenti:"), this), 2, 0);
        m_displayModeSelector->addItem(tr("Riquadro"), 0);
        m_displayModeSelector->addItem(tr("Schermo intero"), 1);
        controls->addWidget(m_displayModeSelector, 2, 1);
        controls->addWidget(m_startButton, 2, 2);
        controls->addWidget(m_stopButton, 2, 3);

        controls->setColumnStretch(1, 2);
        controls->setColumnStretch(3, 3);

        // Avoid sizing a combo box from its longest item; let it use the
        // actual available horizontal space instead.
        const QList<QComboBox*> responsiveSelectors = {
            m_modeSelector, m_audioInputSelector, m_cameraSelector,
            m_resolutionSelector, m_displayModeSelector, m_windowSelector
        };
        for (QComboBox* selector : responsiveSelectors)
        {
            selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            selector->setMinimumContentsLength(8);
            selector->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }
        m_startButton->setMinimumWidth(150);
        m_stopButton->setMinimumWidth(70);
        layout->addLayout(controls);
        windowControls->addWidget(m_windowLabel);
        windowControls->addWidget(m_windowSelector, 1);
        windowControls->addWidget(m_refreshWindowsButton);
        layout->addWidget(m_windowControlsWidget);
        m_windowControlsWidget->setVisible(false);

        m_preview->setAlignment(Qt::AlignCenter);
        m_preview->setMinimumSize(480, 270);
        m_preview->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_preview->setStyleSheet(QStringLiteral("QLabel { background: #171717; color: white; }"));
        m_preview->setScaledContents(false);
        layout->addWidget(m_preview, 1);
        m_status->setWordWrap(true);
        m_status->setMinimumWidth(0);
        m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        layout->addWidget(m_status);

        refreshCameraList();
        refreshAudioInputList();
        refreshWindowList();
        connect(&m_mediaDevices, &QMediaDevices::videoInputsChanged,
                this, [this]() { refreshCameraList(); });
        connect(&m_mediaDevices, &QMediaDevices::audioInputsChanged,
                this, [this]() { refreshAudioInputList(); });
        connect(m_modeSelector, &QComboBox::currentIndexChanged, this,
                [this]() { updateModeControls(); });
        connect(m_audioInputSelector, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_audioSource) stopCamera();
        });
        connect(m_refreshWindowsButton, &QPushButton::clicked,
                this, [this]() { refreshWindowList(); });
        connect(m_windowSelector, &QComboBox::currentIndexChanged,
                this, [this]() { updateModeControls(); });
        connect(m_windowCapture, &QWindowCapture::errorOccurred, this,
                [this](QWindowCapture::Error, const QString& errorString) {
            if (m_windowCaptureActive)
            {
                m_status->setText(tr("Errore cattura finestra: %1").arg(errorString));
                stopCamera();
            }
        });
        m_stopButton->setEnabled(false);
        updateModeControls();

        connect(&m_encoder, &WebcamH264Encoder::encodedAccessUnit, this,
            [this](const QByteArray& accessUnit, bool keyFrame) {
                ++m_encodedAccessUnitCount;
                if (!m_sender || !m_sender->isRunning() ||
                    !m_sender->sendAccessUnit(accessUnit, keyFrame))
                {
                    ++m_sendFailureCount;
                }
            });
        if (m_sender)
        {
            connect(m_sender, &WebcamStreamSender::accessUnitSent, this,
                [this](qsizetype, qsizetype) {
                    ++m_sentAccessUnitCount;
                });
            connect(m_sender, &WebcamStreamSender::datagramSent, this,
                [this](qsizetype bytes) {
                    ++m_sentDatagramCount;
                    m_sentBytes += static_cast<quint64>(bytes);
                });
            connect(m_sender, &WebcamStreamSender::senderError, this,
                [this](const QString& message) {
                    m_lastTransportError = message;
                    m_status->setText(message);
                });
        }
        m_statsTimer.setInterval(1000);
        connect(&m_statsTimer, &QTimer::timeout, this,
                [this]() { updateTransferStatus(); });
        connect(&m_encoder, &WebcamH264Encoder::encoderError, this,
            [this](const QString& message) { m_status->setText(message); });
        connect(&m_audioEncoder, &WebcamOpusEncoder::packetEncoded, this,
            [this](const QByteArray& packet) {
                if (m_audioSender && m_audioSender->isRunning())
                {
                    m_audioSender->sendAccessUnit(packet, false);
                }
            });
        connect(&m_audioEncoder, &WebcamOpusEncoder::encoderError, this,
            [this](const QString& message) { m_status->setText(message); });
        connect(m_startButton, &QPushButton::clicked, this, [this]() { startCamera(); });
        connect(m_stopButton, &QPushButton::clicked, this, [this]() { stopCamera(); });
        connect(m_cameraSelector, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_camera)
            {
                stopCamera();
            }
            refreshResolutionList();
        });
        connect(m_videoSink, &QVideoSink::videoFrameChanged, this,
            [this](const QVideoFrame& frame) {
                if (!frame.isValid())
                {
                    return;
                }
                const QImage image = frame.toImage();
                if (image.isNull())
                {
                    return;
                }
                QImage outputImage = image;
                if (m_windowCaptureActive)
                {
                    QImage canvas(QSize(1920, 1080), QImage::Format_RGBA8888);
                    canvas.fill(Qt::black);
                    const QImage scaled = image.scaled(
                        canvas.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    QPainter painter(&canvas);
                    painter.drawImage(QPoint((canvas.width() - scaled.width()) / 2,
                                              (canvas.height() - scaled.height()) / 2),
                                      scaled);
                    outputImage = canvas;
                }
                ++m_cameraFrameCount;
                m_lastFrame = outputImage;
                updatePreview();
                if (m_encoder.isRunning())
                {
                    m_encoder.encodeFrame(outputImage);
                }
            });
    }

    ~WebcamPreviewDialog() override
    {
        stopCamera();
#ifdef Q_OS_WIN
        for (QWindow* wrapper : std::as_const(m_foreignWindowWrappers))
        {
            delete wrapper;
        }
        m_foreignWindowWrappers.clear();
#endif
    }

public:
    void setReceiverStatus(const QString& computerName, const QString& status)
    {
        m_status->setText(tr("%1 — %2").arg(computerName, status));
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        stopCamera();
        QDialog::closeEvent(event);
    }

private:
    void refreshCameraList()
    {
        const QByteArray previousId = m_cameraSelector->currentData().toByteArray();
        const auto cameras = QMediaDevices::videoInputs();
        m_cameraSelector->clear();
        for (const auto& camera : cameras)
        {
            const QString label = camera.description() +
                (camera.isDefault() ? tr(" (predefinita)") : QString());
            m_cameraSelector->addItem(label, QVariant::fromValue(camera.id()));
        }
        if (!previousId.isEmpty())
        {
            const int previousIndex = m_cameraSelector->findData(previousId);
            if (previousIndex >= 0)
                m_cameraSelector->setCurrentIndex(previousIndex);
        }
        refreshResolutionList();
        updateModeControls();
        m_status->setText(cameras.isEmpty()
            ? tr("Nessuna webcam rilevata. La modalità Solo audio resta disponibile se è presente un microfono.")
            : tr("%1 webcam rilevate.").arg(cameras.size()));
    }

    void refreshAudioInputList()
    {
        const QByteArray previousId = m_audioInputSelector->currentData().toByteArray();
        const auto devices = QMediaDevices::audioInputs();
        m_audioInputSelector->clear();
        for (const QAudioDevice& device : devices)
        {
            const QString label = device.description() +
                (device.isDefault() ? tr(" (predefinito)") : QString());
            m_audioInputSelector->addItem(label, device.id());
        }
        if (!previousId.isEmpty())
        {
            const int previousIndex = m_audioInputSelector->findData(previousId);
            if (previousIndex >= 0) m_audioInputSelector->setCurrentIndex(previousIndex);
        }
        else
        {
            const QAudioDevice defaultDevice = QMediaDevices::defaultAudioInput();
            const int defaultIndex = m_audioInputSelector->findData(defaultDevice.id());
            if (defaultIndex >= 0) m_audioInputSelector->setCurrentIndex(defaultIndex);
        }
        updateModeControls();
    }

    void updateModeControls()
    {
        const int mode = m_modeSelector->currentData().toInt();
        const bool audioOnly = mode == 0;
        const bool windowMode = mode == 3 || mode == 4;
        const bool webcamMode = mode == 1 || mode == 2;
        const bool audioEnabled = mode == 0 || mode == 1 || mode == 3;
        const bool videoEnabled = webcamMode || windowMode;
        const bool running = m_camera || m_audioSource || m_windowCaptureActive;

        m_audioInputSelector->setEnabled(audioEnabled && !running &&
                                         m_audioInputSelector->count() > 0);
        m_cameraLabel->setVisible(webcamMode);
        m_cameraSelector->setVisible(webcamMode);
        m_cameraSelector->setEnabled(webcamMode && !running &&
                                     m_cameraSelector->count() > 0);
        m_resolutionLabel->setVisible(webcamMode);
        m_resolutionSelector->setVisible(webcamMode);
        m_resolutionSelector->setEnabled(webcamMode && !running &&
                                         m_resolutionSelector->count() > 0);
        m_windowControlsWidget->setVisible(windowMode);
        m_windowSelector->setEnabled(windowMode && !running &&
                                      m_windowSelector->count() > 0);
        m_refreshWindowsButton->setEnabled(windowMode && !running);
        m_displayModeSelector->setEnabled(videoEnabled && !running);
        m_preview->setVisible(!audioOnly);

        if (audioOnly)
        {
            m_preview->setPixmap(QPixmap());
            m_preview->setText(tr("Modalità solo audio: nessun riquadro video verrà aperto sui PC studenti."));
        }

        const bool audioAvailable = !audioEnabled || m_audioInputSelector->count() > 0;
        const bool webcamAvailable = !webcamMode || m_cameraSelector->count() > 0;
        const bool windowAvailable = !windowMode || m_windowSelector->count() > 0;
        m_startButton->setEnabled(!running && audioAvailable &&
                                  webcamAvailable && windowAvailable);
    }

    void refreshWindowList()
    {
        const QString previousSelection = m_windowSelector->currentText();
        m_windowSelector->clear();
        m_capturableWindows.clear();

#ifdef Q_OS_WIN
        // Qt 6.10 allows a QCapturableWindow to be created from a foreign
        // top-level QWindow. Enumerate HWNDs directly so applications omitted
        // by the Qt/FFmpeg window enumerator can still be offered for capture.
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        for (QWindow* wrapper : std::as_const(m_foreignWindowWrappers))
        {
            delete wrapper;
        }
        m_foreignWindowWrappers.clear();

        struct WindowScan
        {
            QList<QPair<HWND, QString>> candidates;
            QStringList rejected;
            int enumerated = 0;
            int invalidCaptureCount = 0;
            QStringList qtRejected;
        };
        WindowScan scan;

        // Mirror Qt's own Windows eligibility checks so that diagnostic
        // results distinguish OS-ineligible windows from Qt capture failures.
        EnumWindows([](HWND hwnd, LPARAM parameter) -> BOOL {
            auto* result = reinterpret_cast<WindowScan*>(parameter);
            if (!IsWindow(hwnd) || hwnd == GetDesktopWindow())
            {
                return TRUE;
            }

            DWORD processId = 0;
            GetWindowThreadProcessId(hwnd, &processId);
            if (processId == 0 || processId == GetCurrentProcessId())
            {
                return TRUE;
            }
            ++result->enumerated;

            const int titleLength = GetWindowTextLengthW(hwnd);
            std::wstring titleBuffer(static_cast<size_t>(qMax(titleLength, 0)) + 1, L'\\0');
            const int copied = titleLength > 0
                ? GetWindowTextW(hwnd, titleBuffer.data(), titleLength + 1) : 0;
            if (copied > 0)
            {
                titleBuffer.resize(static_cast<size_t>(copied));
            }
            else
            {
                titleBuffer.clear();
            }
            QString title = QString::fromStdWString(titleBuffer).trimmed();

            wchar_t classBuffer[256] = {};
            const int classLength = GetClassNameW(hwnd, classBuffer,
                                                   static_cast<int>(sizeof(classBuffer) / sizeof(classBuffer[0])));
            const QString className = classLength > 0
                ? QString::fromWCharArray(classBuffer, classLength)
                : QStringLiteral("classe sconosciuta");
            if (title.isEmpty())
            {
                title = QStringLiteral("[senza titolo: %1]").arg(className);
            }

            const auto reject = [result, &title](const QString& reason) {
                result->rejected.append(title + QStringLiteral(" — ") + reason);
                return TRUE;
            };

            if (GetAncestor(hwnd, GA_ROOT) != hwnd)
            {
                return reject(QStringLiteral("finestra secondaria/posseduta"));
            }
            if (!IsWindowVisible(hwnd))
            {
                return reject(QStringLiteral("non visibile"));
            }
            if (IsIconic(hwnd))
            {
                return reject(QStringLiteral("minimizzata"));
            }
            if (hwnd == GetShellWindow())
            {
                return reject(QStringLiteral("finestra shell di Windows"));
            }
            if (classLength <= 0)
            {
                return reject(QStringLiteral("classe finestra non disponibile"));
            }
            if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_DISABLED) != 0)
            {
                return reject(QStringLiteral("disabilitata"));
            }
            if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0)
            {
                return reject(QStringLiteral("finestra di servizio/tool"));
            }

            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED,
                                                &cloaked, sizeof(cloaked))) && cloaked != 0)
            {
                return reject(QStringLiteral("nascosta da Desktop Window Manager"));
            }

            RECT rect{};
            if (!GetWindowRect(hwnd, &rect) ||
                rect.left >= rect.right || rect.top >= rect.bottom)
            {
                return reject(QStringLiteral("dimensioni finestra non valide"));
            }

            result->candidates.append(qMakePair(hwnd, title));
            return TRUE;
        }, reinterpret_cast<LPARAM>(&scan));

        int invalidCaptureCount = 0;
        QStringList qtRejected;
        for (const auto& candidate : std::as_const(scan.candidates))
        {
            const QString title = candidate.second;
            if (title.isEmpty() ||
                title.compare(windowTitle(), Qt::CaseInsensitive) == 0 ||
                title.startsWith(QStringLiteral("Veyon Plus - Webcam docente"),
                                Qt::CaseInsensitive))
            {
                continue;
            }

            QWindow* wrapper = QWindow::fromWinId(reinterpret_cast<WId>(candidate.first));
            if (!wrapper)
            {
                ++invalidCaptureCount;
                qtRejected.append(title + QStringLiteral(" — QWindow::fromWinId non disponibile"));
                continue;
            }
            wrapper->setTitle(title);
            QCapturableWindow capturableWindow(wrapper);
            if (!capturableWindow.isValid())
            {
                ++invalidCaptureCount;
                qtRejected.append(title + QStringLiteral(" — Qt non la considera acquisibile"));
                delete wrapper;
                continue;
            }

            const int index = m_capturableWindows.size();
            m_foreignWindowWrappers.append(wrapper);
            m_capturableWindows.append(capturableWindow);
            m_windowSelector->addItem(title, index);
        }
#else
        // Older Qt versions do not expose the public QWindow constructor.
        const auto windows = QWindowCapture::capturableWindows();
        for (const QCapturableWindow& window : windows)
        {
            if (!window.isValid())
            {
                continue;
            }
            const QString title = window.description().trimmed();
            if (title.isEmpty() ||
                title.compare(windowTitle(), Qt::CaseInsensitive) == 0 ||
                title.startsWith(QStringLiteral("Veyon Plus - Webcam docente"),
                                Qt::CaseInsensitive))
            {
                continue;
            }
            const int index = m_capturableWindows.size();
            m_capturableWindows.append(window);
            m_windowSelector->addItem(title, index);
        }
#endif
#else
        const auto windows = QWindowCapture::capturableWindows();
        for (const QCapturableWindow& window : windows)
        {
            if (!window.isValid())
            {
                continue;
            }
            const QString title = window.description().trimmed();
            if (title.isEmpty() ||
                title.compare(windowTitle(), Qt::CaseInsensitive) == 0 ||
                title.startsWith(QStringLiteral("Veyon Plus - Webcam docente"),
                                Qt::CaseInsensitive))
            {
                continue;
            }
            const int index = m_capturableWindows.size();
            m_capturableWindows.append(window);
            m_windowSelector->addItem(title, index);
        }
#endif

        if (!previousSelection.isEmpty())
        {
            const int previousIndex = m_windowSelector->findText(previousSelection);
            if (previousIndex >= 0)
            {
                m_windowSelector->setCurrentIndex(previousIndex);
            }
        }

#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        QStringList diagnosticDetails = scan.rejected;
        diagnosticDetails.append(qtRejected);
        m_status->setText(tr("Finestre controllate: %1; idonee per Windows: %2; acquisibili da Qt: %3; escluse: %4. Passa il mouse per i dettagli.")
                              .arg(scan.enumerated)
                              .arg(scan.candidates.size())
                              .arg(m_windowSelector->count())
                              .arg(diagnosticDetails.size()));
        m_status->setToolTip(diagnosticDetails.join(QLatin1Char('\\n')));
#else
        if (m_windowSelector->count() == 0)
        {
            m_status->setText(tr("Nessuna finestra acquisibile trovata. Apri l'applicazione e aggiorna l'elenco."));
        }
        else
        {
            m_status->setText(tr("%1 finestre individuate. Seleziona quella da condividere.")
                                  .arg(m_windowSelector->count()));
        }
#endif
        updateModeControls();
    }

    void refreshResolutionList()
    {
        const QByteArray cameraId = m_cameraSelector->currentData().toByteArray();
        m_resolutionSelector->clear();
        const auto cameras = QMediaDevices::videoInputs();
        const auto cameraIt = std::find_if(cameras.cbegin(), cameras.cend(),
            [&cameraId](const QCameraDevice& device) { return device.id() == cameraId; });
        if (cameraIt == cameras.cend())
        {
            m_resolutionSelector->setEnabled(false);
            return;
        }

        QList<QSize> resolutions;
        for (const QCameraFormat& format : cameraIt->videoFormats())
        {
            const QSize size = format.resolution();
            if (size.isValid() && !resolutions.contains(size))
            {
                resolutions.append(size);
            }
        }
        std::sort(resolutions.begin(), resolutions.end(), [](const QSize& a, const QSize& b) {
            const qint64 areaA = qint64(a.width()) * a.height();
            const qint64 areaB = qint64(b.width()) * b.height();
            if (areaA != areaB) return areaA > areaB;
            return a.width() > b.width();
        });
        for (const QSize& size : resolutions)
        {
            m_resolutionSelector->addItem(
                QStringLiteral("%1 × %2").arg(size.width()).arg(size.height()),
                QVariant::fromValue(size));
        }
        const int preferred = m_resolutionSelector->findData(QSize(1920, 1080));
        if (preferred >= 0)
        {
            m_resolutionSelector->setCurrentIndex(preferred);
        }
        m_resolutionSelector->setEnabled(!resolutions.isEmpty() && !m_camera);
    }

    void startCamera()
    {
        if (m_camera || m_audioSource || m_windowCaptureActive)
        {
            return;
        }

        const int mode = m_modeSelector->currentData().toInt();
        const bool audioOnly = mode == 0;
        const bool windowMode = mode == 3 || mode == 4;
        const bool webcamMode = mode == 1 || mode == 2;
        const bool videoEnabled = webcamMode || windowMode;
        const bool audioEnabled = mode == 0 || mode == 1 || mode == 3;

        if (audioEnabled && !startAudioCapture())
        {
            QMessageBox::warning(this, tr("Audio non disponibile"),
                tr("Non è stato possibile aprire il microfono selezionato a 48 kHz. La trasmissione non è stata avviata."));
            return;
        }

        QSize requestedResolution;
        QCameraDevice selectedCamera;
        QCameraFormat selectedFormat;
        QCapturableWindow selectedWindow;
        int frameRate = 30;

        if (webcamMode)
        {
            if (m_cameraSelector->currentIndex() < 0)
            {
                stopAudioCapture();
                m_status->setText(tr("Nessuna webcam disponibile per la modalità video."));
                return;
            }

            const auto cameraId = m_cameraSelector->currentData().toByteArray();
            const auto cameras = QMediaDevices::videoInputs();
            const auto cameraIt = std::find_if(cameras.cbegin(), cameras.cend(),
                [&cameraId](const QCameraDevice& device) { return device.id() == cameraId; });
            if (cameraIt == cameras.cend())
            {
                stopAudioCapture();
                m_status->setText(tr("Il dispositivo selezionato non è più disponibile."));
                return;
            }

            selectedCamera = *cameraIt;
            requestedResolution = m_resolutionSelector->currentData().toSize();
            for (const QCameraFormat& format : selectedCamera.videoFormats())
            {
                if (format.resolution() == requestedResolution &&
                    (selectedFormat.isNull() || format.maxFrameRate() > selectedFormat.maxFrameRate()))
                {
                    selectedFormat = format;
                }
            }
            if (selectedFormat.isNull())
            {
                stopAudioCapture();
                QMessageBox::warning(this, tr("Formato non disponibile"),
                    tr("La risoluzione selezionata non è più disponibile. Aggiorna la scelta e riprova."));
                refreshResolutionList();
                return;
            }
            frameRate = qMin(30, qMax(1, qRound(selectedFormat.maxFrameRate())));
        }
        else if (windowMode)
        {
            refreshWindowList();
            const int selectedIndex = m_windowSelector->currentData().toInt();
            if (selectedIndex < 0 || selectedIndex >= m_capturableWindows.size())
            {
                stopAudioCapture();
                QMessageBox::warning(this, tr("Finestra non disponibile"),
                    tr("Non è disponibile una finestra acquisibile. Apri l'applicazione e premi Aggiorna elenco."));
                return;
            }

            selectedWindow = m_capturableWindows.at(selectedIndex);
            if (!selectedWindow.isValid())
            {
                stopAudioCapture();
                QMessageBox::warning(this, tr("Finestra non disponibile"),
                    tr("La finestra selezionata è stata chiusa. Aggiorna l'elenco e riprova."));
                refreshWindowList();
                return;
            }

            // Window streams use a stable 1080p canvas. The captured content
            // is letterboxed before encoding, preserving its original aspect ratio.
            requestedResolution = QSize(1920, 1080);
        }

        const int displayMode = m_displayModeSelector->currentData().toInt();
        if (!m_startSession || !m_startSession(displayMode, audioEnabled, audioOnly))
        {
            stopAudioCapture();
            m_status->setText(tr("Impossibile avviare la sessione sui PC studenti."));
            return;
        }
        m_sessionStarted = true;

        if (videoEnabled)
        {
            m_cameraFrameCount = 0;
            m_encodedAccessUnitCount = 0;
            m_sentAccessUnitCount = 0;
            m_sentDatagramCount = 0;
            m_sentBytes = 0;
            m_sendFailureCount = 0;
            m_lastTransportError.clear();

            QString encoderError;
            if (!m_encoder.start(requestedResolution.width(), requestedResolution.height(),
                                 frameRate, &encoderError))
            {
                m_status->setText(encoderError);
                stopAudioCapture();
                stopSession();
                return;
            }

            m_captureSession.setVideoSink(m_videoSink);
            if (webcamMode)
            {
                m_windowCapture->stop();
                m_captureSession.setWindowCapture(nullptr);
                m_camera = new QCamera(selectedCamera, this);
                m_camera->setCameraFormat(selectedFormat);
                m_captureSession.setCamera(m_camera);
                connect(m_camera, &QCamera::errorOccurred, this,
                    [this](QCamera::Error, const QString& errorString) {
                        m_status->setText(tr("Errore webcam: %1").arg(errorString));
                        stopCamera();
                    });
                m_camera->start();
            }
            else
            {
                m_captureSession.setCamera(nullptr);
                m_captureSession.setWindowCapture(m_windowCapture);
                m_windowCapture->setWindow(selectedWindow);
                m_windowCaptureActive = true;
                m_windowCapture->start();
            }
        }

        if (videoEnabled)
        {
            m_statsTimer.start();
        }

        m_startButton->setEnabled(false);
        m_stopButton->setEnabled(true);
        m_modeSelector->setEnabled(false);
        m_audioInputSelector->setEnabled(false);
        m_cameraSelector->setEnabled(false);
        m_resolutionSelector->setEnabled(false);
        m_windowSelector->setEnabled(false);
        m_refreshWindowsButton->setEnabled(false);
        m_displayModeSelector->setEnabled(false);

        const QString resolutionText = QStringLiteral("%1×%2")
            .arg(requestedResolution.width()).arg(requestedResolution.height());
        if (audioOnly)
        {
            m_status->setText(tr("Solo audio attivo: ingresso %1, Opus mono 48 kHz/128 kbit/s su multicast UDP.")
                                  .arg(m_audioInputSelector->currentText()));
        }
        else if (windowMode && audioEnabled)
        {
            m_status->setText(tr("Demo a finestra attiva: %1, audio da %2, H.264 1080p a 30 fps.")
                                  .arg(m_windowSelector->currentText(),
                                       m_audioInputSelector->currentText()));
        }
        else if (windowMode)
        {
            m_status->setText(tr("Demo a finestra attiva: %1, H.264 1080p a 30 fps senza audio.")
                                  .arg(m_windowSelector->currentText()));
        }
        else if (webcamMode && audioEnabled)
        {
            m_status->setText(tr("Webcam + audio attivi: %1 a %2 fps, H.264 e audio Opus mono 48 kHz/128 kbit/s.")
                                  .arg(resolutionText).arg(frameRate));
        }
        else
        {
            m_status->setText(tr("Webcam solo video attiva: %1 a %2 fps, H.264 su multicast UDP.")
                                  .arg(resolutionText).arg(frameRate));
        }
    }

    void stopSession()
    {
        if (m_sessionStarted)
        {
            m_sessionStarted = false;
            if (m_stopSession)
            {
                m_stopSession();
            }
        }
    }

    bool startAudioCapture()
    {
        const QByteArray selectedId = m_audioInputSelector->currentData().toByteArray();
        const auto devices = QMediaDevices::audioInputs();
        const auto deviceIt = std::find_if(devices.cbegin(), devices.cend(),
            [&selectedId](const QAudioDevice& device) { return device.id() == selectedId; });
        if (deviceIt == devices.cend())
        {
            return false;
        }

        const QAudioDevice device = *deviceIt;
        QAudioFormat format;
        format.setSampleRate(AudioSampleRate);
        format.setSampleFormat(QAudioFormat::Int16);
        format.setChannelCount(1);
        if (!device.isFormatSupported(format))
        {
            format.setChannelCount(2);
            if (!device.isFormatSupported(format))
            {
                return false;
            }
        }
        m_audioInputChannels = format.channelCount();

        QString error;
        if (!m_audioEncoder.start(&error))
        {
            m_status->setText(error);
            return false;
        }

        m_audioSource = new QAudioSource(device, format, this);
        m_audioSource->setBufferSize(AudioSampleRate * m_audioInputChannels * 2 / 10);
        m_audioInputDevice = m_audioSource->start();
        if (!m_audioInputDevice)
        {
            m_audioSource->stop();
            delete m_audioSource;
            m_audioSource = nullptr;
            m_audioEncoder.stop();
            return false;
        }
        connect(m_audioInputDevice, &QIODevice::readyRead, this,
                [this]() { readAudioInput(); });
        return true;
    }

    void readAudioInput()
    {
        if (!m_audioInputDevice)
        {
            return;
        }
        m_audioRawBuffer.append(m_audioInputDevice->readAll());
        const int inputFrameBytes = m_audioInputChannels * int(sizeof(qint16));
        const int inputPacketBytes = AudioSamplesPerPacket * inputFrameBytes;
        while (m_audioRawBuffer.size() >= inputPacketBytes)
        {
            QByteArray mono(AudioSamplesPerPacket * int(sizeof(qint16)), char(0));
            if (m_audioInputChannels == 1)
            {
                std::memcpy(mono.data(), m_audioRawBuffer.constData(), size_t(mono.size()));
            }
            else
            {
                for (int i = 0; i < AudioSamplesPerPacket; ++i)
                {
                    qint16 left = 0;
                    qint16 right = 0;
                    const char* sample = m_audioRawBuffer.constData() + i * inputFrameBytes;
                    std::memcpy(&left, sample, sizeof(qint16));
                    std::memcpy(&right, sample + sizeof(qint16), sizeof(qint16));
                    const qint16 mixed = static_cast<qint16>((static_cast<qint32>(left) + right) / 2);
                    std::memcpy(mono.data() + i * int(sizeof(qint16)), &mixed, sizeof(qint16));
                }
            }
            m_audioEncoder.encodePcm(mono);
            m_audioRawBuffer.remove(0, inputPacketBytes);
        }
    }

    void stopAudioCapture()
    {
        if (m_audioSource)
        {
            m_audioSource->stop();
            delete m_audioSource;
            m_audioSource = nullptr;
        }
        m_audioInputDevice = nullptr;
        m_audioRawBuffer.clear();
        m_audioEncoder.stop();
    }

    void stopCamera()
    {
        m_statsTimer.stop();
        stopAudioCapture();
        m_encoder.stop();

        if (m_camera)
        {
            m_camera->stop();
            m_captureSession.setCamera(nullptr);
            m_camera->deleteLater();
            m_camera = nullptr;
        }

        if (m_windowCapture)
        {
            m_windowCapture->stop();
            m_captureSession.setWindowCapture(nullptr);
        }
        m_windowCaptureActive = false;
        m_captureSession.setVideoSink(nullptr);

        stopSession();
        m_lastFrame = {};
        m_preview->setPixmap(QPixmap());
        m_preview->setText(tr("Anteprima arrestata."));
        m_stopButton->setEnabled(false);
        m_modeSelector->setEnabled(true);
        updateModeControls();
    }

    void updatePreview()
    {
        if (!m_lastFrame.isNull())
        {
            m_preview->setPixmap(QPixmap::fromImage(m_lastFrame).scaled(
                m_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    void updateTransferStatus()
    {
        const double mebibytesSent = static_cast<double>(m_sentBytes) / (1024.0 * 1024.0);
        QString status = tr("Cattura webcam: %1 frame | H.264 codificati: %2 | access unit inviate: %3 | UDP inviati: %4 datagrammi (%5 MiB) | errori invio: %6")
            .arg(m_cameraFrameCount)
            .arg(m_encodedAccessUnitCount)
            .arg(m_sentAccessUnitCount)
            .arg(m_sentDatagramCount)
            .arg(mebibytesSent, 0, 'f', 1)
            .arg(m_sendFailureCount);
        if (!m_lastTransportError.isEmpty())
        {
            status += tr(" | Ultimo errore: %1").arg(m_lastTransportError);
        }
        m_status->setText(status);
    }

    WebcamStreamSender* m_sender;
    WebcamStreamSender* m_audioSender;
    StartSession m_startSession;
    StopSession m_stopSession;
    bool m_sessionStarted = false;
    WebcamH264Encoder m_encoder;
    WebcamOpusEncoder m_audioEncoder;
    QAudioSource* m_audioSource = nullptr;
    QIODevice* m_audioInputDevice = nullptr;
    QByteArray m_audioRawBuffer;
    int m_audioInputChannels = 1;
    QComboBox* m_cameraSelector;
    QComboBox* m_resolutionSelector;
    QComboBox* m_displayModeSelector;
    QComboBox* m_modeSelector;
    QComboBox* m_audioInputSelector;
    QLabel* m_preview;
    QLabel* m_cameraLabel = nullptr;
    QLabel* m_resolutionLabel = nullptr;
    QWidget* m_windowControlsWidget = nullptr;
    QLabel* m_windowLabel = nullptr;
    QComboBox* m_windowSelector = nullptr;
    QPushButton* m_refreshWindowsButton = nullptr;
    QPushButton* m_startButton;
    QPushButton* m_stopButton;
    QLabel* m_status;
    QVideoSink* m_videoSink;
    QMediaDevices m_mediaDevices;
    QMediaCaptureSession m_captureSession;
    QCamera* m_camera = nullptr;
    QWindowCapture* m_windowCapture = nullptr;
    QList<QCapturableWindow> m_capturableWindows;
#ifdef Q_OS_WIN
    QList<QWindow*> m_foreignWindowWrappers;
#endif
    bool m_windowCaptureActive = false;
    QImage m_lastFrame;
    QTimer m_statsTimer;
    quint64 m_cameraFrameCount = 0;
    quint64 m_encodedAccessUnitCount = 0;
    quint64 m_sentAccessUnitCount = 0;
    quint64 m_sentDatagramCount = 0;
    quint64 m_sentBytes = 0;
    quint64 m_sendFailureCount = 0;
    QString m_lastTransportError;
};

} // namespace

WebcamPlugin::WebcamPlugin(QObject* parent) :
    QObject(parent),
    m_webcamFeature(QStringLiteral("TeacherWebcam"),
        Feature::Flag::Action | Feature::Flag::AllComponents,
        uid(), Feature::Uid(),
        tr("Webcam"), tr("Webcam"),
        tr("Webcam docente: acquisisce la videocamera, codifica H.264 e invia il flusso multicast UDP autenticato ai computer selezionati."),
        QStringLiteral(":/master/camera-photo.png")),
    m_features({m_webcamFeature}),
    m_receiver(),
    m_decoder(),
    m_sender(),
    m_audioReceiver(),
    m_audioDecoder()
{
    connect(&m_receiver, &WebcamStreamReceiver::receiverError, this,
        [this](const QString& message) {
            qWarning().noquote() << "Veyon Plus webcam receiver:" << message;
            if (m_studentDisplay)
            {
                static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                    tr("Webcam docente: errore di ricezione multicast.\\n%1").arg(message));
            }
        });
    connect(&m_receiver, &WebcamStreamReceiver::accessUnitReceived, &m_decoder,
        [this](const QByteArray& accessUnit, quint64 timestampUsec, bool keyFrame) {
            Q_UNUSED(timestampUsec);
            m_decoder.decodeAccessUnit(accessUnit, keyFrame);
        });
    connect(&m_decoder, &WebcamH264Decoder::frameDecoded, this,
        [this](const QImage& image) {
            m_lastVideoFrameClock.restart();
            if (m_studentDisplay)
            {
                static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setFrame(image);
            }
        });
    m_videoWatchdog.setInterval(5000);
    connect(&m_videoWatchdog, &QTimer::timeout, this, [this]() {
        if (!m_receiver.isRunning() || !m_lastVideoFrameClock.isValid() ||
            m_lastVideoFrameClock.elapsed() < 10000)
        {
            return;
        }

        if (m_studentDisplay)
        {
            const quint64 rawDatagrams = m_receiver.rawDatagramCount();
            const quint64 validDatagrams = m_receiver.validDatagramCount();
            const quint64 completedFrames = m_receiver.completedFrameCount();
            QString diagnosis;
            if (rawDatagrams == 0)
            {
                diagnosis = tr("NESSUN pacchetto UDP multicast arriva al PC. Verificare scheda LAN selezionata, multicast/IGMP sullo switch e firewall.");
            }
            else if (validDatagrams == 0)
            {
                diagnosis = tr("I pacchetti UDP arrivano ma non superano autenticazione/protocollo. Verificare chiave e sessione inviate dal controllo Veyon.");
            }
            else if (completedFrames == 0)
            {
                diagnosis = tr("Pacchetti autenticati presenti ma nessun frame completo: probabile perdita di frammenti UDP o percorso multicast instabile.");
            }
            else if (m_receiver.completedKeyFrameCount() == 0)
            {
                diagnosis = tr("Frame completi ricevuti ma nessun keyframe H.264: il decoder attende un punto di ripristino.");
            }
            else
            {
                diagnosis = tr("Frame completi e keyframe ricevuti, ma nessuna immagine decodificata: controllare i messaggi di errore H.264.");
            }

            static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                tr("Flusso webcam non decodificato da 10 secondi. %1\nUDP ricevuti: %2 | autenticati: %3 | rifiutati: %4 | sessione errata: %5\nFrame completi: %6 | keyframe: %7 | frame incompleti/scaduti: %8\nRiavvio ricevitore…")
                    .arg(diagnosis)
                    .arg(rawDatagrams)
                    .arg(validDatagrams)
                    .arg(m_receiver.rejectedDatagramCount())
                    .arg(m_receiver.sessionMismatchCount())
                    .arg(completedFrames)
                    .arg(m_receiver.completedKeyFrameCount())
                    .arg(m_receiver.expiredFrameCount()));
        }

        QString decoderError;
        if (!m_decoder.start(&decoderError))
        {
            if (m_studentDisplay)
            {
                static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                    tr("Impossibile riavviare il decoder H.264: %1").arg(decoderError));
            }
            m_lastVideoFrameClock.restart();
            return;
        }

        if (!m_receiver.start(m_videoGroupAddress, m_videoPort, m_videoSessionId,
                              m_videoAuthenticationKey, m_videoNetworkInterface))
        {
            if (m_studentDisplay)
            {
                static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                    tr("Riavvio del ricevitore multicast non riuscito."));
            }
        }
        m_lastVideoFrameClock.restart();
    });
    connect(&m_decoder, &WebcamH264Decoder::decoderError, this,
        [this](const QString& message) {
            qWarning().noquote() << "Veyon Plus webcam decoder:" << message;
            if (m_studentDisplay)
            {
                static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                    tr("Webcam docente: errore di decodifica H.264.\\n%1").arg(message));
            }
        });
    connect(&m_sender, &WebcamStreamSender::senderError, this,
        [](const QString& message) {
            qWarning().noquote() << "Veyon Plus webcam sender:" << message;
        });
    connect(&m_audioReceiver, &WebcamStreamReceiver::accessUnitReceived, &m_audioDecoder,
        [this](const QByteArray& packet, quint64 timestampUsec, bool keyFrame) {
            Q_UNUSED(timestampUsec);
            Q_UNUSED(keyFrame);
            m_audioDecoder.decodePacket(packet);
        });
    connect(&m_audioDecoder, &WebcamOpusDecoder::pcmDecoded, this,
        [this](const QByteArray& pcm) { playAudioPcm(pcm); });
}

WebcamPlugin::~WebcamPlugin()
{
    m_receiver.stop();
    m_sender.stop();
    m_audioReceiver.stop();
    m_audioDecoder.stop();
    stopAudioPlayback();
    if (m_dialog)
    {
        delete m_dialog;
    }
    if (m_studentDisplay)
    {
        delete m_studentDisplay.data();
    }
}


void WebcamPlugin::stopAudioPlayback()
{
    if (m_audioSink)
    {
        m_audioSink->stop();
        delete m_audioSink;
        m_audioSink = nullptr;
    }
    m_audioOutputDevice = nullptr;
}

void WebcamPlugin::playAudioPcm(const QByteArray& pcm)
{
    if (!m_audioOutputDevice || pcm.isEmpty() ||
        pcm.size() % int(sizeof(qint16)) != 0 || !m_audioSink)
    {
        return;
    }

    QByteArray output;
    if (m_audioOutputChannels == 1)
    {
        output = pcm;
    }
    else
    {
        const qsizetype samples = pcm.size() / int(sizeof(qint16));
        output.resize(samples * 2 * int(sizeof(qint16)));
        for (qsizetype i = 0; i < samples; ++i)
        {
            const char* source = pcm.constData() + i * int(sizeof(qint16));
            char* destination = output.data() + i * 2 * int(sizeof(qint16));
            std::memcpy(destination, source, sizeof(qint16));
            std::memcpy(destination + sizeof(qint16), source, sizeof(qint16));
        }
    }

    const qsizetype bytesPerSecond = AudioSampleRate * m_audioOutputChannels * int(sizeof(qint16));
    const qsizetype queued = m_audioSink->bufferSize() - m_audioSink->bytesFree();

    // start of playback or underrun: queue 80 ms of silence first so that
    // jitter in the network or on the busy main thread does not cause dropouts
    if (queued <= 0)
    {
        m_audioOutputDevice->write(QByteArray(bytesPerSecond * 80 / 1000, char(0)));
    }

    // Keep playback latency bounded; do not build an ever-growing queue.
    if (queued < bytesPerSecond * 300 / 1000 && m_audioSink->bytesFree() >= output.size())
    {
        m_audioOutputDevice->write(output);
    }
}

bool WebcamPlugin::sendReceiverStart(const ComputerControlInterfaceList& interfaces, int displayMode, bool audioEnabled, bool audioOnly)
{
    if (interfaces.isEmpty())
    {
        return false;
    }

    m_activeSessionId = QUuid::createUuid();
    m_activeAuthenticationKey = createAuthenticationKey();

    m_sender.stop();
    m_audioSender.stop();

    const QNetworkInterface lanInterface = selectMulticastLanInterface();
    if (!lanInterface.isValid())
    {
        qWarning() << "Veyon Plus webcam: no active multicast-capable LAN interface found";
        m_activeSessionId = QUuid();
        m_activeAuthenticationKey.clear();
        return false;
    }

    if (!audioOnly && !m_sender.start(QHostAddress(QString::fromLatin1(WebcamMulticastGroup)),
                                      WebcamMulticastPort, m_activeSessionId,
                                      m_activeAuthenticationKey, lanInterface))
    {
        m_activeSessionId = QUuid();
        m_activeAuthenticationKey.clear();
        return false;
    }

    if (audioEnabled && !m_audioSender.start(
            QHostAddress(QString::fromLatin1(WebcamAudioMulticastGroup)),
            WebcamAudioMulticastPort, m_activeSessionId, m_activeAuthenticationKey, lanInterface))
    {
        m_sender.stop();
        m_activeSessionId = QUuid();
        m_activeAuthenticationKey.clear();
        return false;
    }

    FeatureMessage message(m_webcamFeature.uid(), WebcamCommand::StartReceiver);
    message.addArgument(WebcamArgument::GroupAddress, QString::fromLatin1(WebcamMulticastGroup));
    message.addArgument(WebcamArgument::Port, WebcamMulticastPort);
    message.addArgument(WebcamArgument::SessionId, m_activeSessionId.toString(QUuid::WithoutBraces));
    message.addArgument(WebcamArgument::AuthenticationKey, m_activeAuthenticationKey);
    message.addArgument(WebcamArgument::DisplayMode, displayMode);
    message.addArgument(WebcamArgument::AudioEnabled, audioEnabled);
    message.addArgument(WebcamArgument::AudioOnly, audioOnly);
    sendFeatureMessage(message, interfaces);
    m_activeReceiverInterfaces = interfaces;
    return true;
}

void WebcamPlugin::sendReceiverStop(const ComputerControlInterfaceList& interfaces)
{
    m_sender.stop();
    m_audioSender.stop();
    if (interfaces.isEmpty())
    {
        return;
    }

    FeatureMessage message(m_webcamFeature.uid(), WebcamCommand::StopReceiver);
    message.addArgument(WebcamArgument::SessionId,
                        m_activeSessionId.toString(QUuid::WithoutBraces));
    sendFeatureMessage(message, interfaces);
}

bool WebcamPlugin::controlFeature(Feature::Uid featureUid,
                                  Operation operation,
                                  const QVariantMap& arguments,
                                  const ComputerControlInterfaceList& computerControlInterfaces)
{
    Q_UNUSED(arguments);

    if (featureUid != m_webcamFeature.uid())
    {
        return false;
    }

    if (operation == Operation::Start)
    {
        // Refresh the recipient list every time the feature is opened. The dialog
        // can remain alive while the teacher changes the selected student PCs.
        m_targetInterfaces = computerControlInterfaces;
        if (!m_dialog)
        {
            m_dialog = new WebcamPreviewDialog(
                &m_sender,
                &m_audioSender,
                [this](int displayMode, bool audioEnabled, bool audioOnly) {
                    return sendReceiverStart(m_targetInterfaces, displayMode, audioEnabled, audioOnly);
                },
                [this]() {
                    if (!m_activeSessionId.isNull())
                    {
                        sendReceiverStop(m_activeReceiverInterfaces);
                    }
                    m_activeReceiverInterfaces.clear();
                    m_activeSessionId = QUuid();
                    m_activeAuthenticationKey.clear();
                });
            m_dialog->setAttribute(Qt::WA_DeleteOnClose);
            connect(m_dialog, &QObject::destroyed, this, [this]() { m_dialog = nullptr; });
        }
        m_dialog->show();
        m_dialog->raise();
        m_dialog->activateWindow();
        return true;
    }

    if (operation == Operation::Stop)
    {
        if (m_dialog)
        {
            m_dialog->close();
        }
        else if (!m_activeSessionId.isNull())
        {
            sendReceiverStop(m_activeReceiverInterfaces.isEmpty()
                ? computerControlInterfaces : m_activeReceiverInterfaces);
            m_activeReceiverInterfaces.clear();
            m_activeSessionId = QUuid();
            m_activeAuthenticationKey.clear();
        }
        return true;
    }

    return false;
}

bool WebcamPlugin::handleFeatureMessage(VeyonServerInterface& server,
                                        const MessageContext& messageContext,
                                        const FeatureMessage& message)
{
    if (message.featureUid() != m_webcamFeature.uid())
    {
        return false;
    }

    const auto command = message.command<WebcamCommand>();
    if (command != WebcamCommand::StartReceiver &&
        command != WebcamCommand::StopReceiver)
    {
        return false;
    }

    // Keep the RFB socket carrying this Master session; asynchronous replies
    // are sent with the same socket in MessageContext::ioDevice().
    m_masterSocket = messageContext.ioDevice();
    // The session key is sent only through Veyon's authenticated control plane.
    server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
    return true;
}

bool WebcamPlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
                                        const FeatureMessage& message)
{
    if (message.featureUid() != m_webcamFeature.uid() ||
        message.command<WebcamCommand>() != WebcamCommand::ReceiverStatus ||
        computerControlInterface.isNull())
    {
        return false;
    }

    const QString computerName = computerControlInterface->computerName();
    const QString status = message.argument(WebcamArgument::StatusText).toString();
    if (m_dialog)
    {
        static_cast<WebcamPreviewDialog*>(m_dialog.data())->setReceiverStatus(computerName, status);
    }
    return true;
}

bool WebcamPlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
                                                   const FeatureMessage& message)
{
    Q_UNUSED(server);
    if (message.featureUid() != m_webcamFeature.uid() ||
        message.command<WebcamCommand>() != WebcamCommand::ReceiverStatus)
    {
        return false;
    }
    m_pendingStatusMessages.enqueue(message);
    return true;
}

void WebcamPlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
                                            const MessageContext& messageContext)
{
    if (m_masterSocket.isNull() ||
        messageContext.ioDevice() != m_masterSocket.data())
    {
        return;
    }
    while (!m_pendingStatusMessages.isEmpty())
    {
        const FeatureMessage message(m_pendingStatusMessages.head());
        if (!server.sendFeatureMessageReply(messageContext, message))
        {
            break;
        }
        m_pendingStatusMessages.removeFirst();
    }
}

bool WebcamPlugin::handleFeatureMessage(VeyonWorkerInterface& worker,
                                        const FeatureMessage& message)
{
    Q_UNUSED(worker);
    if (message.featureUid() != m_webcamFeature.uid())
    {
        return false;
    }

    const auto command = message.command<WebcamCommand>();
    if (command == WebcamCommand::StartReceiver)
    {
        const auto reportStatus = [&worker, &message](const QString& status) {
            FeatureMessage reply(message.featureUid(), WebcamCommand::ReceiverStatus);
            reply.addArgument(WebcamArgument::StatusText, status);
            worker.sendFeatureMessageReply(reply);
        };
        const bool audioOnly = message.argument(WebcamArgument::AudioOnly).toBool();
        const bool audioEnabled = message.argument(WebcamArgument::AudioEnabled).toBool();
        const QHostAddress groupAddress(message.argument(WebcamArgument::GroupAddress).toString());
        bool portOk = false;
        const uint portValue = message.argument(WebcamArgument::Port).toUInt(&portOk);
        const QUuid sessionId(message.argument(WebcamArgument::SessionId).toString());
        const QByteArray authenticationKey =
            message.argument(WebcamArgument::AuthenticationKey).toByteArray();
        bool displayModeOk = false;
        const int displayMode = message.argument(WebcamArgument::DisplayMode).toInt(&displayModeOk);

        const bool validVideoParameters = audioOnly ||
            (portOk && portValue > 0 && portValue <= 65535 &&
             groupAddress.protocol() == QAbstractSocket::IPv4Protocol &&
             groupAddress.isMulticast());
        if (!validVideoParameters || sessionId.isNull() ||
            authenticationKey.size() != WebcamStreamProtocol::AuthenticationKeySize ||
            !displayModeOk || (displayMode != 0 && displayMode != 1) ||
            (audioOnly && !audioEnabled))
        {
            qWarning() << "Veyon Plus webcam receiver rejected invalid start parameters";
            reportStatus(tr("ERRORE: parametri di avvio non validi."));
            return true;
        }

        m_videoWatchdog.stop();
        m_receiver.stop();
        m_decoder.stop();
        m_audioReceiver.stop();
        m_audioDecoder.stop();
        stopAudioPlayback();

        if (m_studentDisplay)
        {
            m_studentDisplay->close();
            delete m_studentDisplay.data();
            m_studentDisplay = nullptr;
        }

        const QNetworkInterface lanInterface = selectMulticastLanInterface();
        if (!lanInterface.isValid())
        {
            qWarning() << "Veyon Plus webcam: student has no active multicast-capable LAN interface";
            reportStatus(tr("ERRORE: nessuna scheda LAN attiva compatibile con multicast."));
            return true;
        }

        if (!audioOnly)
        {
            m_studentDisplay = new WebcamStudentDisplay(displayMode);
            auto* studentDisplay = static_cast<WebcamStudentDisplay*>(m_studentDisplay.data());
            studentDisplay->setStatus(tr("Avvio del ricevitore webcam multicast…"));
            studentDisplay->raise();

            QString decoderError;
            if (!m_decoder.start(&decoderError))
            {
                qWarning().noquote() << "Veyon Plus webcam decoder could not be started:" << decoderError;
                reportStatus(tr("ERRORE decoder H.264: %1").arg(decoderError));
                if (m_studentDisplay)
                    static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                        tr("Errore decoder H.264: %1").arg(decoderError));
                return true;
            }

            m_videoGroupAddress = groupAddress;
            m_videoPort = static_cast<quint16>(portValue);
            m_videoSessionId = sessionId;
            m_videoAuthenticationKey = authenticationKey;
            m_videoNetworkInterface = lanInterface;
            if (!m_receiver.start(groupAddress, static_cast<quint16>(portValue),
                                  sessionId, authenticationKey, lanInterface))
            {
                m_decoder.stop();
                qWarning() << "Veyon Plus webcam receiver could not be started";
                reportStatus(tr("ERRORE ricevitore UDP: impossibile entrare nel gruppo multicast o aprire la porta."));
                if (m_studentDisplay)
                    static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                        tr("Errore ricevitore UDP: impossibile entrare nel gruppo multicast o aprire la porta."));
                return true;
            }

            static_cast<WebcamStudentDisplay*>(m_studentDisplay.data())->setStatus(
                tr("Ricevitore webcam attivo. In attesa del primo fotogramma multicast…"));
            m_lastVideoFrameClock.start();
            m_videoWatchdog.start();
            reportStatus(tr("OK: ricevitore video multicast attivo."));
        }
        else
        {
            m_videoGroupAddress.clear();
            m_videoPort = 0;
            m_videoSessionId = QUuid();
            m_videoAuthenticationKey.clear();
            m_videoNetworkInterface = {};
            m_lastVideoFrameClock.invalidate();
        }

        if (audioEnabled)
        {
            QString audioError;
            const QHostAddress audioGroup(QString::fromLatin1(WebcamAudioMulticastGroup));
            if (m_audioDecoder.start(&audioError) &&
                m_audioReceiver.start(audioGroup, WebcamAudioMulticastPort,
                                      sessionId, authenticationKey, lanInterface))
            {
                const QAudioDevice outputDevice = QMediaDevices::defaultAudioOutput();
                QAudioFormat outputFormat;
                outputFormat.setSampleRate(AudioSampleRate);
                outputFormat.setSampleFormat(QAudioFormat::Int16);
                outputFormat.setChannelCount(2);
                if (!outputDevice.isNull() && !outputDevice.isFormatSupported(outputFormat))
                {
                    outputFormat.setChannelCount(1);
                }
                if (!outputDevice.isNull() && outputDevice.isFormatSupported(outputFormat))
                {
                    m_audioOutputChannels = outputFormat.channelCount();
                    m_audioSink = new QAudioSink(outputDevice, outputFormat, this);
                    m_audioSink->setBufferSize(AudioSampleRate * m_audioOutputChannels * 2 / 2);
                    m_audioOutputDevice = m_audioSink->start();
                    if (!m_audioOutputDevice)
                    {
                        stopAudioPlayback();
                        m_audioReceiver.stop();
                        m_audioDecoder.stop();
                        qWarning() << "Veyon Plus webcam audio output could not be started";
                        reportStatus(tr("ERRORE: uscita audio non disponibile sul PC studente."));
                    }
                    else if (audioOnly)
                    {
                        reportStatus(tr("OK: ricezione solo audio attiva; nessuna finestra video aperta."));
                    }
                }
                else
                {
                    m_audioReceiver.stop();
                    m_audioDecoder.stop();
                    qWarning() << "Veyon Plus webcam: no compatible 48 kHz audio output";
                    reportStatus(tr("ERRORE: nessuna uscita audio compatibile a 48 kHz."));
                }
            }
            else
            {
                m_audioReceiver.stop();
                m_audioDecoder.stop();
                qWarning().noquote() << "Veyon Plus webcam audio receiver unavailable:" << audioError;
                reportStatus(tr("ERRORE ricevitore audio: %1").arg(audioError));
            }
        }
        else
        {
            reportStatus(tr("OK: ricevitore video attivo senza audio."));
        }
        return true;
    }

    if (command == WebcamCommand::StopReceiver)
    {
        const QUuid requestedSessionId(
            message.argument(WebcamArgument::SessionId).toString());
        if (!requestedSessionId.isNull() &&
            (requestedSessionId == m_receiver.sessionId() ||
             requestedSessionId == m_audioReceiver.sessionId()))
        {
            m_videoWatchdog.stop();
            m_receiver.stop();
            m_decoder.stop();
            m_videoGroupAddress.clear();
            m_videoPort = 0;
            m_videoSessionId = QUuid();
            m_videoAuthenticationKey.clear();
            m_videoNetworkInterface = {};
            m_lastVideoFrameClock.invalidate();
            m_audioReceiver.stop();
            m_audioDecoder.stop();
            stopAudioPlayback();
            if (m_studentDisplay)
            {
                m_studentDisplay->close();
                delete m_studentDisplay.data();
                m_studentDisplay = nullptr;
            }
        }
        return true;
    }

    return false;
}
