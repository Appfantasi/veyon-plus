#include "WebcamBroadcastWorker.h"
#include "WebcamBroadcastStreamPipeline.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMessageBox>
#include <QScreen>
#include <QVBoxLayout>

WebcamBroadcastWorkerWindow::WebcamBroadcastWorkerWindow(QWidget* parent)
    : QDialog(parent)
    , m_videoSurface(new QLabel(this))
    , m_statusLabel(new QLabel(tr("In attesa del docente"), this))
    , m_overlayLabel(new QLabel(tr("In attesa della lezione del docente..."), this))
    , m_heartbeatTimer(new QTimer(this))
    , m_pipeline(new WebcamBroadcastStreamPipeline(nullptr, this))
{
    setWindowTitle(tr("Webcam Broadcast Docente"));
    setMinimumSize(420, 240);
    setStyleSheet(QStringLiteral("background-color: #0b0f19;"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setStyleSheet(QStringLiteral(
        "background-color: #1e293b; color: #e2e8f0; padding: 5px 10px; font-size: 11px;"));
    layout->addWidget(m_statusLabel);

    m_videoSurface->setAlignment(Qt::AlignCenter);
    m_videoSurface->setText(tr("In attesa del docente"));
    m_videoSurface->setStyleSheet(QStringLiteral("color: #f8fafc; font-size: 14px;"));
    layout->addWidget(m_videoSurface, 1);

    m_overlayLabel->setVisible(true);
    m_overlayLabel->setWordWrap(true);
    m_overlayLabel->setStyleSheet(QStringLiteral(
        "background-color: rgba(15, 23, 42, 0.88); color: #f8fafc; padding: 7px 12px; font-size: 12px;"));
    layout->addWidget(m_overlayLabel);

    // Visualizzazione reale dei fotogrammi RGB24 decodificati dentro la finestra Qt
    connect(m_pipeline, &WebcamBroadcastStreamPipeline::frameReady,
            this, [this](const QImage& frame) {
        if (!frame.isNull()) {
            const qreal dpr = devicePixelRatioF();
            const QSize target = m_videoSurface->size() * dpr;
            QPixmap pix = QPixmap::fromImage(frame.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            pix.setDevicePixelRatio(dpr);
            m_videoSurface->setPixmap(pix);
        }
    });

    connect(m_pipeline, &WebcamBroadcastStreamPipeline::streamVerified,
            this, [this]() {
        m_statusLabel->setText(tr("Connesso · Trasmissione in diretta"));
    });

    connect(m_pipeline, &WebcamBroadcastStreamPipeline::errorOccurred,
            this, [this](const QString& err) {
        m_statusLabel->setText(tr("Riconnessione / Errore: %1").arg(err));
    });

    m_heartbeatTimer->setInterval(5000);
}

WebcamBroadcastWorkerWindow::~WebcamBroadcastWorkerWindow()
{
    stopPlayback();
}

bool WebcamBroadcastWorkerWindow::askStudentConsent()
{
    const auto answer = QMessageBox::question(
        this,
        tr("Consenso trasmissione"),
        tr("Il docente ha richiesto di avviare \"Webcam Broadcast Docente\" su questa postazione. Vuoi autorizzare?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    const bool accepted = (answer == QMessageBox::Yes);
    Q_EMIT consentDecided(accepted);
    return accepted;
}

void WebcamBroadcastWorkerWindow::applyDisplayMode(const QString& displayMode, bool alwaysOnTop)
{
    m_alwaysOnTop = alwaysOnTop;
    const auto* screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    const Qt::WindowFlags onTopFlag = alwaysOnTop ? Qt::WindowStaysOnTopHint : Qt::Widget;

    if (displayMode == QStringLiteral("audio_only")) {
        hide();
        return;
    }
    if (displayMode == QStringLiteral("fullscreen")) {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | onTopFlag);
        showFullScreen();
        return;
    }
    if (displayMode == QStringLiteral("pip_corner")) {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | onTopFlag);
        setGeometry(area.right() - 404, area.bottom() - 236, 384, 216);
        show();
        return;
    }

    setWindowFlags(Qt::Window | onTopFlag);
    resize(854, 480);
    move(area.center() - rect().center());
    show();
}

void WebcamBroadcastWorkerWindow::startPlayback(
    const QString& targetHost,
    int videoPort,
    int audioPort,
    bool enableVideo,
    bool enableAudio,
    const QString& displayMode,
    bool preventClose,
    bool requireConsent,
    bool alwaysOnTop,
    const QString& srtpKeyBase64,
    const QString& teacherMessage)
{
    if (requireConsent && !askStudentConsent()) {
        m_statusLabel->setText(tr("Trasmissione rifiutata dall'utente"));
        return;
    }

    m_preventClose = preventClose;
    m_active = true;
    if (!teacherMessage.isEmpty()) {
        m_overlayLabel->setText(teacherMessage);
    }

    m_statusLabel->setText(tr("Connessione in corso..."));
    applyDisplayMode(displayMode, alwaysOnTop);
    m_pipeline->startReceiver(targetHost, videoPort, audioPort, enableVideo, enableAudio, srtpKeyBase64);
    m_heartbeatTimer->start();
}

void WebcamBroadcastWorkerWindow::setPaused(bool paused)
{
    if (m_pipeline) m_pipeline->setPaused(paused);
    m_statusLabel->setText(paused ? tr("Trasmissione in pausa") : tr("Connesso · Trasmissione in diretta"));
}

void WebcamBroadcastWorkerWindow::setTeacherMessage(const QString& text)
{
    m_overlayLabel->setText(text);
    m_overlayLabel->setVisible(!text.isEmpty());
}

void WebcamBroadcastWorkerWindow::setFullscreenMode(bool fullscreen)
{
    applyDisplayMode(fullscreen ? QStringLiteral("fullscreen") : QStringLiteral("floating_ontop"), m_alwaysOnTop);
}

void WebcamBroadcastWorkerWindow::stopPlayback()
{
    m_active = false;
    m_heartbeatTimer->stop();
    if (m_pipeline) m_pipeline->stop();
    m_statusLabel->setText(tr("Trasmissione terminata"));
    m_videoSurface->clear();
    m_videoSurface->setText(tr("Trasmissione terminata"));
    hide();
}

void WebcamBroadcastWorkerWindow::closeEvent(QCloseEvent* event)
{
    if (m_active && m_preventClose) {
        event->ignore();
        return;
    }
    stopPlayback();
    event->accept();
}

void WebcamBroadcastWorkerWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && m_preventClose) {
        event->ignore();
        return;
    }
    QDialog::keyPressEvent(event);
}
