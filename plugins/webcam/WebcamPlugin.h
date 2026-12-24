#pragma once

#include "FeatureProviderInterface.h"
#include "WebcamH264Decoder.h"
#include "WebcamOpusDecoder.h"
#include "WebcamStreamReceiver.h"
#include "WebcamStreamSender.h"

#include <QPointer>
#include <QIODevice>
#include <QMediaDevices>
#include <QElapsedTimer>
#include <QTimer>
#include <QQueue>

class QAudioSink;
class QDialog;
class QIODevice;
class VeyonWorkerInterface;
class QWidget;

enum class WebcamCommand
{
    StartReceiver = 1,
    StopReceiver = 2,
    ReceiverStatus = 3
};

enum class WebcamArgument
{
    GroupAddress = 0,
    Port = 1,
    SessionId = 2,
    AuthenticationKey = 3,
    DisplayMode = 4,
    AudioEnabled = 5,
    Status = 6,
    StatusText = 7,
    AudioOnly = 8
};

class WebcamPlugin final : public QObject,
                           public FeatureProviderInterface,
                           public PluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PluginInterface_iid)
    Q_INTERFACES(FeatureProviderInterface PluginInterface)

public:
    explicit WebcamPlugin(QObject* parent = nullptr);
    ~WebcamPlugin() override;

    Plugin::Uid uid() const override
    {
        return Plugin::Uid{QStringLiteral("c61d4e5e-2ad0-4b0d-9f2d-7a8e1c4f63b2")};
    }

    QVersionNumber version() const override { return QVersionNumber(1, 0); }
    QString name() const override { return QStringLiteral("webcam"); }
    QString description() const override { return tr("Webcam docente in diretta"); }
    QString vendor() const override { return QStringLiteral("Veyon Plus"); }
    QString copyright() const override { return QStringLiteral("Veyon Plus"); }

    const FeatureList& featureList() const override { return m_features; }

    bool controlFeature(Feature::Uid featureUid,
                        Operation operation,
                        const QVariantMap& arguments,
                        const ComputerControlInterfaceList& computerControlInterfaces) override;

    bool handleFeatureMessage(VeyonServerInterface& server,
                              const MessageContext& messageContext,
                              const FeatureMessage& message) override;
    bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
                              const FeatureMessage& message) override;
    bool handleFeatureMessageFromWorker(VeyonServerInterface& server,
                                        const FeatureMessage& message) override;
    void sendAsyncFeatureMessages(VeyonServerInterface& server,
                                  const MessageContext& messageContext) override;

    bool handleFeatureMessage(VeyonWorkerInterface& worker,
                              const FeatureMessage& message) override;

private:
    bool sendReceiverStart(const ComputerControlInterfaceList& interfaces, int displayMode, bool audioEnabled, bool audioOnly);
    void sendReceiverStop(const ComputerControlInterfaceList& interfaces);
    void stopAudioPlayback();
    void playAudioPcm(const QByteArray& pcm);

    const Feature m_webcamFeature;
    const FeatureList m_features;
    QPointer<QDialog> m_dialog;
    ComputerControlInterfaceList m_targetInterfaces;
    ComputerControlInterfaceList m_activeReceiverInterfaces;
    QUuid m_activeSessionId;
    QByteArray m_activeAuthenticationKey;
    QPointer<QWidget> m_studentDisplay;
    WebcamStreamReceiver m_receiver;
    WebcamH264Decoder m_decoder;
    WebcamStreamSender m_sender;
    WebcamStreamSender m_audioSender;
    WebcamStreamReceiver m_audioReceiver;
    WebcamOpusDecoder m_audioDecoder;
    QTimer m_videoWatchdog;
    QElapsedTimer m_lastVideoFrameClock;
    QHostAddress m_videoGroupAddress;
    quint16 m_videoPort = 0;
    QUuid m_videoSessionId;
    QByteArray m_videoAuthenticationKey;
    QNetworkInterface m_videoNetworkInterface;
    QPointer<QIODevice> m_masterSocket;
    QQueue<FeatureMessage> m_pendingStatusMessages;
    QAudioSink* m_audioSink = nullptr;
    QIODevice* m_audioOutputDevice = nullptr;
    int m_audioOutputChannels = 1;
};
