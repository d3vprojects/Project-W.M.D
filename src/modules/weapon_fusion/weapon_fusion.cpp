#include "modules/weapon_fusion/weapon_fusion.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/mod_registry.h"
#include "modules/wild_modes/wild_modes.h"
#include "modules/wild_modes/wild_modes.h"
#include "core/texture_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <windows.h>

namespace projectwmd {
namespace weapon_fusion {

namespace {

// ============================================================================
// Ghidra-Verified Addresses & VTables (Win32 x86, base 0x00400000)
// ============================================================================

#define ADDR_TEAMMAN_SINGLETON    (projectwmd::addr::Get().g_teamman)
#define ADDR_TURNSTATS_SINGLETON  (projectwmd::addr::Get().g_turnstats)
#define ADDR_PAYLOADMAN_SINGLETON (projectwmd::addr::Get().g_payloadman)
#define ADDR_GADGETMAN_SINGLETON  (projectwmd::addr::Get().g_gadgetman)
#define ADDR_XOR_KEY              (projectwmd::addr::Get().g_xor_key)

#define ADDR_SPAWNDESC_INIT_FN    (projectwmd::addr::Get().fn_spawndesc_init)
#define ADDR_SPAWN_PAYLOAD_FN     (projectwmd::addr::Get().fn_spawn_payload)
#define ADDR_GET_EQUIP_SCRIPT_FN  (projectwmd::addr::Get().fn_get_equip_script)
#define ADDR_EQUIP_NAME_TO_ID_FN  (projectwmd::addr::Get().fn_equip_name_to_id)
#define ADDR_EQUIP_TABLE          (projectwmd::addr::Get().g_equiptable)
#define ADDR_EQUIP_SCRIPTS        (projectwmd::addr::Get().g_equipscripts)
constexpr int32_t kPayload_Bazooka          = 1;
constexpr int32_t kPayload_Grenade          = 2;
constexpr int32_t kPayload_HolyHandGrenade  = 3;
constexpr int32_t kPayload_ClusterBomb      = 4;
constexpr int32_t kPayload_ClusterFragment  = 5;
constexpr int32_t kPayload_BananaBomb       = 6;
constexpr int32_t kPayload_BananaFragment   = 7;
constexpr int32_t kPayload_Mortar           = 8;
constexpr int32_t kPayload_MortarFragment   = 9;
constexpr int32_t kPayload_Dynamite         = 10;
constexpr int32_t kPayload_Sheep            = 11;
constexpr int32_t kPayload_OldLady          = 13;
constexpr int32_t kPayload_AirStrike        = 16;
constexpr int32_t kPayload_HomingMissile    = 17;
constexpr int32_t kPayload_Donkey           = 18;
constexpr int32_t kPayload_Mine             = 19;
constexpr int32_t kPayload_OilFire          = 22;
constexpr int32_t kPayload_BunkerBuster     = 23;
constexpr int32_t kPayload_Armageddon       = 24;
constexpr int32_t kPayload_SentryGun        = 25;
constexpr int32_t kPayload_UnwantedPresent  = 26;
constexpr int32_t kPayload_CarpetBomb       = 27;
constexpr int32_t kPayload_DodgyPhoneBatt   = 30;
constexpr int32_t kPayload_StickyGrenade    = 53;
constexpr int32_t kPayload_W1RocketFire     = 77;

#define ADDR_CREATE_WIDGET_FN     (projectwmd::addr::Get().fn_create_widget)
#define ADDR_TAB_TYPETAG          (projectwmd::addr::Get().g_tab_typetag)
#define ADDR_CSTR_ASSIGN_FN       (projectwmd::addr::Get().fn_cstr_assign)
#define ADDR_APPLY_STYLE_FN       (projectwmd::addr::Get().fn_apply_style)
#define ADDR_TAB_SETFONT_FN       (projectwmd::addr::Get().fn_tab_setfont)
#define ADDR_TAB_SETTITLE_FN      (projectwmd::addr::Get().fn_tab_settitle)
#define ADDR_SET_WIDTH_FN         (projectwmd::addr::Get().fn_set_width)
#define ADDR_SET_HEIGHT_FN        (projectwmd::addr::Get().fn_set_height)
#define ADDR_TAB_OPENTAB_FN       (projectwmd::addr::Get().fn_tab_opentab)
#define ADDR_TAB_CLOSETAB_FN      (projectwmd::addr::Get().fn_tab_closetab)
#define ADDR_WP_SET_CRAFTMODE_FN  (projectwmd::addr::Get().fn_wp_set_craftmode)
#define ADDR_LOCAL_TEAM_FN        (projectwmd::addr::Get().fn_local_team)
#define ADDR_EQUIP_DISPLAYNAME    (projectwmd::addr::Get().fn_equip_displayname)
#define ADDR_EQUIP_PROMPTKEY      (projectwmd::addr::Get().fn_equip_promptkey)

#define ADDR_VT_WP_FRAME_TICK     (projectwmd::addr::Get().vt_wp_frame_tick)
#define ADDR_WP_FRAME_TICK_ORIG   (projectwmd::addr::Get().fn_wp_frame_tick_orig)
#define ADDR_VT_WP_CELL_TICK      (projectwmd::addr::Get().vt_wp_cell_tick)
#define ADDR_WP_CELL_TICK_ORIG    (projectwmd::addr::Get().fn_wp_cell_tick_orig)
#define ADDR_VT_WP_CELL_INPUT     (projectwmd::addr::Get().vt_wp_cell_input)
#define ADDR_WP_CELL_INPUT_ORIG   (projectwmd::addr::Get().fn_wp_cell_input_orig)
#define ADDR_VT_GOLDENBAZ_EXPL    (projectwmd::addr::Get().vt_goldenbaz_expl)
#define ADDR_GOLDENBAZ_EXPL_ORIG  (projectwmd::addr::Get().fn_goldenbaz_expl_orig)
#define ADDR_VT_BAZOOKA_EXPL      (projectwmd::addr::Get().vt_bazooka_expl)
#define ADDR_BAZOOKA_EXPL_ORIG    (projectwmd::addr::Get().fn_bazooka_expl_orig)
#define ADDR_VT_GRENADE_EXPL      (projectwmd::addr::Get().vt_grenade_expl)
#define ADDR_GRENADE_EXPL_ORIG    (projectwmd::addr::Get().fn_grenade_expl_orig)
#define ADDR_VT_HOMING_EXPL       (projectwmd::addr::Get().vt_homing_expl)
#define ADDR_HOMING_EXPL_ORIG     (projectwmd::addr::Get().fn_homing_expl_orig)
#define ADDR_VT_BOMBDROP_UPD      (projectwmd::addr::Get().vt_bombdrop_upd)
#define ADDR_BOMBDROP_UPD_ORIG    (projectwmd::addr::Get().fn_bombdrop_upd_orig)

// Phase 2: Worm tracking, Overhead HUD, Texture upload
#define ADDR_TEX_TYPE_TAG         (projectwmd::addr::Get().g_tex_type_tag)
#define ADDR_GET_RESMGR_FN        (projectwmd::addr::Get().fn_get_resmgr)
#define ADDR_CREATE_RES_FN        (projectwmd::addr::Get().fn_create_res)
#define ADDR_UPLOAD_RGBA_FN       (projectwmd::addr::Get().fn_upload_rgba)
#define ADDR_CREATE_PRELOAD_TEX   (projectwmd::addr::Get().fn_create_preloaded_tex)
#define ADDR_WORM_MAN_SINGLETON   (projectwmd::addr::Get().g_wormman)
#define ADDR_WORM_GET_CURRENT_FN  (projectwmd::addr::Get().fn_wormman_get_current)
#define ADDR_WORM_GET_BY_HDL_FN   (projectwmd::addr::Get().fn_wormman_get_by_handle)
#define ADDR_WORMHUDMAN_SINGLETON (projectwmd::addr::Get().g_wormhudman)
#define ADDR_GET_RENDERMGR_FN     (projectwmd::addr::Get().fn_get_rendermgr)
#define ADDR_WORLD_TO_HUD_FN      (projectwmd::addr::Get().fn_world_to_hud)
#define ADDR_HUD_BEGIN_LIST_FN    (projectwmd::addr::Get().fn_hud_begin_list)
#define ADDR_HUD_END_LIST_FN      (projectwmd::addr::Get().fn_hud_end_list)
#define ADDR_HUD_SUBMIT_LIST_FN   (projectwmd::addr::Get().fn_hud_submit_list)
#define ADDR_HUD_ALLOC_QUAD_FN    (projectwmd::addr::Get().fn_hud_alloc_quad)
#define ADDR_GET_FONTMGR_FN       (projectwmd::addr::Get().fn_get_fontmgr)
#define ADDR_GET_FONT_FN          (projectwmd::addr::Get().fn_get_font)
#define ADDR_CREATE_XOM_OBJ_FN    (projectwmd::addr::Get().fn_create_xom_obj)
#define ADDR_XFINDBYNAME_CLS      (projectwmd::addr::Get().g_xfindbyname_cls)
#define ADDR_ANI_LOAD_FN          (projectwmd::addr::Get().fn_ani_load)
#define ADDR_ANI_PLAY_FN          (projectwmd::addr::Get().fn_ani_play)
#define ADDR_VT_WORMHUDPANEL_GFX  (projectwmd::addr::Get().vt_wormhudpanel_gfx)
#define ADDR_WORMHUDPANEL_GFX_ORIG (projectwmd::addr::Get().fn_wormhudpanel_gfx_orig)

// TeamData / TeamLogic layout (verified via 0x0070E040, 0x0070E480, 0x00711DC0)
constexpr size_t OFF_TM_TEAMDATA       = 0x6C;
constexpr size_t kDefaultTeamDataBytes = 0x698;
constexpr size_t kMaxTeamDataBytes     = 0x1000;
constexpr int    kMaxTeams             = 6;
constexpr int    kEquipCount           = 0x84;
constexpr size_t OFF_TD_AMMO_ARR       = 0x15D;
constexpr size_t OFF_TD_DELAY_ARR      = 0x1E1;
constexpr size_t OFF_TM_DIRTY_BASE     = 0x291C;

// Weapon IDs (verified in g_EquipTable 0x011E6160 / DWARF EquipEnum)
constexpr int WEP_BAZOOKA           = 0;
constexpr int WEP_GRENADE           = 1;
constexpr int WEP_CLUSTER_BOMB      = 2;
constexpr int WEP_BANANA_BOMB       = 3;
constexpr int WEP_HOLY_HAND_GRENADE = 4;
constexpr int WEP_SHOTGUN           = 5;
constexpr int WEP_UZI               = 6;
constexpr int WEP_SENTRY_GUN        = 9;
constexpr int WEP_FIRE_PUNCH        = 10;
constexpr int WEP_BASEBALL_BAT      = 11;
constexpr int WEP_PROD              = 12;
constexpr int WEP_DYNAMITE          = 15;
constexpr int WEP_MINE              = 16;
constexpr int WEP_SHEEP             = 17;
constexpr int WEP_SUPER_SHEEP       = 18;
constexpr int WEP_OLD_LADY          = 19;
constexpr int WEP_AIRSTRIKE         = 20;
constexpr int WEP_BUNKER_BUSTER     = 21;
constexpr int WEP_HOMING_MISSILE    = 22;
constexpr int WEP_DONKEY            = 23;
constexpr int WEP_ARMAGEDDON        = 24;
constexpr int WEP_SHEEP_ON_A_ROPE   = 30;
constexpr int WEP_CARPET_BOMB       = 31;
constexpr int WEP_DODGY_PHONE       = 32;
constexpr int WEP_UNWANTED_PRESENT  = 33;
constexpr int WEP_OMG_STRIKE        = 34;
constexpr int WEP_DRONE             = 35;
constexpr int WEP_W1_ROCKET         = 36;
constexpr int WEP_TASTY_WORM_LICK   = 37;
constexpr int WEP_WORM_STINGER      = 38;
constexpr int WEP_NOTHING           = 39;
constexpr int WEP_FRAG_BAZOOKA      = 40;
constexpr int WEP_SILVER_GRENADE    = 41;
constexpr int WEP_MORTAR            = 45;
constexpr int WEP_CLUSTER_FRAG      = 46;
constexpr int WEP_BANANA_FRAG       = 47;
constexpr int WEP_MORTAR_FRAG       = 48;
constexpr int WEP_W1_ROCKET_FIRE    = 50;
constexpr int WEP_OIL_FIRE          = 54;
constexpr int WEP_STICKY_GRENADE    = 90;

constexpr int RECIPE_FRAG_BAZOOKA     = 0;
constexpr int RECIPE_HOLY_AIRSTRIKE   = 1;
constexpr int RECIPE_HOLY_HOMING      = 2;
constexpr int RECIPE_GRN_CLUSTER      = 3;
constexpr int RECIPE_GRN_BANANA       = 4;
constexpr int RECIPE_GRN_HOLY         = 5;
constexpr int RECIPE_GRN_SHOTGUN      = 6;
constexpr int RECIPE_GRN_UZI          = 7;
constexpr int RECIPE_GRN_SENTRY       = 8;
constexpr int RECIPE_GRN_FIREPUNCH    = 9;
constexpr int RECIPE_GRN_BAT          = 10;
constexpr int RECIPE_GRN_PROD         = 11;
constexpr int RECIPE_GRN_DYNAMITE     = 12;
constexpr int RECIPE_GRN_MINE         = 13;
constexpr int RECIPE_GRN_SHEEP        = 14;
constexpr int RECIPE_GRN_SUPERSHEEP   = 15;
constexpr int RECIPE_GRN_OLDLADY      = 16;
constexpr int RECIPE_GRN_AIRSTRIKE    = 17;
constexpr int RECIPE_GRN_BUNKER       = 18;
constexpr int RECIPE_GRN_HOMING       = 19;
constexpr int RECIPE_GRN_DONKEY       = 20;
constexpr int RECIPE_GRN_ARMAGEDDON   = 21;
constexpr int RECIPE_GRN_SHEEPROPE    = 22;
constexpr int RECIPE_GRN_CARPET       = 23;
constexpr int RECIPE_GRN_PHONE        = 24;
constexpr int RECIPE_GRN_PRESENT      = 25;
constexpr int RECIPE_GRN_OMG          = 26;
constexpr int RECIPE_GRN_DRONE        = 27;
constexpr int RECIPE_GRN_W1ROCKET     = 28;
constexpr int RECIPE_GRN_LICK         = 29;
constexpr int RECIPE_GRN_STINGER      = 30;

using CreateWidgetFn = void* (__thiscall*)(void* scene, uint32_t typeTag, const uint32_t* pParentId, int layer);
using CStrAssignFn   = void (__thiscall*)(void* cstr, const char* text);
using ApplyStyleFn   = void (__thiscall*)(void* obj, uint32_t flags);
using TabSetFontFn   = void (__thiscall*)(void* tab, uint32_t* pFontResId);
using SetFloatFn     = void (__thiscall*)(void* obj, float val);
using SetTitleFn     = void (__thiscall*)(void* tab, const char* title, uint8_t loc);
using TabVoidFn      = void (__thiscall*)(void* tab);
using SetCraftModeFn = void (__thiscall*)(void* wpFrame, uint8_t mode);
using EquipNameFn    = const char* (__cdecl*)(int equipId);
using EquipPromptFn  = void (__cdecl*)(int equipId, char* outBuf);
using WpFrameTickFn  = void (__thiscall*)(void* wpFrame);
using WpCellTickFn   = void (__thiscall*)(void* cell);
using WpCellInputFn  = uint32_t (__thiscall*)(void* cell, uint8_t pressed, uint32_t a2, uint32_t a3);
using OnExplodeFn       = void (__thiscall*)(void* payload, float* hitPos);
using LogicUpdateFn     = float (__stdcall*)(void* obj, float dt);
using FmodLoadFn        = int (__stdcall*)(void* eventSys, const char* nameOrData, void* loadInfo, void** project);
using SpawnDescInitFn  = void* (__thiscall*)(void* desc, int32_t payloadType, const float posVel[4], int32_t netId);
using SpawnPayloadFn   = void* (__thiscall*)(void* payloadMan, void* desc);
using GetEquipScriptFn = void* (__cdecl*)(int32_t equipId);
using EquipNameToIdFn  = int (__cdecl*)(const char* name);
using WormGetCurrentFn = void* (__thiscall*)(void* wormMan, int teamFilter);
using WormGetByHdlFn   = void* (__thiscall*)(void* wormMan, uint32_t handle, int teamFilter);
using GetRenderMgrFn   = void* (__cdecl*)();
using WorldToHudFn     = float* (__cdecl*)(float* outHudPos, const float* worldPos);
using HudBeginListFn   = uint8_t (__thiscall*)(void* draw2d, uint32_t existingList, uint8_t flag);
using HudEndListFn     = uint32_t (__thiscall*)(void* draw2d);
using HudSubmitListFn  = uint8_t (__thiscall*)(void* draw2d, uint32_t layer, uint32_t depth, float x, float y, uint32_t listHdl);
using HudAllocQuadFn   = uint8_t* (__thiscall*)(void* draw2d, uint32_t layer, uint32_t flag);
using GetFontMgrFn     = void* (__cdecl*)();
using GetFontFn        = void* (__thiscall*)(void* fontMgr, const char* fontName, uint32_t size);
using WormHudGfxFn     = float (__stdcall*)(void* panel, float dt);
using GetResMgrFn      = void* (__cdecl*)();
using CreateResFn      = void* (__thiscall*)(void* resMgr, uint32_t typeTag, int fixedIdx);
using UploadRgbaFn     = uint8_t (__thiscall*)(void* cRM_Tex, const void* rgba, int w, int h, int bpp, const char* uniqueName);
using CreatePreloadFn  = void* (__cdecl*)(void* cRM_Tex);

const ModRegistry* g_mods  = nullptr;
LogFn              g_log   = nullptr;
ToastFn            g_toast = nullptr;

// Live Weapon Panel widget pointers (reset whenever wpFrame pointer changes)
void* g_wpFrame    = nullptr;
void* g_tabFusion  = nullptr;
void* g_btnFuse    = nullptr;
void* g_boxSlotA   = nullptr;
void* g_boxSlotB   = nullptr;
void* g_boxResult  = nullptr;
void* g_icoSlotA   = nullptr;
void* g_icoSlotB   = nullptr;
void* g_icoResult  = nullptr;
void* g_txtPlus    = nullptr;
void* g_txtArrow   = nullptr;
void* g_txtInfo    = nullptr;
void* g_slotGearAni[6]   = {};
bool  g_slotGearInit[6]  = {};
void* g_craftedCells[6]  = {};
uint32_t g_nativeGearResId = 0;
uint32_t g_slotBoxResId = 0;
float g_origIngY[4] = {};
bool  g_savedIngY   = false;

// ============================================================================
// Modular Fusion Recipe Registry (add new fusions here + attach behavior hook)
// ============================================================================
enum class DangerTier : uint8_t {
    Tier1_Safe      = 1, // 1 turn, safe (not cancelled on hit), no overhead alert
    Tier2_Dangerous = 2, // 2 turns, cancelled on >=10 dmg/death (refunds 1 weapon), amber overhead alert
    Tier3_Extreme   = 3, // 3 turns, cancelled on >=10 dmg/death (no refund), red overhead alert
};

constexpr int kMinCancelDamage = 10;

struct RgbaTint {
    bool  enabled;
    float r, g, b, a;
};

struct ExplodeSpawnRule {
    bool    enabled     = false;
    int32_t payloadType = 0;     // e.g. kPayload_Grenade (2), kPayload_HolyHandGrenade (3)
    int32_t scriptEquip = 0;     // equipId for GetEquipScript()
    int     count       = 1;     // number of child payloads spawned in a fan spread
    float   fuseSecs    = 3.0f;  // fuse time in seconds
    float   velX        = 2.5f;  // base horizontal velocity
    float   velY        = -14.0f;// initial upward pop (negative Y = up in physics space)
    float   spreadVelX  = 5.0f;  // horizontal fan step when count > 1
    int     maxTriggers = 1;     // how many OnExplode triggers per shot (e.g., 4 for Concrete Donkey bounces)
};

struct DropSwapRule {
    bool    enabled       = false;
    int32_t matchPayload  = 0;     // incoming payloadType to intercept in Hook_SpawnPayload
    int32_t newPayload    = 0;     // replacement payloadType
    int32_t scriptEquip   = 0;     // equipId for GetEquipScript()
    float   fuseSecs      = 3.0f;  // fuse time in seconds
    int     keepEveryNth  = 1;     // 2 = keep drops 0,2,4 (3 of 5); 1 = keep all
    int     maxDrops      = 0;     // 0 = unlimited
};

struct FusionRecipe {
    int              id;
    int              inputA;             // canonical equipId A (order-independent)
    int              inputB;             // canonical equipId B
    int              visualBaseEquip;    // base weapon whose normal gadgetType, payloadType, icon & script this fusion uses
    const char*      displayName;        // shown in Weapon Panel, HUD, and slot labels
    const char*      fuseBtnLabel;       // compact action label
    bool             useBrightCraftIcon; // true when dimmed state-2 icon is blank in g_EquipTable
    DangerTier       dangerTier;         // 1 = Safe (1T), 2 = Dangerous (2T), 3 = Extreme (3T)
    uint8_t          buildTurns;         // team turns required to complete fusion
    const char*      customIconPng;      // optional custom PNG weapon icon (panel + HUD + fusion preview)
    const char*      customPlanePng;     // optional custom PNG sprite for AirStrike bomber plane
    RgbaTint         gadgetTint;         // optional RGBA tint for preview icon / gadget
    RgbaTint         projectileTint;     // optional RGBA tint for spawned projectile
    ExplodeSpawnRule explodeSpawn;       // optional chained payload(s) spawned on impact/explosion
    DropSwapRule     dropSwap;           // optional drop-payload swap (AirStrike / CarpetBomb / Armageddon)
};

static constexpr RgbaTint         kNoTint  = { false, 1.0f, 1.0f, 1.0f, 1.0f };
static constexpr ExplodeSpawnRule kNoExpl  = { false, 0, 0, 0, 0.0f, 0.0f, 0.0f, 0.0f, 1 };
static constexpr DropSwapRule     kNoDrop  = { false, 0, 0, 0, 0.0f, 1, 0 };

// Dynamic Sidecar Recipe Registry — unlimited recipes (up to kMaxRecipes = 512) without touching vanilla crafted weapons!
// Power-Precedence Rule: the stronger/higher-tier weapon is ALWAYS the primary (visualBaseEquip),
// and the weaker weapon modifies/enhances what the primary weapon does on impact/detonation.
// Progress: 31 / 435 done (100% of Normal Grenade's 29 combos + Holy AirStrike + Holy Homing Missile)
FusionRecipe g_recipes[] = {
    // 0: Bazooka + Grenade (Primary: Bazooka)
    {
        RECIPE_FRAG_BAZOOKA, WEP_BAZOOKA, WEP_GRENADE, WEP_BAZOOKA,
        "FRAG BAZOOKA", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, kNoTint, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 1, 3.0f, 2.5f, -14.0f, 0.0f, 1 }, kNoDrop
    },
    // 1: AirStrike + Holy Hand Grenade (Primary: AirStrike)
    {
        RECIPE_HOLY_AIRSTRIKE, WEP_AIRSTRIKE, WEP_HOLY_HAND_GRENADE, WEP_AIRSTRIKE,
        "HOLY AIRSTRIKE", "FUSE", false, DangerTier::Tier3_Extreme, 3,
        nullptr, nullptr, { true, 1.0f, 0.86f, 0.18f, 1.0f }, { true, 1.0f, 0.94f, 0.45f, 1.0f },
        kNoExpl, { true, kPayload_AirStrike, kPayload_HolyHandGrenade, WEP_HOLY_HAND_GRENADE, 3.0f, 2, 5 }
    },
    // 2: Homing Missile + Holy Hand Grenade (Primary: Homing Missile)
    {
        RECIPE_HOLY_HOMING, WEP_HOMING_MISSILE, WEP_HOLY_HAND_GRENADE, WEP_HOMING_MISSILE,
        "HOLY HOMING MISSILE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 1.0f, 0.88f, 0.22f, 1.0f }, { true, 1.0f, 0.94f, 0.45f, 1.0f },
        { true, kPayload_HolyHandGrenade, WEP_HOLY_HAND_GRENADE, 1, 3.0f, 2.0f, -16.0f, 0.0f, 1 }, kNoDrop
    },
    // --- Complete Normal Grenade Batch (28 remaining pairs -> all 29 Grenade combos!) ---
    // 3: Grenade + Cluster Bomb (Primary: Cluster Bomb -> spawns 2 live Grenades)
    {
        RECIPE_GRN_CLUSTER, WEP_GRENADE, WEP_CLUSTER_BOMB, WEP_CLUSTER_BOMB,
        "FRAG CLUSTER BOMB", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.35f, 0.95f, 0.95f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -15.0f, 5.5f, 1 }, kNoDrop
    },
    // 4: Grenade + Banana Bomb (Primary: Banana Bomb -> spawns 3 live Grenades)
    {
        RECIPE_GRN_BANANA, WEP_GRENADE, WEP_BANANA_BOMB, WEP_BANANA_BOMB,
        "FRAG BANANA BOMB", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 1.0f, 0.95f, 0.20f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -17.0f, 6.0f, 1 }, kNoDrop
    },
    // 5: Grenade + Holy Hand Grenade (Primary: Holy Hand Grenade -> spawns 3 live Grenades)
    {
        RECIPE_GRN_HOLY, WEP_GRENADE, WEP_HOLY_HAND_GRENADE, WEP_HOLY_HAND_GRENADE,
        "FRAG HOLY GRENADE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 1.0f, 0.88f, 0.25f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -17.0f, 6.5f, 1 }, kNoDrop
    },
    // 6: Grenade + Shotgun (Primary: Grenade -> buckshot cluster fragments)
    {
        RECIPE_GRN_SHOTGUN, WEP_GRENADE, WEP_SHOTGUN, WEP_GRENADE,
        "BUCKSHOT GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.95f, 0.65f, 0.35f, 1.0f }, kNoTint,
        { true, kPayload_ClusterFragment, WEP_CLUSTER_FRAG, 4, 1.2f, 0.0f, -12.0f, 3.2f, 1 }, kNoDrop
    },
    // 7: Grenade + Uzi (Primary: Grenade -> shrapnel burst)
    {
        RECIPE_GRN_UZI, WEP_GRENADE, WEP_UZI, WEP_GRENADE,
        "SHRAPNEL GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.70f, 0.80f, 1.0f, 1.0f }, kNoTint,
        { true, kPayload_MortarFragment, WEP_MORTAR_FRAG, 6, 1.2f, 0.0f, -16.0f, 4.0f, 1 }, kNoDrop
    },
    // 8: Grenade + Sentry Gun (Primary: Sentry Gun -> pops 2 live Grenades on destruction/expiry)
    {
        RECIPE_GRN_SENTRY, WEP_GRENADE, WEP_SENTRY_GUN, WEP_SENTRY_GUN,
        "FRAG SENTRY GUN", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.60f, 0.90f, 0.75f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.0f, 0.0f, -14.0f, 5.0f, 1 }, kNoDrop
    },
    // 9: Grenade + Fire Punch (Primary: Grenade -> flame burst)
    {
        RECIPE_GRN_FIREPUNCH, WEP_GRENADE, WEP_FIRE_PUNCH, WEP_GRENADE,
        "INFERNO GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 1.0f, 0.45f, 0.15f, 1.0f }, kNoTint,
        { true, kPayload_OilFire, WEP_OIL_FIRE, 5, 2.0f, 0.0f, -12.0f, 3.8f, 1 }, kNoDrop
    },
    // 10: Grenade + Baseball Bat (Primary: Grenade -> launches 2 high-speed Grenades)
    {
        RECIPE_GRN_BAT, WEP_GRENADE, WEP_BASEBALL_BAT, WEP_GRENADE,
        "HOMERUN GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.95f, 0.78f, 0.42f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -20.0f, 10.0f, 1 }, kNoDrop
    },
    // 11: Grenade + Prod (Primary: Grenade -> pops 2 Mines)
    {
        RECIPE_GRN_PROD, WEP_GRENADE, WEP_PROD, WEP_GRENADE,
        "NUISANCE GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 1.0f, 0.78f, 0.72f, 1.0f }, kNoTint,
        { true, kPayload_Mine, WEP_MINE, 2, 1.0f, 0.0f, -12.0f, 5.0f, 1 }, kNoDrop
    },
    // 12: Grenade + Dynamite (Primary: Dynamite -> blasts 3 live Grenades)
    {
        RECIPE_GRN_DYNAMITE, WEP_GRENADE, WEP_DYNAMITE, WEP_DYNAMITE,
        "FRAG DYNAMITE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 1.0f, 0.30f, 0.25f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -16.0f, 6.0f, 1 }, kNoDrop
    },
    // 13: Grenade + Mine (Primary: Mine -> pops 2 live Grenades when triggered)
    {
        RECIPE_GRN_MINE, WEP_GRENADE, WEP_MINE, WEP_MINE,
        "FRAG MINE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.75f, 0.95f, 0.35f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.0f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 14: Grenade + Sheep (Primary: Sheep -> pops 2 live Grenades on detonation)
    {
        RECIPE_GRN_SHEEP, WEP_GRENADE, WEP_SHEEP, WEP_SHEEP,
        "FRAG SHEEP", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 1.0f, 0.96f, 0.90f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -15.0f, 5.5f, 1 }, kNoDrop
    },
    // 15: Grenade + Super Sheep (Primary: Super Sheep -> pops 3 live Grenades on impact)
    {
        RECIPE_GRN_SUPERSHEEP, WEP_GRENADE, WEP_SUPER_SHEEP, WEP_SUPER_SHEEP,
        "FRAG SUPER SHEEP", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.45f, 0.75f, 1.0f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -16.0f, 6.0f, 1 }, kNoDrop
    },
    // 16: Grenade + Old Lady (Primary: Old Lady -> pops 2 live Grenades on detonation)
    {
        RECIPE_GRN_OLDLADY, WEP_GRENADE, WEP_OLD_LADY, WEP_OLD_LADY,
        "FRAG OLD LADY", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.90f, 0.65f, 0.95f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -14.0f, 5.0f, 1 }, kNoDrop
    },
    // 17: Grenade + Air Strike (Primary: Air Strike -> drops 5 live Grenades)
    {
        RECIPE_GRN_AIRSTRIKE, WEP_GRENADE, WEP_AIRSTRIKE, WEP_AIRSTRIKE,
        "FRAG AIRSTRIKE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.55f, 1.0f, 0.45f, 1.0f }, kNoTint,
        kNoExpl, { true, kPayload_AirStrike, kPayload_Grenade, WEP_GRENADE, 2.5f, 1, 5 }
    },
    // 18: Grenade + Bunker Buster (Primary: Bunker Buster -> pops 3 live Grenades in the tunnel)
    {
        RECIPE_GRN_BUNKER, WEP_GRENADE, WEP_BUNKER_BUSTER, WEP_BUNKER_BUSTER,
        "FRAG BUNKER BUSTER", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.85f, 0.85f, 0.75f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 19: Grenade + Homing Missile (Primary: Homing Missile -> pops 2 live Grenades on impact)
    {
        RECIPE_GRN_HOMING, WEP_GRENADE, WEP_HOMING_MISSILE, WEP_HOMING_MISSILE,
        "HOMING FRAG MISSILE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.55f, 1.0f, 0.50f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 20: Grenade + Concrete Donkey (Primary: Concrete Donkey -> drops 2 live Grenades per bounce, up to 4 bounces!)
    {
        RECIPE_GRN_DONKEY, WEP_GRENADE, WEP_DONKEY, WEP_DONKEY,
        "FRAG CONCRETE DONKEY", "FUSE", false, DangerTier::Tier3_Extreme, 3,
        nullptr, nullptr, { true, 0.82f, 0.82f, 0.88f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.0f, 0.0f, -16.0f, 7.0f, 4 }, kNoDrop
    },
    // 21: Grenade + Armageddon (Primary: Armageddon -> meteors become live Grenades)
    {
        RECIPE_GRN_ARMAGEDDON, WEP_GRENADE, WEP_ARMAGEDDON, WEP_ARMAGEDDON,
        "FRAG ARMAGEDDON", "FUSE", false, DangerTier::Tier3_Extreme, 3,
        nullptr, nullptr, { true, 1.0f, 0.40f, 0.20f, 1.0f }, kNoTint,
        kNoExpl, { true, kPayload_Armageddon, kPayload_Grenade, WEP_GRENADE, 2.0f, 1, 0 }
    },
    // 22: Grenade + Sheep On A Rope (Primary: Sheep On A Rope -> pops 2 live Grenades on detonation)
    {
        RECIPE_GRN_SHEEPROPE, WEP_GRENADE, WEP_SHEEP_ON_A_ROPE, WEP_SHEEP_ON_A_ROPE,
        "FRAG SHEEP ON A ROPE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.95f, 0.90f, 0.70f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -15.0f, 6.0f, 1 }, kNoDrop
    },
    // 23: Grenade + Carpet Bomb (Primary: Carpet Bomb -> drops live Grenades)
    {
        RECIPE_GRN_CARPET, WEP_GRENADE, WEP_CARPET_BOMB, WEP_CARPET_BOMB,
        "FRAG CARPET BOMB", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.95f, 0.40f, 0.55f, 1.0f }, kNoTint,
        kNoExpl, { true, kPayload_CarpetBomb, kPayload_Grenade, WEP_GRENADE, 2.0f, 1, 0 }
    },
    // 24: Grenade + Dodgy Phone Battery (Primary: Dodgy Phone Battery -> pops 2 live Grenades)
    {
        RECIPE_GRN_PHONE, WEP_GRENADE, WEP_DODGY_PHONE, WEP_DODGY_PHONE,
        "FRAG PHONE BATTERY", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.35f, 0.85f, 1.0f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.5f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 25: Grenade + Unwanted Present (Primary: Unwanted Present -> pops 2 live Grenades)
    {
        RECIPE_GRN_PRESENT, WEP_GRENADE, WEP_UNWANTED_PRESENT, WEP_UNWANTED_PRESENT,
        "FRAG PRESENT", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 1.0f, 0.50f, 0.75f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 2, 2.0f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 26: Grenade + OMG Strike (Primary: Grenade -> summons 2 Holy Hand Grenades)
    {
        RECIPE_GRN_OMG, WEP_GRENADE, WEP_OMG_STRIKE, WEP_GRENADE,
        "OMEGA FRAG GRENADE", "FUSE", false, DangerTier::Tier3_Extreme, 3,
        nullptr, nullptr, { true, 0.95f, 0.30f, 1.0f, 1.0f }, kNoTint,
        { true, kPayload_HolyHandGrenade, WEP_HOLY_HAND_GRENADE, 2, 3.0f, 0.0f, -16.0f, 6.0f, 1 }, kNoDrop
    },
    // 27: Grenade + Drone (Primary: Grenade -> pops 3 Sticky Grenades)
    {
        RECIPE_GRN_DRONE, WEP_GRENADE, WEP_DRONE, WEP_GRENADE,
        "DRONE FRAG GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 0.65f, 0.95f, 0.90f, 1.0f }, kNoTint,
        { true, kPayload_StickyGrenade, WEP_STICKY_GRENADE, 3, 2.5f, 0.0f, -14.0f, 5.5f, 1 }, kNoDrop
    },
    // 28: Grenade + W1 Rocket (Primary: W1 Rocket -> launches 3 live Grenades on impact)
    {
        RECIPE_GRN_W1ROCKET, WEP_GRENADE, WEP_W1_ROCKET, WEP_W1_ROCKET,
        "FRAG W1 ROCKET", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 1.0f, 0.55f, 0.20f, 1.0f }, kNoTint,
        { true, kPayload_Grenade, WEP_GRENADE, 3, 2.5f, 0.0f, -16.0f, 6.0f, 1 }, kNoDrop
    },
    // 29: Grenade + Tasty Worm Lick (Primary: Grenade -> pops 2 Sticky Grenades)
    {
        RECIPE_GRN_LICK, WEP_GRENADE, WEP_TASTY_WORM_LICK, WEP_GRENADE,
        "STICKY FRAG GRENADE", "FUSE", false, DangerTier::Tier1_Safe, 1,
        nullptr, nullptr, { true, 1.0f, 0.55f, 0.80f, 1.0f }, kNoTint,
        { true, kPayload_StickyGrenade, WEP_STICKY_GRENADE, 2, 2.0f, 0.0f, -13.0f, 5.0f, 1 }, kNoDrop
    },
    // 30: Grenade + Worm Stinger (Primary: Grenade -> pops 3 Mortars)
    {
        RECIPE_GRN_STINGER, WEP_GRENADE, WEP_WORM_STINGER, WEP_GRENADE,
        "STINGER FRAG GRENADE", "FUSE", false, DangerTier::Tier2_Dangerous, 2,
        nullptr, nullptr, { true, 0.90f, 0.70f, 0.30f, 1.0f }, kNoTint,
        { true, kPayload_Mortar, WEP_MORTAR, 3, 2.0f, 0.0f, -17.0f, 6.5f, 1 }, kNoDrop
    },
};

// Safe visual node color tint helper (verified via FUN_00838470 & FUN_00837030):
// Only writes XColor4f at +0x138 and sets dirty bit 0x20 when renderObj+0xDC bit 0x08 is
// already present (meaning the render object has a non-null colorController sub-object).
void ApplyVisualNodeTint(void* visualNode, const RgbaTint& tint) {
    if (!visualNode) return;
    auto* n = reinterpret_cast<uint8_t*>(visualNode);
    void* renderObj = *reinterpret_cast<void**>(n + 0x40C);
    if (!renderObj) return;
    if ((reinterpret_cast<const uint8_t*>(renderObj)[0xDC] & 0x08u) == 0u) return;
    const float rgba[4] = {
        tint.enabled ? tint.r : 1.0f,
        tint.enabled ? tint.g : 1.0f,
        tint.enabled ? tint.b : 1.0f,
        tint.enabled ? tint.a : 1.0f
    };
    std::memcpy(n + 0x138, rgba, sizeof(rgba));
    *reinterpret_cast<uint32_t*>(n + 0x38) |= 0x20u;
}
constexpr int kRecipeCount  = static_cast<int>(sizeof(g_recipes) / sizeof(g_recipes[0]));
constexpr int kMaxRecipes   = 512;
constexpr int kCarrierCount = 6; // 6 unused/reward/cut engine slots (never collide with 39 base or 66 crafted weapons!)
static_assert(kRecipeCount <= kMaxRecipes, "Increase kMaxRecipes to fit all FusionRecipe entries");

// Dynamic Sidecar Carrier Pool (6 unused/cut/internal slots NEVER touched by UnlockAllRewards or Crafting 56..121!)
const char* const kCarrierNames[kCarrierCount] = {
    "Skunk", "Poison", "FlameThrower", "Mortar", "TF2Bazooka", "Target"
};
int  g_carrierEquips[kCarrierCount] = { 42, 43, 44, 45, 49, 55 };
bool g_carriersResolved             = false;

bool IsModEnabled();
int  GetActiveTeam();
int  GetUiTeam();

void ResolveCarrierPool() {
    if (g_carriersResolved) return;
    auto nameToId = reinterpret_cast<EquipNameToIdFn>(ADDR_EQUIP_NAME_TO_ID_FN);
    if (!nameToId) return;
    g_carriersResolved = true;
    for (int c = 0; c < kCarrierCount; ++c) {
        const int id = nameToId(kCarrierNames[c]);
        if (id >= 0 && id < kEquipCount) {
            g_carrierEquips[c] = id;
        }
    }
    if (g_log) {
        g_log("[WeaponFusion] Sidecar Carrier Pool ready (%d recipes, max=%d): [%d,%d,%d,%d,%d,%d]",
              kRecipeCount, kMaxRecipes,
              g_carrierEquips[0], g_carrierEquips[1], g_carrierEquips[2],
              g_carrierEquips[3], g_carrierEquips[4], g_carrierEquips[5]);
    }
}

int FindCarrierIndexByEquip(int equipId) {
    ResolveCarrierPool();
    for (int c = 0; c < kCarrierCount; ++c) {
        if (g_carrierEquips[c] == equipId) return c;
    }
    return -1;
}

constexpr int kMaxPendingJobs = 6;

struct PendingFusionJob {
    bool       active            = false;
    int        recipeId          = -1;
    uint32_t   forgingWormHandle = 0xFFFFFFFFu;
    int        turnsRemaining    = 0;
    DangerTier tier              = DangerTier::Tier1_Safe;
};

struct TeamFusionState {
    bool             fusedThisTurn                  = false;
    int              equippedRecipe                 = -1;
    int              carrierRecipe[kCarrierCount]   = { -1, -1, -1, -1, -1, -1 };
    bool             hasOutput[kMaxRecipes]         = {};
    int              pendingShots[kMaxRecipes]      = {};
    PendingFusionJob jobs[kMaxPendingJobs]          = {};
};

bool            g_inFusionTab              = false;
int             g_slotA                    = -1;
int             g_slotB                    = -1;
bool            g_pendingSkipTurn          = false;
TeamFusionState g_teamState[kMaxTeams]     = {};
size_t          g_detectedCraftSlotsOffset = 0;
int32_t         g_lastTurnMainState        = -1;
uint64_t        g_holyStrikeLastDropMs     = 0;
int             g_holyStrikeDropIdx        = 0;
FmodLoadFn      g_origFmodLoad             = nullptr;

// Cached overhead alert triangle textures: [0=Tier2 Amber, 1=Tier3 Red]
void* g_alertIconTex[2] = {};

// OpenGL runtime texture recoloring state for AirStrikeBomber_01..04 (render-thread safe!)
struct GlRecolorSlot {
    uint32_t             texId = 0;
    int                  w     = 0;
    int                  h     = 0;
    std::vector<uint8_t> origRgba;
    std::vector<uint8_t> tintedRgba;
    bool                 captured = false;
};
GlRecolorSlot g_planeGlSlots[4] = {};
int           g_planeGlCount    = 0;
bool          g_planeGlScanned  = false;
bool          g_wantPlaneTint   = false;
bool          g_curPlaneTint    = false;

constexpr int32_t kMainState_InTurn = 10; // 0xA (verified via DWARF eMainState)

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

bool IsModEnabled() {
    if (!g_mods) return false;
    const int n = g_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = g_mods->Get(i);
        if (e && e->id == "weapon_fusion") {
            return e->enabled;
        }
    }
    return false;
}

