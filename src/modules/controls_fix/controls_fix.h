#pragma once

#include <windows.h>

namespace projectwmd::controls_fix {

using LogFn = void (*)(const char* fmt, ...);
using RealDirectInput8CreateFn = HRESULT (WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

// Installs Control Scheme dropdown fix, fast XInput hotplug, DirectInput8->XInput
// fallback bridge, and native mouse button/wheel keybinding support.
bool Install(LogFn logFn, RealDirectInput8CreateFn realDi8Create);

// Called from ProjectWmdWndProc for unconsumed mouse / focus messages.
void OnWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam);

} // namespace projectwmd::controls_fix
