#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif

#include "controls_fix.h"
#include "../../core/addresses.h"

#include <dinput.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

namespace projectwmd::controls_fix {

namespace {

LogFn g_log = nullptr;
RealDirectInput8CreateFn g_realDi8Create = nullptr;

// Local IIDs / GUIDs so we NEVER link -ldinput8 (which would cause circular import in dinput8.dll)
static const GUID kIID_IDirectInput8W = {
    0xBF798031, 0x483A, 0x4DA2, { 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00 }
};
static const GUID kGUID_XAxis  = { 0xA36D02E0, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_YAxis  = { 0xA36D02E1, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_ZAxis  = { 0xA36D02E2, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_RxAxis = { 0xA36D02F4, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_RyAxis = { 0xA36D02F5, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_RzAxis = { 0xA36D02E3, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_POV    = { 0xA36D02F2, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID kGUID_Button = { 0xA36D02F0, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };

struct SimpleJoyState {
    LONG lX;
    LONG lY;
    LONG lZ;
    LONG lRx;
    LONG lRy;
    LONG lRz;
    DWORD rgdwPOV[1];
    BYTE rgbButtons[16];
};

static DIOBJECTDATAFORMAT kSimpleJoyObjects[] = {
    { &kGUID_XAxis,  offsetof(SimpleJoyState, lX),            DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_YAxis,  offsetof(SimpleJoyState, lY),            DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_ZAxis,  offsetof(SimpleJoyState, lZ),            DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_RxAxis, offsetof(SimpleJoyState, lRx),           DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_RyAxis, offsetof(SimpleJoyState, lRy),           DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_RzAxis, offsetof(SimpleJoyState, lRz),           DIDFT_OPTIONAL | DIDFT_AXIS   | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_POV,    offsetof(SimpleJoyState, rgdwPOV[0]),    DIDFT_OPTIONAL | DIDFT_POV    | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[0]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[1]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[2]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[3]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[4]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[5]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[6]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[7]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[8]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[9]), DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[10]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[11]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[12]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[13]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[14]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
    { &kGUID_Button, offsetof(SimpleJoyState, rgbButtons[15]),DIDFT_OPTIONAL | DIDFT_BUTTON | DIDFT_ANYINSTANCE, 0 },
};

static DIDATAFORMAT kSimpleJoyFormat = {
    sizeof(DIDATAFORMAT),
    sizeof(DIOBJECTDATAFORMAT),
    DIDF_ABSAXIS,
    sizeof(SimpleJoyState),
    static_cast<DWORD>(sizeof(kSimpleJoyObjects) / sizeof(kSimpleJoyObjects[0])),
    kSimpleJoyObjects
};

// ============================================================================
// Memory Patching Helpers
// ============================================================================

static bool WriteBytes(uintptr_t addr, const void* data, size_t len) {
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &oldProt))
        return false;
    std::memcpy(reinterpret_cast<void*>(addr), data, len);
    DWORD tmp = 0;
    VirtualProtect(reinterpret_cast<void*>(addr), len, oldProt, &tmp);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), len);
    return true;
}

static bool PatchRel32Call(uintptr_t callsite, void* targetFn) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(callsite);
    if (!callsite || p[0] != 0xE8) return false;
    int32_t rel = static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(targetFn) - (callsite + 5));
    return WriteBytes(callsite + 1, &rel, sizeof(rel));
}

static bool PatchVtableSlot(uintptr_t slotAddr, void* newFn) {
    if (!slotAddr) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(void*), PAGE_READWRITE, &oldProt))
        return false;
    *reinterpret_cast<void**>(slotAddr) = newFn;
    DWORD tmp = 0;
    VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(void*), oldProt, &tmp);
    return true;
}

// ============================================================================
// Part 1: DirectInput8 -> XInput Bridge (IAT hook on XInputGetState)
// ============================================================================

using XInputGetStateFn = DWORD (WINAPI*)(DWORD dwUserIndex, XINPUT_STATE* pState);
XInputGetStateFn g_origXInputGetState = nullptr;

struct DiSlot {
    IDirectInputDevice8W* dev = nullptr;
    GUID instanceGuid{};
    DWORD packetNum = 1;
    XINPUT_GAMEPAD lastPad{};
    bool active = false;
};

IDirectInput8W* g_di8 = nullptr;
DiSlot g_diSlots[4]{};
DWORD g_lastDiEnumTick = 0;
bool g_diInitFailed = false;

