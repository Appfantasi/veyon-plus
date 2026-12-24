// SPDX-License-Identifier: GPL-2.0-or-later

#include "DemoAudioCapture.h"

#include <QDebug>
#include <QVector>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>

#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <windows.h>
#include <objbase.h>

#include <opus/opus.h>

namespace
{
constexpr int OutputSampleRate = 48000;
constexpr int Channels = 2;
constexpr int SamplesPerPacket = 960; // 20 ms at 48 kHz
constexpr int MaximumOpusPacketSize = 4000;
constexpr int TargetBitrate = 128000;

bool resolveSampleFormat(const WAVEFORMATEX* format, bool* isFloat)
{
	if (format == nullptr || isFloat == nullptr)
	{
		return false;
	}

	if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
	{
		*isFloat = true;
		return format->wBitsPerSample == 32;
	}

	if (format->wFormatTag == WAVE_FORMAT_PCM)
	{
		*isFloat = false;
		return format->wBitsPerSample == 8 ||
			format->wBitsPerSample == 16 ||
			format->wBitsPerSample == 24 ||
			format->wBitsPerSample == 32;
	}

	if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
		format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
	{
		const auto* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
		const auto& subFormat = extensible->SubFormat;
		const bool isIeeeFloat = subFormat.Data1 == 0x00000003 &&
			subFormat.Data2 == 0x0000 &&
			subFormat.Data3 == 0x0010 &&
			subFormat.Data4[0] == 0x80 &&
			subFormat.Data4[1] == 0x00 &&
			subFormat.Data4[2] == 0x00 &&
			subFormat.Data4[3] == 0xaa &&
			subFormat.Data4[4] == 0x00 &&
			subFormat.Data4[5] == 0x38 &&
			subFormat.Data4[6] == 0x9b &&
			subFormat.Data4[7] == 0x71;
		const bool isPcm = subFormat.Data1 == 0x00000001 &&
			subFormat.Data2 == 0x0000 &&
			subFormat.Data3 == 0x0010 &&
			subFormat.Data4[0] == 0x80 &&
			subFormat.Data4[1] == 0x00 &&
			subFormat.Data4[2] == 0x00 &&
			subFormat.Data4[3] == 0xaa &&
			subFormat.Data4[4] == 0x00 &&
			subFormat.Data4[5] == 0x38 &&
			subFormat.Data4[6] == 0x9b &&
			subFormat.Data4[7] == 0x71;

		if (isIeeeFloat)
		{
			*isFloat = true;
			return format->wBitsPerSample == 32;
		}
		if (isPcm)
		{
			*isFloat = false;
			return format->wBitsPerSample == 8 ||
				format->wBitsPerSample == 16 ||
				format->wBitsPerSample == 24 ||
				format->wBitsPerSample == 32;
		}
	}

	return false;
}

float readSample(const BYTE* data, WORD bitsPerSample, bool isFloat)
{
	if (isFloat)
	{
		float value = 0.0f;
		std::memcpy(&value, data, sizeof(value));
		return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
	}

	switch (bitsPerSample)
	{
	case 8:
		return (static_cast<int>(*data) - 128) / 128.0f;
	case 16:
	{
		INT16 value = 0;
		std::memcpy(&value, data, sizeof(value));
		return value / 32768.0f;
	}
	case 24:
	{
		INT32 value = static_cast<INT32>(data[0]) |
			(static_cast<INT32>(data[1]) << 8) |
			(static_cast<INT32>(data[2]) << 16);
		if (value & 0x00800000)
		{
			value |= static_cast<INT32>(0xff000000);
		}
		return value / 8388608.0f;
	}
	case 32:
	{
		INT32 value = 0;
		std::memcpy(&value, data, sizeof(value));
		return static_cast<float>(static_cast<double>(value) / 2147483648.0);
	}
	default:
		return 0.0f;
	}
}

void releaseComObjects(IAudioCaptureClient*& captureClient,
					   IAudioClient*& audioClient,
					   IMMDevice*& device,
					   IMMDeviceEnumerator*& enumerator)
{
	if (captureClient)
	{
		captureClient->Release();
		captureClient = nullptr;
	}
	if (audioClient)
	{
		audioClient->Stop();
		audioClient->Release();
		audioClient = nullptr;
	}
	if (device)
	{
		device->Release();
		device = nullptr;
	}
	if (enumerator)
	{
		enumerator->Release();
		enumerator = nullptr;
	}
}
}