bool ShouldConsumeAmmo() {
    if (!g_mods) return true;
    const int n = g_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = g_mods->Get(i);
        if (e && e->id == "weapon_fusion") {
            return IsBoolEnabled(e->GetSettingValue("consume_ingredients"));
        }
    }
    return true;
}

void SetWidgetActive(void* obj, uint32_t active) {
    if (!obj) return;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    using SetActFn = void (__thiscall*)(void*, uint32_t);
    reinterpret_cast<SetActFn>(vtbl[0x150 / 4])(obj, active);
}

void SetWidgetPos(void* obj, float x, float y) {
    if (!obj) return;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    using SetPosFn = void (__thiscall*)(void*, float, float);
    reinterpret_cast<SetPosFn>(vtbl[0xB8 / 4])(obj, x, y);
}

float GetWidgetX(void* obj) {
    if (!obj) return 0.0f;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    if (!vtbl) return 0.0f;
    using GetFloatFn = float (__thiscall*)(void*);
    return reinterpret_cast<GetFloatFn>(vtbl[0xA4 / 4])(obj);
}

float GetWidgetY(void* obj) {
    if (!obj) return 0.0f;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    if (!vtbl) return 0.0f;
    using GetFloatFn = float (__thiscall*)(void*);
    return reinterpret_cast<GetFloatFn>(vtbl[0xA8 / 4])(obj);
}

