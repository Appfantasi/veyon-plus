#include "WebcamBroadcastPlugin.h"
#include "WebcamBroadcastConfiguration.h"
#include "WebcamBroadcastStreamPipeline.h"
#include "WebcamBroadcastWorker.h"
#include "WebcamBroadcastTeacherDialog.h"
#include "WebcamBroadcastConfigPage.h"

#include "ComputerControlInterface.h"
#include "FeatureMessage.h"
#include "FeatureWorkerManager.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"

#include <QDebug>
#include <QHostAddress>
#include <QDir>
#include <QMessageBox>

WebcamBroadcastPlugin::WebcamBroadcastPlugin(QObject* parent)
    : QObject(parent)
    , m_startFeature(
          QStringLiteral("WebcamBroadcast"),
          Feature::Flags(Feature::Flag::Action | Feature::Flag::AllComponents),
          Feature::Uid(QStringLiteral("2b5a90c1-44d3-4f88-90b7-6c4f9b2a3102")),
          Feature::Uid(),
          tr("Trasmetti Webcam"),
          tr("Webcam Broadcast Docente"),
          tr("Trasmette in diretta video HD e audio microfono dalla webcam del docente ai PC degli studenti tramite RTP multicast."),
          QStringLiteral(":/webcambroadcast/icon.png"))
    , m_stopFeature(
          QStringLiteral("WebcamBroadcastStop"),
          Feature::Flag::Action | Feature::Flag::AllComponents,
          Feature::Uid(QStringLiteral("8d1e7c34-61f2-4a9b-83e4-5f9d0c1b4103")),
          m_startFeature.uid(),
          tr("Interrompi Trasmetti Webcam"),
          tr("Ferma Webcam Broadcast Docente"),
          tr("Arresto immediato del flusso video/audio webcam."),
          QStringLiteral(":/webcambroadcast/stop.png"))
    , m_features({m_startFeature, m_stopFeature})
    , m_config(new WebcamBroadcastConfiguration(this))
    , m_pipeline(new WebcamBroadcastStreamPipeline(m_config, this))
{
}

QStringList WebcamBroadcastPlugin::sensitiveArguments(Feature::Uid featureUid) const
{
    if (featureUid == m_startFeature.uid()) {
        return sensitiveArgumentKeys({Argument::SrtpKey});
    }
    return {};
}

WebcamBroadcastPlugin::~WebcamBroadcastPlugin()
{
    if (m_isStreaming && m_pipeline) {
        m_pipeline->stop();
    }
}

