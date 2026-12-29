// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamCaptureEngine.h"
#include "WebcamProtocol.h"

#include <QBuffer>
#include <QElapsedTimer>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmsystem.h>

namespace
{
inline quint8 clampByte(int v)
{
	return static_cast<quint8>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

QImage convertYuy2ToRgb32(const quint8* src, int width, int height, int stride)
{
	QImage img(width, height, QImage::Format_RGB32);
	for (int y = 0; y < height; ++y)
	{
		const quint8* row = src + y * stride;
		auto* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
		for (int x = 0; x + 1 < width; x += 2)
		{
			const int y0 = row[x * 2 + 0];
			const int u  = row[x * 2 + 1] - 128;
			const int y1 = row[x * 2 + 2];
			const int v  = row[x * 2 + 3] - 128;

			const int c0 = y0 - 16;
			const int c1 = y1 - 16;

			const int r0 = (298 * c0 + 409 * v + 128) >> 8;
			const int g0 = (298 * c0 - 100 * u - 208 * v + 128) >> 8;
			const int b0 = (298 * c0 + 516 * u + 128) >> 8;

			const int r1 = (298 * c1 + 409 * v + 128) >> 8;
			const int g1 = (298 * c1 - 100 * u - 208 * v + 128) >> 8;
			const int b1 = (298 * c1 + 516 * u + 128) >> 8;

			dst[x]     = qRgb(clampByte(r0), clampByte(g0), clampByte(b0));
			dst[x + 1] = qRgb(clampByte(r1), clampByte(g1), clampByte(b1));
		}
	}
	return img;
}

QImage convertNv12ToRgb32(const quint8* src, int width, int height, int stride)
{
	QImage img(width, height, QImage::Format_RGB32);
	const quint8* uvPlane = src + stride * height;
	for (int y = 0; y < height; ++y)
	{
		const quint8* yRow = src + y * stride;
		const quint8* uvRow = uvPlane + (y / 2) * stride;
		auto* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
		for (int x = 0; x < width; ++x)
		{
			const int yVal = yRow[x] - 16;
			const int uvIdx = (x & ~1);
			const int u = uvRow[uvIdx] - 128;
			const int v = uvRow[uvIdx + 1] - 128;

			const int r = (298 * yVal + 409 * v + 128) >> 8;
			const int g = (298 * yVal - 100 * u - 208 * v + 128) >> 8;
			const int b = (298 * yVal + 516 * u + 128) >> 8;
			dst[x] = qRgb(clampByte(r), clampByte(g), clampByte(b));
		}
	}
	return img;
}
}
#endif

WebcamCaptureEngine::WebcamCaptureEngine(QObject* parent) :
	QObject(parent)
{
}

WebcamCaptureEngine::~WebcamCaptureEngine()
{
	stop();
}

QStringList WebcamCaptureEngine::availableVideoDevices()
{
	QStringList devices;
#ifdef Q_OS_WIN
	const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	const bool comInitialized = SUCCEEDED(hrInit);
	MFStartup(MF_VERSION);

	IMFAttributes* attrs = nullptr;
	if (SUCCEEDED(MFCreateAttributes(&attrs, 1)))
	{
		attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
		IMFActivate** ppDevices = nullptr;
		UINT32 count = 0;
		if (SUCCEEDED(MFEnumDeviceSources(attrs, &ppDevices, &count)))
		{
			for (UINT32 i = 0; i < count; ++i)
			{
				WCHAR* friendlyName = nullptr;
				UINT32 len = 0;
				if (SUCCEEDED(ppDevices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &friendlyName, &len)))
				{
					devices.append(QString::fromWCharArray(friendlyName));
					CoTaskMemFree(friendlyName);
				}
				else
				{
					devices.append(tr("Camera %1").arg(i + 1));
				}
				ppDevices[i]->Release();
			}
			CoTaskMemFree(ppDevices);
		}
		attrs->Release();
	}

	MFShutdown();
	if (comInitialized)
	{
		CoUninitialize();
	}
#endif
	return devices;
}

bool WebcamCaptureEngine::start(int videoDeviceIndex)
{
	if (m_running.loadAcquire() != 0)
	{
		return true;
	}

	m_running.storeRelease(1);

	m_videoThread = QThread::create([this, videoDeviceIndex]() {
		runVideoCapture(videoDeviceIndex);
	});
	m_videoThread->setObjectName(QStringLiteral("WebcamVideoCapture"));

	m_audioThread = QThread::create([this]() {
		runAudioCapture();
	});
	m_audioThread->setObjectName(QStringLiteral("WebcamAudioCapture"));

	m_videoThread->start(QThread::HighPriority);
	m_audioThread->start(QThread::TimeCriticalPriority);

	return true;
}

void WebcamCaptureEngine::stop()
{
	if (m_running.loadAcquire() == 0)
	{
		return;
	}

	m_running.storeRelease(0);

	if (m_videoThread)
	{
		m_videoThread->wait(3000);
		delete m_videoThread;
		m_videoThread = nullptr;
	}

	if (m_audioThread)
	{
		m_audioThread->wait(3000);
		delete m_audioThread;
		m_audioThread = nullptr;
	}
}

