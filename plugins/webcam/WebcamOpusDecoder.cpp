#include "WebcamOpusDecoder.h"

#include <array>

namespace
{
constexpr int OpusDecoderSampleRate = 48000;
constexpr int OpusDecoderChannels = 1;
constexpr int MaximumSamplesPerPacket = 5760; // Opus maximum packet duration: 120 ms
}

WebcamOpusDecoder::WebcamOpusDecoder(QObject* parent) :
    QObject(parent)
{
}

WebcamOpusDecoder::~WebcamOpusDecoder()
{
    stop();
}

bool WebcamOpusDecoder::start(QString* errorMessage)
{
    stop();

    int error = OPUS_OK;
    m_decoder = opus_decoder_create(OpusDecoderSampleRate, OpusDecoderChannels, &error);
    if (!m_decoder || error != OPUS_OK)
    {
        const QString message = tr("Impossibile inizializzare il decodificatore Opus: %1")
                                    .arg(QString::fromLatin1(opus_strerror(error)));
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

void WebcamOpusDecoder::stop()
{
    if (m_decoder)
    {
        opus_decoder_destroy(m_decoder);
        m_decoder = nullptr;
    }
}

bool WebcamOpusDecoder::isRunning() const
{
    return m_decoder != nullptr;
}

bool WebcamOpusDecoder::decodePacket(const QByteArray& packet)
{
    if (!m_decoder || packet.isEmpty() || packet.size() > 4000)
    {
        return false;
    }

    std::array<opus_int16, MaximumSamplesPerPacket * OpusDecoderChannels> decoded{};
    const int sampleCount = opus_decode(
        m_decoder,
        reinterpret_cast<const unsigned char*>(packet.constData()),
        static_cast<opus_int32>(packet.size()),
        decoded.data(),
        MaximumSamplesPerPacket,
        0);

    if (sampleCount < 0)
    {
        Q_EMIT decoderError(tr("Errore di decodifica Opus: %1")
                                .arg(QString::fromLatin1(opus_strerror(sampleCount))));
        return false;
    }

    const auto* bytes = reinterpret_cast<const char*>(decoded.data());
    Q_EMIT pcmDecoded(QByteArray(bytes, sampleCount * OpusDecoderChannels * int(sizeof(opus_int16))));
    return true;
}