const uint32_t* GetWidgetIdPtr(void* obj) {
    if (!obj) return nullptr;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    using GetIdFn = const uint32_t* (__thiscall*)(void*);
    return reinterpret_cast<GetIdFn>(vtbl[0x20 / 4])(obj);
}

void MarkDirty(void* obj) {
    if (!obj) return;
    auto* p = reinterpret_cast<uint8_t*>(obj);
    *reinterpret_cast<uint32_t*>(p + 0x14) |= 0x10u;
    void* scene = *reinterpret_cast<void**>(p + 0x110);
    if (scene) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(scene) + 0x08) |= 0x02u;
    }
}

void RebuildWpFocus(void* anyWidget) {
    if (!anyWidget) return;
    void* scene = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(anyWidget) + 0x110);
    if (!scene) return;
    void* rootObj = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(scene) + 0xC85C);
    if (!rootObj) return;
    void* focusSys = reinterpret_cast<uint8_t*>(scene) + 0x10;
    using FocusRebuildFn = void (__thiscall*)(void* focusSys, void* root, uint32_t restoreFocus);
    if (projectwmd::addr::Get().fn_focus_rebuild) {
        reinterpret_cast<FocusRebuildFn>(projectwmd::addr::Get().fn_focus_rebuild)(focusSys, rootObj, 1u);
    }
}

void LayoutWeaponPanelTabs(void* wpFrame) {
    if (!wpFrame) return;
    auto** fields  = reinterpret_cast<void**>(wpFrame);
    void* tabWeap  = fields[0xC0];
    void* tabCraft = fields[0xC1];
    if (!tabWeap) return;

    void* activeTabs[4] = {};
    int count = 0;
    activeTabs[count++] = tabWeap;
    if (tabCraft) {
        const uint32_t craftFlags = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(tabCraft) + 0x10);
        if ((craftFlags & 1u) != 0) activeTabs[count++] = tabCraft;
    }
    if (g_tabFusion && IsModEnabled()) {
        activeTabs[count++] = g_tabFusion;
    }

    const float panelW = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(wpFrame) + 0xD0);
    const float usableW = (panelW > 100.0f) ? (panelW - 12.0f) : 324.0f;
    const float tabW = std::min(122.0f, usableW / static_cast<float>(count));
    const float baseY = GetWidgetY(tabWeap);
    const float craftY = tabCraft ? GetWidgetY(tabCraft) : baseY;
    const float startX = -usableW * 0.5f + tabW * 0.5f;

    auto setWidth = reinterpret_cast<SetFloatFn>(ADDR_SET_WIDTH_FN);
    for (int i = 0; i < count; ++i) {
        setWidth(activeTabs[i], tabW);
        const float y = (i == 0) ? baseY : craftY;
        SetWidgetPos(activeTabs[i], startX + static_cast<float>(i) * tabW, y);
        MarkDirty(activeTabs[i]);
    }
}
void* GetTeamMan() {
    return *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
}

int GetActiveTeam() {
    void* ts = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    if (!ts) return -1;
    int32_t t = -1;
    std::memcpy(&t, static_cast<const uint8_t*>(ts) + 0x40, sizeof(int32_t));
    return (t >= 0 && t < kMaxTeams) ? t : -1;
}

size_t GetTeamDataStride() {
    static size_t s_stride = 0;
    if (s_stride != 0) return s_stride;

    s_stride = kDefaultTeamDataBytes;
    const uintptr_t fn = projectwmd::addr::Get().fn_read_teamdata;
    if (fn) {
        const auto* p = reinterpret_cast<const uint8_t*>(fn);
        for (size_t i = 0x30; i + 5 <= 0xE0; ++i) {
            if (p[i] == 0x68) {
                uint32_t imm = 0;
                std::memcpy(&imm, p + i + 1, sizeof(uint32_t));
                if (imm >= 0x600 && imm <= kMaxTeamDataBytes && (imm % 4u) == 0u) {
                    s_stride = imm;
                    break;
                }
            }
        }
    }
    if (g_log) {
        g_log("[WeaponFusion] TeamData stride=0x%X (fn_read_teamdata=0x%08lX)",
              static_cast<unsigned>(s_stride), static_cast<unsigned long>(fn));
    }
    return s_stride;
}

size_t GetDirtyArrayOffset() {
    const size_t stride = GetTeamDataStride();
    const ptrdiff_t delta = static_cast<ptrdiff_t>(stride) - static_cast<ptrdiff_t>(kDefaultTeamDataBytes);
    return static_cast<size_t>(static_cast<ptrdiff_t>(OFF_TM_DIRTY_BASE) + 6 * delta);
}

bool AreCraftSlotsValidAt(const uint8_t* td, size_t baseOff, size_t stride) {
    if (baseOff + 6 * 8 > stride) return false;
    for (int s = 0; s < 6; ++s) {
        int32_t equipId = -1;
        std::memcpy(&equipId, td + baseOff + s * 8, sizeof(int32_t));
        const uint8_t ready = td[baseOff + s * 8 + 4];
        const bool idOk = (equipId == WEP_NOTHING) || (equipId >= 0 && equipId < kEquipCount);
        if (!idOk || ready > 1u) {
            return false;
        }
    }
    return true;
}

size_t DetectCraftSlotsOffset(const uint8_t* td) {
    if (g_detectedCraftSlotsOffset != 0) return g_detectedCraftSlotsOffset;

    const size_t stride = GetTeamDataStride();
    // Scan from 0x278..0x294 (step 4) for the FIRST offset where 6 consecutive 8-byte
    // craftSlots are valid. On GOG this is 0x278; on Steam (+4B before craftSlots,
    // +16B after) it is 0x27C. Starting at 0x278 prevents false hits at 0x274.
    size_t chosen = 0x278;
    bool found = false;
    for (size_t off = 0x278; off <= 0x294 && off + 6 * 8 <= stride; off += 4) {
        if (AreCraftSlotsValidAt(td, off, stride)) {
            chosen = off;
            found = true;
            break;
        }
    }
    g_detectedCraftSlotsOffset = chosen;

    if (g_log) {
        int32_t sIds[6] = {};
        for (int s = 0; s < 6; ++s) {
            std::memcpy(&sIds[s], td + chosen + s * 8, sizeof(int32_t));
        }
        g_log("[WeaponFusion] craftSlotsOffset=0x%X (found=%d stride=0x%X slots=[%d,%d,%d,%d,%d,%d])",
              static_cast<unsigned>(chosen), found ? 1 : 0, static_cast<unsigned>(stride),
              sIds[0], sIds[1], sIds[2], sIds[3], sIds[4], sIds[5]);
    }
    return chosen;
}

void ReadTeamData(void* tm, int teamIdx, uint8_t outBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    const auto* src = static_cast<const uint8_t*>(tm) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(outBuf, src, stride);
    auto* dw = reinterpret_cast<uint32_t*>(outBuf);
    for (size_t i = 0; i < dwordsCnt; ++i) dw[i] ^= key;
}

void WriteTeamData(void* tm, int teamIdx, const uint8_t inBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    uint8_t tmp[kMaxTeamDataBytes];
    std::memcpy(tmp, inBuf, stride);
    auto* dw = reinterpret_cast<uint32_t*>(tmp);
    for (size_t i = 0; i < dwordsCnt; ++i) dw[i] ^= key;
    auto* dst = static_cast<uint8_t*>(tm) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(dst, tmp, stride);
}

uint8_t GetTeamAmmo(int teamIdx, int equipId) {
    void* tm = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams || equipId < 0 || equipId >= kEquipCount) return 0;
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    return td[OFF_TD_AMMO_ARR + equipId];
}

int CanonicalWeaponId(int equipId) {
    if (equipId == WEP_FRAG_BAZOOKA)   return WEP_BAZOOKA;
    if (equipId == WEP_SILVER_GRENADE) return WEP_GRENADE;
    return equipId;
}

const FusionRecipe* FindRecipeByPair(int a, int b) {
    ResolveCarrierPool();
    const int ca = CanonicalWeaponId(a);
    const int cb = CanonicalWeaponId(b);
    for (int i = 0; i < kRecipeCount; ++i) {
        const auto& r = g_recipes[i];
        if ((ca == r.inputA && cb == r.inputB) || (ca == r.inputB && cb == r.inputA)) {
            return &r;
        }
    }
    return nullptr;
}

const FusionRecipe* FindRecipeForCarrier(int teamIdx, int equipId) {
    const int cIdx = FindCarrierIndexByEquip(equipId);
    if (cIdx < 0) return nullptr;
    if (teamIdx >= 0 && teamIdx < kMaxTeams) {
        const int recId = g_teamState[teamIdx].carrierRecipe[cIdx];
        if (recId >= 0 && recId < kRecipeCount) {
            return &g_recipes[recId];
        }
    }
    return nullptr;
}

const FusionRecipe* FindRecipeByOutput(int equipId) {
    const int uiTeam = GetUiTeam();
    if (const FusionRecipe* rec = FindRecipeForCarrier(uiTeam, equipId)) return rec;
    const int actTeam = GetActiveTeam();
    if (actTeam != uiTeam) {
        if (const FusionRecipe* rec = FindRecipeForCarrier(actTeam, equipId)) return rec;
    }
    return nullptr;
}

int FindCarrierEquipForRecipe(int teamIdx, int recipeId) {
    if (teamIdx < 0 || teamIdx >= kMaxTeams || recipeId < 0 || recipeId >= kRecipeCount) return -1;
    ResolveCarrierPool();
    for (int c = 0; c < kCarrierCount; ++c) {
        if (g_teamState[teamIdx].carrierRecipe[c] == recipeId) {
            return g_carrierEquips[c];
        }
    }
    return -1;
}

void MorphCarrierToRecipe(int carrierEquip, const FusionRecipe& r) {
    if (carrierEquip < 0 || carrierEquip >= kEquipCount) return;
    if (r.visualBaseEquip < 0 || r.visualBaseEquip >= kEquipCount) return;

    const uintptr_t eqTbl = ADDR_EQUIP_TABLE;
    if (eqTbl) {
        auto* srcBase = reinterpret_cast<const uint8_t*>(eqTbl + static_cast<size_t>(r.visualBaseEquip) * 0x1Cu);
        auto* dstBase = reinterpret_cast<uint8_t*>(eqTbl + static_cast<size_t>(carrierEquip) * 0x1Cu);

        // Copy +0x00..+0x0F (name ptr 4B, gadgetType 4B, payloadType 4B, flags 4B) and +0x18 (usable 4B).
        // Crucial: TeamMan::CanUseWeapon (FUN_007112f0) passes g_EquipTable[id].name (+0x00) into
        // WeaponCatalog::IsEnabled (FUN_00702d50), which rejects cut/internal names like "Skunk"/"Poison"!
        // Copying visualBaseEquip's name pointer + flags makes the carrier pass all engine enable/DLC checks
        // while Hook_EquipDisplayName still displays our custom fusion name in the Weapon Panel & HUD.
        if (std::memcmp(dstBase + 0x00, srcBase + 0x00, 16) != 0) {
            DWORD oldProt = 0;
            if (VirtualProtect(dstBase + 0x00, 16, PAGE_READWRITE, &oldProt)) {
                std::memcpy(dstBase + 0x00, srcBase + 0x00, 16);
                VirtualProtect(dstBase + 0x00, 16, oldProt, &oldProt);
            }
        }
        uint32_t usable = 1u;
        std::memcpy(&usable, srcBase + 0x18, 4);
        if (usable == 0u) usable = 1u;
        if (std::memcmp(dstBase + 0x18, &usable, 4) != 0) {
            DWORD oldProt = 0;
            if (VirtualProtect(dstBase + 0x18, 4, PAGE_READWRITE, &oldProt)) {
                std::memcpy(dstBase + 0x18, &usable, 4);
                VirtualProtect(dstBase + 0x18, 4, oldProt, &oldProt);
            }
        }

        // Copy +0x10..+0x15 (icons, 6B) or custom PNG icon
        uint8_t desiredIcons[6] = {};
        bool usedCustom = false;
        if (r.customIconPng && r.customIconPng[0]) {
            const uint32_t resId = projectwmd::LoadImageFileAsResId(r.customIconPng);
            const uint16_t lowId = static_cast<uint16_t>(resId & 0xFFFFu);
            if (lowId != 0u) {
                std::memcpy(desiredIcons + 0, &lowId, 2);
                std::memcpy(desiredIcons + 2, &lowId, 2);
                std::memcpy(desiredIcons + 4, &lowId, 2);
                usedCustom = true;
            }
        }
        if (!usedCustom) {
            std::memcpy(desiredIcons, srcBase + 0x10, 6);
        }
        if (std::memcmp(dstBase + 0x10, desiredIcons, 6) != 0) {
            DWORD oldProt = 0;
            if (VirtualProtect(dstBase + 0x10, 6, PAGE_READWRITE, &oldProt)) {
                std::memcpy(dstBase + 0x10, desiredIcons, 6);
                VirtualProtect(dstBase + 0x10, 6, oldProt, &oldProt);
            }
        }
    }

    const uintptr_t scTbl = ADDR_EQUIP_SCRIPTS;
    if (scTbl) {
        auto** scripts = reinterpret_cast<void**>(scTbl);
        if (scripts[r.visualBaseEquip] && scripts[carrierEquip] != scripts[r.visualBaseEquip]) {
            scripts[carrierEquip] = scripts[r.visualBaseEquip];
        }
    }

    // Copy GadgetMan per-equip Poser / Aiming Rig (GadgetMan + 0xC0 + equipId * 4)
    // so the worm holds the primary weapon's exact visual model, AimAnim, HoldAnim, and crosshair!
    const uintptr_t gmPtrAddr = ADDR_GADGETMAN_SINGLETON;
    if (gmPtrAddr) {
        void* gm = *reinterpret_cast<void* const*>(gmPtrAddr);
        if (gm) {
            auto** posers = reinterpret_cast<void**>(static_cast<uint8_t*>(gm) + 0xC0);
            if (posers[r.visualBaseEquip] && posers[carrierEquip] != posers[r.visualBaseEquip]) {
                posers[carrierEquip] = posers[r.visualBaseEquip];
            }
        }
    }
}

void SyncCarriersForTeam(int teamIdx) {
    if (!IsModEnabled() || teamIdx < 0 || teamIdx >= kMaxTeams) return;
    ResolveCarrierPool();
    for (int c = 0; c < kCarrierCount; ++c) {
        const int recId = g_teamState[teamIdx].carrierRecipe[c];
        if (recId >= 0 && recId < kRecipeCount) {
            MorphCarrierToRecipe(g_carrierEquips[c], g_recipes[recId]);
        }
    }
}

int AllocateCarrierForRecipe(int teamIdx, int recipeId) {
    if (teamIdx < 0 || teamIdx >= kMaxTeams || recipeId < 0 || recipeId >= kRecipeCount) return -1;
    ResolveCarrierPool();
    for (int c = 0; c < kCarrierCount; ++c) {
        if (g_teamState[teamIdx].carrierRecipe[c] == recipeId) {
            MorphCarrierToRecipe(g_carrierEquips[c], g_recipes[recipeId]);
            return g_carrierEquips[c];
        }
    }
    for (int c = 0; c < kCarrierCount; ++c) {
        if (g_teamState[teamIdx].carrierRecipe[c] == -1) {
            g_teamState[teamIdx].carrierRecipe[c] = recipeId;
            MorphCarrierToRecipe(g_carrierEquips[c], g_recipes[recipeId]);
            if (g_log) {
                g_log("[WeaponFusion] Sidecar bound team=%d carrier[%d]=equip %d -> %s (recipe %d)",
                      teamIdx, c, g_carrierEquips[c], g_recipes[recipeId].displayName, recipeId);
            }
            return g_carrierEquips[c];
        }
    }
    return -1;
}

void ReleaseCarrierIfUnused(int teamIdx, int recipeId, const uint8_t* td) {
    if (teamIdx < 0 || teamIdx >= kMaxTeams || recipeId < 0 || recipeId >= kRecipeCount) return;
    for (int j = 0; j < kMaxPendingJobs; ++j) {
        if (g_teamState[teamIdx].jobs[j].active && g_teamState[teamIdx].jobs[j].recipeId == recipeId) {
            return; // still forging
        }
    }
    for (int c = 0; c < kCarrierCount; ++c) {
        if (g_teamState[teamIdx].carrierRecipe[c] == recipeId) {
            const int carrierEquip = g_carrierEquips[c];
            if (td && carrierEquip >= 0 && carrierEquip < kEquipCount && td[OFF_TD_AMMO_ARR + carrierEquip] > 0u) {
                return; // still has ammo
            }
            g_teamState[teamIdx].carrierRecipe[c] = -1;
            if (g_log) {
                g_log("[WeaponFusion] Sidecar released team=%d carrier[%d]=equip %d (was %s)",
                      teamIdx, c, carrierEquip, g_recipes[recipeId].displayName);
            }
        }
    }
}

const char* ShortWeaponLabel(int equipId) {
    if (equipId < 0) return "";
    if (const FusionRecipe* rec = FindRecipeByOutput(equipId)) {
        return rec->displayName;
    }
    if (equipId == WEP_BAZOOKA) return "BAZOOKA";
    if (equipId == WEP_GRENADE) return "GRENADE";
    auto fn = reinterpret_cast<EquipNameFn>(ADDR_EQUIP_DISPLAYNAME);
    const char* s = fn(equipId);
    return (s && s[0]) ? s : "WEAPON";
}