void WebcamCaptureEngine::setAudioMuted(bool muted)
{
	m_audioMuted.storeRelease(muted ? 1 : 0);
}

void WebcamCaptureEngine::runVideoCapture(int videoDeviceIndex)
{
#ifdef Q_OS_WIN
	const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	const bool comInitialized = SUCCEEDED(hrCom);
	if (FAILED(MFStartup(MF_VERSION)))
	{
		Q_EMIT captureError(tr("Failed to initialize Windows Media Foundation."));
		if (comInitialized)
		{
			CoUninitialize();
		}
		return;
	}

	IMFAttributes* enumAttrs = nullptr;
	IMFActivate** ppDevices = nullptr;
	UINT32 deviceCount = 0;
	IMFMediaSource* source = nullptr;
	IMFSourceReader* reader = nullptr;

	auto cleanup = [&]() {
		if (reader)
		{
			reader->Release();
			reader = nullptr;
		}
		if (source)
		{
			source->Shutdown();
			source->Release();
			source = nullptr;
		}
		if (ppDevices)
		{
			for (UINT32 i = 0; i < deviceCount; ++i)
			{
				if (ppDevices[i])
				{
					ppDevices[i]->Release();
				}
			}
			CoTaskMemFree(ppDevices);
			ppDevices = nullptr;
		}
		if (enumAttrs)
		{
			enumAttrs->Release();
			enumAttrs = nullptr;
		}
		MFShutdown();
		if (comInitialized)
		{
			CoUninitialize();
		}
	};

	if (FAILED(MFCreateAttributes(&enumAttrs, 1)) ||
		FAILED(enumAttrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)) ||
		FAILED(MFEnumDeviceSources(enumAttrs, &ppDevices, &deviceCount)) ||
		deviceCount == 0)
	{
		Q_EMIT captureError(tr("No webcam video capture device found."));
		cleanup();
		return;
	}

	const UINT32 selectedIdx = (videoDeviceIndex >= 0 && static_cast<UINT32>(videoDeviceIndex) < deviceCount)
								   ? static_cast<UINT32>(videoDeviceIndex)
								   : 0;

	if (FAILED(ppDevices[selectedIdx]->ActivateObject(IID_PPV_ARGS(&source))))
	{
		Q_EMIT captureError(tr("Unable to open selected webcam."));
		cleanup();
		return;
	}

	IMFAttributes* readerAttrs = nullptr;
	MFCreateAttributes(&readerAttrs, 1);
	if (readerAttrs)
	{
		readerAttrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
	}

	const HRESULT hrReader = MFCreateSourceReaderFromMediaSource(source, readerAttrs, &reader);
	if (readerAttrs)
	{
		readerAttrs->Release();
	}
	if (FAILED(hrReader) || !reader)
	{
		Q_EMIT captureError(tr("Failed to create Media Foundation source reader."));
		cleanup();
		return;
	}

	// Select highest quality stream format (prefer RGB32, fallback to NV12 or YUY2)
	GUID activeSubtype = MFVideoFormat_RGB32;
	UINT32 width = 1280;
	UINT32 height = 720;
	bool formatSet = false;

	const GUID preferredSubtypes[] = {MFVideoFormat_RGB32, MFVideoFormat_NV12, MFVideoFormat_YUY2};
	for (const auto& subtype : preferredSubtypes)
	{
		IMFMediaType* targetType = nullptr;
		if (SUCCEEDED(MFCreateMediaType(&targetType)))
		{
			targetType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
			targetType->SetGUID(MF_MT_SUBTYPE, subtype);
			if (SUCCEEDED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
													  nullptr, targetType)))
			{
				activeSubtype = subtype;
				formatSet = true;
			}
			targetType->Release();
			if (formatSet)
			{
				break;
			}
		}
	}

	IMFMediaType* currentType = nullptr;
	if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &currentType)))
	{
		MFGetAttributeSize(currentType, MF_MT_FRAME_SIZE, &width, &height);
		currentType->GetGUID(MF_MT_SUBTYPE, &activeSubtype);
		currentType->Release();
	}

	QElapsedTimer timer;
	timer.start();

	while (m_running.loadAcquire() != 0)
	{
		DWORD streamIndex = 0;
		DWORD flags = 0;
		LONGLONG llTimestamp = 0;
		IMFSample* sample = nullptr;

		const HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
											  0, &streamIndex, &flags, &llTimestamp, &sample);
		if (FAILED(hr))
		{
			break;
		}
		if (flags & MF_SOURCE_READERF_STREAMTICK)
		{
			if (sample)
			{
				sample->Release();
			}
			continue;
		}
		if (!sample)
		{
			continue;
		}

		IMFMediaBuffer* buffer = nullptr;
		if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)))
		{
			BYTE* data = nullptr;
			DWORD maxLen = 0;
			DWORD curLen = 0;
			if (SUCCEEDED(buffer->Lock(&data, &maxLen, &curLen)) && data && curLen > 0)
			{
				QImage frame;
				if (activeSubtype == MFVideoFormat_RGB32)
				{
					const int stride = static_cast<int>(width) * 4;
					if (curLen >= static_cast<DWORD>(stride * static_cast<int>(height)))
					{
						frame = QImage(data, static_cast<int>(width), static_cast<int>(height),
									   stride, QImage::Format_RGB32).copy();
					}
				}
				else if (activeSubtype == MFVideoFormat_YUY2)
				{
					const int stride = static_cast<int>(width) * 2;
					if (curLen >= static_cast<DWORD>(stride * static_cast<int>(height)))
					{
						frame = convertYuy2ToRgb32(data, static_cast<int>(width), static_cast<int>(height), stride);
					}
				}
				else if (activeSubtype == MFVideoFormat_NV12)
				{
					const int stride = static_cast<int>(width);
					if (curLen >= static_cast<DWORD>(stride * static_cast<int>(height) * 3 / 2))
					{
						frame = convertNv12ToRgb32(data, static_cast<int>(width), static_cast<int>(height), stride);
					}
				}

				buffer->Unlock();

				if (!frame.isNull())
				{
					Q_EMIT previewFrameReady(frame);

					QByteArray jpegBytes;
					QBuffer buf(&jpegBytes);
					buf.open(QIODevice::WriteOnly);
					frame.save(&buf, "JPEG", WebcamProtocol::DefaultJpegQuality);

					Q_EMIT videoFrameCaptured(jpegBytes,
											  frame.width(),
											  frame.height(),
											  static_cast<quint64>(timer.elapsed()));
				}
			}
			buffer->Release();
		}
		sample->Release();
	}

	cleanup();
