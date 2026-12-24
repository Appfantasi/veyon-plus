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
	return Feature::Uid("6f4cd922-b63e-40bf-9451-536065c7cdf9");
}

enum class Command : qint32
{
	AudioPacket = 100
};

enum Argument : int
{
	Packet = 0,
	Sequence = 1
};
}
