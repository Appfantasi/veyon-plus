#pragma once

#include <QObject>
#include <QImage>
#include <QElapsedTimer>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

class WebcamH264Encoder final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamH264Encoder(QObject* parent = nullptr);
    ~WebcamH264Encoder() override;

    bool start(int width, int height, int framesPerSecond, QString* errorMessage = nullptr);
    void stop();
    bool isRunning() const;
    bool encodeFrame(const QImage& image);

Q_SIGNALS:
    void encodedAccessUnit(const QByteArray& accessUnit, bool keyFrame);
    void encoderError(const QString& message);

private:
    bool drainPackets();

    AVCodecContext* m_context = nullptr;
    AVFrame* m_frame = nullptr;
    AVPacket* m_packet = nullptr;
    SwsContext* m_scaler = nullptr;
    QElapsedTimer m_frameClock;
    qint64 m_lastFrameNs = -1;
    qint64 m_nextPts = 0;
    int m_width = 1920;
    int m_height = 1080;
    int m_framesPerSecond = 30;
    qint64 m_frameIntervalNs = 33'333'333;
};
