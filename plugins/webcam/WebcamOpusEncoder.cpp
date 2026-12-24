#include "WebcamOpusEncoder.h"

#include <QDebug>

#include <array>

namespace
{
constexpr int WebcamOpusEncoderSampleRate = 48000;
constexpr int WebcamOpusEncoderChannels = 1;
constexpr int WebcamOpusEncoderSamplesPerPacket = 960; // 20 ms at 48 kHz
constexpr int WebcamOpusEncoderPcmBytesPerPacket = WebcamOpusEncoderSamplesPerPacket * WebcamOpusEncoderChannels * int(sizeof(opus_int16));
constexpr int WebcamOpusEncoderMaximumOpusPacketSize = 4000;
constexpr int WebcamOpusEncoderTargetBitrate = 128000;
}

WebcamOpusEncoder::WebcamOpusEncoder(QObject* parent) :
    QObject(parent)
{
}

WebcamOpusEncoder::~WebcamOpusEncoder()
{
    stop();
}

bool WebcamOpusEncoder::start(QString* errorMessage)
{
    stop();

    int error = OPUS_OK;
    m_encoder = opus_encoder_create(WebcamOpusEncoderSampleRate, WebcamOpusEncoderChannels, OPUS_APPLICATION_AUDIO, &error);
    if (!m_encoder || error != OPUS_OK)
    {
        const QString message = tr("Impossibile inizializzare il codificatore Opus: %1")
                                    .arg(QString::fromLatin1(opus_strerror(error)));
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    const int bitrateResult = opus_encoder_ctl(m_encoder, OPUS_SET_BITRATE(WebcamOpusEncoderTargetBitrate));
    const int complexityResult = opus_encoder_ctl(m_encoder, OPUS_SET_COMPLEXITY(8));
    const int vbrResult = opus_encoder_ctl(m_encoder, OPUS_SET_VBR(1));
    const int fecResult = opus_encoder_ctl(m_encoder, OPUS_SET_INBAND_FEC(1));
    const int lossResult = opus_encoder_ctl(m_encoder, OPUS_SET_PACKET_LOSS_PERC(5));
    opus_encoder_ctl(m_encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));

    if (bitrateResult != OPUS_OK || complexityResult != OPUS_OK ||
        vbrResult != OPUS_OK || fecResult != OPUS_OK || lossResult != OPUS_OK)
    {
        const QString message = tr("Configurazione del codificatore Opus non riuscita.");
        if (errorMessage)
        {
            *errorMessage = message;
        }
        Q_EMIT encoderError(message);
        stop();
        return false;
    }

    return true;
}

void WebcamOpusEncoder::stop()
{
    if (m_encoder)
    {
        opus_encoder_destroy(m_encoder);
        m_encoder = nullptr;
    }
}

bool WebcamOpusEncoder::isRunning() const
{
    return m_encoder != nullptr;
}

bool WebcamOpusEncoder::encodePcm(const QByteArray& pcm)
{
    if (!m_encoder || pcm.size() != WebcamOpusEncoderPcmBytesPerPacket)
    {
        Q_EMIT encoderError(tr("Il blocco audio PCM deve contenere esattamente 20 ms mono a 48 kHz."));
        return false;
    }

    std::array<unsigned char, WebcamOpusEncoderMaximumOpusPacketSize> encoded{};
    const auto* samples = reinterpret_cast<const opus_int16*>(pcm.constData());
    const int encodedSize = opus_encode(m_encoder, samples, WebcamOpusEncoderSamplesPerPacket,
                                        encoded.data(), static_cast<opus_int32>(encoded.size()));
    if (encodedSize < 0)
    {
        Q_EMIT encoderError(tr("Errore di codifica Opus: %1")
                                .arg(QString::fromLatin1(opus_strerror(encodedSize))));
        return false;
    }

    Q_EMIT packetEncoded(QByteArray(reinterpret_cast<const char*>(encoded.data()), encodedSize));
    return true;
}
