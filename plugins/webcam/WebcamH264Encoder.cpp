#include "WebcamH264Encoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <QByteArray>

namespace
{
constexpr int VideoWidth = 1920;
constexpr int VideoHeight = 1080;
constexpr int VideoFramesPerSecond = 30;
constexpr qint64 VideoBitRate = 6'000'000;

QString ffmpegErrorString(int error)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(error, buffer, sizeof(buffer));
    return QString::fromLocal8Bit(buffer);
}
}

WebcamH264Encoder::WebcamH264Encoder(QObject* parent) :
    QObject(parent)
{
}

WebcamH264Encoder::~WebcamH264Encoder()
{
    stop();
}

bool WebcamH264Encoder::start(QString* errorMessage)
{
    stop();

    // Use libx264 exclusively: the multicast stream has no container-level
    // codec extradata, so a deterministic Annex-B bitstream with repeated
    // SPS/PPS headers is required for receivers that join mid-stream.
    const AVCodec* codec = avcodec_find_encoder_by_name("libx264");
    if (!codec)
    {
        const QString message = tr("Encoder libx264 non disponibile. Verificare che il runtime Veyon Plus includa la libreria FFmpeg e libx264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        return false;
    }

    m_context = avcodec_alloc_context3(codec);
    if (!m_context)
    {
        const QString message = tr("Memoria insufficiente per inizializzare l'encoder H.264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        return false;
    }

    m_context->width = VideoWidth;
    m_context->height = VideoHeight;
    m_context->pix_fmt = AV_PIX_FMT_YUV420P;
    m_context->time_base = AVRational{1, VideoFramesPerSecond};
    m_context->framerate = AVRational{VideoFramesPerSecond, 1};
    m_context->bit_rate = VideoBitRate;
    m_context->gop_size = VideoFramesPerSecond / 2;
    m_context->max_b_frames = 0;
    m_context->thread_count = 0;
    m_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
    m_context->sample_aspect_ratio = AVRational{1, 1};
    m_context->color_range = AVCOL_RANGE_MPEG;
    m_context->color_primaries = AVCOL_PRI_BT709;
    m_context->color_trc = AVCOL_TRC_BT709;
    m_context->colorspace = AVCOL_SPC_BT709;

    if (QString::fromLatin1(codec->name) == QStringLiteral("libx264"))
    {
        const int presetResult = av_opt_set(m_context->priv_data, "preset", "ultrafast", 0);
        const int tuneResult = av_opt_set(m_context->priv_data, "tune", "zerolatency", 0);
        const int profileResult = av_opt_set(m_context->priv_data, "profile", "baseline", 0);
        const int paramsResult = av_opt_set(m_context->priv_data, "x264-params",
                                            "repeat-headers=1:annexb=1:keyint=15:min-keyint=15:scenecut=0", 0);
        if (presetResult < 0 || tuneResult < 0 || profileResult < 0 || paramsResult < 0)
        {
            const QString message = tr("Impossibile configurare i parametri a bassa latenza dell'encoder H.264.");
            if (errorMessage)
            {
                *errorMessage = message;
            }
            Q_EMIT encoderError(message);
            stop();
            return false;
        }
    }

    int result = avcodec_open2(m_context, codec, nullptr);
    if (result < 0)
    {
        const QString message = tr("Impossibile avviare l'encoder H.264: %1")
                                    .arg(ffmpegErrorString(result));
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    m_frame = av_frame_alloc();
    m_packet = av_packet_alloc();
    if (!m_frame || !m_packet)
    {
        const QString message = tr("Impossibile allocare i buffer video H.264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    m_frame->format = m_context->pix_fmt;
    m_frame->width = m_context->width;
    m_frame->height = m_context->height;
    result = av_frame_get_buffer(m_frame, 32);
    if (result < 0)
    {
        const QString message = tr("Impossibile allocare il frame H.264: %1")
                                    .arg(ffmpegErrorString(result));
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    m_scaler = sws_getContext(VideoWidth, VideoHeight, AV_PIX_FMT_RGBA,
                              VideoWidth, VideoHeight, AV_PIX_FMT_YUV420P,
                              SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_scaler)
    {
        const QString message = tr("Impossibile inizializzare la conversione colore per H.264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    qInfo().noquote() << "Veyon Plus webcam: H.264 encoder" << codec->name
                      << "GOP" << m_context->gop_size << "frames, Annex-B with repeated SPS/PPS";

    m_frameClock.start();
    m_lastFrameNs = -1;
    m_nextPts = 0;
    return true;
}

void WebcamH264Encoder::stop()
{
    if (m_scaler)
    {
        sws_freeContext(m_scaler);
        m_scaler = nullptr;
    }
    if (m_packet)
    {
        av_packet_free(&m_packet);
    }
    if (m_frame)
    {
        av_frame_free(&m_frame);
    }
    if (m_context)
    {
        avcodec_free_context(&m_context);
    }
    m_frameClock.invalidate();
    m_lastFrameNs = -1;
    m_nextPts = 0;
}

bool WebcamH264Encoder::isRunning() const
{
    return m_context && m_frame && m_packet && m_scaler;
}

bool WebcamH264Encoder::encodeFrame(const QImage& sourceImage)
{
    if (!isRunning() || sourceImage.isNull())
    {
        return false;
    }

    // Cap the encoder at 30 fps even when the selected camera mode delivers 60 fps.
    const qint64 nowNs = m_frameClock.nsecsElapsed();
    if (m_lastFrameNs >= 0 && nowNs - m_lastFrameNs < 33'333'333)
    {
        return true;
    }
    m_lastFrameNs = nowNs;

    const QImage image = sourceImage.size() == QSize(VideoWidth, VideoHeight)
        ? sourceImage.convertToFormat(QImage::Format_RGBA8888)
        : sourceImage.scaled(VideoWidth, VideoHeight, Qt::IgnoreAspectRatio,
                             Qt::FastTransformation).convertToFormat(QImage::Format_RGBA8888);

    if (image.isNull())
    {
        Q_EMIT encoderError(tr("Impossibile convertire il fotogramma della webcam."));
        return false;
    }

    int result = av_frame_make_writable(m_frame);
    if (result < 0)
    {
        Q_EMIT encoderError(tr("Buffer H.264 non scrivibile: %1").arg(ffmpegErrorString(result)));
        return false;
    }

    const uint8_t* sourceData[4] = {
        image.constBits(), nullptr, nullptr, nullptr
    };
    const int sourceLinesize[4] = {
        static_cast<int>(image.bytesPerLine()), 0, 0, 0
    };

    const int convertedLines = sws_scale(m_scaler, sourceData, sourceLinesize, 0, VideoHeight,
                                         m_frame->data, m_frame->linesize);
    if (convertedLines != VideoHeight)
    {
        Q_EMIT encoderError(tr("Conversione del fotogramma H.264 incompleta."));
        return false;
    }
    m_frame->pts = m_nextPts++;

    result = avcodec_send_frame(m_context, m_frame);
    if (result < 0)
    {
        Q_EMIT encoderError(tr("Errore durante l'invio del frame all'encoder H.264: %1")
                                .arg(ffmpegErrorString(result)));
        return false;
    }

    return drainPackets();
}

bool WebcamH264Encoder::drainPackets()
{
    while (true)
    {
        const int result = avcodec_receive_packet(m_context, m_packet);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
        {
            return true;
        }
        if (result < 0)
        {
            Q_EMIT encoderError(tr("Errore durante la codifica H.264: %1")
                                    .arg(ffmpegErrorString(result)));
            return false;
        }

        const QByteArray accessUnit(
            reinterpret_cast<const char*>(m_packet->data), m_packet->size);
        const bool keyFrame = (m_packet->flags & AV_PKT_FLAG_KEY) != 0;
        Q_EMIT encodedAccessUnit(accessUnit, keyFrame);
        av_packet_unref(m_packet);
    }
}