static bool IsXInputDevicePath(IDirectInputDevice8W* dev) {
    DIPROPGUIDANDPATH gp{};
    gp.diph.dwSize       = sizeof(gp);
    gp.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    gp.diph.dwObj        = 0;
    gp.diph.dwHow        = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_GUIDANDPATH, &gp.diph))) {
        if (wcsstr(gp.wszPath, L"IG_") != nullptr || wcsstr(gp.wszPath, L"ig_") != nullptr) {
            return true;
        }
    }
    return false;
}

static bool IsGuidAlreadyBound(const GUID& g) {
    for (int i = 0; i < 4; ++i) {
        if (g_diSlots[i].active &&
            std::memcmp(&g_diSlots[i].instanceGuid, &g, sizeof(GUID)) == 0) {
            return true;
        }
    }
    return false;
}

static BOOL CALLBACK EnumDiGamepadsCallback(const DIDEVICEINSTANCEW* inst, VOID* /*ctx*/) {
    if (!inst || !g_di8) return DIENUM_CONTINUE;
    if (IsGuidAlreadyBound(inst->guidInstance)) return DIENUM_CONTINUE;

    int freeSlot = -1;
    for (int i = 0; i < 4; ++i) {
        if (!g_diSlots[i].active) { freeSlot = i; break; }
    }
    if (freeSlot < 0) return DIENUM_STOP;

    IDirectInputDevice8W* dev = nullptr;
    if (FAILED(g_di8->CreateDevice(inst->guidInstance, &dev, nullptr)) || !dev) {
        return DIENUM_CONTINUE;
    }

    // Skip devices that Windows/Wine already exposes via XInput (IG_ path)
    if (IsXInputDevicePath(dev)) {
        dev->Release();
        return DIENUM_CONTINUE;
    }

    if (FAILED(dev->SetDataFormat(&kSimpleJoyFormat))) {
        dev->Release();
        return DIENUM_CONTINUE;
    }

    // Non-exclusive background cooperative level so we never require HWND or steal focus
    dev->SetCooperativeLevel(nullptr, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);

    // Normalize axis ranges to 0..65535
    DIPROPRANGE range{};
    range.diph.dwSize       = sizeof(range);
    range.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    range.diph.dwObj        = 0;
    range.diph.dwHow        = DIPH_DEVICE;
    range.lMin              = 0;
    range.lMax              = 65535;
    dev->SetProperty(DIPROP_RANGE, &range.diph);

    dev->Acquire();

    g_diSlots[freeSlot].dev          = dev;
    g_diSlots[freeSlot].instanceGuid = inst->guidInstance;
    g_diSlots[freeSlot].packetNum    = 1;
    g_diSlots[freeSlot].lastPad      = {};
    g_diSlots[freeSlot].active       = true;

    if (g_log) {
        g_log("[ControlsFix] DirectInput8 gamepad bound to fallback slot %d", freeSlot);
    }
    return DIENUM_CONTINUE;
}

static void EnsureDi8Enumerated() {
    if (g_diInitFailed || !g_realDi8Create) return;
    DWORD now = GetTickCount();
    if (g_lastDiEnumTick != 0 && (now - g_lastDiEnumTick) < 2000) return;
    g_lastDiEnumTick = now;

    if (!g_di8) {
        HRESULT hr = g_realDi8Create(
            GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
            kIID_IDirectInput8W, reinterpret_cast<void**>(&g_di8), nullptr);
        if (FAILED(hr) || !g_di8) {
            g_diInitFailed = true;
            return;
        }
    }

    g_di8->EnumDevices(DI8DEVCLASS_GAMECTRL, EnumDiGamepadsCallback, nullptr, DIEDFL_ATTACHEDONLY);
}

static SHORT AxisToShort(LONG v, bool invert) {
    LONG centered = v - 32768;
    if (invert) centered = -centered;
    if (centered < -32768) centered = -32768;
    if (centered >  32767) centered =  32767;
    // Small deadzone to prevent idle drift
    if (centered > -2500 && centered < 2500) centered = 0;
    return static_cast<SHORT>(centered);
}

