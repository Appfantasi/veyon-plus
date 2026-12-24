// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "Feature.h"

// Audio packets are transported as Veyon FeatureMessages over the existing,
// authenticated Demo/VNC connection. This keeps audio on the same connection
// and avoids requiring an additional firewall port.
namespace DemoAudioProtocol
{
inline Feature::Uid featureUid()
{
	return Feature::Uid("b6e96a4e-6a5a-45e1-b4e8-a3a762b512fa");
}

inline constexpr quint32 StreamMagic = 0x56444131; // "VDA1"
inline constexpr quint16 AudioPortOffset = 1000;
inline constexpr quint16 MaximumPacketSize = 4000;

enum class Command : qint32
{
	AudioPacket = 100
};

enum Argument : int
{
	Packet = 0,
	Sequence = 1,
	Stream = 2
};
}