#else
	Q_UNUSED(videoDeviceIndex)
	Q_EMIT captureError(tr("Webcam capture is currently only supported on Windows."));
#endif
}

void WebcamCaptureEngine::runAudioCapture()
{
#ifdef Q_OS_WIN
	WAVEFORMATEX wfx{};
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = WebcamProtocol::AudioChannels;
	wfx.nSamplesPerSec = WebcamProtocol::AudioSampleRate;
	wfx.wBitsPerSample = WebcamProtocol::AudioBitsPerSample;
	wfx.nBlockAlign = (wfx.nChannels * wfx.wBitsPerSample) / 8;
	wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
	wfx.cbSize = 0;

	HWAVEIN hWaveIn = nullptr;
	HANDLE hEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (waveInOpen(&hWaveIn, WAVE_MAPPER, &wfx, reinterpret_cast<DWORD_PTR>(hEvent), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR)
	{
		if (hEvent)
		{
			CloseHandle(hEvent);
		}
		Q_EMIT captureError(tr("No microphone audio capture device found."));
		return;
	}

	// 20ms chunks at 48kHz Stereo 16-bit = 3840 bytes
	static constexpr int NumBuffers = 8;
	static constexpr int ChunkBytes = (WebcamProtocol::AudioSampleRate / 50) *
									  WebcamProtocol::AudioChannels *
									  (WebcamProtocol::AudioBitsPerSample / 8);

	QByteArray buffers[NumBuffers];
	WAVEHDR headers[NumBuffers]{};

	for (int i = 0; i < NumBuffers; ++i)
	{
		buffers[i].resize(ChunkBytes);
		headers[i].lpData = buffers[i].data();
		headers[i].dwBufferLength = ChunkBytes;
		waveInPrepareHeader(hWaveIn, &headers[i], sizeof(WAVEHDR));
		waveInAddBuffer(hWaveIn, &headers[i], sizeof(WAVEHDR));
	}

	QElapsedTimer timer;
	timer.start();
	waveInStart(hWaveIn);

	while (m_running.loadAcquire() != 0)
	{
		WaitForSingleObject(hEvent, 50);

		for (int i = 0; i < NumBuffers; ++i)
		{
			if (headers[i].dwFlags & WHDR_DONE)
			{
				if (headers[i].dwBytesRecorded > 0 && m_audioMuted.loadAcquire() == 0)
				{
					QByteArray pcm(headers[i].lpData, static_cast<qsizetype>(headers[i].dwBytesRecorded));
					Q_EMIT audioChunkCaptured(pcm, static_cast<quint64>(timer.elapsed()));
				}

				if (m_running.loadAcquire() != 0)
				{
					headers[i].dwFlags &= ~WHDR_DONE;
					waveInAddBuffer(hWaveIn, &headers[i], sizeof(WAVEHDR));
				}
			}
		}
	}

	waveInStop(hWaveIn);
	waveInReset(hWaveIn);
	for (int i = 0; i < NumBuffers; ++i)
	{
		waveInUnprepareHeader(hWaveIn, &headers[i], sizeof(WAVEHDR));
	}
	waveInClose(hWaveIn);
	CloseHandle(hEvent);
#endif
}