static DWORD PollDirectInputSlot(DWORD slotIdx, XINPUT_STATE* pState) {
    if (slotIdx >= 4 || !pState) return ERROR_DEVICE_NOT_CONNECTED;
    DiSlot& s = g_diSlots[slotIdx];
    if (!s.active || !s.dev) return ERROR_DEVICE_NOT_CONNECTED;

    HRESULT hr = s.dev->Poll();
    if (FAILED(hr)) {
        hr = s.dev->Acquire();
        if (FAILED(hr)) {
            s.dev->Release();
            s.dev = nullptr;
            s.active = false;
            return ERROR_DEVICE_NOT_CONNECTED;
        }
        s.dev->Poll();
    }

    SimpleJoyState js{};
    js.lX = 32768; js.lY = 32768; js.lZ = 32768;
    js.lRx = 32768; js.lRy = 32768; js.lRz = 32768;
    js.rgdwPOV[0] = 0xFFFFFFFFu;

    hr = s.dev->GetDeviceState(sizeof(js), &js);
    if (FAILED(hr)) {
        s.dev->Release();
        s.dev = nullptr;
        s.active = false;
        return ERROR_DEVICE_NOT_CONNECTED;
    }

    XINPUT_GAMEPAD pad{};
    pad.sThumbLX = AxisToShort(js.lX, false);
    pad.sThumbLY = AxisToShort(js.lY, true);
    pad.sThumbRX = AxisToShort(js.lZ, false);
    pad.sThumbRY = AxisToShort(js.lRz, true);

    // D-Pad from POV hat (hundredths of degrees, 0=N, 9000=E, 18000=S, 27000=W)
    DWORD pov = js.rgdwPOV[0];
    if ((pov & 0xFFFFu) != 0xFFFFu && pov < 36000u) {
        if (pov <= 4500u || pov >= 31500u) pad.wButtons |= XINPUT_GAMEPAD_DPAD_UP;
        if (pov >= 4500u && pov <= 13500u) pad.wButtons |= XINPUT_GAMEPAD_DPAD_RIGHT;
        if (pov >= 13500u && pov <= 22500u) pad.wButtons |= XINPUT_GAMEPAD_DPAD_DOWN;
        if (pov >= 22500u && pov <= 31500u) pad.wButtons |= XINPUT_GAMEPAD_DPAD_LEFT;
    }

    // Standard HID / DirectInput gamepad button layout (DualShock / generic USB)
    auto btn = [&](int i) -> bool { return (js.rgbButtons[i] & 0x80) != 0; };
    if (btn(0))  pad.wButtons |= XINPUT_GAMEPAD_X;
    if (btn(1))  pad.wButtons |= XINPUT_GAMEPAD_A;
    if (btn(2))  pad.wButtons |= XINPUT_GAMEPAD_B;
    if (btn(3))  pad.wButtons |= XINPUT_GAMEPAD_Y;
    if (btn(4))  pad.wButtons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (btn(5))  pad.wButtons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (btn(6))  pad.bLeftTrigger  = 255;
    if (btn(7))  pad.bRightTrigger = 255;
    if (btn(8))  pad.wButtons |= XINPUT_GAMEPAD_BACK;
    if (btn(9))  pad.wButtons |= XINPUT_GAMEPAD_START;
    if (btn(10)) pad.wButtons |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (btn(11)) pad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;

    if (std::memcmp(&pad, &s.lastPad, sizeof(pad)) != 0) {
        s.lastPad = pad;
        ++s.packetNum;
    }

    pState->dwPacketNumber = s.packetNum;
    pState->Gamepad        = pad;
    return ERROR_SUCCESS;
}

static DWORD WINAPI Hook_XInputGetState(DWORD dwUserIndex, XINPUT_STATE* pState) {
    DWORD res = g_origXInputGetState
        ? g_origXInputGetState(dwUserIndex, pState)
        : ERROR_DEVICE_NOT_CONNECTED;
    if (res == ERROR_SUCCESS) {
        return ERROR_SUCCESS;
    }
    if (dwUserIndex < 4) {
        EnsureDi8Enumerated();
        return PollDirectInputSlot(dwUserIndex, pState);
    }
    return res;
}

static bool InstallXInputIatHook() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return false;
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!impDir.VirtualAddress || !impDir.Size) return false;

    auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + impDir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        const char* dllName = reinterpret_cast<const char*>(base + desc->Name);
        if (_stricmp(dllName, "XINPUT9_1_0.DLL") != 0 &&
            _stricmp(dllName, "XINPUT1_3.DLL") != 0 &&
            _stricmp(dllName, "XINPUT1_4.DLL") != 0) {
            continue;
        }
        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(
            base + (desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk));
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);

        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(byName->Name), "XInputGetState") == 0) {
                DWORD oldProt = 0;
                if (!VirtualProtect(&iatThunk->u1.Function, sizeof(uintptr_t), PAGE_READWRITE, &oldProt))
                    return false;
                g_origXInputGetState = reinterpret_cast<XInputGetStateFn>(iatThunk->u1.Function);
                iatThunk->u1.Function = reinterpret_cast<uintptr_t>(&Hook_XInputGetState);
                DWORD tmp = 0;
                VirtualProtect(&iatThunk->u1.Function, sizeof(uintptr_t), oldProt, &tmp);
                return true;
            }
        }
    }
    return false;
}