int GetUiTeam() {
    using LocalTeamFn = int (__cdecl*)();
    int localT = reinterpret_cast<LocalTeamFn>(ADDR_LOCAL_TEAM_FN)();
    if (localT >= 0 && localT < kMaxTeams) return localT;
    return GetActiveTeam();
}

// Whitelist of the 30 base weapons allowed for Fusion (excludes 9 movement/utility items)
constexpr bool IsFusionEligibleWeapon(int equipId) {
    if (equipId == WEP_SILVER_GRENADE) return true; // maps to Grenade (1)
    if (equipId < 0 || equipId >= WEP_NOTHING) return false;
    switch (equipId) {
        case 7:  // JetPack
        case 8:  // Parachute
        case 13: // Electromagnet
        case 14: // Girder
        case 25: // NinjaRope
        case 26: // BlowTorch
        case 27: // Teleport
        case 28: // WormSelect
        case 29: // SkipGo
            return false;
        default:
            return true;
    }
}

constexpr uint32_t MakeUiColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255u) {
    // Verified via cIP2_WP_Frame::Init (0x7E592CFF = dark teal) & live screenshot (0xFF4040FF = blue):
    // cIP2_2DObject::SetColor (vtbl[0xE4]) packs 0xBBGGRRAA.
    return (static_cast<uint32_t>(b) << 24) |
           (static_cast<uint32_t>(g) << 16) |
           (static_cast<uint32_t>(r) << 8)  |
            static_cast<uint32_t>(a);
}

uint32_t TintToUiColor(const RgbaTint& tint) {
    if (!tint.enabled) return 0xFFFFFFFFu;
    const auto toU8 = [](float v) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(v * 255.0f, 0.0f, 255.0f));
    };
    return MakeUiColor(toU8(tint.r), toU8(tint.g), toU8(tint.b), toU8(tint.a));
}

void SetWidgetColor(void* obj, uint32_t colorBgra) {
    if (!obj) return;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    using SetColFn = void (__thiscall*)(void*, uint32_t);
    reinterpret_cast<SetColFn>(vtbl[0xE4 / 4])(obj, colorBgra);
    MarkDirty(obj);
}

void SetTexResIdNative(void* texObj, uint32_t resId) {
    if (!texObj || resId == 0u) return;
    auto* vtbl = *reinterpret_cast<void***>(texObj);
    using SetResIdFn = void (__thiscall*)(void*, const uint32_t*);
    reinterpret_cast<SetResIdFn>(vtbl[0x70 / 4])(texObj, &resId);
    auto* p = reinterpret_cast<uint8_t*>(texObj);
    *reinterpret_cast<void**>(p + 0x2A8) = nullptr;
    MarkDirty(texObj);
}

uint32_t GetOrCreateSlotBoxResId() {
    if (g_slotBoxResId != 0u) return g_slotBoxResId;
    const uintptr_t getRmAddr  = ADDR_GET_RESMGR_FN;
    const uintptr_t createAddr = ADDR_CREATE_RES_FN;
    const uintptr_t uploadAddr = ADDR_UPLOAD_RGBA_FN;
    const uintptr_t tagAddr    = ADDR_TEX_TYPE_TAG;
    if (!getRmAddr || !createAddr || !uploadAddr || !tagAddr) return 0u;

    void* resMgr = reinterpret_cast<GetResMgrFn>(getRmAddr)();
    const uint16_t texType = *reinterpret_cast<const uint16_t*>(tagAddr);
    if (!resMgr || texType == 0u) return 0u;

    void* cRM_Tex = reinterpret_cast<CreateResFn>(createAddr)(resMgr, texType, -1);
    if (!cRM_Tex) return 0u;

    constexpr int S = 64;
    std::vector<uint8_t> rgba(S * S * 4, 0u);
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            const size_t idx = (static_cast<size_t>(y) * S + static_cast<size_t>(x)) * 4u;
            const bool border = (x < 3 || x >= S - 3 || y < 3 || y >= S - 3);
            if (border) {
                // Subtle light-teal highlight border matching WeaponPanel grid
                rgba[idx + 0] = 104;
                rgba[idx + 1] = 166;
                rgba[idx + 2] = 178;
                rgba[idx + 3] = 255;
            } else {
                // Dark teal interior matching WeaponPanel empty slot squares (#3D6368)
                rgba[idx + 0] = 61;
                rgba[idx + 1] = 99;
                rgba[idx + 2] = 104;
                rgba[idx + 3] = 255;
            }
        }
    }
    if (!reinterpret_cast<UploadRgbaFn>(uploadAddr)(cRM_Tex, rgba.data(), S, S, 4, "pwmd_fusion_slot_box")) {
        return 0u;
    }
    auto* vtbl = *reinterpret_cast<void***>(cRM_Tex);
    using GetResIdFn = const uint32_t* (__thiscall*)(void*);
    const uint32_t* pId = reinterpret_cast<GetResIdFn>(vtbl[0x20 / 4])(cRM_Tex);
    if (pId) g_slotBoxResId = *pId;
    return g_slotBoxResId;
}

void UpdateMultiSlotSpinningGears(void* wpFrame) {
    if (!wpFrame || !IsModEnabled()) return;

    auto** fields = reinterpret_cast<void**>(wpFrame);
    void* origGear = fields[0xC2]; // native single cIP2_2DAni spinning gear (wpFrame + 0x308)
    if (origGear && g_nativeGearResId == 0u) {
        const uint32_t resId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(origGear) + 0x2E8);
        if (resId != 0u) {
            g_nativeGearResId = resId;
        }
    }

    const int teamIdx = GetUiTeam();
    void* tm = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams || g_nativeGearResId == 0u) {
        for (int s = 0; s < 6; ++s) SetWidgetActive(g_slotGearAni[s], 0u);
        return;
    }

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    const size_t craftOff = DetectCraftSlotsOffset(td);

    bool slotForging[6] = {};
    for (int s = 0; s < 6; ++s) {
        int32_t slotEquip = WEP_NOTHING;
        std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
        if (slotEquip != WEP_NOTHING && td[craftOff + s * 8 + 4] == 0u) {
            slotForging[s] = true;
        }
    }

    // Lazily initialize our 6 native cIP2_2DAni gear clones once g_nativeGearResId is known
    const uintptr_t loadAddr = ADDR_ANI_LOAD_FN;
    const uintptr_t playAddr = ADDR_ANI_PLAY_FN;
    if (!loadAddr || !playAddr) return;

    using AniLoadFn = void (__thiscall*)(void* ani);
    using AniPlayFn = void (__thiscall*)(void* ani, const char* animName);
    auto aniLoad = reinterpret_cast<AniLoadFn>(loadAddr);
    auto aniPlay = reinterpret_cast<AniPlayFn>(playAddr);

    // Hide the single vanilla gear widget and manage ALL 6 crafted slots uniformly with identical native gears!
    if (origGear) SetWidgetActive(origGear, 0u);

    for (int s = 0; s < 6; ++s) {
        void* ani = g_slotGearAni[s];
        if (!ani) continue;
        if (slotForging[s] && g_craftedCells[s]) {
            if (!g_slotGearInit[s]) {
                auto* a = reinterpret_cast<uint8_t*>(ani);
                *reinterpret_cast<uint32_t*>(a + 0x2E8) = g_nativeGearResId;
                aniLoad(ani);
                aniPlay(ani, "Go");
                a[0x2A5] = 1u; // loop
                a[0x2A8] = 1u; // playing
                g_slotGearInit[s] = true;
            }
            // Exact native gear position from cIP2_WP_Cell::Tick (cellPos + 15.0f, +15.0f)
            SetWidgetPos(ani, GetWidgetX(g_craftedCells[s]) + 15.0f, GetWidgetY(g_craftedCells[s]) + 15.0f);
            SetWidgetActive(ani, 1u);
        } else {
            SetWidgetActive(ani, 0u);
        }
    }
}

void SetTexIconFromEquip(void* texObj, int equipId) {
    if (!texObj) return;
    const uintptr_t eqTbl = ADDR_EQUIP_TABLE;
    const uintptr_t tagAddr = ADDR_TEX_TYPE_TAG;
    if (!eqTbl || !tagAddr || equipId < 0 || equipId >= kEquipCount) {
        SetWidgetActive(texObj, 0u);
        return;
    }
    const uint16_t lowId   = *reinterpret_cast<const uint16_t*>(eqTbl + static_cast<size_t>(equipId) * 0x1Cu + 0x10u);
    const uint16_t texType = *reinterpret_cast<const uint16_t*>(tagAddr);
    if (lowId == 0u || texType == 0u) {
        SetWidgetActive(texObj, 0u);
        return;
    }
    const uint32_t resId = (static_cast<uint32_t>(texType) << 16) | static_cast<uint32_t>(lowId);
    SetTexResIdNative(texObj, resId);
    SetWidgetActive(texObj, 1u);
}

void SetTxtLabel(void* txtObj, const char* text, uint32_t abgr = 0xFFFFFFFFu) {
    if (!txtObj) return;
    auto* p   = reinterpret_cast<uint8_t*>(txtObj);
    auto* buf = reinterpret_cast<char*>(p + 0x2A8);
    const int len = std::snprintf(buf, 250, "%s", text ? text : "");
    *reinterpret_cast<int32_t*>(p + 0xAA8) = (len > 0) ? len : 0;
    *reinterpret_cast<uint32_t*>(p + 0x10) &= ~0x02000000u; // raw (non-localized) text
    SetWidgetColor(txtObj, abgr);
}

uint32_t GetWormHandle(void* worm) {
    if (!worm) return 0xFFFFFFFFu;
    auto* vtbl = *reinterpret_cast<void***>(worm);
    using GetHdlFn = uint32_t (__thiscall*)(void*);
    return reinterpret_cast<GetHdlFn>(vtbl[0xF4 / 4])(worm);
}

void* GetCurrentWorm() {
    const uintptr_t wmAddr = ADDR_WORM_MAN_SINGLETON;
    const uintptr_t fnAddr = ADDR_WORM_GET_CURRENT_FN;
    if (!wmAddr || !fnAddr) return nullptr;
    void* wm = *reinterpret_cast<void* const*>(wmAddr);
    if (!wm) return nullptr;
    return reinterpret_cast<WormGetCurrentFn>(fnAddr)(wm, -1);
}

void* GetWormByHandle(uint32_t handle) {
    if (handle == 0xFFFFFFFFu) return nullptr;
    const uintptr_t wmAddr = ADDR_WORM_MAN_SINGLETON;
    const uintptr_t fnAddr = ADDR_WORM_GET_BY_HDL_FN;
    if (!wmAddr || !fnAddr) return nullptr;
    void* wm = *reinterpret_cast<void* const*>(wmAddr);
    if (!wm) return nullptr;
    return reinterpret_cast<WormGetByHdlFn>(fnAddr)(wm, handle, -1);
}

int GetWormHealth(void* worm) {
    if (!worm) return 0;
    const uintptr_t keyAddr = ADDR_XOR_KEY;
    if (!keyAddr) return 100;
    uint32_t enc = 0;
    std::memcpy(&enc, static_cast<const uint8_t*>(worm) + 0x44, sizeof(uint32_t));
    return static_cast<int>(enc ^ *reinterpret_cast<const uint32_t*>(keyAddr));
}

void UpdateFusionSlotLabels() {
    auto setTitle = reinterpret_cast<SetTitleFn>(ADDR_TAB_SETTITLE_FN);
    const int teamIdx = GetUiTeam();
    const bool lockedThisTurn = (teamIdx >= 0 && teamIdx < kMaxTeams && g_teamState[teamIdx].fusedThisTurn);
    const FusionRecipe* rec = FindRecipeByPair(g_slotA, g_slotB);

    if (g_icoSlotA) {
        if (g_inFusionTab && g_slotA >= 0) SetTexIconFromEquip(g_icoSlotA, g_slotA);
        else SetWidgetActive(g_icoSlotA, 0u);
    }
    if (g_icoSlotB) {
        if (g_inFusionTab && g_slotB >= 0) SetTexIconFromEquip(g_icoSlotB, g_slotB);
        else SetWidgetActive(g_icoSlotB, 0u);
    }
    if (g_icoResult) {
        if (g_inFusionTab && rec) {
            SetTexIconFromEquip(g_icoResult, rec->visualBaseEquip);
            SetWidgetColor(g_icoResult, TintToUiColor(rec->gadgetTint));
        } else {
            SetWidgetActive(g_icoResult, 0u);
        }
    }

    if (g_btnFuse) {
        const char* lbl = lockedThisTurn ? "LOCKED" : "FUSE";
        setTitle(g_btnFuse, lbl, 0);
        MarkDirty(g_btnFuse);
    }

    // Single-line info + Danger Tier label underneath
    if (g_txtInfo && g_inFusionTab) {
        char infoBuf[96];
        uint32_t col = MakeUiColor(255, 255, 255);
        if (lockedThisTurn) {
            std::snprintf(infoBuf, sizeof(infoBuf), "FUSION USED THIS TURN");
            col = MakeUiColor(180, 180, 180);
        } else if (g_slotA < 0 && g_slotB < 0) {
            std::snprintf(infoBuf, sizeof(infoBuf), "SELECT 2 WEAPONS TO FUSE");
            col = MakeUiColor(235, 248, 255);
        } else if (g_slotA >= 0 && g_slotB < 0) {
            std::snprintf(infoBuf, sizeof(infoBuf), "%s + ?", ShortWeaponLabel(g_slotA));
            col = MakeUiColor(255, 255, 255);
        } else if (g_slotA < 0 && g_slotB >= 0) {
            std::snprintf(infoBuf, sizeof(infoBuf), "? + %s", ShortWeaponLabel(g_slotB));
            col = MakeUiColor(255, 255, 255);
        } else if (!rec) {
            std::snprintf(infoBuf, sizeof(infoBuf), "NO FUSION RECIPE");
            col = MakeUiColor(255, 115, 115);
        } else if (rec->dangerTier == DangerTier::Tier1_Safe) {
            std::snprintf(infoBuf, sizeof(infoBuf), "%s  [SAFE - %uT]", rec->displayName, rec->buildTurns);
            col = MakeUiColor(120, 255, 145);
        } else if (rec->dangerTier == DangerTier::Tier2_Dangerous) {
            std::snprintf(infoBuf, sizeof(infoBuf), "%s  [ALERT 2 - %uT]", rec->displayName, rec->buildTurns);
            col = MakeUiColor(255, 208, 48);
        } else {
            std::snprintf(infoBuf, sizeof(infoBuf), "%s  [ALERT 3 - %uT]", rec->displayName, rec->buildTurns);
            col = MakeUiColor(255, 58, 58);
        }
        SetTxtLabel(g_txtInfo, infoBuf, col);
    }
}

void UpdateIngredientBarVisibility(void* wpFrame) {
    if (!wpFrame || !IsModEnabled() || projectwmd::wild_modes::IsCraftingDisabledForMatch()) return;
    auto** fields = reinterpret_cast<void**>(wpFrame);
    void* tabCraft = fields[0xC1];
    const bool craftOpen = !g_inFusionTab && tabCraft &&
        (*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tabCraft) + 0x32C) != 0);

    for (int i = 0; i < 4; ++i) {
        if (fields[0xB7 + i]) {
            const float curY = GetWidgetY(fields[0xB7 + i]);
            if (!g_savedIngY && curY > -5000.0f) {
                g_origIngY[i] = curY;
            }
            SetWidgetActive(fields[0xB7 + i], craftOpen ? 1u : 0u);
            if (g_savedIngY || !craftOpen) {
                SetWidgetPos(fields[0xB7 + i], GetWidgetX(fields[0xB7 + i]), craftOpen ? g_origIngY[i] : -9000.0f);
            }
        }
        if (fields[0xC3 + i]) {
            SetWidgetActive(fields[0xC3 + i], craftOpen ? 1u : 0u);
            if (!craftOpen) {
                SetWidgetPos(fields[0xC3 + i], GetWidgetX(fields[0xC3 + i]), -9000.0f);
            }
        }
    }
    if (!g_savedIngY && fields[0xB7] && g_origIngY[0] != 0.0f) {
        g_savedIngY = true;
    }
}

void PruneEmptyFusedSlots(int teamIdx) {
    void* tm = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams) return;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    const size_t craftOff = DetectCraftSlotsOffset(td);

    bool changed = false;
    int dirtyCarrierEquip[kCarrierCount] = {};
    int dirtyRecipeId[kCarrierCount]     = {};
    int dirtyCount = 0;
    for (int s = 0; s < 6; ++s) {
        int32_t slotEquip = WEP_NOTHING;
        std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
        const uint8_t ready = td[craftOff + s * 8 + 4];
        const FusionRecipe* rec = FindRecipeForCarrier(teamIdx, slotEquip);
        if (rec && ready == 1u && slotEquip >= 0 && slotEquip < kEquipCount && td[OFF_TD_AMMO_ARR + slotEquip] == 0u) {
            int32_t nothing = WEP_NOTHING;
            std::memcpy(td + craftOff + s * 8, &nothing, sizeof(int32_t));
            td[craftOff + s * 8 + 4] = 0u;
            if (dirtyCount < kCarrierCount) {
                dirtyCarrierEquip[dirtyCount] = slotEquip;
                dirtyRecipeId[dirtyCount]     = rec->id;
                ++dirtyCount;
            }
            changed = true;
        }
    }
    if (changed) {
        // Compact non-empty slots leftwards (mirrors FUN_0070ebf0)
        int writeIdx = 0;
        for (int s = 0; s < 6; ++s) {
            int32_t slotEquip = WEP_NOTHING;
            std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
            if (slotEquip != WEP_NOTHING) {
                if (writeIdx != s) {
                    std::memcpy(td + craftOff + writeIdx * 8, td + craftOff + s * 8, 8);
                    int32_t nothing = WEP_NOTHING;
                    std::memcpy(td + craftOff + s * 8, &nothing, sizeof(int32_t));
                    td[craftOff + s * 8 + 4] = 0u;
                }
                ++writeIdx;
            }
        }
        WriteTeamData(tm, teamIdx, td);
        auto* dirtyBase = static_cast<uint8_t*>(tm) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
        for (int i = 0; i < dirtyCount; ++i) {
            const int cEquip = dirtyCarrierEquip[i];
            const int rId    = dirtyRecipeId[i];
            dirtyBase[cEquip] = 1u;
            g_teamState[teamIdx].hasOutput[rId]    = false;
            g_teamState[teamIdx].pendingShots[rId] = 0;
            ReleaseCarrierIfUnused(teamIdx, rId, td);
            if (g_log) {
                g_log("[WeaponFusion] Pruned depleted %s slot (carrier=%d) for team %d",
                      g_recipes[rId].displayName, cEquip, teamIdx);
            }
        }
    }
}

