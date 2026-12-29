// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "SpeakerMuteFeaturePlugin.h"

#include "FeatureWorkerManager.h"
#include "VeyonServerInterface.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>

namespace
{
// PKEY_AudioEndpoint_FormFactor = {1da5d803-d492-4edd-8c23-e0c0ffee7f0e}, pid 0
const PROPERTYKEY KeyAudioEndpointFormFactor = {
	{0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}},
	0
};

bool isHeadphoneEndpoint(UINT formFactor, const QString& friendlyName)
{
	if (formFactor == Headphones || formFactor == Headset)
	{
		return true;
	}

	const QString lower = friendlyName.toLower();
	if (lower.contains(QStringLiteral("headphone")) ||
		lower.contains(QStringLiteral("headset")) ||
		lower.contains(QStringLiteral("cuffi")) ||
		lower.contains(QStringLiteral("auricolar")) ||
		lower.contains(QStringLiteral("earphone")) ||
		lower.contains(QStringLiteral("airpods")))
	{
		return true;
	}

	return false;
}
}
#endif

SpeakerMuteFeaturePlugin::SpeakerMuteFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_disableSpeakersFeature(Feature(QStringLiteral("DisableSpeakers"),
									 Feature::Flag::Action | Feature::Flag::AllComponents,
									 Feature::Uid("a1b2c3d4-1111-4222-8333-444455556666"),
									 Feature::Uid(),
									 tr("Mute PC speakers"), {},
									 tr("Mute PC speaker audio outputs while keeping headphones active."),
									 QStringLiteral(":/speakermute/speaker-off.png"))),
	m_enableSpeakersFeature(Feature(QStringLiteral("EnableSpeakers"),
									Feature::Flag::Action | Feature::Flag::AllComponents,
									Feature::Uid("b2c3d4e5-2222-4333-8444-555566667777"),
									Feature::Uid(),
									 tr("Unmute PC speakers"), {},
									 tr("Re-enable PC speaker audio outputs on selected computers."),
									 QStringLiteral(":/speakermute/speaker-on.png"))),
	m_features({m_disableSpeakersFeature, m_enableSpeakersFeature})
{
}

bool SpeakerMuteFeaturePlugin::controlFeature(Feature::Uid featureUid,
											  Operation operation,
											  const QVariantMap& arguments,
											  const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments)

	if (operation != Operation::Start)
	{
		return false;
	}

	if (featureUid == m_disableSpeakersFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::DisableSpeakers},
						   computerControlInterfaces);
		return true;
	}

	if (featureUid == m_enableSpeakersFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::EnableSpeakers},
						   computerControlInterfaces);
		return true;
	}

	return false;
}

bool SpeakerMuteFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
													const MessageContext& messageContext,
													const FeatureMessage& message)
{
	Q_UNUSED(messageContext)

	if (message.featureUid() == m_disableSpeakersFeature.uid() ||
		message.featureUid() == m_enableSpeakersFeature.uid())
	{
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	return false;
}

bool SpeakerMuteFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (message.featureUid() == m_disableSpeakersFeature.uid() ||
		message.featureUid() == m_enableSpeakersFeature.uid())
	{
		const bool mute = (message.command<FeatureCommand>() == FeatureCommand::DisableSpeakers);
		setSpeakersMuted(mute);
		return true;
	}

	return false;
}

void SpeakerMuteFeaturePlugin::setSpeakersMuted(bool muted)
{
#ifdef Q_OS_WIN
	const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool comInitialized = SUCCEEDED(hrCom);

	IMMDeviceEnumerator* enumerator = nullptr;
	if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
								 nullptr,
								 CLSCTX_ALL,
								 __uuidof(IMMDeviceEnumerator),
								 reinterpret_cast<void**>(&enumerator))) && enumerator)
	{
		IMMDeviceCollection* collection = nullptr;
		if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)) && collection)
		{
			UINT count = 0;
			collection->GetCount(&count);
			for (UINT i = 0; i < count; ++i)
			{
				IMMDevice* device = nullptr;
				if (FAILED(collection->Item(i, &device)) || !device)
				{
					continue;
				}

				UINT formFactor = UnknownFormFactor;
				QString friendlyName;

				IPropertyStore* props = nullptr;
				if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props)
				{
					PROPVARIANT pvForm;
					PropVariantInit(&pvForm);
					if (SUCCEEDED(props->GetValue(KeyAudioEndpointFormFactor, &pvForm)) && pvForm.vt == VT_UI4)
					{
						formFactor = pvForm.ulVal;
					}
					PropVariantClear(&pvForm);

					PROPVARIANT pvName;
					PropVariantInit(&pvName);
					if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pvName)) &&
						pvName.vt == VT_LPWSTR && pvName.pwszVal != nullptr)
					{
						friendlyName = QString::fromWCharArray(pvName.pwszVal);
					}
					PropVariantClear(&pvName);

					props->Release();
				}

				if (!isHeadphoneEndpoint(formFactor, friendlyName))
				{
					IAudioEndpointVolume* endpointVol = nullptr;
					if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume),
												   CLSCTX_ALL,
												   nullptr,
												   reinterpret_cast<void**>(&endpointVol))) && endpointVol)
					{
						endpointVol->SetMute(muted ? TRUE : FALSE, nullptr);
						endpointVol->Release();
					}
				}

				device->Release();
			}
			collection->Release();
		}
		enumerator->Release();
	}

	if (comInitialized)
	{
		CoUninitialize();
	}
#else
	Q_UNUSED(muted)
#endif
}