// ============================================================================
// Part 2: Mouse Button & Wheel Keybindings (on native "Keyboard" InputDevice)
// ============================================================================

struct MouseActionDef {
    const char* internalName;
    const char* displayName;
    uint32_t    code;
};

static constexpr int kNumMouseActions = 6;
static const MouseActionDef kMouseActions[kNumMouseActions] = {
    { "MouseRight",  "Right Mouse",  0xF0 },
    { "MouseMiddle", "Middle Mouse", 0xF1 },
    { "Mouse4",      "Mouse 4",      0xF2 },
    { "Mouse5",      "Mouse 5",      0xF3 },
    { "WheelUp",     "Wheel Up",     0xF4 },
    { "WheelDown",   "Wheel Down",   0xF5 },
};

using DatumAddActionFn   = int   (__cdecl*)(void* datum, const char* name, uint32_t code);
using InputDeviceCtorFn  = void* (__thiscall*)(void* self, void* datum);
using InputMgrUpdateFn   = int   (__stdcall*)(void* self);
using InputSysGetDevFn   = void* (__cdecl*)(const char* name);
using NdsBindingNameFn   = uint32_t (__cdecl*)(uintptr_t param1);

DatumAddActionFn  g_datumAddAction  = nullptr;
InputDeviceCtorFn g_origInputDevCtor = nullptr;
InputMgrUpdateFn  g_origInputMgrUpd = nullptr;
InputSysGetDevFn  g_inputSysGetDev  = nullptr;
NdsBindingNameFn  g_origBindingName = nullptr;

std::atomic<int>   g_mouseActionBaseIdx{ -1 };
std::atomic<bool>  g_mouseDown[4]{};      // 0=Right, 1=Middle, 2=Mouse4, 3=Mouse5
std::atomic<int>   g_wheelPulse[2]{};     // 0=WheelUp, 1=WheelDown
void*              g_kbdInputSource = nullptr;
bool               g_kbdSourceLogged = false;

static void* __fastcall Hook_KbdDevice_Ctor(void* self, void* /*edx*/, void* datum) {
    if (g_datumAddAction && datum) {
        for (int i = 0; i < kNumMouseActions; ++i) {
            g_datumAddAction(datum, kMouseActions[i].internalName, kMouseActions[i].code);
        }
    }
    void* ret = g_origInputDevCtor(self, datum);
    if (ret) {
        uintptr_t begin = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(ret) + 0x0C);
        uintptr_t end   = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(ret) + 0x10);
        if (end > begin && ((end - begin) % 0x0C) == 0) {
            int total = static_cast<int>((end - begin) / 0x0C);
            if (total >= kNumMouseActions) {
                g_mouseActionBaseIdx.store(total - kNumMouseActions, std::memory_order_release);
                if (g_log) {
                    g_log("[ControlsFix] Registered %d mouse actions on Keyboard InputDevice (total=%d, baseIdx=%d)",
                          kNumMouseActions, total, total - kNumMouseActions);
                }
            }
        }
    }
    return ret;
}

static int __stdcall Hook_InputMgr_Update(void* self) {
    int res = g_origInputMgrUpd ? g_origInputMgrUpd(self) : 0;

    int baseIdx = g_mouseActionBaseIdx.load(std::memory_order_acquire);
    if (baseIdx >= 0 && g_inputSysGetDev) {
        if (!g_kbdInputSource) {
            g_kbdInputSource = g_inputSysGetDev("Keyboard");
            if (g_kbdInputSource && !g_kbdSourceLogged && g_log) {
                g_kbdSourceLogged = true;
                g_log("[ControlsFix] Keyboard InputSource acquired (%p), live mouse binding feed active",
                      g_kbdInputSource);
            }
        }
        if (g_kbdInputSource) {
            auto* values = *reinterpret_cast<float**>(
                reinterpret_cast<uint8_t*>(g_kbdInputSource) + 0x20);
            if (values) {
                for (int i = 0; i < 4; ++i) {
                    values[baseIdx + i] = g_mouseDown[i].load(std::memory_order_relaxed) ? 1.0f : 0.0f;
                }
                for (int w = 0; w < 2; ++w) {
                    int p = g_wheelPulse[w].load(std::memory_order_relaxed);
                    if (p > 0) {
                        values[baseIdx + 4 + w] = 1.0f;
                        g_wheelPulse[w].compare_exchange_weak(p, p - 1, std::memory_order_relaxed);
                    } else {
                        values[baseIdx + 4 + w] = 0.0f;
                    }
                }
            }
        }
    }
    return res;
}