void CancelFusionJob(int teamIdx, PendingFusionJob& job, const char* reason) {
    if (!job.active || teamIdx < 0 || teamIdx >= kMaxTeams) return;
    const FusionRecipe* rec = (job.recipeId >= 0 && job.recipeId < kRecipeCount) ? &g_recipes[job.recipeId] : nullptr;
    const DangerTier tier = job.tier;
    const uint32_t wormHdl = job.forgingWormHandle;
    job = PendingFusionJob{};

    if (!rec) return;

    void* tm = GetTeamMan();
    int refundedEquip = -1;
    const int carrierEquip = FindCarrierEquipForRecipe(teamIdx, rec->id);
    if (tm) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(tm, teamIdx, td);
        const size_t craftOff = DetectCraftSlotsOffset(td);

        // Remove one ready=0 slot for carrierEquip and compact
        bool removed = false;
        for (int s = 0; s < 6; ++s) {
            int32_t slotEquip = WEP_NOTHING;
            std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
            if (carrierEquip >= 0 && slotEquip == carrierEquip && td[craftOff + s * 8 + 4] == 0u) {
                int32_t nothing = WEP_NOTHING;
                std::memcpy(td + craftOff + s * 8, &nothing, sizeof(int32_t));
                td[craftOff + s * 8 + 4] = 0u;
                removed = true;
                break;
            }
        }
        if (removed) {
            int writeIdx = 0;
            for (int s = 0; s < 6; ++s) {
                int32_t slotEquip = WEP_NOTHING;
                std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
                if (slotEquip != WEP_NOTHING) {
                    if (writeIdx != s) {
                        std::memcpy(td + craftOff + writeIdx * 8, td + craftOff + s * 8, 8);
                        int32_t nothing = WEP_NOTHING;
                        std::memcpy(td + craftOff + s * 8, &nothing, sizeof(int32_t));
                        td[craftOff + s * 8 + 4] = 0u;
                    }
                    ++writeIdx;
                }
            }
        }

        // Tier <= 2 refund rule: return 1 of the 2 consumed input weapons (if finite)
        if (tier <= DangerTier::Tier2_Dangerous && ShouldConsumeAmmo()) {
            const bool finA = (td[OFF_TD_AMMO_ARR + rec->inputA] != 0xFFu);
            const bool finB = (td[OFF_TD_AMMO_ARR + rec->inputB] != 0xFFu);
            if (finA && finB) {
                refundedEquip = ((GetTickCount() ^ wormHdl) & 1u) ? rec->inputA : rec->inputB;
            } else if (finA) {
                refundedEquip = rec->inputA;
            } else if (finB) {
                refundedEquip = rec->inputB;
            }
            if (refundedEquip >= 0 && refundedEquip < kEquipCount) {
                const uint8_t cur = td[OFF_TD_AMMO_ARR + refundedEquip];
                td[OFF_TD_AMMO_ARR + refundedEquip] = static_cast<uint8_t>(std::min<int>(99, static_cast<int>(cur) + 1));
            }
        }

        WriteTeamData(tm, teamIdx, td);
        auto* dirtyBase = static_cast<uint8_t*>(tm) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
        if (carrierEquip >= 0) dirtyBase[carrierEquip] = 1u;
        if (refundedEquip >= 0) dirtyBase[refundedEquip] = 1u;
        ReleaseCarrierIfUnused(teamIdx, rec->id, td);
    }

    if (g_toast) {
        char msg[128];
        if (refundedEquip >= 0) {
            std::snprintf(msg, sizeof(msg), "FUSION CANCELLED: %s (+1 %s REFUNDED)",
                          rec->displayName, ShortWeaponLabel(refundedEquip));
        } else {
            std::snprintf(msg, sizeof(msg), "ALERT LVL %u FUSION CANCELLED: %s!",
                          static_cast<unsigned>(tier), rec->displayName);
        }
        g_toast(msg, true);
    }
    if (g_log) {
        g_log("[WeaponFusion] Cancelled %s (tier=%u, team=%d, worm=0x%X, reason=%s, refunded=%d)",
              rec->displayName, static_cast<unsigned>(tier), teamIdx, wormHdl,
              reason ? reason : "unknown", refundedEquip);
    }
}

void CheckDeadForgingWorms() {
    for (int t = 0; t < kMaxTeams; ++t) {
        for (int j = 0; j < kMaxPendingJobs; ++j) {
            auto& job = g_teamState[t].jobs[j];
            if (!job.active || job.tier < DangerTier::Tier2_Dangerous) continue;
            if (job.forgingWormHandle == 0xFFFFFFFFu) continue;
            void* worm = GetWormByHandle(job.forgingWormHandle);
            if (!worm || GetWormHealth(worm) <= 0) {
                CancelFusionJob(t, job, "worm dead/drowned");
            }
        }
    }
}

void PromotePendingFusionsForTeam(int teamIdx) {
    if (teamIdx < 0 || teamIdx >= kMaxTeams) return;

    // First ensure any Tier 2/3 job whose forging worm died is cancelled
    CheckDeadForgingWorms();

    int readyCountByRecipe[kMaxRecipes] = {};
    bool anyCompleted = false;
    for (int j = 0; j < kMaxPendingJobs; ++j) {
        auto& job = g_teamState[teamIdx].jobs[j];
        if (!job.active || job.recipeId < 0 || job.recipeId >= kRecipeCount) continue;
        if (job.turnsRemaining > 0) {
            --job.turnsRemaining;
        }
        if (job.turnsRemaining <= 0) {
            ++readyCountByRecipe[job.recipeId];
            job = PendingFusionJob{};
            anyCompleted = true;
        } else if (g_log) {
            g_log("[WeaponFusion] Team %d forging %s: %d turn(s) remaining (worm=0x%X)",
                  teamIdx, g_recipes[job.recipeId].displayName, job.turnsRemaining, job.forgingWormHandle);
        }
    }
    if (!anyCompleted) return;

    void* tm = GetTeamMan();
    if (!tm) return;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    const size_t craftOff = DetectCraftSlotsOffset(td);
    auto* dirtyBase = static_cast<uint8_t*>(tm) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;

    for (int i = 0; i < kRecipeCount; ++i) {
        const auto& rec = g_recipes[i];
        const int addCount = readyCountByRecipe[rec.id];
        if (addCount <= 0) continue;

        const int carrierEquip = FindCarrierEquipForRecipe(teamIdx, rec.id);
        if (carrierEquip < 0 || carrierEquip >= kEquipCount) continue;

        // Mirror FUN_0070ece0: promote ready=0 -> ready=1 (or deduplicate into existing ready=1 slot)
        int existingReady = -1;
        for (int s = 0; s < 6; ++s) {
            int32_t slotEquip = WEP_NOTHING;
            std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
            if (slotEquip == carrierEquip && td[craftOff + s * 8 + 4] == 1u) {
                existingReady = s;
                break;
            }
        }

        int promoted = 0;
        for (int s = 0; s < 6 && promoted < addCount; ++s) {
            int32_t slotEquip = WEP_NOTHING;
            std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
            if (slotEquip == carrierEquip && td[craftOff + s * 8 + 4] == 0u) {
                if (existingReady >= 0) {
                    int32_t nothing = WEP_NOTHING;
                    std::memcpy(td + craftOff + s * 8, &nothing, sizeof(int32_t));
                    td[craftOff + s * 8 + 4] = 0u;
                } else {
                    td[craftOff + s * 8 + 4] = 1u; // ready = true!
                    existingReady = s;
                }
                ++promoted;
            }
        }

        // Grant finite ammo (+addCount), clearing any scheme-inherited 0xFF (infinite) value
        uint8_t curAmmo = td[OFF_TD_AMMO_ARR + carrierEquip];
        if (curAmmo == 0xFFu) curAmmo = 0u;
        const uint8_t newAmmo = static_cast<uint8_t>(std::min<int>(9, static_cast<int>(curAmmo) + addCount));
        td[OFF_TD_AMMO_ARR + carrierEquip]  = newAmmo;
        td[OFF_TD_DELAY_ARR + carrierEquip] = 0u;

        dirtyBase[carrierEquip] = 1u;
        g_teamState[teamIdx].hasOutput[rec.id]      = true;
        const int triggersPerUse = std::max(1, rec.explodeSpawn.maxTriggers);
        g_teamState[teamIdx].pendingShots[rec.id]  += addCount * triggersPerUse;

        if (g_toast) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "FUSION READY: %s!", rec.displayName);
            g_toast(msg, false);
        }
        if (g_log) {
            g_log("[WeaponFusion] Team %d finished fusion -> %s READY (carrier=%d, slot=%d, ammo=%u, pending=%d)",
                  teamIdx, rec.displayName, carrierEquip, existingReady, newAmmo, g_teamState[teamIdx].pendingShots[rec.id]);
        }
    }

    WriteTeamData(tm, teamIdx, td);
}

void SetFusionMode(void* wpFrame, bool enter) {
    g_inFusionTab = enter;
    if (!wpFrame) return;

    auto** fields = reinterpret_cast<void**>(wpFrame);
    void* tabWeap  = fields[0xC0]; // WeaponPanelTab
    void* tabCraft = fields[0xC1]; // CraftPanelTab

    if (enter) {
        // Ensure vanilla crafting drawer is closed while Fusion tab is active
        auto setCraft = reinterpret_cast<SetCraftModeFn>(ADDR_WP_SET_CRAFTMODE_FN);
        setCraft(wpFrame, 0);
        if (tabWeap) {
            reinterpret_cast<TabVoidFn>(ADDR_TAB_CLOSETAB_FN)(tabWeap);
            reinterpret_cast<uint8_t*>(tabWeap)[0x32C] = 0;
            reinterpret_cast<uint8_t*>(tabWeap)[0x2C4] = 0;
        }
        if (tabCraft) {
            reinterpret_cast<TabVoidFn>(ADDR_TAB_CLOSETAB_FN)(tabCraft);
            reinterpret_cast<uint8_t*>(tabCraft)[0x32C] = 0;
            reinterpret_cast<uint8_t*>(tabCraft)[0x2C4] = 0;
        }
        if (g_tabFusion) {
            reinterpret_cast<TabVoidFn>(ADDR_TAB_OPENTAB_FN)(g_tabFusion);
            reinterpret_cast<uint8_t*>(g_tabFusion)[0x32C] = 1;
            reinterpret_cast<uint8_t*>(g_tabFusion)[0x2C4] = 1;
        }
        if (g_log) g_log("[WeaponFusion] Entered FUSION tab (team=%d)", GetUiTeam());
    } else {
        if (g_tabFusion) {
            reinterpret_cast<TabVoidFn>(ADDR_TAB_CLOSETAB_FN)(g_tabFusion);
            reinterpret_cast<uint8_t*>(g_tabFusion)[0x32C] = 0;
            reinterpret_cast<uint8_t*>(g_tabFusion)[0x2C4] = 0;
        }
        if (g_log) g_log("[WeaponFusion] Exited FUSION tab");
    }

    UpdateIngredientBarVisibility(wpFrame);
    SetWidgetActive(g_boxSlotA,  enter ? 1u : 0u);
    SetWidgetActive(g_boxSlotB,  enter ? 1u : 0u);
    SetWidgetActive(g_boxResult, enter ? 1u : 0u);
    SetWidgetActive(g_btnFuse,   enter ? 1u : 0u);
    SetWidgetActive(g_txtPlus,   enter ? 1u : 0u);
    SetWidgetActive(g_txtArrow,  enter ? 1u : 0u);
    SetWidgetActive(g_txtInfo,   enter ? 1u : 0u);
    if (!enter) {
        SetWidgetActive(g_icoSlotA,  0u);
        SetWidgetActive(g_icoSlotB,  0u);
        SetWidgetActive(g_icoResult, 0u);
    }

    RebuildWpFocus(wpFrame);

    if (enter) {
        UpdateFusionSlotLabels();
    }
}

void ExecuteFusion() {
    const int teamIdx = GetUiTeam();
    void* tm = GetTeamMan();
    if (!tm || teamIdx < 0) {
        if (g_log) g_log("[WeaponFusion] ExecuteFusion aborted: tm=%p teamIdx=%d", tm, teamIdx);
        return;
    }

    if (g_teamState[teamIdx].fusedThisTurn) {
        if (g_log) g_log("[WeaponFusion] Team %d already used its 1 fusion this turn", teamIdx);
        UpdateFusionSlotLabels();
        return;
    }

    const FusionRecipe* rec = FindRecipeByPair(g_slotA, g_slotB);
    if (!rec) {
        if (g_log) g_log("[WeaponFusion] No recipe for pair (%d, %d)", g_slotA, g_slotB);
        return;
    }

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    const size_t craftOff = DetectCraftSlotsOffset(td);
    const size_t dirtyOff = GetDirtyArrayOffset();

    const uint8_t ammoA = td[OFF_TD_AMMO_ARR + rec->inputA];
    const uint8_t ammoB = td[OFF_TD_AMMO_ARR + rec->inputB];
    if (ammoA == 0 || ammoB == 0) {
        if (g_log) {
            g_log("[WeaponFusion] Team %d lacks ammo for %s (inputA=%d:%u, inputB=%d:%u)",
                  teamIdx, rec->displayName, rec->inputA, ammoA, rec->inputB, ammoB);
        }
        return;
    }

    // Find first empty slot in the 6 bottom crafted slots (mirrors FUN_00712720: inserts {equipId, ready=0})
    int targetSlot = -1;
    int32_t sIds[6] = {};
    for (int s = 0; s < 6; ++s) {
        int32_t slotEquip = WEP_NOTHING;
        std::memcpy(&slotEquip, td + craftOff + s * 8, sizeof(int32_t));
        sIds[s] = slotEquip;
        if (slotEquip == WEP_NOTHING && targetSlot == -1) {
            targetSlot = s;
        }
    }
    if (targetSlot == -1) {
        if (g_log) {
            g_log("[WeaponFusion] Team %d crafted slots are full! craftOff=0x%X slots=[%d,%d,%d,%d,%d,%d]",
                  teamIdx, static_cast<unsigned>(craftOff),
                  sIds[0], sIds[1], sIds[2], sIds[3], sIds[4], sIds[5]);
        }
        return;
    }

    // Allocate (or reuse) a Sidecar carrier slot for (teamIdx, rec->id)
    const int carrierEquip = AllocateCarrierForRecipe(teamIdx, rec->id);
    if (carrierEquip < 0 || carrierEquip >= kEquipCount) {
        if (g_log) g_log("[WeaponFusion] Team %d Sidecar carrier pool is full (max 6 distinct fusions)!", teamIdx);
        return;
    }

    if (ShouldConsumeAmmo()) {
        if (td[OFF_TD_AMMO_ARR + rec->inputA] != 0xFFu) --td[OFF_TD_AMMO_ARR + rec->inputA];
        if (td[OFF_TD_AMMO_ARR + rec->inputB] != 0xFFu) --td[OFF_TD_AMMO_ARR + rec->inputB];
    }

    // Ensure carrier never inherits scheme-infinite (0xFF) ammo
    if (td[OFF_TD_AMMO_ARR + carrierEquip] == 0xFFu) {
        td[OFF_TD_AMMO_ARR + carrierEquip] = 0u;
    }

    // Find a free PendingFusionJob slot for this team
    int jobIdx = -1;
    for (int j = 0; j < kMaxPendingJobs; ++j) {
        if (!g_teamState[teamIdx].jobs[j].active) {
            jobIdx = j;
            break;
        }
    }
    if (jobIdx == -1) {
        if (g_log) g_log("[WeaponFusion] Team %d pending fusion job queue is full!", teamIdx);
        return;
    }

    // Queue fused weapon as crafting-in-progress (ready = 0 -> native gears overlay)
    int32_t idVal = carrierEquip;
    std::memcpy(td + craftOff + targetSlot * 8, &idVal, sizeof(int32_t));
    td[craftOff + targetSlot * 8 + 4] = 0u; // ready = false

    WriteTeamData(tm, teamIdx, td);
    auto* dirtyBase = static_cast<uint8_t*>(tm) + dirtyOff + static_cast<size_t>(teamIdx) * kEquipCount;
    dirtyBase[rec->inputA]   = 1u;
    dirtyBase[rec->inputB]   = 1u;
    dirtyBase[carrierEquip]  = 1u;

    void* curWorm = GetCurrentWorm();
    const uint32_t wormHandle = GetWormHandle(curWorm);

    auto& job = g_teamState[teamIdx].jobs[jobIdx];
    job.active            = true;
    job.recipeId          = rec->id;
    job.forgingWormHandle = wormHandle;
    job.turnsRemaining    = static_cast<int>(rec->buildTurns);
    job.tier              = rec->dangerTier;

    g_teamState[teamIdx].fusedThisTurn = true;
    g_slotA = -1;
    g_slotB = -1;
    UpdateFusionSlotLabels();

    // Immediately exit Fusion tab and auto-skip the active worm's turn (no weapon firing allowed!)
    if (g_wpFrame) {
        SetFusionMode(g_wpFrame, false);
    }
    g_pendingSkipTurn = true;

    if (g_toast) {
        char msg[128];
        if (rec->dangerTier == DangerTier::Tier1_Safe) {
            std::snprintf(msg, sizeof(msg), "FUSION STARTED: %s (%u TURN)",
                          rec->displayName, rec->buildTurns);
        } else {
            std::snprintf(msg, sizeof(msg), "ALERT LVL %u FUSION: %s (%u TURNS) - HIT WORM TO CANCEL!",
                          static_cast<unsigned>(rec->dangerTier), rec->displayName, rec->buildTurns);
        }
        g_toast(msg, true);
    }

    if (g_log) {
        g_log("[WeaponFusion] Team %d started Tier %u fusion (%d + %d) -> %s (slot=%d, turns=%u, worm=0x%X, autoSkip=1)",
              teamIdx, static_cast<unsigned>(rec->dangerTier), rec->inputA, rec->inputB,
              rec->displayName, targetSlot, rec->buildTurns, wormHandle);
    }
}

void* CreateNativeTex(void* scene, const uint32_t* pParentId, uint32_t texTag, int layer, float x, float y, float w, float h) {
    if (!scene || !pParentId || texTag == 0u) return nullptr;
    auto createWidget = reinterpret_cast<CreateWidgetFn>(ADDR_CREATE_WIDGET_FN);
    auto setWidth     = reinterpret_cast<SetFloatFn>(ADDR_SET_WIDTH_FN);
    auto setHeight    = reinterpret_cast<SetFloatFn>(ADDR_SET_HEIGHT_FN);
    void* tex = createWidget(scene, texTag, pParentId, layer);
    if (!tex) return nullptr;
    auto* p = reinterpret_cast<uint8_t*>(tex);
    *reinterpret_cast<uint32_t*>(p + 0x10) &= 0xFFF7FFFFu; // non-focusable
    setWidth(tex, w);
    setHeight(tex, h);
    SetWidgetPos(tex, x, y);
    SetWidgetColor(tex, 0xFFFFFFFFu);
    SetWidgetActive(tex, 0u);
    return tex;
}

void* CreateNativeTxt(void* scene, const uint32_t* pParentId, void* templateTxt, int layer, const char* text, float x, float y, float w, float h) {
    if (!scene || !pParentId || !templateTxt) return nullptr;
    const uint32_t txtTag = (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(templateTxt) + 0x04)) >> 16;
    if (txtTag == 0u) return nullptr;
    auto createWidget = reinterpret_cast<CreateWidgetFn>(ADDR_CREATE_WIDGET_FN);
    auto setWidth     = reinterpret_cast<SetFloatFn>(ADDR_SET_WIDTH_FN);
    auto setHeight    = reinterpret_cast<SetFloatFn>(ADDR_SET_HEIGHT_FN);
    void* txt = createWidget(scene, txtTag, pParentId, layer);
    if (!txt) return nullptr;
    auto* p   = reinterpret_cast<uint8_t*>(txt);
    auto* tpl = reinterpret_cast<const uint8_t*>(templateTxt);
    *reinterpret_cast<uint32_t*>(p + 0x10) &= 0xFFF7FFFFu; // non-focusable
    // Copy native font pointer from template cIP2_2DTxt (+0x12B0) and center alignment (+0x12B4 = 0)
    *reinterpret_cast<void**>(p + 0x12B0)    = *reinterpret_cast<void* const*>(tpl + 0x12B0);
    *reinterpret_cast<uint32_t*>(p + 0x12B4) = 0u;
    setWidth(txt, w);
    setHeight(txt, h);
    SetWidgetPos(txt, x, y);
    SetTxtLabel(txt, text, 0xFFFFFFFFu);
    SetWidgetActive(txt, 0u);
    return txt;
}

void* CreateNativeButton(void* scene, const uint32_t* pParentId, void* templateTab, int layer, const char* title, float x, float y, float w, float h) {
    auto createWidget = reinterpret_cast<CreateWidgetFn>(ADDR_CREATE_WIDGET_FN);
    auto cstrAssign   = reinterpret_cast<CStrAssignFn>(ADDR_CSTR_ASSIGN_FN);
    auto applyStyle   = reinterpret_cast<ApplyStyleFn>(ADDR_APPLY_STYLE_FN);
    auto tabSetFont   = reinterpret_cast<TabSetFontFn>(ADDR_TAB_SETFONT_FN);
    auto setWidth     = reinterpret_cast<SetFloatFn>(ADDR_SET_WIDTH_FN);
    auto setHeight    = reinterpret_cast<SetFloatFn>(ADDR_SET_HEIGHT_FN);
    auto setTitle     = reinterpret_cast<SetTitleFn>(ADDR_TAB_SETTITLE_FN);

    const uint16_t tabTag = *reinterpret_cast<const uint16_t*>(ADDR_TAB_TYPETAG);
    void* btn = createWidget(scene, tabTag, pParentId, layer);
    if (!btn) return nullptr;

    auto* b = reinterpret_cast<uint8_t*>(btn);
    const auto* tpl = reinterpret_cast<const uint8_t*>(templateTab);

    // Apply native "WeaponPanelTab" style + font (verified via FUN_007fba80 @ 0x007FCCAE)
    cstrAssign(b + 0x1A8, "WeaponPanelTab");
    applyStyle(btn, 0x80u);
    if (tpl) {
        uint32_t fId = *reinterpret_cast<const uint32_t*>(tpl + 0x2D4);
        if (fId != 0) tabSetFont(btn, &fId);
        // Copy exact clickable/focusable flags & focus group from native WeaponPanelTab!
        *reinterpret_cast<uint32_t*>(b + 0x10) = *reinterpret_cast<const uint32_t*>(tpl + 0x10);
        std::memcpy(b + 0x23C, tpl + 0x23C, 8);
    }

    b[0x30C] = 0;
    *reinterpret_cast<uint32_t*>(b + 0x300) = 0;
    b[0x2C5] = 1;
    b[0x2C6] = 0;

    auto* vtbl = *reinterpret_cast<void***>(btn);
    using SetFlagFn = void (__thiscall*)(void*, uint32_t);
    reinterpret_cast<SetFlagFn>(vtbl[0x15C / 4])(btn, 0u);

    SetWidgetActive(btn, 1u);
    setWidth(btn, w);
    setHeight(btn, h);
    SetWidgetPos(btn, x, y);
    setTitle(btn, title, 0);
    MarkDirty(btn);
    return btn;
}

