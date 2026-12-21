#include "addresses.h"

#include <windows.h>
#include <cstring>
#include <vector>

namespace projectwmd::addr {

namespace {

GameAddresses g_addr;

struct SectionRange {
    uintptr_t start = 0;
    size_t    size  = 0;
};

SectionRange FindSection(HMODULE mod, const char* name) {
    SectionRange res;
    if (!mod || !name) return res;
    auto base = reinterpret_cast<uintptr_t>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return res;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return res;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char secName[9] = {};
        std::memcpy(secName, sec[i].Name, 8);
        if (std::strcmp(secName, name) == 0) {
            res.start = base + sec[i].VirtualAddress;
            res.size  = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
            return res;
        }
    }
    return res;
}

bool HasSection(HMODULE mod, const char* name) {
    return FindSection(mod, name).start != 0;
}

int HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

uintptr_t ScanAOB(const SectionRange& sec, const char* pattern) {
    if (!sec.start || !sec.size || !pattern) return 0;
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> mask;
    const char* p = pattern;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        if (*p == '?') {
            bytes.push_back(0);
            mask.push_back(0);
            ++p;
            if (*p == '?') ++p;
        } else {
            int hi = HexVal(p[0]);
            int lo = p[1] ? HexVal(p[1]) : -1;
            if (hi < 0 || lo < 0) return 0;
            bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
            mask.push_back(1);
            p += 2;
        }
    }
    if (bytes.empty() || bytes.size() > sec.size) return 0;

    size_t first = 0;
    while (first < mask.size() && !mask[first]) ++first;
    if (first >= mask.size()) return 0;

    const auto* mem = reinterpret_cast<const uint8_t*>(sec.start);
    const size_t limit = sec.size - bytes.size();
    const uint8_t fb = bytes[first];

    for (size_t i = 0; i <= limit; ++i) {
        if (mem[i + first] != fb) continue;
        bool ok = true;
        for (size_t j = 0; j < bytes.size(); ++j) {
            if (mask[j] && mem[i + j] != bytes[j]) {
                ok = false;
                break;
            }
        }
        if (ok) return sec.start + i;
    }
    return 0;
}

uintptr_t FollowRel32(uintptr_t callsite) {
    if (!callsite) return 0;
    const auto* p = reinterpret_cast<const uint8_t*>(callsite);
    if (p[0] != 0xE8 && p[0] != 0xE9) return 0;
    int32_t rel = 0;
    std::memcpy(&rel, p + 1, sizeof(rel));
    return callsite + 5 + static_cast<intptr_t>(rel);
}

uintptr_t ReadU32(uintptr_t va) {
    if (!va) return 0;
    uint32_t v = 0;
    std::memcpy(&v, reinterpret_cast<const void*>(va), sizeof(v));
    return static_cast<uintptr_t>(v);
}

std::vector<uintptr_t> FindAllE8Callers(const SectionRange& text, uintptr_t targetFn) {
    std::vector<uintptr_t> out;
    if (!text.start || !text.size || !targetFn) return out;
    const auto* mem = reinterpret_cast<const uint8_t*>(text.start);
    for (size_t i = 0; i + 5 <= text.size; ++i) {
        if (mem[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, mem + i + 1, sizeof(rel));
        uintptr_t va = text.start + i;
        if (va + 5 + static_cast<intptr_t>(rel) == targetFn) {
            out.push_back(va);
        }
    }
    return out;
}

// Finds primary MSVC RTTI vtable for a mangled class name (e.g. ".?AVWorm@@")
uintptr_t FindVtableByRTTI(const SectionRange& rdata, const SectionRange& data, const char* mangledName) {
    if (!rdata.start || !data.start || !mangledName) return 0;
    const size_t nameLen = std::strlen(mangledName) + 1; // include NUL
    // Only scan initialized portion of .data (avoid touching uncommitted/huge BSS tail; cap to 2MB)
    const size_t dataScan = (data.size > 0x200000) ? 0x200000 : data.size;
    const auto* dmem = reinterpret_cast<const uint8_t*>(data.start);

    // 1. Find TypeDescriptor in .data (name sits at td + 8)
    uintptr_t tdVa = 0;
    for (size_t i = 8; i + nameLen <= dataScan; ++i) {
        if (dmem[i] == '.' && std::memcmp(dmem + i, mangledName, nameLen) == 0) {
            tdVa = data.start + i - 8;
            break;
        }
    }
    if (!tdVa) return 0;

    // 2. Find RTTICompleteObjectLocator in .rdata:
    //    struct COL { uint32_t sig(0), offset(0), cdOffset, pTypeDescriptor(tdVa), pClassDescriptor };
    const auto* rmem = reinterpret_cast<const uint8_t*>(rdata.start);
    for (size_t i = 0; i + 20 <= rdata.size; i += 4) {
        uint32_t sig = 0, voff = 0, ptd = 0;
        std::memcpy(&sig,  rmem + i + 0,  4);
        std::memcpy(&voff, rmem + i + 4,  4);
        std::memcpy(&ptd,  rmem + i + 12, 4);
        if (sig == 0 && voff == 0 && ptd == static_cast<uint32_t>(tdVa)) {
            uintptr_t colVa = rdata.start + i;
            // 3. Find vftable[-1] == colVa in .rdata
            for (size_t j = 0; j + 8 <= rdata.size; j += 4) {
                uint32_t val = 0;
                std::memcpy(&val, rmem + j, 4);
                if (val == static_cast<uint32_t>(colVa)) {
                    return rdata.start + j + 4;
                }
            }
        }
    }
    return 0;
}

} // namespace

bool IsTextDecrypted() {
    HMODULE mod = GetModuleHandleA(nullptr);
    SectionRange text = FindSection(mod, ".text");
    if (!text.start || text.size < 0x40000) return false;
    const auto* p = reinterpret_cast<const uint8_t*>(text.start);

    auto hasPrologues = [&](size_t startOff) -> bool {
        int hits = 0;
        const size_t endOff = (startOff + 0x10000 <= text.size) ? (startOff + 0x10000) : text.size;
        for (size_t i = startOff; i + 3 <= endOff; ++i) {
            if (p[i] == 0x55 && p[i + 1] == 0x8B && p[i + 2] == 0xEC) {
                if (++hits >= 16) return true;
            }
        }
        return false;
    };

    // Check start, middle, and 3/4 of .text so we don't race with SteamStub decryption.
    return hasPrologues(0)
        && hasPrologues(text.size / 2)
        && hasPrologues((text.size / 4) * 3);
}