static uint32_t __cdecl Hook_NDS_BindingName(uintptr_t param1) {
    uint32_t ret = g_origBindingName ? g_origBindingName(param1) : 0;
    if (param1) {
        char* buf = reinterpret_cast<char*>(param1 + 0x288C);
        if (buf[0] != '\0') {
            std::string s(buf);
            bool changed = false;
            for (int i = 0; i < kNumMouseActions; ++i) {
                std::string fullKey = std::string("Gui.Keyboard.") + kMouseActions[i].internalName;
                size_t pos = 0;
                while ((pos = s.find(fullKey, pos)) != std::string::npos) {
                    s.replace(pos, fullKey.size(), kMouseActions[i].displayName);
                    pos += std::strlen(kMouseActions[i].displayName);
                    changed = true;
                }
                pos = 0;
                while ((pos = s.find(kMouseActions[i].internalName, pos)) != std::string::npos) {
                    s.replace(pos, std::strlen(kMouseActions[i].internalName), kMouseActions[i].displayName);
                    pos += std::strlen(kMouseActions[i].displayName);
                    changed = true;
                }
            }
            if (changed) {
                std::strncpy(buf, s.c_str(), 0x7FF);
                buf[0x7FF] = '\0';
            }
        }
    }
    return ret;
}

// ============================================================================
// Part 3: Control Scheme Dropdown & Fast Hotplug Binary Patches
// ============================================================================

static bool PatchControlTypesAlwaysShowGamepad(uintptr_t fnAddr) {
    if (!fnAddr) return false;
    const auto* p = reinterpret_cast<const uint8_t*>(fnAddr);
    bool patchedCount = false;
    bool patchedReset = false;

    // 1) BB 01 00 00 00 (mov ebx, 1) -> BB 02 00 00 00 (mov ebx, 2)
    for (size_t i = 0; i + 5 <= 0x120; ++i) {
        if (p[i] == 0xBB && p[i + 1] == 0x01 && p[i + 2] == 0x00 &&
            p[i + 3] == 0x00 && p[i + 4] == 0x00) {
            uint8_t two = 0x02;
            patchedCount = WriteBytes(fnAddr + i + 1, &two, 1);
            break;
        }
    }

    // 2) 83 7D EC 01 75 16 (cmp [ebp-0x14], 1; jnz +0x16) -> EB 16 (jmp +0x16)
    for (size_t i = 0; i + 6 <= 0x140; ++i) {
        if (p[i] == 0x83 && p[i + 1] == 0x7D && p[i + 2] == 0xEC &&
            p[i + 3] == 0x01 && p[i + 4] == 0x75 && p[i + 5] == 0x16) {
            uint8_t jmp = 0xEB;
            patchedReset = WriteBytes(fnAddr + i + 4, &jmp, 1);
            break;
        }
    }
    return patchedCount && patchedReset;
}

static bool PatchFastHotplug(uintptr_t fnUpdConn) {
    if (!fnUpdConn) return false;
    const auto* p = reinterpret_cast<const uint8_t*>(fnUpdConn);
    // 83 3D <imm32> 14 75 (cmp dword ptr [counter], 0x14; jnz ...) -> 0x02 (10x faster)
    for (size_t i = 0; i + 8 <= 0x30; ++i) {
        if (p[i] == 0x83 && p[i + 1] == 0x3D && p[i + 6] == 0x14 && p[i + 7] == 0x75) {
            uint8_t fastPeriod = 0x02;
            return WriteBytes(fnUpdConn + i + 6, &fastPeriod, 1);
        }
    }
    return false;
}

} // namespace