void EnsureFusionWidgets(void* wpFrame) {
    if (!wpFrame || !IsModEnabled()) return;
    if (g_wpFrame == wpFrame) {
        const bool en = IsModEnabled();
        if (g_tabFusion) {
            SetWidgetActive(g_tabFusion, en ? 1u : 0u);
            LayoutWeaponPanelTabs(wpFrame);
        }
        if (!en && g_inFusionTab) {
            SetFusionMode(wpFrame, false);
        }
        return;
    }

    // Fresh WeaponPanel instance (new match)
    ResolveCarrierPool();
    g_wpFrame     = wpFrame;
    g_tabFusion   = nullptr;
    g_btnFuse     = nullptr;
    g_boxSlotA    = nullptr;
    g_boxSlotB    = nullptr;
    g_boxResult   = nullptr;
    g_icoSlotA    = nullptr;
    g_icoSlotB    = nullptr;
    g_icoResult   = nullptr;
    g_txtPlus     = nullptr;
    g_txtArrow    = nullptr;
    g_txtInfo     = nullptr;
    for (int s = 0; s < 6; ++s) {
        g_slotGearAni[s]  = nullptr;
        g_slotGearInit[s] = false;
        g_craftedCells[s] = nullptr;
    }
    g_inFusionTab = false;
    g_savedIngY   = false;
    g_slotA       = -1;
    g_slotB       = -1;
    g_pendingSkipTurn          = false;
    g_detectedCraftSlotsOffset = 0;
    g_lastTurnMainState        = -1;
    for (int t = 0; t < kMaxTeams; ++t) {
        g_teamState[t] = TeamFusionState{};
    }

    void* scene = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(wpFrame) + 0x110);
    if (!scene) return;

    const uint32_t* pFrameId = GetWidgetIdPtr(wpFrame);
    auto** fields = reinterpret_cast<void**>(wpFrame);
    const bool craftDisabled = projectwmd::wild_modes::IsCraftingDisabledForMatch();
    void* tabWeap  = fields[0xC0];
    void* tabCraft = craftDisabled ? nullptr : fields[0xC1];
    void* ing0     = craftDisabled ? nullptr : fields[0xB7];
    if (!tabWeap || !pFrameId) return;

    void* tplTab = tabCraft ? tabCraft : tabWeap;
    const float fusionTabX = tabCraft ? (GetWidgetX(tabCraft) + 106.0f) : (GetWidgetX(tabWeap) + 122.0f);
    const float fusionTabY = tabCraft ? GetWidgetY(tabCraft) : GetWidgetY(tabWeap);

    g_tabFusion = CreateNativeButton(scene, pFrameId, tplTab, 5, "FUSION", fusionTabX, fusionTabY, 106.0f, 34.0f);
    if (g_tabFusion) {
        // Link focus navigation from previous tab -> FUSION tab
        const uint32_t* pFusionId = GetWidgetIdPtr(g_tabFusion);
        const uint32_t* pPrevId   = GetWidgetIdPtr(tplTab);
        if (pFusionId && pPrevId) {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(tplTab) + 0x248)      = *pFusionId;
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(g_tabFusion) + 0x244) = *pPrevId;
        }
        SetWidgetActive(g_tabFusion, IsModEnabled() ? 1u : 0u);
    }

    // Bottom Fusion bar on Layer 16/17 (clean dark-teal square slots + weapon icons + compact FUSE button):
    //   Top row:    [Slot 1]  +  [Slot 2]  =  [Result]      [ FUSE ]
    //   Bottom row:            HOLY AIRSTRIKE [ALERT 3 - 3T]
    const float bottomY = ing0 ? GetWidgetY(ing0) : -240.0f;
    const float rowTopY = bottomY + 7.0f;
    const float rowBotY = bottomY - 25.0f;

    const uint32_t texTag = ing0
        ? ((*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(ing0) + 0x04)) >> 16)
        : 0u;
    void* txtTpl = fields[0xB0]; // verified genuine cIP2_2DTxt in cIP2_WP_Frame::Init (0x007FBF4F)
    const uint32_t boxResId = GetOrCreateSlotBoxResId();

    g_boxSlotA  = CreateNativeTex(scene, pFrameId, texTag, 16, -138.0f, rowTopY, 38.0f, 38.0f);
    g_boxSlotB  = CreateNativeTex(scene, pFrameId, texTag, 16,  -78.0f, rowTopY, 38.0f, 38.0f);
    g_boxResult = CreateNativeTex(scene, pFrameId, texTag, 16,  -18.0f, rowTopY, 38.0f, 38.0f);
    if (boxResId != 0u) {
        SetTexResIdNative(g_boxSlotA,  boxResId);
        SetTexResIdNative(g_boxSlotB,  boxResId);
        SetTexResIdNative(g_boxResult, boxResId);
    }

    g_icoSlotA  = CreateNativeTex(scene, pFrameId, texTag, 17, -138.0f, rowTopY, 32.0f, 32.0f);
    g_icoSlotB  = CreateNativeTex(scene, pFrameId, texTag, 17,  -78.0f, rowTopY, 32.0f, 32.0f);
    g_icoResult = CreateNativeTex(scene, pFrameId, texTag, 17,  -18.0f, rowTopY, 32.0f, 32.0f);

    g_txtPlus  = CreateNativeTxt(scene, pFrameId, txtTpl, 17, "+", -108.0f, rowTopY + 2.0f,  22.0f, 24.0f);
    g_txtArrow = CreateNativeTxt(scene, pFrameId, txtTpl, 17, "=",  -48.0f, rowTopY + 2.0f,  22.0f, 24.0f);
    g_btnFuse  = CreateNativeButton(scene, pFrameId, tplTab, 16, "FUSE", 94.0f, rowTopY, 114.0f, 36.0f);
    g_txtInfo  = CreateNativeTxt(scene, pFrameId, txtTpl, 17, "SELECT 2 WEAPONS TO FUSE", 0.0f, rowBotY, 320.0f, 22.0f);

    SetWidgetActive(g_boxSlotA,  0u);
    SetWidgetActive(g_boxSlotB,  0u);
    SetWidgetActive(g_boxResult, 0u);
    SetWidgetActive(g_btnFuse,   0u);
    SetWidgetActive(g_icoSlotA,  0u);
    SetWidgetActive(g_icoSlotB,  0u);
    SetWidgetActive(g_icoResult, 0u);
    SetWidgetActive(g_txtPlus,   0u);
    SetWidgetActive(g_txtArrow,  0u);
    SetWidgetActive(g_txtInfo,   0u);

    // Clone the exact native cIP2_2DAni spinning-gear widget (fields[0xC2]) for all 6 crafted slots!
    void* origGear = fields[0xC2];
    if (origGear) {
        const uint32_t aniTag = (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(origGear) + 0x04)) >> 16;
        const float gearW = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(origGear) + 0xD0);
        const float gearH = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(origGear) + 0xD4);
        auto createWidget = reinterpret_cast<CreateWidgetFn>(ADDR_CREATE_WIDGET_FN);
        auto setWidth     = reinterpret_cast<SetFloatFn>(ADDR_SET_WIDTH_FN);
        auto setHeight    = reinterpret_cast<SetFloatFn>(ADDR_SET_HEIGHT_FN);
        for (int s = 0; s < 6; ++s) {
            void* ani = (aniTag != 0u) ? createWidget(scene, aniTag, pFrameId, 17) : nullptr;
            if (ani) {
                *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(ani) + 0x10) &= 0xFFF7FFFFu;
                if (gearW > 1.0f) setWidth(ani, gearW);
                if (gearH > 1.0f) setHeight(ani, gearH);
                SetWidgetActive(ani, 0u);
            }
            g_slotGearAni[s]  = ani;
            g_slotGearInit[s] = false;
        }
    }

    LayoutWeaponPanelTabs(wpFrame);
    RebuildWpFocus(wpFrame);

    if (g_log) {
        g_log("[WeaponFusion] Injected native FUSION tab & bottom Fusion controls into WeaponPanel (%p)", wpFrame);
    }
}

// ============================================================================
// Hooked Methods
// ============================================================================

void __fastcall Hook_WP_Frame_Tick(void* wpFrame, void*) {
    auto orig = reinterpret_cast<WpFrameTickFn>(ADDR_WP_FRAME_TICK_ORIG);
    if (!IsModEnabled()) {
        for (int s = 0; s < 6; ++s) {
            g_craftedCells[s] = nullptr;
        }
        orig(wpFrame);
        return;
    }

    EnsureFusionWidgets(wpFrame);

    // Keep Sidecar carriers morphed to the currently viewing team's bound fusion recipes
    SyncCarriersForTeam(GetUiTeam());

    // If user clicked WEAPONS or CRAFTING tab, exit Fusion mode cleanly
    if (g_inFusionTab && wpFrame) {
        auto** fields = reinterpret_cast<void**>(wpFrame);
        const bool craftDisabled = projectwmd::wild_modes::IsCraftingDisabledForMatch();
        void* tabWeap  = fields[0xC0];
        void* tabCraft = craftDisabled ? nullptr : fields[0xC1];
        const bool weapOpen  = tabWeap  && (*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tabWeap) + 0x32C) != 0);
        const bool craftOpen = tabCraft && (*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tabCraft) + 0x32C) != 0);
        if (weapOpen || craftOpen) {
            SetFusionMode(wpFrame, false);
        }
    }

    orig(wpFrame);

    // Keep crafting ingredient icons/counts visible ONLY in the CRAFTING tab
    UpdateIngredientBarVisibility(wpFrame);

    // Keep spinning gears animated on ALL simultaneous in-progress crafted/fused slots
    UpdateMultiSlotSpinningGears(wpFrame);
}

void __fastcall Hook_WP_Cell_Tick(void* cell, void*) {
    auto orig = reinterpret_cast<WpCellTickFn>(ADDR_WP_CELL_TICK_ORIG);
    if (!cell || !IsModEnabled()) {
        orig(cell);
        return;
    }

    auto* p = reinterpret_cast<uint8_t*>(cell);
    const uint8_t isCraftedSlot = p[0x2CC];
    if (isCraftedSlot != 0) {
        // Clear stale crafted cell pointers if we entered a new match/scene before EnsureFusionWidgets ran
        void* cellScene = *reinterpret_cast<void**>(p + 0x110);
        for (int s = 0; s < 6; ++s) {
            if (g_craftedCells[s]) {
                void* trackedScene = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(g_craftedCells[s]) + 0x110);
                if (trackedScene != cellScene) {
                    for (int k = 0; k < 6; ++k) g_craftedCells[k] = nullptr;
                    break;
                }
            }
        }
        // Track each crafted slot widget by horizontal order (left-to-right 0..5) for multi-slot gears
        bool known = false;
        for (int s = 0; s < 6; ++s) {
            if (g_craftedCells[s] == cell) { known = true; break; }
        }
        if (!known) {
            for (int s = 0; s < 6; ++s) {
                if (!g_craftedCells[s]) { g_craftedCells[s] = cell; break; }
            }
            // Keep g_craftedCells sorted left-to-right by X position
            for (int i = 0; i < 6; ++i) {
                for (int j = i + 1; j < 6; ++j) {
                    if (g_craftedCells[i] && g_craftedCells[j] &&
                        GetWidgetX(g_craftedCells[j]) < GetWidgetX(g_craftedCells[i])) {
                        std::swap(g_craftedCells[i], g_craftedCells[j]);
                    }
                }
            }
        }

        orig(cell);
        const int32_t craftEquipId = *reinterpret_cast<const int32_t*>(p + 0x2BC);
        const FusionRecipe* rec = FindRecipeByOutput(craftEquipId);
        if (rec && rec->useBrightCraftIcon && *reinterpret_cast<const int32_t*>(p + 0x2C8) == 2) {
            *reinterpret_cast<int32_t*>(p + 0x2C8) = 1;
        }
        return;
    }

    const int32_t equipId = *reinterpret_cast<const int32_t*>(p + 0x2BC);
    if (equipId < 0 || equipId >= kEquipCount || equipId == WEP_NOTHING) {
        orig(cell);
        return;
    }

    // In Fusion tab, temporarily present non-weapon cells as WEP_NOTHING so the engine
    // natively hides their icon & ammo count while keeping the green grid slot intact.
    if (g_inFusionTab && !IsFusionEligibleWeapon(equipId)) {
        *reinterpret_cast<int32_t*>(p + 0x2BC) = WEP_NOTHING;
        orig(cell);
        *reinterpret_cast<int32_t*>(p + 0x2BC) = equipId;
        *reinterpret_cast<int32_t*>(p + 0x2C8) = 0;
        *reinterpret_cast<void**>(p + 0x2A8)   = nullptr;
        return;
    }

    orig(cell);

    if (!g_inFusionTab) return;

    const int teamIdx = GetUiTeam();
    const bool lockedThisTurn = (teamIdx >= 0 && teamIdx < kMaxTeams && g_teamState[teamIdx].fusedThisTurn);
    const uint8_t ammo = GetTeamAmmo(teamIdx, equipId);
    const bool selected = !lockedThisTurn && (equipId == g_slotA || equipId == g_slotB);

    // 3 = highlighted/selected, 1 = available, 2 = dimmed/unavailable (or turn fusion limit reached)
    *reinterpret_cast<int32_t*>(p + 0x2C8) = selected ? 3 : ((!lockedThisTurn && ammo > 0) ? 1 : 2);
}

uint32_t __fastcall Hook_WP_Cell_OnInput(void* cell, void*, uint8_t pressed, uint32_t a2, uint32_t a3) {
    if (!IsModEnabled()) {
        auto orig = reinterpret_cast<WpCellInputFn>(ADDR_WP_CELL_INPUT_ORIG);
        return orig(cell, pressed, a2, a3);
    }
    if (cell && pressed == 0) {
        auto* p = reinterpret_cast<uint8_t*>(cell);
        const uint8_t isCraftedSlot = p[0x2CC];
        const int32_t equipId = *reinterpret_cast<const int32_t*>(p + 0x2BC);
        if (!g_inFusionTab) {
            const int teamIdx = GetUiTeam();
            if (teamIdx >= 0 && teamIdx < kMaxTeams) {
                if (isCraftedSlot != 0) {
                    if (const FusionRecipe* rec = FindRecipeByOutput(equipId)) {
                        // Ensure carrier's EquipTable, EquipScript, and GadgetMan poser match this recipe before orig() equips it!
                        MorphCarrierToRecipe(equipId, *rec);
                        const int triggersPerUse = std::max(1, rec->explodeSpawn.maxTriggers);
                        if (g_teamState[teamIdx].pendingShots[rec->id] <= 0) {
                            g_teamState[teamIdx].pendingShots[rec->id] = triggersPerUse;
                        }
                        g_teamState[teamIdx].hasOutput[rec->id] = true;
                        g_teamState[teamIdx].equippedRecipe = rec->id;
                        if (g_log) {
                            g_log("[WeaponFusion] Equipped %s (team=%d, pending=%d)",
                                  rec->displayName, teamIdx, g_teamState[teamIdx].pendingShots[rec->id]);
                        }
                    } else {
                        g_teamState[teamIdx].equippedRecipe = -1;
                    }
                } else {
                    g_teamState[teamIdx].equippedRecipe = -1;
                }
            }
        }
    }
    if (g_inFusionTab && cell && pressed == 0) {
        auto* p = reinterpret_cast<uint8_t*>(cell);
        const uint8_t isCraftedSlot = p[0x2CC];
        if (isCraftedSlot == 0) {
            const int32_t equipId = *reinterpret_cast<const int32_t*>(p + 0x2BC);
            if (!IsFusionEligibleWeapon(equipId)) {
                return 0; // Block non-weapon items inside Fusion tab
            }
            const int teamIdx = GetUiTeam();
            if (teamIdx >= 0 && teamIdx < kMaxTeams && g_teamState[teamIdx].fusedThisTurn) {
                return 0; // Already fused once this turn
            }
            const uint8_t ammo = GetTeamAmmo(teamIdx, equipId);
            if (ammo > 0) {
                if (g_slotA == equipId) {
                    g_slotA = -1;
                } else if (g_slotB == equipId) {
                    g_slotB = -1;
                } else if (g_slotA == -1) {
                    g_slotA = equipId;
                } else if (g_slotB == -1) {
                    g_slotB = equipId;
                } else {
                    g_slotB = equipId;
                }
                UpdateFusionSlotLabels();
                if (g_log) {
                    g_log("[WeaponFusion] Cell clicked: equip=%d team=%d ammo=%u -> slotA=%d slotB=%d",
                          equipId, teamIdx, ammo, g_slotA, g_slotB);
                }
            }
            return 0; // Consume click inside Fusion tab
        }
    }

    auto orig = reinterpret_cast<WpCellInputFn>(ADDR_WP_CELL_INPUT_ORIG);
    return orig(cell, pressed, a2, a3);
}