DemoAudioCapture::DemoAudioCapture(bool systemAudio, const QString& deviceId, QObject* parent) :
	QThread(parent),
	m_systemAudio(systemAudio),
	m_deviceId(deviceId)
{
	setObjectName(systemAudio ? QStringLiteral("VeyonDemoSystemAudioCapture") : QStringLiteral("VeyonDemoMicrophoneCapture"));
}

DemoAudioCapture::~DemoAudioCapture()
{
	stopCapture();
}

void DemoAudioCapture::startCapture()
{
	if (isRunning())
	{
		return;
	}

	m_stopRequested.store(false);
	start(QThread::LowPriority);
}

void DemoAudioCapture::stopCapture()
{
	m_stopRequested.store(true);
	if (isRunning() && !wait(3000))
	{
		// Never destroy a live QThread: the capture loop has a 50 ms
		// maximum wait between observing the stop request and exiting.
		wait();
	}
}

void DemoAudioCapture::run()
{
	const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (FAILED(comResult))
	{
		Q_EMIT captureError(tr("Impossibile inizializzare COM per l'acquisizione audio (0x%1).")
								.arg(QString::number(static_cast<quint32>(comResult), 16)));
		return;
	}

	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDevice* device = nullptr;
	IAudioClient* audioClient = nullptr;
	IAudioCaptureClient* captureClient = nullptr;
	WAVEFORMATEX* mixFormat = nullptr;
	HANDLE audioEvent = nullptr;
	OpusEncoder* encoder = nullptr;
	bool running = false;

	do
	{
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
									  IID_PPV_ARGS(&enumerator));
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile individuare il sistema audio Windows (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		if (m_systemAudio)
		{
			hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
		}
		else if (m_deviceId.isEmpty())
		{
			hr = enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &device);
		}
		else
		{
			const auto endpointId = m_deviceId.toStdWString();
			hr = enumerator->GetDevice(endpointId.c_str(), &device);
		}
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Nessuna uscita audio predefinita disponibile (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
							  reinterpret_cast<void**>(&audioClient));
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile aprire il dispositivo audio (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		hr = audioClient->GetMixFormat(&mixFormat);
		if (FAILED(hr) || mixFormat == nullptr)
		{
			Q_EMIT captureError(tr("Impossibile leggere il formato audio di Windows (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		bool isFloat = false;
		if (!resolveSampleFormat(mixFormat, &isFloat) ||
			mixFormat->nChannels == 0 ||
			mixFormat->nSamplesPerSec == 0 ||
			mixFormat->nBlockAlign == 0)
		{
			Q_EMIT captureError(tr("Il formato audio della scheda non è supportato."));
			break;
		}

		audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (audioEvent == nullptr)
		{
			Q_EMIT captureError(tr("Impossibile creare l'evento di acquisizione audio."));
			break;
		}

		hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
									 (m_systemAudio ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0) | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
									 2000000, 0, mixFormat, nullptr);
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile avviare WASAPI Loopback (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		hr = audioClient->SetEventHandle(audioEvent);
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile configurare l'evento WASAPI (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		hr = audioClient->GetService(__uuidof(IAudioCaptureClient),
									 reinterpret_cast<void**>(&captureClient));
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile aprire il flusso audio WASAPI (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		int opusError = OPUS_OK;
		encoder = opus_encoder_create(OutputSampleRate, Channels, OPUS_APPLICATION_AUDIO, &opusError);
		if (encoder == nullptr || opusError != OPUS_OK)
		{
			Q_EMIT captureError(tr("Impossibile inizializzare il codificatore Opus: %1.")
									.arg(QString::fromLatin1(opus_strerror(opusError))));
			break;
		}

		opus_encoder_ctl(encoder, OPUS_SET_BITRATE(TargetBitrate));
		opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(6));
		opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(1));
		opus_encoder_ctl(encoder, OPUS_SET_PACKET_LOSS_PERC(3));
		opus_encoder_ctl(encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_MUSIC));

		hr = audioClient->Start();
		if (FAILED(hr))
		{
			Q_EMIT captureError(tr("Impossibile avviare la cattura audio (0x%1).")
									.arg(QString::number(static_cast<quint32>(hr), 16)));
			break;
		}

		running = true;
		Q_EMIT captureError(QString());

		QVector<std::array<float, Channels>> sourceSamples;
		double sourcePosition = 0.0;
		std::array<opus_int16, SamplesPerPacket * Channels> pcm{};
		int pcmSamples = 0;
		const int bytesPerSample = (mixFormat->wBitsPerSample + 7) / 8;
		const double sourceStep = static_cast<double>(mixFormat->nSamplesPerSec) / OutputSampleRate;

		while (!m_stopRequested.load())
		{
			WaitForSingleObject(audioEvent, 50);

			UINT32 packetFrames = 0;
			while (SUCCEEDED(captureClient->GetNextPacketSize(&packetFrames)) && packetFrames > 0)
			{
				BYTE* audioData = nullptr;
				UINT32 frameCount = 0;
				DWORD flags = 0;
				UINT64 devicePosition = 0;
				UINT64 qpcPosition = 0;

				hr = captureClient->GetBuffer(&audioData, &frameCount, &flags,
											  &devicePosition, &qpcPosition);
				if (FAILED(hr))
				{
					break;
				}

				for (UINT32 frame = 0; frame < frameCount; ++frame)
				{
					std::array<float, Channels> stereoSample{};
					if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0 && audioData != nullptr)
					{
						const BYTE* frameData = audioData + frame * mixFormat->nBlockAlign;
						stereoSample[0] = readSample(frameData, mixFormat->wBitsPerSample, isFloat);
						stereoSample[1] = mixFormat->nChannels > 1
							? readSample(frameData + bytesPerSample, mixFormat->wBitsPerSample, isFloat)
							: stereoSample[0];
					}
					stereoSample[0] = std::clamp(stereoSample[0], -1.0f, 1.0f);
					stereoSample[1] = std::clamp(stereoSample[1], -1.0f, 1.0f);
					sourceSamples.append(stereoSample);
				}

				captureClient->ReleaseBuffer(frameCount);

				while (sourcePosition + 1.0 < sourceSamples.size())
				{
					const qsizetype leftIndex = static_cast<qsizetype>(sourcePosition);
					const float fraction = static_cast<float>(sourcePosition - leftIndex);
					const auto& left = sourceSamples.at(leftIndex);
					const auto& right = sourceSamples.at(leftIndex + 1);

					for (int channel = 0; channel < Channels; ++channel)
					{
						const float sample = left[channel] * (1.0f - fraction) + right[channel] * fraction;
						pcm[pcmSamples * Channels + channel] = static_cast<opus_int16>(
							std::clamp(std::lround(sample * 32767.0f), -32768l, 32767l));
					}
					++pcmSamples;

					if (pcmSamples == SamplesPerPacket)
					{
						std::array<unsigned char, MaximumOpusPacketSize> encoded{};
						const int encodedSize = opus_encode(encoder, pcm.data(), SamplesPerPacket,
															encoded.data(), static_cast<opus_int32>(encoded.size()));
						if (encodedSize > 0)
						{
							Q_EMIT packetCaptured(m_systemAudio ? 0 : 1, QByteArray(
								reinterpret_cast<const char*>(encoded.data()), encodedSize));
						}
						pcmSamples = 0;
					}

					sourcePosition += sourceStep;
				}

				const qsizetype consumedSamples = static_cast<qsizetype>(sourcePosition);
				if (consumedSamples > 0)
				{
					sourceSamples.remove(0, consumedSamples);
					sourcePosition -= consumedSamples;
				}

				packetFrames = 0;
				captureClient->GetNextPacketSize(&packetFrames);
			}
		}
	} while (false);

	if (audioClient && running)
	{
		audioClient->Stop();
	}

	if (encoder)
	{
		opus_encoder_destroy(encoder);
	}

	if (mixFormat)
	{
		CoTaskMemFree(mixFormat);
	}
	if (audioEvent)
	{
		CloseHandle(audioEvent);
	}

	releaseComObjects(captureClient, audioClient, device, enumerator);
	CoUninitialize();
}