void OnWindowMessage(UINT msg, WPARAM wParam, LPARAM /*lParam*/) {
    switch (msg) {
        case WM_RBUTTONDOWN:
            g_mouseDown[0].store(true, std::memory_order_relaxed);
            break;
        case WM_RBUTTONUP:
            g_mouseDown[0].store(false, std::memory_order_relaxed);
            break;
        case WM_MBUTTONDOWN:
            g_mouseDown[1].store(true, std::memory_order_relaxed);
            break;
        case WM_MBUTTONUP:
            g_mouseDown[1].store(false, std::memory_order_relaxed);
            break;
        case WM_XBUTTONDOWN: {
            WORD xb = HIWORD(wParam);
            if (xb == XBUTTON1) g_mouseDown[2].store(true, std::memory_order_relaxed);
            else if (xb == XBUTTON2) g_mouseDown[3].store(true, std::memory_order_relaxed);
            break;
        }
        case WM_XBUTTONUP: {
            WORD xb = HIWORD(wParam);
            if (xb == XBUTTON1) g_mouseDown[2].store(false, std::memory_order_relaxed);
            else if (xb == XBUTTON2) g_mouseDown[3].store(false, std::memory_order_relaxed);
            break;
        }
        case WM_MOUSEWHEEL: {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta > 0)      g_wheelPulse[0].store(2, std::memory_order_relaxed);
            else if (delta < 0) g_wheelPulse[1].store(2, std::memory_order_relaxed);
            break;
        }
        case WM_KILLFOCUS:
            for (int i = 0; i < 4; ++i) g_mouseDown[i].store(false, std::memory_order_relaxed);
            g_wheelPulse[0].store(0, std::memory_order_relaxed);
            g_wheelPulse[1].store(0, std::memory_order_relaxed);
            break;
        default:
            break;
    }
}

bool Install(LogFn logFn, RealDirectInput8CreateFn realDi8Create) {
    g_log = logFn;
    g_realDi8Create = realDi8Create;

    const auto& a = projectwmd::addr::Get();

    // 1. Control Scheme dropdown always shows Keyboard + Gamepad
    bool okDropdown = PatchControlTypesAlwaysShowGamepad(a.fn_nds_list_control_types);

    // 2. Fast hotplug polling (20 frames -> 2 frames per device)
    bool okHotplug = PatchFastHotplug(a.fn_inputmgr_upd_conn_orig);

    // 3. DirectInput8 -> XInput IAT fallback bridge
    bool okXInput = InstallXInputIatHook();

    // 4. Register mouse actions on Keyboard InputDevice + live feed + display labels
    bool okKbdCtor = false;
    if (a.cs_kbd_device_ctor && a.fn_inputdevice_ctor_orig && a.fn_datum_add_action) {
        g_datumAddAction   = reinterpret_cast<DatumAddActionFn>(a.fn_datum_add_action);
        g_origInputDevCtor = reinterpret_cast<InputDeviceCtorFn>(a.fn_inputdevice_ctor_orig);
        okKbdCtor = PatchRel32Call(a.cs_kbd_device_ctor, reinterpret_cast<void*>(&Hook_KbdDevice_Ctor));
    }

    bool okInputUpd = false;
    if (a.vt_inputmgr_update && a.fn_inputmgr_update_orig && a.fn_inputsys_get_device) {
        g_origInputMgrUpd = reinterpret_cast<InputMgrUpdateFn>(a.fn_inputmgr_update_orig);
        g_inputSysGetDev  = reinterpret_cast<InputSysGetDevFn>(a.fn_inputsys_get_device);
        okInputUpd = PatchVtableSlot(a.vt_inputmgr_update, reinterpret_cast<void*>(&Hook_InputMgr_Update));
    }

    bool okBindName = false;
    if (a.patch_reg_binding_name_imm && a.fn_nds_binding_name_orig) {
        g_origBindingName = reinterpret_cast<NdsBindingNameFn>(a.fn_nds_binding_name_orig);
        uint32_t hookAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Hook_NDS_BindingName));
        okBindName = WriteBytes(a.patch_reg_binding_name_imm, &hookAddr, sizeof(hookAddr));
    }

    if (g_log) {
        g_log("[ControlsFix] Installed: Dropdown=%d Hotplug=%d XInputBridge=%d MouseKbd=%d InputUpd=%d BindName=%d",
              okDropdown ? 1 : 0, okHotplug ? 1 : 0, okXInput ? 1 : 0,
              okKbdCtor ? 1 : 0, okInputUpd ? 1 : 0, okBindName ? 1 : 0);
    }

    return okDropdown || okHotplug || okXInput || okKbdCtor || okInputUpd || okBindName;
}

} // namespace projectwmd::controls_fix
