#include "WebcamBroadcastConfigPage.h"
#include "WebcamBroadcastConfiguration.h"
#include "WebcamBroadcastStreamPipeline.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>

WebcamBroadcastConfigPage::WebcamBroadcastConfigPage(
    WebcamBroadcastConfiguration* config,
    QWidget* parent)
    : ConfigurationPage(parent)
    , m_config(config ? config : new WebcamBroadcastConfiguration(this))
    , m_videoDeviceCombo(new QComboBox(this))
    , m_audioDeviceCombo(new QComboBox(this))
    , m_multicastEdit(new QLineEdit(this))
    , m_ttlSpin(new QSpinBox(this))
    , m_videoPortSpin(new QSpinBox(this))
    , m_audioPortSpin(new QSpinBox(this))
    , m_resolutionCombo(new QComboBox(this))
    , m_fpsCombo(new QComboBox(this))
    , m_bitrateSpin(new QSpinBox(this))
    , m_hwAccelCombo(new QComboBox(this))
    , m_micVolumeSlider(new QSlider(Qt::Horizontal, this))
    , m_enableVideoCheck(new QCheckBox(tr("Abilita trasmissione video webcam"), this))
    , m_enableAudioCheck(new QCheckBox(tr("Abilita trasmissione audio microfono"), this))
    , m_noiseSuppCheck(new QCheckBox(tr("Riduzione rumore ambientale (FFmpeg afftdn)"), this))
    , m_echoCancelCheck(new QCheckBox(tr("Filtraggio eco e banda vocale"), this))
    , m_srtpCheck(new QCheckBox(tr("Abilita cifratura reale SRTP AES-128"), this))
    , m_srtpKeyEdit(new QLineEdit(this))
    , m_consentCheck(new QCheckBox(tr("Richiedi consenso esplicito allo studente"), this))
    , m_preventCloseCheck(new QCheckBox(tr("Impedisci chiusura finestra lato client"), this))
    , m_alwaysOnTopCheck(new QCheckBox(tr("Mantieni finestra sempre in primo piano"), this))
    , m_displayModeCombo(new QComboBox(this))
    , m_ffmpegPathEdit(new QLineEdit(this))
    , m_teacherMsgEdit(new QLineEdit(this))
    , m_refreshBtn(new QPushButton(tr("Aggiorna dispositivi"), this))
    , m_testNetBtn(new QPushButton(tr("Verifica porte / multicast"), this))
{
    setWindowTitle(tr("Webcam Broadcast Docente"));

    m_ttlSpin->setRange(1, 32);
    m_videoPortSpin->setRange(1024, 65535);
    m_audioPortSpin->setRange(1024, 65535);

    m_resolutionCombo->addItems({
        QStringLiteral("640x480"),
        QStringLiteral("1280x720"),
        QStringLiteral("1920x1080")
    });

    m_fpsCombo->addItems({QStringLiteral("15"), QStringLiteral("25"), QStringLiteral("30")});

    m_bitrateSpin->setRange(400, 8000);
    m_bitrateSpin->setSuffix(tr(" kbps"));

    m_hwAccelCombo->addItem(tr("Automatica (NVENC / QSV / AMF / VA-API)"), QStringLiteral("auto"));
    m_hwAccelCombo->addItem(tr("NVIDIA NVENC"), QStringLiteral("nvenc"));
    m_hwAccelCombo->addItem(tr("Intel Quick Sync"), QStringLiteral("qsv"));
    m_hwAccelCombo->addItem(tr("AMD AMF"), QStringLiteral("amf"));
    m_hwAccelCombo->addItem(tr("VA-API (Linux)"), QStringLiteral("vaapi"));
    m_hwAccelCombo->addItem(tr("Solo CPU (libx264)"), QStringLiteral("software"));

    m_micVolumeSlider->setRange(0, 150);

    m_displayModeCombo->addItem(tr("Finestra integrata in primo piano"), QStringLiteral("floating_ontop"));
    m_displayModeCombo->addItem(tr("Schermo intero"), QStringLiteral("fullscreen"));
    m_displayModeCombo->addItem(tr("Picture-in-Picture angolo"), QStringLiteral("pip_corner"));
    m_displayModeCombo->addItem(tr("Solo audio in background"), QStringLiteral("audio_only"));

    m_srtpKeyEdit->setEchoMode(QLineEdit::PasswordEchoOnEdit);

    auto* devRow = new QHBoxLayout();
    devRow->addWidget(m_refreshBtn);
    devRow->addWidget(m_testNetBtn);

    auto* keyRow = new QHBoxLayout();
    keyRow->addWidget(m_srtpKeyEdit, 1);
    auto* rotKeyBtn = new QPushButton(tr("Ruota chiave"), this);
    keyRow->addWidget(rotKeyBtn);

    auto* ffRow = new QHBoxLayout();
    ffRow->addWidget(m_ffmpegPathEdit, 1);
    auto* browseBtn = new QPushButton(tr("Sfoglia..."), this);
    ffRow->addWidget(browseBtn);

    auto* form = new QFormLayout(this);
    form->addRow(tr("Webcam docente:"), m_videoDeviceCombo);
    form->addRow(tr("Microfono docente:"), m_audioDeviceCombo);
    form->addRow(QString(), devRow);
    form->addRow(tr("Risoluzione:"), m_resolutionCombo);
    form->addRow(tr("Frame rate (FPS):"), m_fpsCombo);
    form->addRow(tr("Bitrate video:"), m_bitrateSpin);
    form->addRow(tr("Accelerazione hardware:"), m_hwAccelCombo);
    form->addRow(tr("Volume microfono:"), m_micVolumeSlider);
    form->addRow(QString(), m_enableVideoCheck);
    form->addRow(QString(), m_enableAudioCheck);
    form->addRow(QString(), m_noiseSuppCheck);
    form->addRow(QString(), m_echoCancelCheck);
    form->addRow(tr("Indirizzo multicast:"), m_multicastEdit);
    form->addRow(tr("TTL multicast:"), m_ttlSpin);
    form->addRow(tr("Porta video:"), m_videoPortSpin);
    form->addRow(tr("Porta audio:"), m_audioPortSpin);
    form->addRow(QString(), m_srtpCheck);
    form->addRow(tr("Chiave SRTP (Base64):"), keyRow);
    form->addRow(tr("Modalità finestra studente:"), m_displayModeCombo);
    form->addRow(tr("Messaggio di attesa:"), m_teacherMsgEdit);
    form->addRow(QString(), m_consentCheck);
    form->addRow(QString(), m_preventCloseCheck);
    form->addRow(QString(), m_alwaysOnTopCheck);
    form->addRow(tr("Percorso FFmpeg personalizzato:"), ffRow);

    connect(m_refreshBtn, &QPushButton::clicked, this, &WebcamBroadcastConfigPage::refreshDevices);
    connect(m_testNetBtn, &QPushButton::clicked, this, &WebcamBroadcastConfigPage::checkNetworkPorts);
    connect(rotKeyBtn, &QPushButton::clicked, this, &WebcamBroadcastConfigPage::regenerateSrtpKey);
    connect(browseBtn, &QPushButton::clicked, this, &WebcamBroadcastConfigPage::browseFfmpeg);

    refreshDevices();
    resetWidgets();
    connectWidgetsToProperties();
}