// Generic data-driven OnExplode handler for ANY fusion with an ExplodeSpawnRule!
// Routes BazookaPayload, GrenadePayload, HomingMissilePayload (and future payloads) automatically
// based on the active team's equipped Sidecar fusion recipe.
void HandleActiveRecipeOnExplode(void* payload, float* hitPos, uintptr_t origAddr, int baseWeaponId) {
    uint8_t  descBuf[0xB0] = {};
    float    posVel[4]     = {};
    int32_t  spawnerId     = -1;
    uint32_t ownerMeta[3]  = {};
    uint8_t  ownerFlag     = 0;
    float    dropTime      = 0.0f;
    bool     shouldSpawn   = false;
    const int activeTeam   = GetActiveTeam();

    const FusionRecipe* rec = nullptr;
    if (payload && hitPos && IsModEnabled() && activeTeam >= 0 && activeTeam < kMaxTeams) {
        const int eqRec = g_teamState[activeTeam].equippedRecipe;
        if (eqRec >= 0 && eqRec < kRecipeCount && g_recipes[eqRec].visualBaseEquip == baseWeaponId) {
            rec = &g_recipes[eqRec];
        }
        if (rec && rec->explodeSpawn.enabled) {
            const bool hasPending = (g_teamState[activeTeam].pendingShots[rec->id] > 0);
            if (hasPending) {
                --g_teamState[activeTeam].pendingShots[rec->id];
                const auto* p = reinterpret_cast<const uint8_t*>(payload);
                posVel[0] = hitPos[0];
                posVel[1] = hitPos[1] - 12.0f; // slightly above impact point to clear the crater floor
                posVel[2] = rec->explodeSpawn.velX;
                posVel[3] = rec->explodeSpawn.velY;

                std::memcpy(&spawnerId, p + 0x294, sizeof(int32_t));   // physics entity collision ID
                std::memcpy(ownerMeta,  p + 0x810, sizeof(ownerMeta)); // ownerTeam, ownerWorm, ownerVehicle
                std::memcpy(&dropTime,  p + 0x820, sizeof(float));     // BasePayload::m_dropTime
                ownerFlag = p[0x83D];
                shouldSpawn = std::isfinite(posVel[0]) && std::isfinite(posVel[1]);

                if (g_log) {
                    g_log("[WeaponFusion] %s OnExplode: team=%d spawnerId=%d dropTime=%.2f pendingLeft=%d pos=(%.1f, %.1f)",
                          rec->displayName, activeTeam, spawnerId, dropTime,
                          g_teamState[activeTeam].pendingShots[rec->id],
                          posVel[0], posVel[1]);
                }
            }
        }
    }

    auto orig = reinterpret_cast<OnExplodeFn>(origAddr);
    orig(payload, hitPos);

    if (shouldSpawn && rec) {
        void* payloadMan = *reinterpret_cast<void* const*>(ADDR_PAYLOADMAN_SINGLETON);
        auto initDesc    = reinterpret_cast<SpawnDescInitFn>(ADDR_SPAWNDESC_INIT_FN);
        auto spawnFn     = reinterpret_cast<SpawnPayloadFn>(ADDR_SPAWN_PAYLOAD_FN);
        auto getScriptFn = reinterpret_cast<GetEquipScriptFn>(ADDR_GET_EQUIP_SCRIPT_FN);
        if (!payloadMan || !initDesc || !spawnFn) return;

        const auto& rule = rec->explodeSpawn;
        const int count = std::clamp(rule.count, 1, 8);
        void* childScript = getScriptFn ? getScriptFn(rule.scriptEquip) : nullptr;
        for (int k = 0; k < count; ++k) {
            const float centerOffset = static_cast<float>(k) - (static_cast<float>(count - 1) * 0.5f);
            float pv[4] = {
                posVel[0] + centerOffset * 4.0f,
                posVel[1],
                rule.velX + centerOffset * rule.spreadVelX,
                rule.velY - std::fabs(centerOffset) * 1.2f
            };
            std::memset(descBuf, 0, sizeof(descBuf));
            initDesc(descBuf, rule.payloadType, pv, -1);
            std::memcpy(descBuf + 0x14, &spawnerId, sizeof(int32_t));
            std::memcpy(descBuf + 0x20, ownerMeta,  sizeof(ownerMeta));
            descBuf[0x30] = 1u;
            descBuf[0x31] = ownerFlag;
            std::memcpy(descBuf + 0x38, &childScript, sizeof(void*));
            const uint32_t zero32 = 0;
            std::memcpy(descBuf + 0x3C, &zero32, sizeof(uint32_t));
            std::memcpy(descBuf + 0x40, &dropTime, sizeof(float));
            std::memcpy(descBuf + 0x6C, &rule.fuseSecs, sizeof(float));
            spawnFn(payloadMan, descBuf);
        }
        if (g_log) {
            g_log("[WeaponFusion] %s exploded at (%.1f, %.1f) -> spawned %dx payload=%d (script=%p, fuse=%.1fs)!",
                  rec->displayName, posVel[0], posVel[1], count, rule.payloadType, childScript, rule.fuseSecs);
        }

        PruneEmptyFusedSlots(activeTeam);
    }
}

void __fastcall Hook_AnyPayload_OnExplode(void* payload, void*, float* hitPos) {
    uintptr_t origAddr = ADDR_BAZOOKA_EXPL_ORIG;
    int       baseWep  = -1;
    if (payload) {
        const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(payload);
        const auto& slots = projectwmd::addr::Get().payload_expl_slots;
        for (const auto& s : slots) {
            if (s.vtBase == vt) {
                origAddr = s.origFn;
                baseWep  = s.equipId;
                break;
            }
        }
    }
    HandleActiveRecipeOnExplode(payload, hitPos, origAddr, baseWep);
}

// Generic hook on PayloadMan::SpawnPayload callsites for DropSwapRule fusions
// (HOLY AIRSTRIKE, FRAG AIRSTRIKE, FRAG CARPET BOMB, FRAG ARMAGEDDON, etc.)
void* __fastcall Hook_SpawnPayload(void* payloadMan, void*, void* desc) {
    const FusionRecipe* tintedRec = nullptr;
    if (desc && IsModEnabled()) {
        int32_t payloadType = -1;
        std::memcpy(&payloadType, desc, sizeof(int32_t));

        const int activeTeam = GetActiveTeam();
        if (activeTeam >= 0 && activeTeam < kMaxTeams) {
            const int eqRec = g_teamState[activeTeam].equippedRecipe;
            if (eqRec >= 0 && eqRec < kRecipeCount) {
                const auto& rec = g_recipes[eqRec];
                const auto& dr  = rec.dropSwap;
                if (dr.enabled && payloadType == dr.matchPayload && g_teamState[activeTeam].hasOutput[rec.id]) {
                    const uint64_t nowMs = GetTickCount64();
                    if (nowMs - g_holyStrikeLastDropMs > 2500ull) {
                        g_holyStrikeDropIdx = 0;
                    }
                    g_holyStrikeLastDropMs = nowMs;
                    const int idx = g_holyStrikeDropIdx++;

                    if ((dr.maxDrops > 0 && idx >= dr.maxDrops) ||
                        (dr.keepEveryNth > 1 && (idx % dr.keepEveryNth) != 0)) {
                        return nullptr;
                    }

                    auto* d = static_cast<uint8_t*>(desc);
                    auto getScriptFn = reinterpret_cast<GetEquipScriptFn>(ADDR_GET_EQUIP_SCRIPT_FN);
                    void* newScript  = getScriptFn ? getScriptFn(dr.scriptEquip) : nullptr;
                    std::memcpy(d + 0x00, &dr.newPayload, sizeof(int32_t));
                    if (newScript) {
                        std::memcpy(d + 0x38, &newScript, sizeof(void*));
                    }
                    std::memcpy(d + 0x6C, &dr.fuseSecs, sizeof(float));
                    tintedRec = &rec;

                    if (g_log && idx < 6) {
                        g_log("[WeaponFusion] %s drop #%d (srcPayload=%d) -> payload=%d (team=%d, fuse=%.1fs)",
                              rec.displayName, idx, payloadType, dr.newPayload, activeTeam, dr.fuseSecs);
                    }
                }
            }
        }
    }
    auto orig = reinterpret_cast<SpawnPayloadFn>(ADDR_SPAWN_PAYLOAD_FN);
    void* child = orig(payloadMan, desc);
    if (child && tintedRec && tintedRec->projectileTint.enabled) {
        // BasePayload + 0xB5C (param_1[0x2d7]) = visual render node
        void* visNode = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(child) + 0xB5C);
        ApplyVisualNodeTint(visNode, tintedRec->projectileTint);
    }
    return child;
}

// Discover AirStrikeBomber_01..04 XImage OpenGL texture IDs inside XMeshInstance->GetContainer()
// using the engine's native XFindByName object (verified in FUN_008d9870).
void DiscoverPlaneGlTextures(void* planeNode) {
    if (g_planeGlScanned || !planeNode) return;
    void* meshInst = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(planeNode) + 0x40C);
    if (!meshInst) return;
    void* container = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(meshInst) + 0xA0);
    if (!container) return;

    const uintptr_t createXomAddr = ADDR_CREATE_XOM_OBJ_FN;
    const uintptr_t findClsAddr   = ADDR_XFINDBYNAME_CLS;
    if (!createXomAddr || !findClsAddr) return;

    g_planeGlScanned = true;
    using CreateXomFn  = void* (__cdecl*)(void* cls);
    using AddRefFn     = void  (__stdcall*)(void* obj);
    using SetNameFn    = void  (__stdcall*)(void* obj, const char* name);
    using FindFn       = int   (__stdcall*)(void* obj, void* container);
    using GetResultFn  = void* (__stdcall*)(void* obj);

    static const char* kNames[4] = {
        "AirStrikeBomber_01", "AirStrikeBomber_02", "AirStrikeBomber_03", "AirStrikeBomber_04"
    };

    for (int i = 0; i < 4; ++i) {
        void* finder = reinterpret_cast<CreateXomFn>(createXomAddr)(reinterpret_cast<void*>(findClsAddr));
        if (!finder) break;
        auto* vtbl = *reinterpret_cast<void***>(finder);
        if (!vtbl || !vtbl[0x08 / 4] || !vtbl[0x0C / 4] || !vtbl[0x14 / 4] || !vtbl[0x2C / 4] || !vtbl[0x34 / 4]) {
            break;
        }
        reinterpret_cast<AddRefFn>(vtbl[0x08 / 4])(finder);
        reinterpret_cast<SetNameFn>(vtbl[0x2C / 4])(finder, kNames[i]);
        const int foundIdx = reinterpret_cast<FindFn>(vtbl[0x14 / 4])(finder, container);
        if (foundIdx >= 0) {
            void* xImg = reinterpret_cast<GetResultFn>(vtbl[0x34 / 4])(finder);
            if (xImg) {
                auto* ib = reinterpret_cast<const uint8_t*>(xImg);
                const uint16_t w = *reinterpret_cast<const uint16_t*>(ib + 0x34);
                const uint16_t h = *reinterpret_cast<const uint16_t*>(ib + 0x36);
                const uint32_t texId = *reinterpret_cast<const uint32_t*>(ib + 0x48);
                if (texId != 0u && w > 0 && w <= 2048 && h > 0 && h <= 2048 && g_planeGlCount < 4) {
                    auto& slot = g_planeGlSlots[g_planeGlCount++];
                    slot.texId = texId;
                    slot.w     = static_cast<int>(w);
                    slot.h     = static_cast<int>(h);
                    if (g_log) {
                        g_log("[WeaponFusion] Found plane XImage '%s' -> GLuint=%u (%dx%d)",
                              kNames[i], texId, slot.w, slot.h);
                    }
                }
            }
        }
        reinterpret_cast<AddRefFn>(vtbl[0x0C / 4])(finder); // Release
    }
}

void ApplyPendingPlaneGlRecolor() {
    if (g_planeGlCount <= 0 || g_curPlaneTint == g_wantPlaneTint) return;

    HMODULE hGl = GetModuleHandleA("opengl32.dll");
    if (!hGl) return;

    using GlGetIntFn     = void (__stdcall*)(uint32_t pname, int32_t* params);
    using GlBindTexFn    = void (__stdcall*)(uint32_t target, uint32_t tex);
    using GlGetTexImgFn  = void (__stdcall*)(uint32_t target, int32_t level, uint32_t format, uint32_t type, void* pixels);
    using GlTexImage2DFn = void (__stdcall*)(uint32_t target, int32_t level, int32_t internalFormat, int32_t w, int32_t h, int32_t border, uint32_t format, uint32_t type, const void* pixels);

    auto pGetInt    = reinterpret_cast<GlGetIntFn>(reinterpret_cast<void*>(GetProcAddress(hGl, "glGetIntegerv")));
    auto pBindTex   = reinterpret_cast<GlBindTexFn>(reinterpret_cast<void*>(GetProcAddress(hGl, "glBindTexture")));
    auto pGetTexImg = reinterpret_cast<GlGetTexImgFn>(reinterpret_cast<void*>(GetProcAddress(hGl, "glGetTexImage")));
    auto pTexImg2D  = reinterpret_cast<GlTexImage2DFn>(reinterpret_cast<void*>(GetProcAddress(hGl, "glTexImage2D")));
    if (!pGetInt || !pBindTex || !pGetTexImg || !pTexImg2D) return;

    constexpr uint32_t kGL_TEXTURE_2D         = 0x0DE1u;
    constexpr uint32_t kGL_TEXTURE_BINDING_2D = 0x8069u;
    constexpr uint32_t kGL_RGBA               = 0x1908u;
    constexpr int32_t  kGL_RGBA8              = 0x8058;
    constexpr uint32_t kGL_UNSIGNED_BYTE      = 0x1401u;

    int32_t prevTex = 0;
    pGetInt(kGL_TEXTURE_BINDING_2D, &prevTex);

    const auto& tint = g_recipes[RECIPE_HOLY_AIRSTRIKE].gadgetTint;
    for (int i = 0; i < g_planeGlCount; ++i) {
        auto& s = g_planeGlSlots[i];
        if (s.texId == 0u || s.w <= 0 || s.h <= 0) continue;
        pBindTex(kGL_TEXTURE_2D, s.texId);

        if (!s.captured) {
            const size_t nBytes = static_cast<size_t>(s.w) * static_cast<size_t>(s.h) * 4u;
            s.origRgba.resize(nBytes);
            s.tintedRgba.resize(nBytes);
            pGetTexImg(kGL_TEXTURE_2D, 0, kGL_RGBA, kGL_UNSIGNED_BYTE, s.origRgba.data());

            // Build gleaming golden-yellow recolor while preserving dark outlines, shading, and alpha!
            for (size_t px = 0; px < nBytes; px += 4) {
                const float r = static_cast<float>(s.origRgba[px + 0]);
                const float g = static_cast<float>(s.origRgba[px + 1]);
                const float b = static_cast<float>(s.origRgba[px + 2]);
                const float lum = 0.299f * r + 0.587f * g + 0.114f * b;
                const float nr = std::clamp((lum * 0.75f + r * 0.45f) * tint.r * 1.15f, 0.0f, 255.0f);
                const float ng = std::clamp((lum * 0.70f + g * 0.35f) * tint.g * 1.05f, 0.0f, 255.0f);
                const float nb = std::clamp((lum * 0.25f + b * 0.20f) * tint.b,         0.0f, 255.0f);
                s.tintedRgba[px + 0] = static_cast<uint8_t>(nr);
                s.tintedRgba[px + 1] = static_cast<uint8_t>(ng);
                s.tintedRgba[px + 2] = static_cast<uint8_t>(nb);
                s.tintedRgba[px + 3] = s.origRgba[px + 3];
            }
            s.captured = true;
        }

        const auto& src = g_wantPlaneTint ? s.tintedRgba : s.origRgba;
        pTexImg2D(kGL_TEXTURE_2D, 0, kGL_RGBA8, s.w, s.h, 0, kGL_RGBA, kGL_UNSIGNED_BYTE, src.data());
    }

    pBindTex(kGL_TEXTURE_2D, static_cast<uint32_t>(prevTex));
    g_curPlaneTint = g_wantPlaneTint;
    if (g_log) {
        g_log("[WeaponFusion] Applied OpenGL plane recolor: gold=%d (textures=%d)",
              g_curPlaneTint ? 1 : 0, g_planeGlCount);
    }
}

// Track active AirStrike plane visual node (BombDropGadget + 0x300) and toggle golden OpenGL texture tint
float __stdcall Hook_BombDropGadget_LogicUpdate(void* gadget, float dt) {
    auto orig = reinterpret_cast<LogicUpdateFn>(ADDR_BOMBDROP_UPD_ORIG);
    const float ret = orig(gadget, dt);
    if (gadget && IsModEnabled()) {
        auto* g = reinterpret_cast<uint8_t*>(gadget);
        void* planeNode = *reinterpret_cast<void**>(g + 0x300);
        if (planeNode) {
            DiscoverPlaneGlTextures(planeNode);
            const int activeTeam = GetActiveTeam();
            const bool isHolyStrike = (activeTeam >= 0 && activeTeam < kMaxTeams &&
                                       g_teamState[activeTeam].equippedRecipe == RECIPE_HOLY_AIRSTRIKE &&
                                       g_teamState[activeTeam].hasOutput[RECIPE_HOLY_AIRSTRIKE]);
            g_wantPlaneTint = isHolyStrike;
        }
    }
    return ret;
}

// Patch max_playbacks (1 -> 8) in a cached copy of Worms.fev (leaving vanilla Worms.fev untouched)
// so overlapping Holy Hand Grenades play all 3 "Hallelujah" choirs & explosions simultaneously!
bool PatchFevEventMaxPlaybacks(std::vector<uint8_t>& buf, const uint8_t guid[16], uint32_t newMax) {
    if (buf.size() < 0x30) return false;
    for (size_t i = 0; i + 0x28 <= buf.size(); ++i) {
        if (std::memcmp(buf.data() + i, guid, 16) == 0) {
            // Layout after 16-byte GUID: vol(4), pitch(4), volRand(4), pitchRand(4), priority(4), maxPlaybacks(4)
            const size_t maxOff = i + 0x24;
            uint32_t curMax = 0;
            std::memcpy(&curMax, buf.data() + maxOff, sizeof(uint32_t));
            if (curMax >= 1 && curMax < newMax) {
                std::memcpy(buf.data() + maxOff, &newMax, sizeof(uint32_t));
                return true;
            }
        }
    }
    return false;
}

int __stdcall Hook_FmodEventSystemLoad(void* eventSys, const char* nameOrData, void* loadInfo, void** project) {
    if (nameOrData && g_origFmodLoad) {
        std::string path(nameOrData);
        auto endsWithCI = [](const std::string& s, const char* suf) {
            const size_t sl = std::strlen(suf);
            if (s.size() < sl) return false;
            for (size_t i = 0; i < sl; ++i) {
                char a = s[s.size() - sl + i];
                char b = suf[i];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                if (a != b) return false;
            }
            return true;
        };

        if (g_log) {
            g_log("[WeaponFusion] FMOD EventSystem::load('%s')", path.c_str());
        }

        if (endsWithCI(path, "worms.fev")) {
            std::string diskPath = path;
            std::ifstream in(diskPath, std::ios::binary | std::ios::ate);
            const bool hadSlash = (path.find_first_of("\\/") != std::string::npos);
            if (!in && !hadSlash) {
                diskPath = "Audio/PC/" + path;
                in.open(diskPath, std::ios::binary | std::ios::ate);
            }
            if (in) {
                const auto sz = in.tellg();
                if (sz > 0x1000 && sz < 32 * 1024 * 1024) {
                    std::vector<uint8_t> buf(static_cast<size_t>(sz));
                    in.seekg(0);
                    if (in.read(reinterpret_cast<char*>(buf.data()), sz)) {
                        static constexpr uint8_t kGuidHolyFanfare[16]   = {
                            0x7d,0x1a,0x61,0x9a,0xa8,0xed,0x7e,0x4b,0x9c,0xd1,0x20,0x42,0xe3,0x3d,0xf9,0x29
                        };
                        static constexpr uint8_t kGuidHolyExplosion[16] = {
                            0x36,0xf2,0xf2,0xa7,0x90,0x4d,0x09,0x4a,0xbf,0x32,0x94,0x6b,0xd1,0x11,0x81,0x44
                        };
                        const bool p1 = PatchFevEventMaxPlaybacks(buf, kGuidHolyFanfare,   8u);
                        const bool p2 = PatchFevEventMaxPlaybacks(buf, kGuidHolyExplosion, 8u);
                        if (p1 || p2) {
                            const size_t slash = diskPath.find_last_of("\\/");
                            const std::string dir = (slash != std::string::npos) ? diskPath.substr(0, slash + 1) : "";
                            const std::string diskOut = dir + ".projectwmd_worms.fev";
                            const std::string fmodArg = hadSlash ? diskOut : ".projectwmd_worms.fev";
                            std::ofstream out(diskOut, std::ios::binary | std::ios::trunc);
                            if (out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
                                out.close();
                                if (g_log) {
                                    g_log("[WeaponFusion] FMOD polyphony patch active: HolyFanfare=%d HolyExplosion=%d (max_playbacks=8 -> '%s')",
                                          p1 ? 1 : 0, p2 ? 1 : 0, fmodArg.c_str());
                                }
                                return g_origFmodLoad(eventSys, fmodArg.c_str(), loadInfo, project);
                            }
                        }
                    }
                }
            } else if (g_log) {
                g_log("[WeaponFusion] WARNING: could not open '%s' for FMOD polyphony patch", diskPath.c_str());
            }
        }
    }
    return g_origFmodLoad(eventSys, nameOrData, loadInfo, project);
}

bool PatchFmodLoadIat() {
    HMODULE exe = GetModuleHandleA(nullptr);
    if (!exe) return false;
    auto* base = reinterpret_cast<uint8_t*>(exe);
    auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!impDir.VirtualAddress) return false;

    static constexpr const char* kTargetSym =
        "?load@EventSystem@FMOD@@QAG?AW4FMOD_RESULT@@PBDPAUFMOD_EVENT_LOADINFO@@PAPAVEventProject@2@@Z";

    auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + impDir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        const char* dllName = reinterpret_cast<const char*>(base + desc->Name);
        if (_stricmp(dllName, "fmod_event.dll") != 0) continue;

        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk));
        auto* iatThunk  = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + desc->FirstThunk);

        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL32(origThunk->u1.Ordinal)) continue;
            auto* impByName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(impByName->Name), kTargetSym) == 0) {
                DWORD oldProt = 0;
                if (VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProt)) {
                    g_origFmodLoad = reinterpret_cast<FmodLoadFn>(static_cast<uintptr_t>(iatThunk->u1.Function));
                    iatThunk->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(&Hook_FmodEventSystemLoad));
                    VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), oldProt, &oldProt);
                    return true;
                }
            }
        }
    }
    return false;
}

