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

bool startsWithAnnexBStartCode(const QByteArray& data)
{
    return (data.size() >= 4 &&
            data.at(0) == char(0) && data.at(1) == char(0) &&
            data.at(2) == char(0) && data.at(3) == char(1)) ||
           (data.size() >= 3 &&
            data.at(0) == char(0) && data.at(1) == char(0) &&
            data.at(2) == char(1));
}

QByteArray normalizeH264AccessUnit(const QByteArray& data)
{
    if (startsWithAnnexBStartCode(data))
    {
        return data;
    }

    // Some Windows H.264 encoders emit AVCC length-prefixed NAL units.
    // The Veyon multicast protocol transports complete access units without
    // container extradata, so convert those NALs to Annex B before decoding.
    static constexpr int candidateLengthSizes[] = {4, 2, 1};
    for (const int lengthSize : candidateLengthSizes)
    {
        QByteArray converted;
        qsizetype offset = 0;
        bool valid = true;
        int nalCount = 0;

        while (offset < data.size())
        {
            if (data.size() - offset < lengthSize)
            {
                valid = false;
                break;
            }

            quint32 nalSize = 0;
            for (int i = 0; i < lengthSize; ++i)
            {
                nalSize = (nalSize << 8) |
                    static_cast<uchar>(data.at(offset + i));
            }
            offset += lengthSize;

            if (nalSize == 0 || nalSize > static_cast<quint32>(data.size() - offset))
            {
                valid = false;
                break;
            }

            const uchar nalHeader = static_cast<uchar>(data.at(offset));
            const uchar nalType = nalHeader & 0x1f;
            if ((nalHeader & 0x80) != 0 || nalType == 0 || nalType > 23)
            {
                valid = false;
                break;
            }

            static constexpr char startCode[] = {0, 0, 0, 1};
            converted.append(startCode, sizeof(startCode));
            converted.append(data.constData() + offset, static_cast<qsizetype>(nalSize));
            offset += static_cast<qsizetype>(nalSize);
            ++nalCount;
        }

        if (valid && offset == data.size() && nalCount > 0)
        {
            return converted;
        }
    }

    return {};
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

    m_waitingForKeyFrame = true;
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
    m_waitingForKeyFrame = true;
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

    // A receiver may join multicast after the current GOP has started. P/B
    // frames cannot initialize an H.264 decoder, so wait for an IDR frame.
    if (m_waitingForKeyFrame && !keyFrame)
    {
        return true;
    }

    const QByteArray normalizedAccessUnit = normalizeH264AccessUnit(accessUnit);
    if (normalizedAccessUnit.isEmpty())
    {
        m_waitingForKeyFrame = true;
        avcodec_flush_buffers(m_context);
        Q_EMIT decoderError(tr("Pacchetto H.264 non valido: formato NAL non riconosciuto (dimensione %1 byte, intestazione %2).")
                                .arg(accessUnit.size())
                                .arg(QString::fromLatin1(accessUnit.left(12).toHex(' '))));
        return false;
    }

    // An IDR frame is a clean recovery point after packet loss or late join.
    if (keyFrame)
    {
        avcodec_flush_buffers(m_context);
        m_waitingForKeyFrame = false;
    }

    av_packet_unref(m_packet);
    int result = av_new_packet(m_packet, static_cast<int>(normalizedAccessUnit.size()));
    if (result < 0)
    {
        m_waitingForKeyFrame = true;
        Q_EMIT decoderError(tr("Impossibile allocare il pacchetto H.264: %1")
                                .arg(ffmpegDecoderErrorString(result)));
        return false;
    }

    std::memcpy(m_packet->data, normalizedAccessUnit.constData(),
                static_cast<size_t>(normalizedAccessUnit.size()));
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
            m_waitingForKeyFrame = true;
            avcodec_flush_buffers(m_context);
            return false;
        }
        result = avcodec_send_packet(m_context, m_packet);
    }

    av_packet_unref(m_packet);
    if (result < 0)
    {
        m_waitingForKeyFrame = true;
        avcodec_flush_buffers(m_context);
        Q_EMIT decoderError(tr("Errore durante l'invio del video al decoder H.264: %1 (pacchetto %2 byte, intestazione %3).")
                                .arg(ffmpegDecoderErrorString(result))
                                .arg(normalizedAccessUnit.size())
                                .arg(QString::fromLatin1(normalizedAccessUnit.left(12).toHex(' '))));
        return false;
    }

    if (!drainFrames())
    {
        m_waitingForKeyFrame = true;
        avcodec_flush_buffers(m_context);
        return false;
    }

    return true;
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
