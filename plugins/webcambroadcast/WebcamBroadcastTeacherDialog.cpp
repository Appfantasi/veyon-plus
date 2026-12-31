#include "WebcamBroadcastTeacherDialog.h"
#include "WebcamBroadcastConfiguration.h"
#include "WebcamBroadcastStreamPipeline.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

WebcamBroadcastTeacherDialog::WebcamBroadcastTeacherDialog(
    WebcamBroadcastConfiguration* config,
    WebcamBroadcastStreamPipeline* pipeline,
    int targetStudentCount,
    QWidget* parent)
    : QDialog(parent)
    , m_config(config)
    , m_pipeline(pipeline)
    , m_statusLabel(new QLabel(tr("In attesa di avvio · %1 postazioni selezionate").arg(targetStudentCount), this))
    , m_statsLabel(new QLabel(tr("Encoder: — · Bitrate: 0.00 Mbps · FPS: 0 · Studenti collegati: 0/%1").arg(targetStudentCount), this))
    , m_previewLabel(new QLabel(tr("Anteprima webcam in attesa…"), this))
    , m_camCombo(new QComboBox(this))
    , m_micCombo(new QComboBox(this))
    , m_volSlider(new QSlider(Qt::Horizontal, this))
    , m_vuBar(new QProgressBar(this))
    , m_msgEdit(new QLineEdit(config ? config->teacherMessage() : QString(), this))
    , m_startBtn(new QPushButton(tr("Avvia trasmissione"), this))
    , m_pauseBtn(new QPushButton(tr("Pausa"), this))
    , m_stopBtn(new QPushButton(tr("Interrompi"), this))
    , m_micCheck(new QCheckBox(tr("Microfono ON"), this))
    , m_camCheck(new QCheckBox(tr("Webcam ON"), this))
    , m_fullscreenCheck(new QCheckBox(tr("Schermo intero studenti"), this))
    , m_targetCount(targetStudentCount)
{
    setWindowTitle(tr("Webcam Broadcast Docente — Pannello Docente"));
    setMinimumSize(760, 680);
    resize(900, 760);

    m_previewLabel->setMinimumSize(640, 360);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setStyleSheet(QStringLiteral(
        "background-color: #05080f; color: #e2e8f0; border: 1px solid #334155; font-size: 15px;"));
    m_previewLabel->setScaledContents(false);

    m_statusLabel->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px; color: #0f172a;"));
    m_statsLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: #475569;"));

    m_camCombo->addItem(tr("Automatica"), QString());
    for (const auto& d : WebcamBroadcastStreamPipeline::detectVideoDevices()) {
        m_camCombo->addItem(d, d);
    }

    m_micCombo->addItem(tr("Automatico"), QString());
    for (const auto& d : WebcamBroadcastStreamPipeline::detectAudioDevices()) {
        m_micCombo->addItem(d, d);
    }

    m_volSlider->setRange(0, 150);
    m_volSlider->setValue(m_config ? m_config->micVolumePercent() : 100);
    m_vuBar->setRange(0, 100);
    m_vuBar->setValue(0);

    m_micCheck->setChecked(m_config ? m_config->enableAudio() : true);
    m_camCheck->setChecked(m_config ? m_config->enableVideo() : true);
    m_fullscreenCheck->setChecked(m_config && m_config->displayMode() == QStringLiteral("fullscreen"));

    m_pauseBtn->setCheckable(true);
    m_pauseBtn->setEnabled(false);
    m_stopBtn->setEnabled(false);

    auto* sendMsgBtn = new QPushButton(tr("Invia avviso"), this);
    auto* msgRow = new QHBoxLayout();
    msgRow->addWidget(m_msgEdit, 1);
    msgRow->addWidget(sendMsgBtn);

    auto* form = new QFormLayout();
    form->addRow(tr("Webcam:"), m_camCombo);
    form->addRow(tr("Microfono:"), m_micCombo);
    form->addRow(tr("Volume ingresso:"), m_volSlider);
    form->addRow(tr("Livello segnale:"), m_vuBar);
    form->addRow(tr("Messaggio studenti:"), msgRow);

    auto* toggles = new QHBoxLayout();
    toggles->addWidget(m_camCheck);
    toggles->addWidget(m_micCheck);
    toggles->addWidget(m_fullscreenCheck);

    auto* actions = new QHBoxLayout();
    actions->addWidget(m_startBtn);
    actions->addWidget(m_pauseBtn);
    actions->addWidget(m_stopBtn);

    auto* root = new QVBoxLayout(this);
    root->addWidget(m_statusLabel);
    root->addWidget(m_statsLabel);
    root->addWidget(m_previewLabel, 1);
    root->addSpacing(8);
    root->addLayout(form);
    root->addLayout(toggles);
    root->addSpacing(8);
    root->addLayout(actions);

    connect(m_startBtn, &QPushButton::clicked, this, [this]() {
        if (m_config) {
            m_config->setVideoDevice(m_camCombo->currentData().toString());
            m_config->setAudioDevice(m_micCombo->currentData().toString());
            m_config->setMicVolumePercent(m_volSlider->value());
            m_config->setTeacherMessage(m_msgEdit->text());
            m_config->saveToSettings();
        }
        Q_EMIT startRequested();
    });
    connect(m_pauseBtn, &QPushButton::toggled, this, &WebcamBroadcastTeacherDialog::pauseToggled);
    connect(m_stopBtn, &QPushButton::clicked, this, &WebcamBroadcastTeacherDialog::stopRequested);
    connect(m_micCheck, &QCheckBox::toggled, this, &WebcamBroadcastTeacherDialog::micToggled);
    connect(m_camCheck, &QCheckBox::toggled, this, &WebcamBroadcastTeacherDialog::camToggled);
    connect(m_fullscreenCheck, &QCheckBox::toggled, this, &WebcamBroadcastTeacherDialog::fullscreenToggled);
    connect(sendMsgBtn, &QPushButton::clicked, this, [this]() {
        Q_EMIT messageBroadcastRequested(m_msgEdit->text());
    });
}

