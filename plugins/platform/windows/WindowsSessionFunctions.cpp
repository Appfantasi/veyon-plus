// SPDX-FileCopyrightText: 2020-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <winsock2.h>
#include <windows.h>
#include <wtsapi32.h>

#include <QCoreApplication>
#include <QHostInfo>
#include <QSettings>

#include "WindowsCoreFunctions.h"
#include "PlatformSessionManager.h"
#include "PlatformUserFunctions.h"
#include "VeyonConfiguration.h"
#include "WindowsPlatformConfiguration.h"
#include "WindowsSessionFunctions.h"
#include "WtsSessionManager.h"
