#include "WebcamH264Decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

#include <cstring>

namespace
{
QString ffmpegDecoderErrorString(int error)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(error, buffer, sizeof(buffer));
    return QString::fromLocal8Bit(buffer);
}
}

WebcamH264Decoder::WebcamH264Decoder(QObject* parent) :
    QObject(parent)
{
}

WebcamH264Decoder::~WebcamH264Decoder()
{
    stop();
}

bool WebcamH264Decoder::start(QString* errorMessage)
{
    stop();

    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec)
    {
        const QString message = tr("Decoder H.264 non disponibile nella libreria FFmpeg.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT decoderError(message);
        return false;
    }

    m_context = avcodec_alloc_context3(codec);
    if (!m_context)
    {
        const QString message = tr("Memoria insufficiente per inizializzare il decoder H.264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT decoderError(message);
        return false;
    }

    m_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
    m_context->thread_count = 2;

    int result = avcodec_open2(m_context, codec, nullptr);
    if (result < 0)
    {
        const QString message = tr("Impossibile avviare il decoder H.264: %1")
                                    .arg(ffmpegDecoderErrorString(result));
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT decoderError(message);
        stop();
        return false;
    }

    m_frame = av_frame_alloc();
    m_packet = av_packet_alloc();
    if (!m_frame || !m_packet)
    {
        const QString message = tr("Impossibile allocare i buffer del decoder H.264.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT decoderError(message);
        stop();
        return false;
    }

    return true;
}

void WebcamH264Decoder::stop()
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
}

bool WebcamH264Decoder::isRunning() const
{
    return m_context && m_frame && m_packet;
}

bool WebcamH264Decoder::decodeAccessUnit(const QByteArray& accessUnit, bool keyFrame)
{
    if (!isRunning() || accessUnit.isEmpty() ||
        accessUnit.size() > 8 * 1024 * 1024)
    {
        return false;
    }

    // An IDR frame is a clean recovery point after packet loss.
    if (keyFrame)
    {
        avcodec_flush_buffers(m_context);
    }

    av_packet_unref(m_packet);
    int result = av_new_packet(m_packet, static_cast<int>(accessUnit.size()));
    if (result < 0)
    {
        Q_EMIT decoderError(tr("Impossibile allocare il pacchetto H.264: %1")
                                .arg(ffmpegDecoderErrorString(result)));
        return false;
    }

    std::memcpy(m_packet->data, accessUnit.constData(),
                static_cast<size_t>(accessUnit.size()));
    if (keyFrame)
    {
        m_packet->flags |= AV_PKT_FLAG_KEY;
    }

    result = avcodec_send_packet(m_context, m_packet);
    if (result == AVERROR(EAGAIN))
    {
        if (!drainFrames())
        {
            av_packet_unref(m_packet);
            return false;
        }
        result = avcodec_send_packet(m_context, m_packet);
    }

    av_packet_unref(m_packet);
    if (result < 0)
    {
        Q_EMIT decoderError(tr("Errore durante l'invio del video al decoder H.264: %1")
                                .arg(ffmpegDecoderErrorString(result)));
        return false;
    }

    return drainFrames();
}

bool WebcamH264Decoder::drainFrames()
{
    while (true)
    {
        const int result = avcodec_receive_frame(m_context, m_frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
        {
            return true;
        }
        if (result < 0)
        {
            Q_EMIT decoderError(tr("Errore durante la decodifica H.264: %1")
                                    .arg(ffmpegDecoderErrorString(result)));
            return false;
        }

        if (m_frame->width <= 0 || m_frame->height <= 0 ||
            m_frame->width > 3840 || m_frame->height > 2160)
        {
            av_frame_unref(m_frame);
            Q_EMIT decoderError(tr("Il decoder ha restituito dimensioni video non valide."));
            return false;
        }

        m_scaler = sws_getCachedContext(
            m_scaler,
            m_frame->width, m_frame->height,
            static_cast<AVPixelFormat>(m_frame->format),
            m_frame->width, m_frame->height,
            AV_PIX_FMT_RGBA,
            SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

        if (!m_scaler)
        {
            av_frame_unref(m_frame);
            Q_EMIT decoderError(tr("Impossibile inizializzare la conversione colore del video."));
            return false;
        }

        QImage image(m_frame->width, m_frame->height, QImage::Format_RGBA8888);
        if (image.isNull())
        {
            av_frame_unref(m_frame);
            Q_EMIT decoderError(tr("Memoria insufficiente per visualizzare il fotogramma."));
            return false;
        }

        uint8_t* destinationData[4] = {
            image.bits(), nullptr, nullptr, nullptr
        };
        const int destinationLinesize[4] = {
            static_cast<int>(image.bytesPerLine()), 0, 0, 0
        };

        const int convertedLines = sws_scale(
            m_scaler,
            m_frame->data, m_frame->linesize,
            0, m_frame->height,
            destinationData, destinationLinesize);

        av_frame_unref(m_frame);
        if (convertedLines != image.height())
        {
            Q_EMIT decoderError(tr("Conversione del fotogramma ricevuto incompleta."));
            return false;
        }

        Q_EMIT frameDecoded(image);
    }
}