void WebcamBroadcastConfigPage::refreshDevices()
{
    m_videoDeviceCombo->clear();
    m_videoDeviceCombo->addItem(tr("Predefinita (rilevamento automatico)"), QString());
    for (const auto& dev : WebcamBroadcastStreamPipeline::detectVideoDevices()) {
        m_videoDeviceCombo->addItem(dev, dev);
    }

    m_audioDeviceCombo->clear();
    m_audioDeviceCombo->addItem(tr("Predefinito (rilevamento automatico)"), QString());
    for (const auto& dev : WebcamBroadcastStreamPipeline::detectAudioDevices()) {
        m_audioDeviceCombo->addItem(dev, dev);
    }
}

void WebcamBroadcastConfigPage::checkNetworkPorts()
{
    QString error;
    const bool videoOk = WebcamBroadcastStreamPipeline::checkUdpPortAvailable(
        m_multicastEdit->text().trimmed(), m_videoPortSpin->value(), &error);
    const bool audioOk = WebcamBroadcastStreamPipeline::checkUdpPortAvailable(
        m_multicastEdit->text().trimmed(), m_audioPortSpin->value(), &error);

    if (videoOk && audioOk) {
        QMessageBox::information(this, tr("Verifica rete"),
            tr("Porte %1 e %2 libere e pronte per la trasmissione multicast.")
                .arg(m_videoPortSpin->value()).arg(m_audioPortSpin->value()));
    } else {
        QMessageBox::warning(this, tr("Conflitto porte o errore multicast"), error);
    }
}

void WebcamBroadcastConfigPage::browseFfmpeg()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Seleziona eseguibile FFmpeg"), m_ffmpegPathEdit->text(),
#ifdef Q_OS_WIN
        tr("Eseguibili (*.exe)")
#else
        tr("Tutti i file (*)")
#endif
    );
    if (!path.isEmpty()) {
        m_ffmpegPathEdit->setText(path);
    }
}

void WebcamBroadcastConfigPage::regenerateSrtpKey()
{
    m_config->rotateSrtpKey();
    m_srtpKeyEdit->setText(m_config->srtpKeyBase64());
}