const char* __cdecl Hook_EquipDisplayName(int equipId) {
    if (IsModEnabled()) {
        if (const FusionRecipe* rec = FindRecipeByOutput(equipId)) {
            return rec->displayName;
        }
    }
    auto orig = reinterpret_cast<EquipNameFn>(ADDR_EQUIP_DISPLAYNAME);
    return orig(equipId);
}

void __cdecl Hook_EquipPromptKey(int equipId, char* outBuf) {
    if (IsModEnabled() && outBuf) {
        if (const FusionRecipe* rec = FindRecipeByOutput(equipId)) {
            const size_t len = std::strlen(rec->displayName);
            const uint32_t ulen = static_cast<uint32_t>(len);
            std::memcpy(outBuf, rec->displayName, len + 1);
            std::memcpy(outBuf + 0x800, &ulen, sizeof(uint32_t));
            return;
        }
    }
    auto orig = reinterpret_cast<EquipPromptFn>(ADDR_EQUIP_PROMPTKEY);
    orig(equipId, outBuf);
}

// ============================================================================
// Overhead Worm Alert Icon + Native WMD-SerifBold Countdown (Tier 2 / Tier 3)
// ============================================================================

void* CreateAlertTriangleTexture(DangerTier tier) {
    const uintptr_t getRmAddr  = ADDR_GET_RESMGR_FN;
    const uintptr_t createAddr = ADDR_CREATE_RES_FN;
    const uintptr_t uploadAddr = ADDR_UPLOAD_RGBA_FN;
    const uintptr_t tagAddr    = ADDR_TEX_TYPE_TAG;
    if (!getRmAddr || !createAddr || !uploadAddr || !tagAddr) return nullptr;

    void* resMgr = reinterpret_cast<GetResMgrFn>(getRmAddr)();
    const uint16_t texType = *reinterpret_cast<const uint16_t*>(tagAddr);
    if (!resMgr || texType == 0u) return nullptr;

    void* cRM_Tex = reinterpret_cast<CreateResFn>(createAddr)(resMgr, texType, -1);
    if (!cRM_Tex) return nullptr;

    constexpr int W = 64;
    constexpr int H = 64;
    std::vector<uint8_t> rgba(W * H * 4, 0u);

    auto setPx = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        const size_t idx = (static_cast<size_t>(y) * W + static_cast<size_t>(x)) * 4u;
        rgba[idx + 0] = r;
        rgba[idx + 1] = g;
        rgba[idx + 2] = b;
        rgba[idx + 3] = a;
    };

    const bool isTier3 = (tier >= DangerTier::Tier3_Extreme);
    const uint8_t fillR = isTier3 ? 238u : 255u;
    const uint8_t fillG = isTier3 ?  36u : 192u;
    const uint8_t fillB = isTier3 ?  36u :  24u;

    // Large, crisp full-canvas warning triangle: apex (32, 4), base y = 58, half-width = 27
    for (int y = 2; y <= 61; ++y) {
        for (int x = 2; x <= 61; ++x) {
            const float fy = static_cast<float>(y);
            const float fx = static_cast<float>(x) - 32.0f;
            const float absX = std::fabs(fx);
            if (fy < 5.0f) {
                if (fy >= 2.0f && absX <= (fy - 1.5f) * 0.65f + 1.5f) {
                    setPx(x, y, 20, 12, 12, 250);
                }
                continue;
            }
            if (fy > 57.0f) {
                if (fy <= 60.0f && absX <= 29.0f) {
                    setPx(x, y, 20, 12, 12, 250);
                }
                continue;
            }
            const float t = (fy - 5.0f) / 52.0f; // 0 at apex, 1 at base
            const float halfW = 2.0f + t * 25.0f;
            if (absX <= halfW + 3.0f) {
                const bool isBorder = (absX > halfW - 0.8f) || (fy < 8.5f) || (fy > 54.0f);
                if (isBorder) {
                    setPx(x, y, 20, 12, 12, 252);
                } else {
                    setPx(x, y, fillR, fillG, fillB, 255);
                }
            }
        }
    }

    // Bold white exclamation mark '!' with dark outline for high contrast
    for (int y = 19; y <= 40; ++y) {
        for (int x = 28; x <= 36; ++x) {
            const bool edge = (x == 28 || x == 36 || y == 19 || y == 40);
            if (edge) setPx(x, y, 30, 16, 16, 230);
            else      setPx(x, y, 255, 255, 255, 255);
        }
    }
    for (int y = 44; y <= 52; ++y) {
        for (int x = 28; x <= 36; ++x) {
            const bool edge = (x == 28 || x == 36 || y == 44 || y == 52);
            if (edge) setPx(x, y, 30, 16, 16, 230);
            else      setPx(x, y, 255, 255, 255, 255);
        }
    }

    char uniqueName[64];
    std::snprintf(uniqueName, sizeof(uniqueName), "pwmd_fusion_alert_tri_t%u", static_cast<unsigned>(tier));
    if (!reinterpret_cast<UploadRgbaFn>(uploadAddr)(cRM_Tex, rgba.data(), W, H, 4, uniqueName)) {
        return nullptr;
    }
    return cRM_Tex;
}

void DrawOverheadAlertBadge(void* draw2d, uint32_t fgLayer, float hudX, float hudY, DangerTier tier, int turnsLeft) {
    if (!draw2d || turnsLeft < 1 || turnsLeft > 9) return;
    const int tIdx = (tier >= DangerTier::Tier3_Extreme) ? 1 : 0;

    void* cRM_Tex = g_alertIconTex[tIdx];
    if (!cRM_Tex) {
        cRM_Tex = CreateAlertTriangleTexture(tier);
        g_alertIconTex[tIdx] = cRM_Tex;
    }
    if (!cRM_Tex) return;

    // Ensure OpenGL texture handle (+0x6C) is created via native CreatePreloadedTexture (0x006E4BD0)
    auto* texBytes = reinterpret_cast<const uint8_t*>(cRM_Tex);
    uint32_t gpuTexId = *reinterpret_cast<const uint32_t*>(texBytes + 0x6C);
    if (gpuTexId == 0u) {
        const uintptr_t preloadAddr = ADDR_CREATE_PRELOAD_TEX;
        if (!preloadAddr) return;
        reinterpret_cast<CreatePreloadFn>(preloadAddr)(cRM_Tex);
        gpuTexId = *reinterpret_cast<const uint32_t*>(texBytes + 0x6C);
        if (gpuTexId == 0u) return;
    }

    auto allocQuad = reinterpret_cast<HudAllocQuadFn>(ADDR_HUD_ALLOC_QUAD_FN);
    if (!allocQuad) return;

    // 1) Draw large warning triangle cleanly above the worm's Name + HP plates
    uint8_t* q = allocQuad(draw2d, fgLayer, 0u);
    if (q) {
        constexpr float kIconW = 56.0f;
        constexpr float kIconH = 56.0f;
        *reinterpret_cast<uint32_t*>(q + 0x04) = 2u;
        *reinterpret_cast<float*>(q + 0x08)    = hudX - kIconW * 0.5f;
        *reinterpret_cast<float*>(q + 0x0C)    = hudY + kIconH * 0.5f;
        *reinterpret_cast<float*>(q + 0x10)    = kIconW;
        *reinterpret_cast<float*>(q + 0x14)    = kIconH;
        const float uv[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
        std::memcpy(q + 0x18, uv, sizeof(uv));
        *reinterpret_cast<uint32_t*>(q + 0x34) = 0u;
        const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        std::memcpy(q + 0x50, white, sizeof(white));
        std::memcpy(q + 0x60, white, sizeof(white));
        std::memcpy(q + 0x70, white, sizeof(white));
        std::memcpy(q + 0x80, white, sizeof(white));
        *reinterpret_cast<uint32_t*>(q + 0x90) = gpuTexId;
        *reinterpret_cast<uint32_t*>(q + 0xAC) = 6u;
        *reinterpret_cast<uint32_t*>(q + 0xB0) = 0u;
        *reinterpret_cast<uint32_t*>(q + 0xC4) = 0x20u;
    }

    // 2) Draw remaining turns number directly below the triangle using native WMD-SerifBold font!
    const uintptr_t fmAddr = ADDR_GET_FONTMGR_FN;
    const uintptr_t gfAddr = ADDR_GET_FONT_FN;
    if (fmAddr && gfAddr) {
        void* fontMgr = reinterpret_cast<GetFontMgrFn>(fmAddr)();
        if (fontMgr) {
            auto getFont = reinterpret_cast<GetFontFn>(gfAddr);
            void* font = getFont(fontMgr, "WMD-SerifBold", 28u);
            if (!font) font = getFont(fontMgr, "WMD-SerifBold", 24u);
            if (!font) font = getFont(fontMgr, "WMD-SerifBold", 20u);
            if (font) {
                auto* fWords = reinterpret_cast<uint32_t*>(font);
                fWords[0x0F] = 0u; // disable clip rect (mirrors FUN_008d58d0 line 103)
                auto* fVtbl = *reinterpret_cast<void***>(font);
                using FontDrawFn = void (__thiscall*)(void*, uint32_t layer, uint32_t depth, float x, float y, const char* text, const float rgba[4], uint32_t centered);
                auto drawText = reinterpret_cast<FontDrawFn>(fVtbl[0x14 / 4]);

                char numStr[8];
                std::snprintf(numStr, sizeof(numStr), "%d", turnsLeft);
                const float textY = hudY - 38.0f;
                const bool isTier3 = (tier >= DangerTier::Tier3_Extreme);
                const float shadowCol[4] = { 0.0f, 0.0f, 0.0f, 0.90f };
                const float textCol[4]   = {
                    1.0f,
                    isTier3 ? 0.25f : 0.80f,
                    isTier3 ? 0.25f : 0.15f,
                    1.0f
                };

                drawText(font, fgLayer, 7u, hudX + 2.0f, textY - 2.0f, numStr, shadowCol, 1u);
                drawText(font, fgLayer, 8u, hudX,        textY,        numStr, textCol,   1u);
            }
        }
    }
}

const PendingFusionJob* FindDangerousJobForWorm(uint32_t wormHandle) {
    if (wormHandle == 0xFFFFFFFFu) return nullptr;
    for (int t = 0; t < kMaxTeams; ++t) {
        for (int j = 0; j < kMaxPendingJobs; ++j) {
            const auto& job = g_teamState[t].jobs[j];
            if (job.active && job.tier >= DangerTier::Tier2_Dangerous &&
                job.turnsRemaining > 0 && job.forgingWormHandle == wormHandle) {
                return &job;
            }
        }
    }
    return nullptr;
}

float __stdcall Hook_WormHUDPanel_GraphicUpdate(void* panel, float dt) {
    auto orig = reinterpret_cast<WormHudGfxFn>(ADDR_WORMHUDPANEL_GFX_ORIG);
    const float ret = orig(panel, dt);

    if (!panel) return ret;

    const bool fusionOn = IsModEnabled();
    // 1) Apply any pending OpenGL texture recolor safely on the GL render thread
    if (fusionOn) {
        ApplyPendingPlaneGlRecolor();
    }

    auto* p = reinterpret_cast<const uint8_t*>(panel);
    if (p[0xA1] == 0u) return ret; // panel hidden (worm dead/invisible)

    const uint32_t wormHandle = *reinterpret_cast<const uint32_t*>(p + 0x90);
    const PendingFusionJob* job = fusionOn ? FindDangerousJobForWorm(wormHandle) : nullptr;
    DangerTier alertTier = DangerTier::Tier2_Dangerous;
    int alertTurns = 0;
    if (job) {
        alertTier  = job->tier;
        alertTurns = job->turnsRemaining;
    } else {
        int hpTier = 0;
        int hpTurns = 0;
        if (wild_modes::GetHotPotatoOverheadAlert(wormHandle, &hpTier, &hpTurns) && hpTurns > 0) {
            alertTier  = (hpTier >= 3) ? DangerTier::Tier3_Extreme : DangerTier::Tier2_Dangerous;
            alertTurns = hpTurns;
        }
    }
    if (alertTurns <= 0) return ret;

    const uintptr_t hudManAddr = ADDR_WORMHUDMAN_SINGLETON;
    const uintptr_t getRmAddr  = ADDR_GET_RENDERMGR_FN;
    const uintptr_t w2hAddr    = ADDR_WORLD_TO_HUD_FN;
    if (!hudManAddr || !getRmAddr || !w2hAddr) return ret;

    void* hudMan = *reinterpret_cast<void* const*>(hudManAddr);
    void* renderMgr = reinterpret_cast<GetRenderMgrFn>(getRmAddr)();
    if (!hudMan || !renderMgr) return ret;

    auto* rmVtbl = *reinterpret_cast<void***>(renderMgr);
    using GetDraw2DFn = void* (__stdcall*)(void*);
    void* draw2d = reinterpret_cast<GetDraw2DFn>(rmVtbl[0x1C / 4])(renderMgr);
    if (!draw2d) return ret;
    if (*reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(draw2d) + 8) == nullptr) return ret;

    const uint32_t fgLayer = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hudMan) + 0x1EC);

    float worldPos[3] = {};
    std::memcpy(worldPos, p + 0x68, sizeof(worldPos));
    float hudPos[3] = {};
    reinterpret_cast<WorldToHudFn>(w2hAddr)(hudPos, worldPos);

    // Draw cleanly above both Name and HP plates with clear visual separation
    const float panelOffsetY = *reinterpret_cast<const float*>(p + 0x84);
    DrawOverheadAlertBadge(draw2d, fgLayer, hudPos[0], hudPos[1] + panelOffsetY + 174.0f, alertTier, alertTurns);
    return ret;
}

} // namespace

void Init(const ModRegistry* mods, LogFn logFn, ToastFn toastFn) {
    g_mods  = mods;
    g_log   = logFn;
    g_toast = toastFn;
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry) {
    if (!patchCallSite || !patchVtableEntry) return false;

    const bool okFrame  = patchVtableEntry(ADDR_VT_WP_FRAME_TICK,    ADDR_WP_FRAME_TICK_ORIG,    reinterpret_cast<void*>(&Hook_WP_Frame_Tick));
    const bool okCellT  = patchVtableEntry(ADDR_VT_WP_CELL_TICK,     ADDR_WP_CELL_TICK_ORIG,     reinterpret_cast<void*>(&Hook_WP_Cell_Tick));
    const bool okCellI  = patchVtableEntry(ADDR_VT_WP_CELL_INPUT,    ADDR_WP_CELL_INPUT_ORIG,    reinterpret_cast<void*>(&Hook_WP_Cell_OnInput));
    int payloadExplPatched = 0;
    const auto& explSlots = projectwmd::addr::Get().payload_expl_slots;
    for (const auto& s : explSlots) {
        if (patchVtableEntry(s.vtSlot, s.origFn, reinterpret_cast<void*>(&Hook_AnyPayload_OnExplode))) {
            ++payloadExplPatched;
        }
    }
    const bool okPlane  = patchVtableEntry(ADDR_VT_BOMBDROP_UPD,     ADDR_BOMBDROP_UPD_ORIG,     reinterpret_cast<void*>(&Hook_BombDropGadget_LogicUpdate));
    const bool okHudPnl = ADDR_VT_WORMHUDPANEL_GFX
                        ? patchVtableEntry(ADDR_VT_WORMHUDPANEL_GFX, ADDR_WORMHUDPANEL_GFX_ORIG, reinterpret_cast<void*>(&Hook_WormHUDPanel_GraphicUpdate))
                        : false;
    const bool okFmod   = PatchFmodLoadIat();

    int namePatched = 0;
    const auto& nameCallers = projectwmd::addr::Get().cs_equip_displayname_all;
    for (uintptr_t cs : nameCallers) {
        if (patchCallSite(cs, nullptr, reinterpret_cast<void*>(&Hook_EquipDisplayName))) {
            ++namePatched;
        }
    }

    int keyPatched = 0;
    const auto& keyCallers = projectwmd::addr::Get().cs_equip_promptkey_all;
    for (uintptr_t cs : keyCallers) {
        if (patchCallSite(cs, nullptr, reinterpret_cast<void*>(&Hook_EquipPromptKey))) {
            ++keyPatched;
        }
    }

    int spawnPatched = 0;
    const auto& spawnCallers = projectwmd::addr::Get().cs_spawn_payload_all;
    for (uintptr_t cs : spawnCallers) {
        if (patchCallSite(cs, nullptr, reinterpret_cast<void*>(&Hook_SpawnPayload))) {
            ++spawnPatched;
        }
    }

    if (g_log) {
        g_log("[WeaponFusion] Hooks installed (Sidecar 512): WpFrame=%d WpCell=%d/%d PayloadExpl=%d/%u PlaneGl=%d HudAlert=%d FmodPoly=%d Name=%d/%u Key=%d/%u Spawn=%d/%u",
              okFrame, okCellT, okCellI, payloadExplPatched, static_cast<unsigned>(explSlots.size()),
              okPlane, okHudPnl, okFmod,
              namePatched, static_cast<unsigned>(nameCallers.size()),
              keyPatched, static_cast<unsigned>(keyCallers.size()),
              spawnPatched, static_cast<unsigned>(spawnCallers.size()));
    }
    return okFrame && okCellT && okCellI && (payloadExplPatched > 0);
}

bool OnTabButtonInput(void* tabBtn, uint8_t pressed) {
    if (!tabBtn) return false;
    const bool isOurs = (tabBtn == g_tabFusion || tabBtn == g_btnFuse);
    if (isOurs && g_log) {
        const char* name = (tabBtn == g_tabFusion) ? "FUSION_TAB" : "FUSE_BTN";
        g_log("[WeaponFusion] TabButtonInput: %s pressed=%u inFusion=%d", name, pressed, g_inFusionTab ? 1 : 0);
    }
    if (pressed != 0) return false;

    if (tabBtn == g_tabFusion && IsModEnabled()) {
        SetFusionMode(g_wpFrame, true);
        return true;
    }
    if (g_inFusionTab && tabBtn == g_btnFuse) {
        ExecuteFusion();
        return true;
    }
    return false;
}

void OnTurnLogicTick(void* turnLogic, int32_t mainState) {
    if (!IsModEnabled()) {
        g_lastTurnMainState = mainState;
        return;
    }

    // 1) Auto-Skip Turn immediately after starting a fusion (uses native TurnLogic::UpdateMain_InTurn +0x70 flag)
    if (g_pendingSkipTurn && turnLogic && mainState == kMainState_InTurn) {
        auto* tl = static_cast<uint8_t*>(turnLogic);
        void* turnEndObj = *reinterpret_cast<void* const*>(tl + 0x40);
        if (turnEndObj != nullptr) {
            tl[0x70] = 1u;
            g_pendingSkipTurn = false;
            if (g_log) g_log("[WeaponFusion] Triggered native Auto-Skip Turn (turnLogic+0x70=1)");
        }
    }

    // 2) Cancel any Tier 2/3 fusion whose forging worm died/drowned
    CheckDeadForgingWorms();

    // 3) Detect transition into kMainState_InTurn (0xA) -> advance multi-turn countdown & prune depleted slots
    if (mainState == kMainState_InTurn && g_lastTurnMainState != kMainState_InTurn) {
        const int activeTeam = GetActiveTeam();
        if (activeTeam >= 0 && activeTeam < kMaxTeams) {
            SyncCarriersForTeam(activeTeam);
            g_teamState[activeTeam].fusedThisTurn = false;
            PromotePendingFusionsForTeam(activeTeam);
            PruneEmptyFusedSlots(activeTeam);
            SyncCarriersForTeam(activeTeam);
            if (g_inFusionTab) {
                UpdateFusionSlotLabels();
            }
        }
    }
    g_lastTurnMainState = mainState;
}

void OnWormDamaged(void* worm, int damage, bool isLethal) {
    if (!IsModEnabled() || !worm) return;
    if (!isLethal && damage < kMinCancelDamage) return;

    const uint32_t handle = GetWormHandle(worm);
    if (handle == 0xFFFFFFFFu) return;

    for (int t = 0; t < kMaxTeams; ++t) {
        for (int j = 0; j < kMaxPendingJobs; ++j) {
            auto& job = g_teamState[t].jobs[j];
            if (!job.active || job.tier < DangerTier::Tier2_Dangerous) continue;
            if (job.forgingWormHandle == handle) {
                CancelFusionJob(t, job, isLethal ? "worm killed" : "worm damaged");
            }
        }
    }
}

} // namespace weapon_fusion
} // namespace projectwmd
