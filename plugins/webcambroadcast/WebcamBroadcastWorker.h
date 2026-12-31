#pragma once

#include <QDialog>
#include <QLabel>
#include <QTimer>

class WebcamBroadcastStreamPipeline;

// Finestra integrata lato studente eseguita nel processo Veyon Worker
// Visualizza i fotogrammi reali ricevuti via frameReady(QImage) senza finestre FFplay esterne
class WebcamBroadcastWorkerWindow : public QDialog
{
    Q_OBJECT

public:
    explicit WebcamBroadcastWorkerWindow(QWidget* parent = nullptr);
    ~WebcamBroadcastWorkerWindow() override;

    void startPlayback(const QString& targetHost,
                       int videoPort,
                       int audioPort,
                       bool enableVideo,
                       bool enableAudio,
                       const QString& displayMode,
                       bool preventClose,
                       bool requireConsent,
                       bool alwaysOnTop = true,
                       const QString& srtpKeyBase64 = QString(),
                       const QString& teacherMessage = QString());

    void setPaused(bool paused);
    void setTeacherMessage(const QString& text);
    void setFullscreenMode(bool fullscreen);
    void stopPlayback();

protected:
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

Q_SIGNALS:
    void consentDecided(bool accepted);

private:
    bool askStudentConsent();
    void applyDisplayMode(const QString& displayMode, bool alwaysOnTop);

    bool m_preventClose{true};
    bool m_alwaysOnTop{true};
    bool m_active{false};
    QLabel* m_videoSurface{nullptr};
    QLabel* m_statusLabel{nullptr};
    QLabel* m_overlayLabel{nullptr};
    QTimer* m_heartbeatTimer{nullptr};
    WebcamBroadcastStreamPipeline* m_pipeline{nullptr};
};