void WebcamBroadcastConfigPage::resetWidgets()
{
    m_config->loadFromSettings();
    m_videoDeviceCombo->setCurrentIndex(qMax(0, m_videoDeviceCombo->findData(m_config->videoDevice())));
    m_audioDeviceCombo->setCurrentIndex(qMax(0, m_audioDeviceCombo->findData(m_config->audioDevice())));
    m_multicastEdit->setText(m_config->multicastAddress());
    m_ttlSpin->setValue(m_config->multicastTtl());
    m_videoPortSpin->setValue(m_config->videoPort());
    m_audioPortSpin->setValue(m_config->audioPort());
    m_resolutionCombo->setCurrentText(m_config->resolution());
    m_fpsCombo->setCurrentText(QString::number(m_config->fps()));
    m_bitrateSpin->setValue(m_config->videoBitrateKbps());
    m_hwAccelCombo->setCurrentIndex(qMax(0, m_hwAccelCombo->findData(m_config->hardwareAccel())));
    m_micVolumeSlider->setValue(m_config->micVolumePercent());
    m_enableVideoCheck->setChecked(m_config->enableVideo());
    m_enableAudioCheck->setChecked(m_config->enableAudio());
    m_noiseSuppCheck->setChecked(m_config->noiseSuppression());
    m_echoCancelCheck->setChecked(m_config->echoCancellation());
    m_srtpCheck->setChecked(m_config->srtpEnabled());
    m_srtpKeyEdit->setText(m_config->srtpKeyBase64());
    m_consentCheck->setChecked(m_config->requireStudentConsent());
    m_preventCloseCheck->setChecked(m_config->preventStudentClose());
    m_alwaysOnTopCheck->setChecked(m_config->alwaysOnTop());
    m_displayModeCombo->setCurrentIndex(qMax(0, m_displayModeCombo->findData(m_config->displayMode())));
    m_ffmpegPathEdit->setText(m_config->ffmpegBinaryPath());
    m_teacherMsgEdit->setText(m_config->teacherMessage());
}

void WebcamBroadcastConfigPage::connectWidgetsToProperties()
{
    connect(m_multicastEdit, &QLineEdit::textChanged, m_config, &WebcamBroadcastConfiguration::setMulticastAddress);
    connect(m_ttlSpin, QOverload<int>::of(&QSpinBox::valueChanged), m_config, &WebcamBroadcastConfiguration::setMulticastTtl);
    connect(m_videoPortSpin, QOverload<int>::of(&QSpinBox::valueChanged), m_config, &WebcamBroadcastConfiguration::setVideoPort);
    connect(m_audioPortSpin, QOverload<int>::of(&QSpinBox::valueChanged), m_config, &WebcamBroadcastConfiguration::setAudioPort);
    connect(m_resolutionCombo, &QComboBox::currentTextChanged, m_config, &WebcamBroadcastConfiguration::setResolution);
    connect(m_fpsCombo, &QComboBox::currentTextChanged, this, [this](const QString& t) { m_config->setFps(t.toInt()); });
    connect(m_bitrateSpin, QOverload<int>::of(&QSpinBox::valueChanged), m_config, &WebcamBroadcastConfiguration::setVideoBitrateKbps);
    connect(m_micVolumeSlider, &QSlider::valueChanged, m_config, &WebcamBroadcastConfiguration::setMicVolumePercent);
    connect(m_enableVideoCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setEnableVideo);
    connect(m_enableAudioCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setEnableAudio);
    connect(m_noiseSuppCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setNoiseSuppression);
    connect(m_echoCancelCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setEchoCancellation);
    connect(m_srtpCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setSrtpEnabled);
    connect(m_srtpKeyEdit, &QLineEdit::textChanged, m_config, &WebcamBroadcastConfiguration::setSrtpKeyBase64);
    connect(m_consentCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setRequireStudentConsent);
    connect(m_preventCloseCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setPreventStudentClose);
    connect(m_alwaysOnTopCheck, &QCheckBox::toggled, m_config, &WebcamBroadcastConfiguration::setAlwaysOnTop);
    connect(m_ffmpegPathEdit, &QLineEdit::textChanged, m_config, &WebcamBroadcastConfiguration::setFfmpegBinaryPath);
    connect(m_teacherMsgEdit, &QLineEdit::textChanged, m_config, &WebcamBroadcastConfiguration::setTeacherMessage);
    connect(m_videoDeviceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_config->setVideoDevice(m_videoDeviceCombo->itemData(idx).toString());
    });
    connect(m_audioDeviceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_config->setAudioDevice(m_audioDeviceCombo->itemData(idx).toString());
    });
    connect(m_hwAccelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_config->setHardwareAccel(m_hwAccelCombo->itemData(idx).toString());
    });
    connect(m_displayModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_config->setDisplayMode(m_displayModeCombo->itemData(idx).toString());
    });
}

void WebcamBroadcastConfigPage::applyConfiguration()
{
    m_config->saveToSettings();
}