bool WebcamBroadcastPlugin::startFeature(
    VeyonMasterInterface& master,
    const Feature& feature,
    const ComputerControlInterfaceList& computerControlInterfaces)
{
    if (feature.uid() == m_stopFeature.uid()) {
        return stopFeature(master, m_startFeature, computerControlInterfaces);
    }

    if (feature.uid() != m_startFeature.uid()) {
        return false;
    }

    // Il comando della barra apre sempre il pannello locale, anche senza studenti selezionati.
    // La selezione degli studenti viene richiesta soltanto quando si avvia la trasmissione.
    if (m_teacherDialog) {
        m_teacherDialog->show();
        m_teacherDialog->raise();
        m_teacherDialog->activateWindow();
        return true;
    }

    m_config->loadFromSettings();
    if (m_config->srtpEnabled() && m_config->srtpKeyBase64().isEmpty()) {
        m_config->rotateSrtpKey();
    }

    auto* dialog = new WebcamBroadcastTeacherDialog(
        m_config, m_pipeline, computerControlInterfaces.size(), master.mainWindow());
    m_teacherDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setWindowModality(Qt::NonModal);

    connect(m_pipeline, &WebcamBroadcastStreamPipeline::frameReady,
            dialog, &WebcamBroadcastTeacherDialog::setPreviewFrame);
    connect(m_pipeline, &WebcamBroadcastStreamPipeline::errorOccurred,
            dialog, &WebcamBroadcastTeacherDialog::showError);
    connect(m_pipeline, &WebcamBroadcastStreamPipeline::telemetryUpdated,
            dialog, &WebcamBroadcastTeacherDialog::updateTelemetry);
    connect(m_pipeline, &WebcamBroadcastStreamPipeline::streamVerified,
            dialog, [this, dialog]() {
        if (m_isStreaming) {
            dialog->setStreamingState(true, false);
        }
    });

    const ComputerControlInterfaceList selectedComputers = computerControlInterfaces;

    connect(dialog, &WebcamBroadcastTeacherDialog::startRequested,
            this, [this, dialog, selectedComputers]() {
        if (m_isStreaming) {
            dialog->showError(tr("La trasmissione è già attiva."));
            return;
        }

        if (selectedComputers.isEmpty()) {
            dialog->showError(tr("Seleziona almeno un PC studente in Veyon Master, poi riapri il pannello Webcam Broadcast."));
            return;
        }

        m_config->saveToSettings();
        if (m_config->srtpEnabled() && m_config->srtpKeyBase64().isEmpty()) {
            m_config->rotateSrtpKey();
        }

        const QString targetHost = m_config->multicastAddress().isEmpty()
            ? QStringLiteral("239.255.42.10")
            : m_config->multicastAddress();

        if (!m_pipeline->startSender(targetHost)) {
            dialog->setStreamingState(false, false);
            dialog->showError(tr("FFmpeg non è riuscito ad avviare la webcam. Controlla il dispositivo selezionato e il log %1.")
                                  .arg(QDir::toNativeSeparators(QDir::tempPath() + QStringLiteral("/webcambroadcast-diag.log"))));
            // Ripristina la preview locale, senza mantenere due processi sulla stessa webcam.
            if (!m_pipeline->startPreview()) {
                dialog->showError(tr("Anteprima non riavviabile: controlla webcam e FFmpeg."));
            }
            return;
        }

        m_isStreaming = true;
        m_connectedStudents.clear();
        dialog->setStreamingState(true, false);

        FeatureMessage message(m_startFeature.uid(), FeatureCommand::StartStream);
        message.addArgument(Argument::TargetHost, targetHost);
        message.addArgument(Argument::VideoPort, m_config->videoPort());
        message.addArgument(Argument::AudioPort, m_config->audioPort());
        message.addArgument(Argument::EnableVideo, m_config->enableVideo());
        message.addArgument(Argument::EnableAudio, m_config->enableAudio());
        message.addArgument(Argument::DisplayMode, m_config->displayMode());
        message.addArgument(Argument::PreventClose, m_config->preventStudentClose());
        message.addArgument(Argument::RequireConsent, m_config->requireStudentConsent());
        message.addArgument(Argument::AlwaysOnTop, m_config->alwaysOnTop());
        message.addArgument(Argument::SrtpKey, m_config->srtpEnabled() ? m_config->srtpKeyBase64() : QString());
        message.addArgument(Argument::TeacherMessage, m_config->teacherMessage());
        sendFeatureMessage(message, selectedComputers);
    });

    connect(dialog, &WebcamBroadcastTeacherDialog::stopRequested,
            this, [this, dialog, selectedComputers]() {
        if (m_isStreaming && !selectedComputers.isEmpty()) {
            FeatureMessage message(m_startFeature.uid(), FeatureCommand::StopStream);
            sendFeatureMessage(message, selectedComputers);
        }

        m_pipeline->stop();
        m_isStreaming = false;
        dialog->setStreamingState(false, false);
        if (!m_pipeline->startPreview()) {
            dialog->showError(tr("Trasmissione interrotta, ma non è stato possibile riaprire l'anteprima locale."));
        }
    });

    connect(dialog, &WebcamBroadcastTeacherDialog::finished,
            this, [this, selectedComputers]() {
        if (m_isStreaming && !selectedComputers.isEmpty()) {
            FeatureMessage message(m_startFeature.uid(), FeatureCommand::StopStream);
            sendFeatureMessage(message, selectedComputers);
        }
        m_isStreaming = false;
        if (m_pipeline) {
            m_pipeline->stop();
        }
    });

    connect(dialog, &QObject::destroyed, this, [this]() {
        m_teacherDialog = nullptr;
    });

    dialog->show();
    dialog->raise();
    dialog->activateWindow();

    // Attiva subito la webcam per mostrare l'anteprima locale. La trasmissione agli studenti
    // parte soltanto quando l'utente preme "Avvia trasmissione".
    if (!m_pipeline->startPreview()) {
        dialog->showError(tr("Impossibile avviare l'anteprima. Verifica webcam, FFmpeg e autorizzazioni."));
    }

    return true;
}

