#pragma once

#include <windows.h>
#include <fwpmu.h>

namespace amnezia {
DWORD setTunnelCrashBlock(const GUID &sublayer, bool ipv4, bool ipv6);
}