bool ResolveAll(LogFn logFn) {
    g_addr = GameAddresses{};
    HMODULE mod = GetModuleHandleA(nullptr);
    g_addr.imageBase = reinterpret_cast<uintptr_t>(mod);
    g_addr.isSteamBuild = HasSection(mod, ".bind");

    SectionRange text  = FindSection(mod, ".text");
    SectionRange rdata = FindSection(mod, ".rdata");
    SectionRange data  = FindSection(mod, ".data");

    if (!text.start || !rdata.start || !data.start) {
        if (logFn) logFn("[Addr] ERROR: Failed to locate PE sections (.text/.rdata/.data)");
        return false;
    }

    int okCount = 0;
    int totalCount = 0;

    auto resolveAOB = [&](const char* name, uintptr_t& dst, int offset, const char* pat) {
        ++totalCount;
        uintptr_t m = ScanAOB(text, pat);
        if (m) {
            dst = m + offset;
            ++okCount;
        } else {
            dst = 0;
            if (logFn) logFn("[Addr] MISS AOB: %s", name);
        }
    };

    auto resolveGlobal = [&](const char* name, uintptr_t& dst, int dispOff, const char* pat) {
        ++totalCount;
        uintptr_t m = ScanAOB(text, pat);
        if (m) {
            dst = ReadU32(m + dispOff);
            ++okCount;
        } else {
            dst = 0;
            if (logFn) logFn("[Addr] MISS GLOBAL: %s", name);
        }
    };

    auto resolveCallsite = [&](const char* name, uintptr_t& csDst, uintptr_t& fnDst, int offset, const char* pat) {
        ++totalCount;
        uintptr_t m = ScanAOB(text, pat);
        if (m) {
            csDst = m + offset;
            fnDst = FollowRel32(csDst);
            if (fnDst) {
                ++okCount;
            } else {
                if (logFn) logFn("[Addr] MISS CALLSITE (not E8): %s @ 0x%08lX", name, (unsigned long)csDst);
            }
        } else {
            csDst = 0;
            fnDst = 0;
            if (logFn) logFn("[Addr] MISS CALLSITE AOB: %s", name);
        }
    };

    auto resolveVtSlot = [&](const char* name, uintptr_t vt, size_t byteOff, uintptr_t& slotDst, uintptr_t& origDst, bool optional = false) {
        if (!optional) ++totalCount;
        if (vt) {
            slotDst = vt + byteOff;
            origDst = ReadU32(slotDst);
            if (origDst && !optional) ++okCount;
            else if (!origDst && !optional && logFn) logFn("[Addr] MISS VTABLE SLOT: %s", name);
        } else {
            slotDst = 0;
            origDst = 0;
            if (!optional && logFn) logFn("[Addr] MISS VTABLE: %s", name);
        }
    };

    // --- 1. RTTI Vtables ---
    uintptr_t vtWorm       = FindVtableByRTTI(rdata, data, ".?AVWorm@@");
    uintptr_t vtTurnLogic  = FindVtableByRTTI(rdata, data, ".?AVTurnLogic@@");
    uintptr_t vtWpFrame    = FindVtableByRTTI(rdata, data, ".?AVcIP2_WP_Frame@@");
    uintptr_t vtWpCell     = FindVtableByRTTI(rdata, data, ".?AVcIP2_WP_Cell@@");
    uintptr_t vtGoldBaz    = FindVtableByRTTI(rdata, data, ".?AVGoldenBazookaPayload@@");
    uintptr_t vtBazooka    = FindVtableByRTTI(rdata, data, ".?AVBazookaPayload@@");
    uintptr_t vtGrenade    = FindVtableByRTTI(rdata, data, ".?AVGrenadePayload@@");
    uintptr_t vtHoming     = FindVtableByRTTI(rdata, data, ".?AVHomingMissilePayload@@");
    uintptr_t vtHolyGrn    = FindVtableByRTTI(rdata, data, ".?AVHolyHandGrenadePayload@@");
    uintptr_t vtBombDrop   = FindVtableByRTTI(rdata, data, ".?AVBombDropGadget@@");
    uintptr_t vtLaserStrike= FindVtableByRTTI(rdata, data, ".?AVLaserStrikeGadget@@");
    uintptr_t vtWormHudPnl = FindVtableByRTTI(rdata, data, ".?AVWormHUDPanel@@");
    uintptr_t vtTabBtn     = FindVtableByRTTI(rdata, data, ".?AVcIP2_2DTabButton@@");
    uintptr_t vtBtn        = FindVtableByRTTI(rdata, data, ".?AVcIP2_2DButton@@");
    uintptr_t vtTxt        = FindVtableByRTTI(rdata, data, ".?AVcIP2_2DTxt@@");
    uintptr_t vtTex        = FindVtableByRTTI(rdata, data, ".?AVcIP2_2DTex@@");
    uintptr_t vtOnlineGog  = FindVtableByRTTI(rdata, data, ".?AVOnlineGOG@XomPlatform@@");
    uintptr_t vtTaskMan    = FindVtableByRTTI(rdata, data, ".?AVTaskMan@@");
    uintptr_t vtRoundEnder = FindVtableByRTTI(rdata, data, ".?AVBaseRoundEnder@@");
    uintptr_t vtInputMgr   = FindVtableByRTTI(rdata, data, ".?AVXomInputDeviceManagerDx@@");

    resolveVtSlot("Worm::AddPendingDamage",       vtWorm,      0x114, g_addr.vt_worm_adddamage,   g_addr.fn_worm_adddamage_orig);
    resolveVtSlot("Worm::ApplyImpulse",           vtWorm,      0x2D4, g_addr.vt_worm_impulse,     g_addr.fn_worm_impulse_orig);
    resolveVtSlot("Worm::Rebound",                vtWorm,      0x158, g_addr.vt_worm_rebound,     g_addr.fn_worm_rebound_orig);
    resolveVtSlot("Worm::GraphicUpdate",          vtWorm,      0x028, g_addr.vt_worm_gfx,         g_addr.fn_worm_gfx_orig);
    resolveVtSlot("TaskMan::TickSimulation",      vtTaskMan,   0x020, g_addr.vt_taskman_ticksim,  g_addr.fn_taskman_ticksim_orig);
    resolveVtSlot("BaseRoundEnder::LogicUpdate",  vtRoundEnder,0x024, g_addr.vt_roundender_upd,   g_addr.fn_roundender_upd_orig);
    resolveVtSlot("TurnLogic::Update",            vtTurnLogic, 0x024, g_addr.vt_turnlogic_upd,    g_addr.fn_turnlogic_upd_orig);
    resolveVtSlot("cIP2_WP_Frame::Tick",          vtWpFrame,   0x0FC, g_addr.vt_wp_frame_tick,    g_addr.fn_wp_frame_tick_orig);
    resolveVtSlot("cIP2_WP_Frame::Render",        vtWpFrame,   0x100, g_addr.vt_wp_frame_render,  g_addr.fn_wp_frame_render_orig);
    resolveVtSlot("cIP2_WP_Cell::Tick",           vtWpCell,    0x0FC, g_addr.vt_wp_cell_tick,     g_addr.fn_wp_cell_tick_orig);
    resolveVtSlot("cIP2_WP_Cell::Input",          vtWpCell,    0x1F4, g_addr.vt_wp_cell_input,    g_addr.fn_wp_cell_input_orig);
    resolveVtSlot("GoldenBazookaPayload::Expl",   vtGoldBaz,   0x128, g_addr.vt_goldenbaz_expl,   g_addr.fn_goldenbaz_expl_orig);
    resolveVtSlot("BazookaPayload::Expl",         vtBazooka,   0x128, g_addr.vt_bazooka_expl,     g_addr.fn_bazooka_expl_orig);
    resolveVtSlot("GrenadePayload::Expl",         vtGrenade,   0x128, g_addr.vt_grenade_expl,     g_addr.fn_grenade_expl_orig);
    resolveVtSlot("HomingMissilePayload::Expl",   vtHoming,    0x128, g_addr.vt_homing_expl,      g_addr.fn_homing_expl_orig);
    resolveVtSlot("HolyHandGrenade::LogicUpdate", vtHolyGrn,   0x024, g_addr.vt_holygrenade_upd,  g_addr.fn_holygrenade_upd_orig);
    resolveVtSlot("BombDropGadget::LogicUpdate",  vtBombDrop,  0x024, g_addr.vt_bombdrop_upd,     g_addr.fn_bombdrop_upd_orig);
    resolveVtSlot("LaserStrikeGadget::Charge",    vtLaserStrike,0x14C,g_addr.vt_laser_charge,     g_addr.fn_laser_charge_orig);
    resolveVtSlot("LaserStrikeGadget::Fire",      vtLaserStrike,0x150,g_addr.vt_laser_fire,       g_addr.fn_laser_fire_orig);
    resolveAOB("fn_trigger_explosion", g_addr.fn_trigger_explosion, 0,
               "55 8B EC 81 EC 44 01 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 FC 53 8B 5D 08 56 8B 83 A0 00 00 00");
    if (g_addr.fn_trigger_explosion) {
        g_addr.cs_trigger_explosion_all = FindAllE8Callers(text, g_addr.fn_trigger_explosion);
    }
    resolveVtSlot("WormHUDPanel::GraphicUpdate",  vtWormHudPnl,0x028, g_addr.vt_wormhudpanel_gfx, g_addr.fn_wormhudpanel_gfx_orig);
    resolveVtSlot("cIP2_2DTabButton::Update",     vtTabBtn,    0x100, g_addr.vt_tab_update,       g_addr.fn_tab_update_orig);
    resolveVtSlot("cIP2_2DTabButton::OnInput",    vtTabBtn,    0x1F4, g_addr.vt_tab_oninput,      g_addr.fn_tab_oninput_orig);
    resolveVtSlot("cIP2_2DButton::Update",        vtBtn,       0x100, g_addr.vt_btn_update,       g_addr.fn_btn_update_orig);
    resolveVtSlot("cIP2_2DButton::OnInput",       vtBtn,       0x1F4, g_addr.vt_btn_oninput,      g_addr.fn_btn_oninput_orig);
    resolveVtSlot("cIP2_2DTxt::Update",           vtTxt,       0x100, g_addr.vt_txt_update,       g_addr.fn_txt_update_orig);
    resolveVtSlot("cIP2_2DTex::Update",           vtTex,       0x100, g_addr.vt_tex_update,       g_addr.fn_tex_update_orig);
    resolveVtSlot("OnlineGOG::Update",            vtOnlineGog, 0x018, g_addr.vt_onlinegog_update, g_addr.fn_onlinegog_upd_orig, /*optional=*/true);
    resolveVtSlot("XomInputDeviceManagerDx::Upd", vtInputMgr,  0x014, g_addr.vt_inputmgr_update,  g_addr.fn_inputmgr_update_orig);
    resolveVtSlot("XomInputDeviceManagerDx::Conn",vtInputMgr,  0x018, g_addr.vt_inputmgr_upd_conn,g_addr.fn_inputmgr_upd_conn_orig);

    // Generic Payload OnExplode (+0x128) table for all explodable primary weapons
    struct PayloadRttiSpec {
        int         equipId;
        const char* rttiName;
    };
    static const PayloadRttiSpec kPayloadSpecs[] = {
        {  0, ".?AVBazookaPayload@@" },
        {  1, ".?AVGrenadePayload@@" },
        {  2, ".?AVClusterBombPayload@@" },
        {  3, ".?AVBananaBombPayload@@" },
        {  4, ".?AVHolyHandGrenadePayload@@" },
        {  9, ".?AVSentryGunPayload@@" },
        { 15, ".?AVDynamitePayload@@" },
        { 16, ".?AVMinePayload@@" },
        { 17, ".?AVSheepPayload@@" },
        { 18, ".?AVSuperSheepPayload@@" },
        { 19, ".?AVOldLadyPayload@@" },
        { 21, ".?AVBunkerBusterPayload@@" },
        { 22, ".?AVHomingMissilePayload@@" },
        { 23, ".?AVDonkeyPayload@@" },
        { 30, ".?AVSheepOnARopePayload@@" },
        { 32, ".?AVDodgyPhoneBatteryPayload@@" },
        { 33, ".?AVReallyUnwantedPresentPayload@@" },
        { 36, ".?AVW1RocketPayload@@" },
    };
    g_addr.payload_expl_slots.clear();
    for (const auto& spec : kPayloadSpecs) {
        uintptr_t vt = FindVtableByRTTI(rdata, data, spec.rttiName);
        if (!vt) continue;
        uintptr_t slot = vt + 0x128u;
        uintptr_t orig = *reinterpret_cast<const uintptr_t*>(slot);
        if (orig) {
            g_addr.payload_expl_slots.push_back({ spec.equipId, vt, slot, orig });
        }
    }
    if (logFn) {
        logFn("[Addr] Resolved %u/%u Payload::OnExplode (+0x128) vtable slots",
              static_cast<unsigned>(g_addr.payload_expl_slots.size()),
              static_cast<unsigned>(sizeof(kPayloadSpecs) / sizeof(kPayloadSpecs[0])));
    }

    // --- 2. Core Globals ---
    resolveGlobal("g_rewardsman",         g_addr.g_rewardsman,         12, "83 7D 0C 00 75 04 33 C0 5D C3 8B 0D ?? ?? ?? ?? 85 C9 74 F2");
    resolveGlobal("g_teamman",            g_addr.g_teamman,            12, "8B 10 8B C8 FF 92 F8 00 00 00 8B 0D ?? ?? ?? ?? 57 50 89 45");
    resolveGlobal("g_turnstats",          g_addr.g_turnstats,          12, "31 66 3B 05 ?? ?? ?? ?? 75 28 8B 0D ?? ?? ?? ?? 0F B7 76 28");
    resolveGlobal("g_payloadman",         g_addr.g_payloadman,         12, "44 00 00 00 00 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 89 44 24 5C 8A 47");
    resolveGlobal("g_gadgetman",          g_addr.g_gadgetman,           1, "A1 ?? ?? ?? ?? 33 D2 3B C8 0F 44 C2 A3 ?? ?? ?? ?? C7 45 FC");
    resolveGlobal("g_xor_key",            g_addr.g_xor_key,            12, "C0 74 18 C6 86 AB 00 00 00 01 C7 05 ?? ?? ?? ?? A0 A5 B0 A0");
    resolveGlobal("g_cameraman",          g_addr.g_cameraman,          12, "C7 87 C8 08 00 00 00 00 00 00 89 3D ?? ?? ?? ?? C7 45 FC FF");
    resolveGlobal("g_frame_dt",           g_addr.g_frame_dt,           12, "C7 86 30 02 00 00 00 00 00 00 D9 05 ?? ?? ?? ?? 5E 5D C2 08");
    resolveGlobal("g_tex_type_tag",       g_addr.g_tex_type_tag,       12, "00 00 68 2C 23 00 00 83 EC 08 66 A3 ?? ?? ?? ?? 6A 09 68 ??");
    resolveGlobal("g_tab_typetag",        g_addr.g_tab_typetag,        12, "A3 ?? ?? ?? ?? 66 A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? A3 ?? ?? ?? ?? 66 A3");
    resolveGlobal("g_nds_opt_item_tag",   g_addr.g_nds_opt_item_tag,   12, "09 00 00 8B C8 E8 ?? ?? ?? ?? 66 A3 ?? ?? ?? ?? 68 CE 32 00");
    resolveGlobal("g_nds_htp_item_tag",   g_addr.g_nds_htp_item_tag,   12, "00 00 68 EA 32 00 00 83 EC 08 66 A3 ?? ?? ?? ?? 6A 0D 68 ??");
    resolveGlobal("g_prize_gold_bazooka", g_addr.g_prize_gold_bazooka, 12, "55 8B EC 8B 45 08 85 C0 75 0F 38 05 ?? ?? ?? ?? 74 1A B8 28");
    resolveGlobal("g_prize_silv_grenade", g_addr.g_prize_silv_grenade, 12, "00 00 00 5D C3 83 F8 01 75 0E 80 3D ?? ?? ?? ?? 00 74 05 B8");

    // --- 3. Texture Loader ---
    resolveAOB("fn_get_resmgr",  g_addr.fn_get_resmgr,  0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 A1 ?? ?? ?? ?? A8 01 75 21 83");
    resolveAOB("fn_create_res",  g_addr.fn_create_res,  0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B D9 66");
    resolveAOB("fn_upload_rgba", g_addr.fn_upload_rgba, 0, "55 8B EC 83 7D 08 00 53 57 8B F9 74 63 8B 5D 0C 85 DB 74 5C");
    resolveAOB("fn_create_preloaded_tex", g_addr.fn_create_preloaded_tex, 0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 0C 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B 7D 08 85 FF 0F 84 ?? ?? 00 00 83 7F 50 00 8B 87 D0 00 00 00 8B 5F 70");

    // --- 4. Proxy / Boot / Language / NDS / UI ---
    resolveCallsite("cs_detect_lang",  g_addr.cs_detect_lang,  g_addr.fn_detect_lang,  12, "00 00 8D 45 F0 50 8D 45 EC 50 8B CE E8 ?? ?? ?? ?? 8B 45 EC");
    resolveAOB("fn_set_config_int",    g_addr.fn_set_config_int, 0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 08 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8D 4D F0 E8 ?? ?? ?? ?? C7 45 FC 00 00 00 00 FF 75 0C 8D 45 F0 68 ?? ?? ?? ?? 6A 05 50");
    resolveCallsite("cs_preload_json", g_addr.cs_preload_json, g_addr.fn_preload_json, 12, "46 10 89 07 FF 40 F4 B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 80");
    resolveAOB("patch_boot_5s_delay",  g_addr.patch_boot_5s_delay,   9, "56 57 8B F9 E8 ?? ?? ?? ?? 05 88 13 00 00 89 47 4C C7 47 30");
    resolveAOB("patch_boot_frame_wait",g_addr.patch_boot_frame_wait, 3, "56 8B F1 83 BE 84 00 00 00 0A 72 5A 8B 56 7C 8B C2 2B 46 78");
    resolveCallsite("cs_nds_load",     g_addr.cs_nds_load,     g_addr.fn_nds_load,     12, "C0 5E 5D C2 04 00 51 8B CE C6 06 01 E8 ?? ?? ?? ?? 84 C0 75");
    resolveAOB("fn_nds_add_field",     g_addr.fn_nds_add_field,      0, "55 8B EC 51 56 8B F1 80 3E 00 75 09 33 C0 5E 8B E5 5D C2 04");
    resolveCallsite("cs_nds_reg",      g_addr.cs_nds_reg,      g_addr.fn_nds_reg,      12, "68 20 02 E2 2E 68 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 6A 00 68");
    resolveAOB("fn_nds_validate_wrap", g_addr.fn_nds_validate_wrapper,0,"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 56 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 4E 04 85 C9 74");
    resolveAOB("fn_nds_list_reserve",  g_addr.fn_nds_list_reserve,   0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F9 83 7F 0C");
    resolveAOB("fn_nds_list_push",     g_addr.fn_nds_list_push,      0, "55 8B EC 8B D1 56 8B 72 04 3B 72 08 7C 07 33 C0 5E 5D C2 04");
    resolveAOB("fn_nds_set_raw_text",  g_addr.fn_nds_set_raw_text,   0, "55 8B EC 56 8B F1 57 8B 7D 08 8D 8E 8C 28 00 00 C6 01 00 85");
    resolveAOB("fn_nds_set_tex_resid", g_addr.fn_nds_set_tex_resid,  0, "55 8B EC 56 57 8B F9 8B 4D 08 8D B7 44 08 00 00 8B 01 89 87");
    resolveAOB("fn_nds_set_blank_tex", g_addr.fn_nds_set_blank_tex,  0, "66 A1 ?? ?? ?? ?? 56 8B F1 8D 96 20 08 00 00 52 66 89 42 02");
    resolveAOB("fn_btn_settitle",      g_addr.fn_btn_settitle,       0, "55 8B EC 53 8B 5D 08 56 8B F1 57 8D BE C8 02 00 00 53 8B CF");
    resolveAOB("fn_obj_setrect",       g_addr.fn_obj_setrect,        0, "55 8B EC 56 8B 75 08 8D 91 C8 00 00 00 F3 0F 10 0E 0F 2E 0A");
    resolveAOB("fn_focus_rebuild",     g_addr.fn_focus_rebuild,      0, "55 8B EC 53 56 57 8B F9 68 20 03 00 00 8D 9F 98 01 00 00 6A");

    // --- 5. Camera Shake ---
    resolveCallsite("cs_explosion_copy",  g_addr.cs_explosion_copy,  g_addr.fn_explosion_copy_orig,  12, "83 C4 14 81 EC 04 01 00 00 8B CC 53 E8 ?? ?? ?? ?? 8B CE E8");
    resolveCallsite("cs_cam_updateshake", g_addr.cs_cam_updateshake, g_addr.fn_cam_updateshake_orig, 12, "C7 86 A0 01 00 00 00 00 00 00 8B CE E8 ?? ?? ?? ?? F3 0F 10");
    resolveCallsite("cs_cam_get_trackable", g_addr.cs_cam_get_trackable, g_addr.fn_cam_get_trackable_orig, 12, "CE C7 84 24 8C 00 00 00 00 00 00 00 E8 ?? ?? ?? ?? 8B 8C 24");
    resolveCallsite("cs_missile_baseupd", g_addr.cs_missile_baseupd, g_addr.fn_basepayload_upd_orig, 10, "8B 7D 08 51 F3 0F 11 04 24 57 E8 ?? ?? ?? ?? DD D8 F6 47 70 01 0F 84 02");
    resolveCallsite("cs_explosion_fx",    g_addr.cs_explosion_fx,    g_addr.fn_explosion_fx_orig,    10, "00 80 3F C7 45 EC 00 00 80 3F E8 ?? ?? ?? ?? 80 7B 5D 00 8D");
    resolveCallsite("cs_particle_init",   g_addr.cs_particle_init,   g_addr.fn_particle_init_orig,   10, "AB 00 00 00 A8 01 74 0E 8B CE E8 ?? ?? ?? ?? 83 B6 00 01 00");
    resolveGlobal("g_wind_root",          g_addr.g_wind_root,           1, "A3 ?? ?? ?? ?? 8B 80 34 30 00 00 8B 0E F3 0F 10 80 C8 12 00 00");

    // --- 6. Hitstop ---
    resolveCallsite("cs_step_particles", g_addr.cs_step_particles, g_addr.fn_step_particles_orig, 12, "C6 05 ?? ?? ?? ?? 01 F3 0F 11 04 24 E8 ?? ?? ?? ?? 83 C4 04");
    resolveCallsite("cs_run_simtree",    g_addr.cs_run_simtree,    g_addr.fn_run_simtree_orig,    12, "C6 80 69 30 00 00 01 FF 77 34 8B CF E8 ?? ?? ?? ?? F3 0F 10");

    // --- 7. Rapid Play ---
    resolveAOB("fn_turnlogic_adv_react", g_addr.fn_turnlogic_adv_react, 0, "56 8B F1 8B 0D ?? ?? ?? ?? 85 C9 74 09 E8 ?? ?? ?? ?? 84 C0 75 52");
    resolveAOB("fn_turnlogic_is_busy",   g_addr.fn_turnlogic_is_busy,   0, "56 8B 71 2C 33 D2 85 F6 74 13 8D 41 38 8D 49 00 80 38 00 75");
    uintptr_t dummySpeedFn = 0;
    resolveCallsite("cs_crate_drop_height", g_addr.cs_crate_drop_height, g_addr.fn_read_script_float, 12, "6A 00 6A 00 68 ?? ?? ?? ?? FF 77 4C E8 ?? ?? ?? ?? D9 9D 68");
    resolveCallsite("cs_crate_drop_speed",  g_addr.cs_crate_drop_speed,  dummySpeedFn,                12, "6A 00 6A 00 68 ?? ?? ?? ?? FF 77 4C E8 ?? ?? ?? ?? D9 9D 6C");

    // --- 8. Restored Content ---
    resolveAOB("fn_parse_platform", g_addr.fn_parse_platform, 0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 53 56 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 FF 75 08 8D 4D F0 E8");
    if (g_addr.fn_parse_platform) {
        g_addr.cs_parse_platform_all = FindAllE8Callers(text, g_addr.fn_parse_platform);
    }

    // --- 9. Wild Modes ---
    resolveCallsite("cs_drop_crate",     g_addr.cs_drop_crate,     g_addr.fn_drop_crate_orig, 12, "FF 84 C0 74 0C E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B 4D F4");
    resolveCallsite("cs_replay_check",   g_addr.cs_replay_check,   g_addr.fn_replay_check_orig, 8, "8B 0D ?? ?? ?? ?? 6A 00 E8 ?? ?? ?? ?? 24 01 8A 8E 84 00 00 00 84 C9 74 72 84 C0 74 6E");
    resolveCallsite("cs_craft_en_match", g_addr.cs_craft_en_match, g_addr.fn_craft_en_orig,   12, "E8 ?? ?? ?? ?? 8B 5D 08 8B CB 8B F8 E8 ?? ?? ?? ?? 8B 57 04");
    ++totalCount;
    if (g_addr.fn_craft_en_orig) {
        auto craftCallers = FindAllE8Callers(text, g_addr.fn_craft_en_orig);
        for (uintptr_t cs : craftCallers) {
            if (cs == g_addr.cs_craft_en_match) continue;
            const auto* after = reinterpret_cast<const uint8_t*>(cs + 5);
            if (after[0] == 0x0F && after[1] == 0xB6 && after[2] == 0xC0 && after[3] == 0x50 && after[4] == 0xE8) {
                g_addr.cs_craft_en_ui = cs;
                break;
            }
        }
        if (g_addr.cs_craft_en_ui) ++okCount;
        else if (logFn) logFn("[Addr] MISS CALLSITE: cs_craft_en_ui (callers=%u)", (unsigned)craftCallers.size());
    }
    uintptr_t matchCraftAnchor = 0;
    resolveCallsite("fn_match_craft_orig", matchCraftAnchor, g_addr.fn_match_craft_orig, 12, "BE 1C 03 00 00 01 75 04 6A 00 EB 26 E8 ?? ?? ?? ?? 84 C0 74 22");
    if (g_addr.fn_match_craft_orig) {
        g_addr.cs_match_craft_all = FindAllE8Callers(text, g_addr.fn_match_craft_orig);
    }
    resolveAOB("fn_read_teamdata", g_addr.fn_read_teamdata, 0,
               "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 C7 45 FC 00 00 00 00 C7 45 F0 00 00 00 00 8B 7D 08 8B CF E8 ?? ?? ?? ?? C7 45 FC 00 00 00 00 8B 45");
    resolveGlobal("g_commentaryman", g_addr.g_commentaryman, 12,
                  "24 04 E8 ?? ?? ?? ?? 8B 47 24 8B 0D ?? ?? ?? ?? 89 06 FF 40 F4 E8 ?? ?? ?? ?? B0 01 5F 5E 8B E5 5D C3 0F B6");
    resolveAOB("fn_commentary_add", g_addr.fn_commentary_add, 0,
               "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 0C 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F9 C7 45 FC 00 00 00 00 8B 07");
    resolveGlobal("fn_xstring_ctor", g_addr.fn_xstring_ctor, 12,
                  "00 8B D9 89 5D F0 68 ?? ?? ?? ?? 68 ?? ?? ?? ?? 6A 08 6A 04 8D 73");
    resolveAOB("fn_xstring_assign", g_addr.fn_xstring_assign, 0,
               "55 8B EC 56 8B 75 08 57 8B F9 85 F6 74 22 80 3E 00 74 1D 8B");

    // --- 10. Weapon Fusion ---
    resolveAOB("fn_spawndesc_init",   g_addr.fn_spawndesc_init,   0, "55 8B EC 8B 45 08 89 01 C7 41 04 00 00 00 00 C7 41 08 00 00 00 00 C7 41 0C 00 00 00 00 C7 41 10 00 00 00 00 8B 45");
    resolveAOB("fn_spawn_payload",    g_addr.fn_spawn_payload,    0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 5D");
    if (g_addr.fn_spawn_payload) {
        g_addr.cs_spawn_payload_all = FindAllE8Callers(text, g_addr.fn_spawn_payload);
    }
    resolveAOB("fn_get_equip_script", g_addr.fn_get_equip_script, 0, "55 8B EC FF 75 08 E8 ?? ?? ?? ?? 8B 04 85 ?? ?? ?? ?? 83 C4");
    ++totalCount;
    if (g_addr.fn_get_equip_script) {
        const auto* p = reinterpret_cast<const uint8_t*>(g_addr.fn_get_equip_script);
        if (p[11] == 0x8B && p[12] == 0x04 && p[13] == 0x85) {
            uint32_t tblAddr = 0;
            std::memcpy(&tblAddr, p + 14, sizeof(uint32_t));
            g_addr.g_equipscripts = static_cast<uintptr_t>(tblAddr);
            if (g_addr.g_equipscripts) ++okCount;
        }
        if (!g_addr.g_equipscripts && logFn) logFn("[Addr] MISS g_equipscripts via fn_get_equip_script+14");
    }
    resolveAOB("fn_equip_name_to_id", g_addr.fn_equip_name_to_id, 0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 08 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 83 3D");
    resolveAOB("fn_create_widget",    g_addr.fn_create_widget,    0, "55 8B EC 53 56 57 8B F9 8D 8F F0 04 00 00 E8 ?? ?? ?? ?? 85");
    resolveAOB("fn_apply_style",      g_addr.fn_apply_style,      0, "55 8B EC 8B 55 08 8B 81 10 01 00 00 09 51 14 85 C0 74 08 85");
    resolveAOB("fn_tab_setfont",      g_addr.fn_tab_setfont,      0, "55 8B EC 81 EC 04 08 00 00 8B 45 08 56 8B 00 8B F1 89 86 D4");
    resolveAOB("fn_tab_settitle",     g_addr.fn_tab_settitle,     0, "55 8B EC 56 57 FF 75 08 8B F1 8D 8E CC 02 00 00 E8 ?? ?? ??");
    // Derive fn_cstr_assign directly from fn_tab_settitle + 34 (E8 rel32)
    ++totalCount;
    if (g_addr.fn_tab_settitle) {
        g_addr.fn_cstr_assign = FollowRel32(g_addr.fn_tab_settitle + 34);
        if (g_addr.fn_cstr_assign) ++okCount;
        else if (logFn) logFn("[Addr] MISS fn_cstr_assign via tab_settitle+34");
    }
    resolveAOB("fn_set_width",        g_addr.fn_set_width,        0, "55 8B EC F3 0F 10 45 08 0F 2E 81 D0 00 00 00 9F F6 C4 44 7B");
    resolveAOB("fn_set_height",       g_addr.fn_set_height,       0, "55 8B EC F3 0F 10 45 08 0F 2E 81 D4 00 00 00 9F F6 C4 44 7B");
    resolveAOB("fn_tab_opentab",      g_addr.fn_tab_opentab,      0, "55 8B EC 83 E4 F8 83 EC 0C 53 56 57 8B F9 33 F6 8B 87 10 01");
    resolveAOB("fn_tab_closetab",     g_addr.fn_tab_closetab,     0, "55 8B EC 51 53 56 8B F1 57 8B 86 08 03 00 00 8B BE 10 01 00");
    resolveAOB("fn_wp_set_craftmode", g_addr.fn_wp_set_craftmode, 0, "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 56 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8A 45 08 88 86");
    resolveAOB("fn_local_team",       g_addr.fn_local_team,       0, "A1 ?? ?? ?? ?? 83 F8 FF 75 0E 8B 0D ?? ?? ?? ?? 85 C9 0F 85");
    resolveAOB("fn_equip_displayname",g_addr.fn_equip_displayname,0, "55 8B EC 81 EC 04 08 00 00 56 E8 ?? ?? ?? ?? 84 C0 74 42 A1");
    if (g_addr.fn_equip_displayname) {
        g_addr.cs_equip_displayname_all = FindAllE8Callers(text, g_addr.fn_equip_displayname);
    }
    resolveAOB("fn_equip_promptkey",  g_addr.fn_equip_promptkey,  0, "55 8B EC 56 57 8B 7D 0C C6 07 00 C7 87 00 08 00 00 00 00 00");
    if (g_addr.fn_equip_promptkey) {
        g_addr.cs_equip_promptkey_all = FindAllE8Callers(text, g_addr.fn_equip_promptkey);
    }
    // Derive g_equiptable from PUSH [EAX*4 + g_EquipTable] (FF 34 85 xx xx xx xx) inside fn_equip_promptkey
    ++totalCount;
    if (g_addr.fn_equip_promptkey) {
        const auto* p = reinterpret_cast<const uint8_t*>(g_addr.fn_equip_promptkey);
        for (size_t i = 0x50; i + 7 <= 0xE0; ++i) {
            if (p[i] == 0xFF && p[i + 1] == 0x34 && p[i + 2] == 0x85) {
                uint32_t tblAddr = 0;
                std::memcpy(&tblAddr, p + i + 3, sizeof(uint32_t));
                g_addr.g_equiptable = static_cast<uintptr_t>(tblAddr);
                if (g_addr.g_equiptable) ++okCount;
                break;
            }
        }
        if (!g_addr.g_equiptable && logFn) logFn("[Addr] MISS g_equiptable via fn_equip_promptkey");
    }

    // --- 11. Weapon Fusion Phase 2 (Worm tracking & Overhead HUD) ---
    resolveGlobal("g_wormman",                g_addr.g_wormman,                2, "8B 0D ?? ?? ?? ?? 33 F6 85 C9 74 09 6A FF E8 ?? ?? ?? ?? 8B F0");
    resolveAOB   ("fn_wormman_get_current",   g_addr.fn_wormman_get_current,   0, "55 8B EC 8B 41 30 85 C0 78 2D 83 F8 30 73 28 8B 55 08 83 FA FF 74 18 83");
    resolveAOB   ("fn_wormman_get_by_handle", g_addr.fn_wormman_get_by_handle, 0, "55 8B EC 8B 45 08 3B 41 2C 72 06 33 C0 5D C2 08 00 8B 55 0C 83 FA FF 74");
    resolveAOB   ("fn_xgraph_set_scale",      g_addr.fn_xgraph_set_scale,      0, "55 8B EC 56 68 E7 00 00 00 68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B");
    {
        uintptr_t hudAnchor = 0;
        resolveCallsite("fn_get_rendermgr", hudAnchor, g_addr.fn_get_rendermgr, 0, "E8 ?? ?? ?? ?? 8B 08 50 FF 51 1C 8B 0D ?? ?? ?? ?? 8B F0 E8");
        ++totalCount;
        if (hudAnchor) {
            uint32_t hudManAddr = 0;
            std::memcpy(&hudManAddr, reinterpret_cast<const uint8_t*>(hudAnchor + 13), sizeof(uint32_t));
            g_addr.g_wormhudman = static_cast<uintptr_t>(hudManAddr);
            if (g_addr.g_wormhudman) ++okCount;
        }
        if (!g_addr.g_wormhudman && logFn) logFn("[Addr] MISS g_wormhudman via fn_get_rendermgr anchor");
    }
    {
        uintptr_t w2hAnchor = 0;
        resolveCallsite("fn_world_to_hud", w2hAnchor, g_addr.fn_world_to_hud, 17, "89 46 58 83 7E 58 00 74 4F 8D 46 38 50 8D 45 F4 50 E8 ?? ?? ?? ??");
    }
    resolveAOB("fn_hud_begin_list",  g_addr.fn_hud_begin_list,  0, "55 8B EC 56 FF 75 08 8B F1 E8 ?? ?? ?? ?? 8A 45 0C 6A 00 8D 8E D4 06 00 00");
    resolveAOB("fn_hud_end_list",    g_addr.fn_hud_end_list,    0, "55 8B EC 81 EC E8 00 00 00 57 8B F9 89 BD 68 FF FF FF 8B 8F");
    resolveAOB("fn_hud_submit_list", g_addr.fn_hud_submit_list, 0, "55 8B EC 53 8B 5D 18 56 8B F1 85 DB 75 08 5E 33 C0 5B 5D C2 14 00 57 6A");
    resolveAOB("fn_hud_alloc_quad",  g_addr.fn_hud_alloc_quad,  0, "55 8B EC 8B 55 08 53 57 8B D9 8D 3C 52 8B 4B 08 C1 E7 05 03 F9 80 BB D9");
    {
        uintptr_t fontAnchor = 0;
        resolveCallsite("fn_get_fontmgr", fontAnchor, g_addr.fn_get_fontmgr, 7, "6A 14 68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B F0");
        ++totalCount;
        if (fontAnchor) {
            g_addr.fn_get_font = FollowRel32(fontAnchor + 7);
            if (g_addr.fn_get_font) ++okCount;
        }
        if (!g_addr.fn_get_font && logFn) logFn("[Addr] MISS fn_get_font via fontAnchor+7");
    }
    {
        uintptr_t xfindAnchor = 0;
        resolveCallsite("fn_create_xom_obj", xfindAnchor, g_addr.fn_create_xom_obj, 5,
                        "68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D8 83 C4 04 89 5D F0 85 DB 74 06 8B 0B 53 FF 51 08 C7 45 FC 00 00 00 00 8B 03 68 ?? ?? ?? ?? 53 FF 50 2C");
        ++totalCount;
        if (xfindAnchor) {
            uint32_t clsAddr = 0;
            std::memcpy(&clsAddr, reinterpret_cast<const uint8_t*>(xfindAnchor - 4), sizeof(uint32_t));
            g_addr.g_xfindbyname_cls = static_cast<uintptr_t>(clsAddr);
            if (g_addr.g_xfindbyname_cls) ++okCount;
        }
        if (!g_addr.g_xfindbyname_cls && logFn) logFn("[Addr] MISS g_xfindbyname_cls via xfindAnchor-4");
    }
    resolveAOB("fn_ani_load", g_addr.fn_ani_load, 0,
               "55 8B EC 83 EC 08 56 FF 75 FB 8B F1 8D 45 FF 50 FF B6 F0 02 00 00 FF B6");
    resolveAOB("fn_ani_play", g_addr.fn_ani_play, 0,
               "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 56 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 45 08 85 C0 74 5E 80 38 00 74 59");

    // --- Core Extended Scheme (RubberWorm: PhysicsMan::c_pMainInstance + SchemeMan::g_TemporaryScheme) ---
    resolveGlobal("g_physicsman", g_addr.g_physicsman, 12,
                  "?? ?? ?? ?? 33 C9 3B F0 0F 44 C1 A3 ?? ?? ?? ?? 88 4D FC 68 ?? ?? ?? ?? 6A 1A 6A 04 8D 86 28 97 00 00 50 E8 ?? ?? ?? ?? C7 45 FC FF FF FF FF 8B CE E8 ?? ?? ?? ?? 8B 4D");
    resolveGlobal("g_temporary_scheme", g_addr.g_temporary_scheme, 12,
                  "00 00 00 00 59 5E 5B 8B E5 5D C3 68 ?? ?? ?? ?? 8D 4C 24 18");

    // --- Core Local Lobby Freedom (Empty Lobby + AI-vs-AI Spectator / Solo Start) ---
    resolveAOB("patch_lobby_auto_add_p1",  g_addr.patch_lobby_auto_add_p1,  12,
               "00 74 01 41 83 C0 18 4A 75 F4 85 C9 0F 85 D0 00 00 00 8D 45");
    resolveAOB("patch_lobby_min_teams",    g_addr.patch_lobby_min_teams,     8,
               "CE E8 ?? ?? ?? ?? 8B F0 83 FE 01 77 07 C6 44 24 17 00 EB 0F");
    if (g_addr.patch_lobby_min_teams) {
        g_addr.cs_lobby_start_getnum   = g_addr.patch_lobby_min_teams - 7;
        g_addr.fn_netsetup_getnum_orig = FollowRel32(g_addr.cs_lobby_start_getnum);
    }
    resolveAOB("patch_lobby_alliance_jnz", g_addr.patch_lobby_alliance_jnz, 12,
               "83 F9 FF 74 09 39 8C 94 80 00 00 00 75 1E 40 3B C6 72 E6 42");
    resolveAOB("patch_avatar_slot0_fb",    g_addr.patch_avatar_slot0_fb,     8,
               "02 8B 7D 08 66 89 45 CE B8 8D 00 00 00 89 4D D0 66 89 45 CC");
    resolveAOB("patch_avatar_force_worm",  g_addr.patch_avatar_force_worm,   0,
               "0F B7 41 02 66 3B 05 ?? ?? ?? ?? 75 38 8B C3 50 89 45 D0 E8 ?? ?? ?? ?? 83 C4 04 3C 01 75 26 8B C3 8B 44 85 D4 89 07");
    if (g_addr.patch_avatar_force_worm) {
        g_addr.fn_is_team_ai = FollowRel32(g_addr.patch_avatar_force_worm + 19);
    }
    {
        uintptr_t wpOpenAnchor = 0;
        resolveAOB("wp_open_user_team_anchor", wpOpenAnchor, 0,
                   "FF 35 ?? ?? ?? ?? B3 01 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 83 C4 04 8B F0 E8 ?? ?? ?? ?? 8B F8");
        totalCount += 2;
        if (wpOpenAnchor && *reinterpret_cast<const uint8_t*>(wpOpenAnchor + 8) == 0xE8) {
            g_addr.cs_wp_get_user_team      = wpOpenAnchor + 8;
            g_addr.fn_wp_get_user_team_orig = FollowRel32(g_addr.cs_wp_get_user_team);
            if (g_addr.fn_wp_get_user_team_orig) ++okCount;
            // g_uTeamOpenedWeaponPanel: first `A1 <addr> 3B C6` (MOV EAX,[g]; CMP EAX,ESI) after the call (GOG anchor+0x1F)
            {
                const auto* q = reinterpret_cast<const uint8_t*>(wpOpenAnchor);
                for (size_t i = 13; i + 7 <= 0x50; ++i) {
                    if (q[i] == 0xA1 && q[i + 5] == 0x3B && q[i + 6] == 0xC6) {
                        uint32_t gAddr = 0;
                        std::memcpy(&gAddr, q + i + 1, sizeof(uint32_t));
                        g_addr.g_wp_opened_team = static_cast<uintptr_t>(gAddr);
                        break;
                    }
                }
                if (!g_addr.g_wp_opened_team && logFn) logFn("[Addr] MISS g_wp_opened_team via wp_open_user_team_anchor");
            }
            // Scan forward for HudScene weapon-panel open gate globals
            {
                const auto* q = reinterpret_cast<const uint8_t*>(wpOpenAnchor);
                auto rd = [&](ptrdiff_t off) { uint32_t v = 0; std::memcpy(&v, q + off, 4); return static_cast<uintptr_t>(v); };
                for (ptrdiff_t i = -0x140; i < 0; ++i) {
                    if (q[i] == 0x83 && q[i+1] == 0x3D && q[i+6] == 0x19 && q[i+7] == 0x0F && q[i+8] == 0x85) g_addr.dg_last_cmd = rd(i + 2);
                    if (q[i] == 0x8B && q[i+1] == 0x15 && q[i+6] == 0x85 && q[i+7] == 0xD2) g_addr.dg_hud_state = rd(i + 2);
                    if (q[i] == 0xA1 && q[i+5] == 0x8B && q[i+6] == 0x80 && q[i+7] == 0x20 && q[i+8] == 0x03) g_addr.dg_wp_frame = rd(i + 1);
                    if (q[i] == 0xB9 && q[i+5] == 0xE8 && q[i+10] == 0x84 && q[i+11] == 0xC0) { g_addr.dg_gate_obj = rd(i + 1); g_addr.fn_dg_gate = FollowRel32(wpOpenAnchor + i + 5); }
                    if (q[i] == 0xE8 && q[i+5] == 0x80 && q[i+6] == 0x78 && q[i+7] == 0x3F) g_addr.fn_dg_flagobj = FollowRel32(wpOpenAnchor + i);
                }
            }
            // Scan forward slightly for: 8B 0D <g_netman> 85 C9 74 09 E8 <fn_is_online>
            const auto* p = reinterpret_cast<const uint8_t*>(wpOpenAnchor);
            for (size_t i = 30; i + 16 <= 120; ++i) {
                if (p[i] == 0x8B && p[i + 1] == 0x0D && p[i + 6] == 0x85 && p[i + 7] == 0xC9 &&
                    p[i + 8] == 0x74 && p[i + 9] == 0x09 && p[i + 10] == 0xE8) {
                    uint32_t netAddr = 0;
                    std::memcpy(&netAddr, p + i + 2, sizeof(uint32_t));
                    g_addr.g_netman     = static_cast<uintptr_t>(netAddr);
                    g_addr.fn_is_online = FollowRel32(wpOpenAnchor + i + 10);
                    if (g_addr.g_netman && g_addr.fn_is_online) ++okCount;
                    break;
                }
            }
        }
    }

    // --- Core Solo Sandbox ---
    resolveGlobal("g_logic_dt", g_addr.g_logic_dt, 12,
                  "C7 86 30 02 00 00 00 00 00 00 D9 05 ?? ?? ?? ?? 5E 5D C2 08");
    resolveCallsite("cs_wormselect_start", g_addr.cs_wormselect_start, g_addr.fn_wormselect_en_orig, 12,
                    "?? ?? 8B F8 E8 ?? ?? ?? ?? 57 8B D8 E8 ?? ?? ?? ?? 83 C4 04 84 C0");
    resolveGlobal("dg_input_mgr", g_addr.dg_input_mgr, 1,
                  "A1 ?? ?? ?? ?? 8A 80 08 51 00 00 84 C0");
    {
        uintptr_t unusedFn = 0;
        resolveCallsite("cs_wormselect_upd", g_addr.cs_wormselect_upd, unusedFn, 10,
                        "8B CF E8 ?? ?? ?? ?? 8B D8 53 E8 ?? ?? ?? ?? 83 C4 04 84 C0");
        if (!g_addr.fn_wormselect_en_orig && unusedFn) g_addr.fn_wormselect_en_orig = unusedFn;
    }
    resolveCallsite("cs_start_crafting", g_addr.cs_start_crafting, g_addr.fn_start_crafting_orig, 10,
                    "00 00 57 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B 86 38 13 00");
    resolveAOB("fn_crafttask_complete", g_addr.fn_crafttask_complete, 0,
               "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 40 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8D");
    {
        uintptr_t csDis = 0, fnDis = 0;
        resolveCallsite("fn_get_disable_weapons_end_turn", csDis, fnDis, 12,
                        "?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C4 0C E8 ?? ?? ?? ?? BF 04 00 00 00 84 C0");
        ++totalCount;
        if (fnDis) {
            const auto* p = reinterpret_cast<const uint8_t*>(fnDis);
            for (size_t i = 0; i + 5 <= 24; ++i) {
                if (p[i] == 0xA0) { // MOV AL, [imm32]
                    uint32_t gAddr = 0;
                    std::memcpy(&gAddr, p + i + 1, sizeof(uint32_t));
                    g_addr.g_disable_weapons_end_turn = static_cast<uintptr_t>(gAddr);
                    ++okCount;
                    break;
                }
            }
        }
        if (!g_addr.g_disable_weapons_end_turn && logFn) {
            logFn("[Addr] MISS g_disable_weapons_end_turn via fn_get_disable_weapons_end_turn");
        }
    }

    // --- Core Extended Scheme: Worm Walk Speed ---
    resolveCallsite("cs_worm_walk_controls", g_addr.cs_worm_walk_controls, g_addr.fn_worm_walk_controls_orig, 10,
                    "45 08 51 8B CF F3 0F 11 04 24 E8 ?? ?? ?? ?? 8B 07 8B CF 8B");

    // --- Smart AI Overhaul ---
    resolveAOB("fn_aiman_check_timeout", g_addr.fn_aiman_check_timeout, 0,
               "56 8B B1 ?? ?? ?? 00 57 8B B9 ?? ?? ?? 00 8B D7 83 C2 01 8B C6 83 D0 00");
    {
        uintptr_t target1 = 0, target2 = 0;
        resolveCallsite("cs_aisearch_timeout_1", g_addr.cs_aisearch_timeout_1, target1, 12,
                        "5D C2 08 00 8B 0D ?? ?? ?? ?? 6A 58 E8 ?? ?? ?? ?? 84 C0 75 6C");
        resolveCallsite("cs_aisearch_timeout_2", g_addr.cs_aisearch_timeout_2, target2, 12,
                        "84 C0 75 1C 8B 0D ?? ?? ?? ?? 6A 58 E8 ?? ?? ?? ?? 84 C0 74 9F");
        if (!g_addr.fn_aiman_check_timeout && target1) g_addr.fn_aiman_check_timeout = target1;
    }
    resolveCallsite("cs_aishotman_parse_char", g_addr.cs_aishotman_parse_char, g_addr.fn_aishotman_parse_char_orig, 10,
                    "0E 8B CF C7 47 0C 00 00 00 00 E8 ?? ?? ?? ?? 89 BF 34 14 00");
    resolveCallsite("cs_ainodeman_parse_char", g_addr.cs_ainodeman_parse_char, g_addr.fn_ainodeman_parse_char_orig, 10,
                    "C7 83 FC B2 04 00 00 00 80 BF E8 ?? ?? ?? ?? 33 C0 8D BB 90");
    resolveCallsite("cs_aishotman_choose_shot", g_addr.cs_aishotman_choose_shot, g_addr.fn_aishotman_choose_shot_orig, 10,
                    "?? ?? ?? 50 8D 8F B0 BC 04 00 E8 ?? ?? ?? ?? 6A 01 8D 4F 04");
    resolveCallsite("cs_aishotman_perform_crafting", g_addr.cs_aishotman_perform_crafting, g_addr.fn_aishotman_perform_crafting_orig, 10,
                    "CF FF 90 F8 00 00 00 50 8B CE E8 ?? ?? ?? ?? 8B 0D ?? ?? ??");
    {
        uintptr_t unusedCs = 0;
        resolveCallsite("fn_craftingman_get", unusedCs, g_addr.fn_craftingman_get, 7,
                        "BE 27 00 00 00 56 57 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 85 C0 0F 85");
        resolveCallsite("fn_craftingman_can_dismantle", unusedCs, g_addr.fn_craftingman_can_dismantle, 14,
                        "BE 27 00 00 00 56 57 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 85 C0 0F 85");
        resolveCallsite("fn_craftingman_start_dismantle", unusedCs, g_addr.fn_craftingman_start_dismantle, 11,
                        "6A 00 56 57 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B 7D B0 80 3F 00");
    }
    {
        uintptr_t target1 = 0, target2 = 0;
        resolveCallsite("cs_aiequip_build_1", g_addr.cs_aiequip_build_1, target1, 17,
                        "8D 8F B0 BC 04 00 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 4D F4 64 89 0D 00 00 00");
        resolveCallsite("cs_aiequip_build_2", g_addr.cs_aiequip_build_2, target2, 11,
                        "85 59 FF FF FF 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? E9 53 FF FF FF 68");
        g_addr.fn_aiequip_build_orig = target1 ? target1 : target2;
    }
    {
        uintptr_t t1 = 0, t2 = 0, t3 = 0;
        resolveCallsite("cs_ai_craft_en_1", g_addr.cs_ai_craft_en_1, t1, 10,
                        "7D 08 57 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 84 C0 0F 84 F6");
        resolveCallsite("cs_ai_craft_en_2", g_addr.cs_ai_craft_en_2, t2, 10,
                        "8B D8 53 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 84 C0 75 1B 8B");
        resolveCallsite("cs_ai_craft_en_3", g_addr.cs_ai_craft_en_3, t3, 10,
                        "DD FF 50 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 84 C0 0F 84 EC");
        g_addr.fn_ai_craft_en_orig = t1 ? t1 : (t2 ? t2 : t3);
    }
    resolveAOB("fn_equip_is_usable", g_addr.fn_equip_is_usable, 0,
               "55 8B EC 51 53 8B 5D 0C 57 8B F9 53 89 7D FC E8 ?? ?? ?? ??");

    // --- Controls Fix & Mouse Keybindings ---
    resolveAOB("fn_inputsys_get_device", g_addr.fn_inputsys_get_device, 0,
               "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 33 F6");
    {
        uintptr_t anchor = 0;
        resolveAOB("kbd_device_ctor_anchor", anchor, 0,
                   "6A 14 E8 ?? ?? ?? ?? 83 C4 34 89 45 EC C6 45 FC 02 85 C0 74");
        totalCount += 2;
        if (anchor && *reinterpret_cast<const uint8_t*>(anchor - 5) == 0xE8 &&
            *reinterpret_cast<const uint8_t*>(anchor + 24) == 0xE8) {
            g_addr.fn_datum_add_action      = FollowRel32(anchor - 5);
            g_addr.cs_kbd_device_ctor       = anchor + 24;
            g_addr.fn_inputdevice_ctor_orig = FollowRel32(anchor + 24);
            if (g_addr.fn_datum_add_action) ++okCount;
            if (g_addr.fn_inputdevice_ctor_orig) ++okCount;
        } else if (logFn) {
            logFn("[Addr] MISS cs_kbd_device_ctor / fn_datum_add_action around anchor=0x%08lX", (unsigned long)anchor);
        }
    }
    {
        uintptr_t regCtrlTypes = 0;
        resolveAOB("reg_list_control_types", regCtrlTypes, 0,
                   "6A 00 68 5C 02 E2 2E 68 ?? ?? ?? ?? 8B CE E8");
        ++totalCount;
        if (regCtrlTypes) {
            uint32_t fn = 0;
            std::memcpy(&fn, reinterpret_cast<const uint8_t*>(regCtrlTypes + 8), sizeof(uint32_t));
            g_addr.fn_nds_list_control_types = static_cast<uintptr_t>(fn);
            if (g_addr.fn_nds_list_control_types) ++okCount;
        }
    }
    {
        uintptr_t regBindName = 0;
        resolveAOB("reg_binding_name", regBindName, 0,
                   "6A 00 68 5F 02 E2 2E 68 ?? ?? ?? ?? 8B CE E8");
        ++totalCount;
        if (regBindName) {
            g_addr.patch_reg_binding_name_imm = regBindName + 8;
            uint32_t fn = 0;
            std::memcpy(&fn, reinterpret_cast<const uint8_t*>(regBindName + 8), sizeof(uint32_t));
            g_addr.fn_nds_binding_name_orig = static_cast<uintptr_t>(fn);
            if (g_addr.fn_nds_binding_name_orig) ++okCount;
        }
    }

    g_addr.resolved = (okCount > 0);
    if (logFn) {
        logFn("[Addr] Resolved %d/%d symbols (build=%s, base=0x%08lX, platCallers=%u, craftCallers=%u)",
              okCount, totalCount,
              g_addr.isSteamBuild ? "STEAM" : "GOG",
              (unsigned long)g_addr.imageBase,
              (unsigned)g_addr.cs_parse_platform_all.size(),
              (unsigned)g_addr.cs_match_craft_all.size());
    }
    return okCount == totalCount;
}

const GameAddresses& Get() {
    return g_addr;
}

} // namespace projectwmd::addr