bool WebcamBroadcastPlugin::stopFeature(
    VeyonMasterInterface& master,
    const Feature& feature,
    const ComputerControlInterfaceList& computerControlInterfaces)
{
    Q_UNUSED(master)

    if (feature.uid() != m_startFeature.uid() && feature.uid() != m_stopFeature.uid()) {
        return false;
    }

    FeatureMessage message(m_startFeature.uid(), FeatureCommand::StopStream);
    sendFeatureMessage(message, computerControlInterfaces);

    if (m_isStreaming) {
        m_pipeline->stop();
        m_isStreaming = false;
    }
    m_connectedStudents.clear();

    if (m_teacherDialog) {
        m_teacherDialog->setStreamingState(false, false);
        if (!m_pipeline->startPreview()) {
            m_teacherDialog->showError(tr("Trasmissione interrotta, ma anteprima locale non disponibile."));
        }
    } else {
        m_pipeline->stop();
    }

    return true;
}

bool WebcamBroadcastPlugin::controlFeature(
    Feature::Uid featureUid,
    Operation operation,
    const QVariantMap& arguments,
    const ComputerControlInterfaceList& computerControlInterfaces)
{
    if (featureUid != m_startFeature.uid()) {
        return false;
    }

    if (operation == Operation::Start) {
        const QString targetHost = arguments.value(QStringLiteral("targetHost"),
            QStringLiteral("239.255.42.10")).toString();
        FeatureMessage msg(m_startFeature.uid(), FeatureCommand::StartStream);
        msg.addArgument(Argument::TargetHost, targetHost);
        msg.addArgument(Argument::VideoPort, 5004);
        msg.addArgument(Argument::AudioPort, 5006);
        sendFeatureMessage(msg, computerControlInterfaces);
        return true;
    }

    if (operation == Operation::Stop) {
        FeatureMessage msg(m_startFeature.uid(), FeatureCommand::StopStream);
        sendFeatureMessage(msg, computerControlInterfaces);
        return true;
    }

    return false;
}

bool WebcamBroadcastPlugin::handleFeatureMessage(
    ComputerControlInterface::Pointer computerControlInterface,
    const FeatureMessage& message)
{
    if (message.featureUid() != m_startFeature.uid()) {
        return false;
    }

    const auto cmd = static_cast<FeatureCommand>(message.command());
    if (cmd == FeatureCommand::StudentConsentReply) {
        const bool accepted = message.argument(Argument::Accepted).toBool();
        const QString host = computerControlInterface
            ? computerControlInterface->computer().hostAddress().toString()
            : QString();
        if (accepted && !host.isEmpty()) {
            m_connectedStudents.insert(host);
        } else if (!host.isEmpty()) {
            m_connectedStudents.remove(host);
        }
        qInfo() << "[WebcamBroadcast] Risposta consenso studente:" << host << accepted
                << "Totale collegati:" << m_connectedStudents.size();
        return true;
    }

    return false;
}

bool WebcamBroadcastPlugin::handleFeatureMessage(
    VeyonServerInterface& server,
    const MessageContext& messageContext,
    const FeatureMessage& message)
{
    Q_UNUSED(messageContext)

    if (message.featureUid() != m_startFeature.uid()) {
        return false;
    }

    auto& workerManager = server.featureWorkerManager();
    const auto cmd = static_cast<FeatureCommand>(message.command());

    if (cmd == FeatureCommand::StartStream) {
        workerManager.startManagedSystemWorker(m_startFeature.uid());
        workerManager.sendMessageToManagedSystemWorker(message);
        return true;
    }

    if (cmd == FeatureCommand::StopStream) {
        workerManager.sendMessageToManagedSystemWorker(message);
        workerManager.stopWorker(m_startFeature.uid());
        return true;
    }

    if (cmd == FeatureCommand::UpdateAudioState) {
        workerManager.sendMessageToManagedSystemWorker(message);
        return true;
    }

    return false;
}

bool WebcamBroadcastPlugin::handleFeatureMessageFromWorker(
    VeyonServerInterface& server,
    const FeatureMessage& message)
{
    if (message.featureUid() != m_startFeature.uid()) {
        return false;
    }

    const auto cmd = static_cast<FeatureCommand>(message.command());
    if (cmd == FeatureCommand::StudentConsentReply) {
        const bool accepted = message.argument(Argument::Accepted).toBool();
        FeatureMessage reply(m_startFeature.uid(), cmd);
        reply.addArgument(Argument::Accepted, accepted);
        server.sendFeatureMessageReply(MessageContext(nullptr), reply);
        return true;
    }

    return cmd == FeatureCommand::Heartbeat;
}

ConfigurationPage* WebcamBroadcastPlugin::createConfigurationPage()
{
    return new WebcamBroadcastConfigPage(m_config);
}
