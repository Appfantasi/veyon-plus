// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamAudioPlayer.h"
#include "WebcamProtocol.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <vector>
#endif

struct WebcamAudioPlayer::Impl
{
#ifdef Q_OS_WIN
	static constexpr int PoolSize = 16;

	struct BufferSlot {
		WAVEHDR hdr{};
		QByteArray data;
		bool inUse{false};
	};

	HWAVEOUT hWaveOut{nullptr};
	QMutex mutex;
	std::vector<BufferSlot> slots{PoolSize};

	static void CALLBACK waveOutProc(HWAVEOUT, UINT uMsg, DWORD_PTR dwInstance, DWORD_PTR dwParam1, DWORD_PTR)
	{
		if (uMsg == WOM_DONE)
		{
			auto* self = reinterpret_cast<Impl*>(dwInstance);
			auto* hdr = reinterpret_cast<WAVEHDR*>(dwParam1);
			QMutexLocker locker(&self->mutex);
			for (auto& slot : self->slots)
			{
				if (&slot.hdr == hdr)
				{
					slot.inUse = false;
					break;
				}
			}
		}
	}
#endif
};

WebcamAudioPlayer::WebcamAudioPlayer(QObject* parent) :
	QObject(parent),
	m_impl(new Impl)
{
}

WebcamAudioPlayer::~WebcamAudioPlayer()
{
	stop();
	delete m_impl;
}

bool WebcamAudioPlayer::start()
{
#ifdef Q_OS_WIN
	if (m_impl->hWaveOut)
	{
		return true;
	}

	WAVEFORMATEX wfx{};
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = WebcamProtocol::AudioChannels;
	wfx.nSamplesPerSec = WebcamProtocol::AudioSampleRate;
	wfx.wBitsPerSample = WebcamProtocol::AudioBitsPerSample;
	wfx.nBlockAlign = (wfx.nChannels * wfx.wBitsPerSample) / 8;
	wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

	if (waveOutOpen(&m_impl->hWaveOut,
					WAVE_MAPPER,
					&wfx,
					reinterpret_cast<DWORD_PTR>(&Impl::waveOutProc),
					reinterpret_cast<DWORD_PTR>(m_impl),
					CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
	{
		m_impl->hWaveOut = nullptr;
		return false;
	}

	return true;
#else
	return false;
#endif
}

void WebcamAudioPlayer::stop()
{
#ifdef Q_OS_WIN
	if (!m_impl->hWaveOut)
	{
		return;
	}

	waveOutReset(m_impl->hWaveOut);
	{
		QMutexLocker locker(&m_impl->mutex);
		for (auto& slot : m_impl->slots)
		{
			if (slot.hdr.dwFlags & WHDR_PREPARED)
			{
				waveOutUnprepareHeader(m_impl->hWaveOut, &slot.hdr, sizeof(WAVEHDR));
			}
			slot.inUse = false;
			slot.data.clear();
		}
	}
	waveOutClose(m_impl->hWaveOut);
	m_impl->hWaveOut = nullptr;
#endif
}

void WebcamAudioPlayer::enqueuePcm(const QByteArray& pcmData)
{
	if (m_muted || pcmData.isEmpty())
	{
		return;
	}

#ifdef Q_OS_WIN
	if (!m_impl->hWaveOut)
	{
		return;
	}

	QMutexLocker locker(&m_impl->mutex);
	for (auto& slot : m_impl->slots)
	{
		if (!slot.inUse)
		{
			if (slot.hdr.dwFlags & WHDR_PREPARED)
			{
				waveOutUnprepareHeader(m_impl->hWaveOut, &slot.hdr, sizeof(WAVEHDR));
			}
			slot.data = pcmData;
			slot.hdr = {};
			slot.hdr.lpData = slot.data.data();
			slot.hdr.dwBufferLength = static_cast<DWORD>(slot.data.size());
			if (waveOutPrepareHeader(m_impl->hWaveOut, &slot.hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR)
			{
				slot.inUse = true;
				if (waveOutWrite(m_impl->hWaveOut, &slot.hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
				{
					slot.inUse = false;
				}
			}
			return;
		}
	}
	// If all slots are busy (jitter overflow), drop oldest incoming chunk rather than building latency
#endif
}

void WebcamAudioPlayer::setMuted(bool muted)
{
	m_muted = muted;
}
