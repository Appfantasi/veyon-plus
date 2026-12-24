#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <atomic>
#include <thread>

struct WebcamCaptureWindow
{
    quintptr handle = 0;
    QString title;
};

class WebcamWindowCapture final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamWindowCapture(QObject* parent = nullptr);
    ~WebcamWindowCapture() override;

    static QList<WebcamCaptureWindow> enumerateWindows();

    bool start(quintptr windowHandle, QString* errorMessage = nullptr);
    void stop();
    bool isRunning() const noexcept;

Q_SIGNALS:
    void frameCaptured(const QImage& image);
    void captureError(const QString& message);

private:
    std::atomic_bool m_running{false};
    std::thread m_captureThread;
};