void WebcamBroadcastTeacherDialog::updateConnectedCount(int count)
{
    m_connectedCount = count;
    m_statsLabel->setText(tr("Studenti collegati: %1/%2").arg(m_connectedCount).arg(m_targetCount));
}

void WebcamBroadcastTeacherDialog::updateTelemetry(double bitrateMbps, double fps, const QString& encoder)
{
    m_statsLabel->setText(
        tr("Encoder: %1 · Bitrate: %2 Mbps · FPS: %3 · Studenti: %4/%5")
            .arg(encoder.isEmpty() ? QStringLiteral("—") : encoder)
            .arg(QString::number(bitrateMbps, 'f', 2))
            .arg(QString::number(fps, 'f', 1))
            .arg(m_connectedCount)
            .arg(m_targetCount));
}

void WebcamBroadcastTeacherDialog::setStreamingState(bool streaming, bool paused)
{
    m_streaming = streaming;
    m_startBtn->setEnabled(!streaming);
    m_pauseBtn->setEnabled(streaming);
    m_stopBtn->setEnabled(streaming);
    m_statusLabel->setText(
        !streaming ? tr("Trasmissione terminata")
        : paused   ? tr("Trasmissione in pausa")
                   : tr("Trasmissione attiva in corso (%1 postazioni)").arg(m_targetCount));
}

void WebcamBroadcastTeacherDialog::showError(const QString& message)
{
    m_statusLabel->setText(tr("Errore: %1").arg(message));
}

void WebcamBroadcastTeacherDialog::setPreviewFrame(const QImage& frame)
{
    if (frame.isNull() || !m_previewLabel) {
        return;
    }

    const QSize targetSize = m_previewLabel->contentsRect().size().isValid()
        ? m_previewLabel->contentsRect().size()
        : QSize(640, 360);
    m_previewLabel->setPixmap(QPixmap::fromImage(frame).scaled(
        targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    if (!m_streaming) {
        m_statusLabel->setText(tr("Anteprima webcam attiva · pronta per la trasmissione"));
    }
}
