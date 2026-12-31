#pragma once

#include "FeatureProviderInterface.h"
#include "PluginInterface.h"
#include "ConfigurationPagePluginInterface.h"

#include <QSet>

class WebcamBroadcastConfiguration;
class WebcamBroadcastStreamPipeline;
class WebcamBroadcastTeacherDialog;

class WebcamBroadcastPlugin : public QObject,
                          public FeatureProviderInterface,
                          public PluginInterface,
                          public ConfigurationPagePluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.WebcamBroadcast")
    Q_INTERFACES(PluginInterface FeatureProviderInterface)
    Q_INTERFACES(ConfigurationPagePluginInterface)

public:
    enum class FeatureCommand
    {
        StartStream,
        StopStream,
        UpdateAudioState,
        StudentConsentReply,
        Heartbeat
    };
    Q_ENUM(FeatureCommand)

    explicit WebcamBroadcastPlugin(QObject* parent = nullptr);
    ~WebcamBroadcastPlugin() override;

    // Interfaccia PluginInterface
    Plugin::Uid uid() const override
    {
        return Plugin::Uid{QStringLiteral("f7e81d42-9c6b-4a51-b9e2-4a20d8d5e101")};
    }

    QVersionNumber version() const override
    {
        return QVersionNumber::fromString(QStringLiteral("1.0.0"));
    }

    QString name() const override
    {
        return QStringLiteral("Webcam Broadcast Docente");
    }

    QString description() const override
    {
        return tr("Trasmette in diretta video HD e audio microfono dalla webcam del docente ai PC degli studenti tramite RTP multicast.");
    }

    QString vendor() const override
    {
        return QStringLiteral("Laboratorio Informatico");
    }

    QString copyright() const override
    {
        return QStringLiteral("Copyright (c) 2026 Laboratorio Informatico");
    }

    Plugin::Flags flags() const override
    {
        return Plugin::ProvidesDefaultImplementation;
    }

    // Interfaccia FeatureProviderInterface
    const FeatureList& featureList() const override
    {
        return m_features;
    }

    QStringList sensitiveArguments(Feature::Uid featureUid) const override;

    bool startFeature(VeyonMasterInterface& master,
                      const Feature& feature,
                      const ComputerControlInterfaceList& computerControlInterfaces) override;

    bool stopFeature(VeyonMasterInterface& master,
                     const Feature& feature,
                     const ComputerControlInterfaceList& computerControlInterfaces) override;

    bool controlFeature(Feature::Uid featureUid,
                        Operation operation,
                        const QVariantMap& arguments,
                        const ComputerControlInterfaceList& computerControlInterfaces) override;

    bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
                              const FeatureMessage& message) override;

    bool handleFeatureMessage(VeyonServerInterface& server,
                              const MessageContext& messageContext,
                              const FeatureMessage& message) override;

    bool handleFeatureMessageFromWorker(VeyonServerInterface& server,
                                        const FeatureMessage& message) override;

    ConfigurationPage* createConfigurationPage() override;


    enum class Argument
    {
        TargetHost,
        VideoPort,
        AudioPort,
        EnableVideo,
        EnableAudio,
        DisplayMode,
        PreventClose,
        RequireConsent,
        AlwaysOnTop,
        SrtpKey,
        TeacherMessage,
        Paused,
        AllowedSenderIp,
        Muted,
        Accepted
    };
    Q_ENUM(Argument)

private:


    const Feature m_startFeature;
    const Feature m_stopFeature;
    const FeatureList m_features;
    WebcamBroadcastConfiguration* m_config{nullptr};
    WebcamBroadcastStreamPipeline* m_pipeline{nullptr};
    WebcamBroadcastTeacherDialog* m_teacherDialog{nullptr};
    QSet<QString> m_connectedStudents;
    bool m_isStreaming{false};
};
