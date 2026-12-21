#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstdlib>

#include "core/lua_runtime.h"
#include "core/mod_registry.h"
#include "core/mode_registry.h"
#include "core/texture_loader.h"
#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/update_checker.h"
#include "modules/camera_shake/camera_shake.h"
#include "modules/hitstop/hitstop.h"
#include "modules/rapid_play/rapid_play.h"
#include "modules/restored_content/restored_content.h"
#include "modules/wild_modes/wild_modes.h"
#include "modules/weapon_fusion/weapon_fusion.h"
#include "modules/visual_remaster/visual_remaster.h"
#include "modules/smart_ai/smart_ai.h"
#include "modules/controls_fix/controls_fix.h"

// ============================================================================
// ProjectWMD — 32-bit (x86) Native dinput8.dll Proxy + Core Engine Hooks (v0.5)
// Target: Worms W.M.D GOG Win32 build (fixed image base 0x00400000)
// ============================================================================

static HMODULE g_realDInput8 = nullptr;
static FILE* g_logFile = nullptr;
static ULONGLONG g_bootStartMs = 0;
static bool g_loggedFrontEndReady = false;
static std::atomic<int> g_jsonPreloadedCount{ 0 };
static std::atomic<int> g_jsonDeferredCount{ 0 };
static projectwmd::ModRegistry g_mods;
static projectwmd::ModeRegistry g_modes;

static void Log(const char* fmt, ...) {
    if (!g_logFile) {
        g_logFile = fopen("projectwmd.log", "w");
    }
    if (!g_logFile) return;

    unsigned long elapsed = g_bootStartMs ? static_cast<unsigned long>(GetTickCount64() - g_bootStartMs) : 0ul;
    fprintf(g_logFile, "[+%5lums] ", elapsed);
    va_list args;
    va_start(args, fmt);
    vfprintf(g_logFile, fmt, args);
    fprintf(g_logFile, "\n");
    fflush(g_logFile);
    va_end(args);
}

// ============================================================================
// Language Table (matches 0x006E0EA0 GetLanguageFilename enum)
// ============================================================================
struct LangEntry {
    uint32_t id;
    const char* label;
    const char* uiSettingLbl;
    const char* uiRestartMsg;
};

static const LangEntry kLanguages[] = {
    { 10, "Portugu\xC3\xAA" "s (BR)", "Idioma",        "Alterar o idioma requer reiniciar o jogo." },
    {  1, "English",                  "Language",      "Changes to Language require a restart of the game." },
    {  9, "Espa\xC3\xB1" "ol",        "Idioma",        "Cambiar el idioma requiere reiniciar el juego." },
    {  3, "Fran\xC3\xA7" "ais",       "Langue",        "Changer de langue n\xC3\xA9" "cessite de red\xC3\xA9" "marrer le jeu." },
    {  4, "Deutsch",                  "Sprache",       "Sprach\xC3\xA4" "nderungen erfordern einen Neustart des Spiels." },
    {  5, "Italiano",                 "Lingua",        "Cambiare lingua richiede il riavvio del gioco." },
    {  7, "Polski",                   "J\xC4\x99" "zyk", "Zmiana j\xC4\x99" "zyka wymaga ponownego uruchomienia gry." },
    {  8, "Russian",                  "Language",      "Changes to Language require a restart of the game." },
    {  6, "Japanese",                 "Language",      "Changes to Language require a restart of the game." },
    { 11, "Chinese",                  "Language",      "Changes to Language require a restart of the game." },
};
static constexpr int kNumLanguages = static_cast<int>(sizeof(kLanguages) / sizeof(kLanguages[0]));

// ============================================================================
// UI State
// ============================================================================
static uint32_t g_savedLangId = 0;
static int g_bootLangIdx = 1;
static int g_selectedLangIdx = 1;

static int   g_selectedModIdx = 0;
static int   g_selectedThumbIdx = 0;
static float g_detailScrollY = 0.0f;
static float g_detailMaxScrollY = 0.0f;
static int   g_cfgScrollRow = 0;
static int   g_cfgMaxScrollRow = 0;
static bool  g_inConfigView = false;
static uint32_t g_uiStateRev = 1;
static std::atomic<int> g_pendingWheelSteps{ 0 };
static std::atomic<DWORD> g_lastModsActiveTick{ 0 };
static std::atomic<DWORD> g_mainThreadId{ 0 };
static std::atomic<uint32_t> g_btnUpdateCounter{ 0 };
static bool g_onlineAuthTriggered = false;
static ULONGLONG g_onlineWaitStartMs = 0;
static WNDPROC g_origWndProc = nullptr;
static HWND g_gameHwnd = nullptr;

static constexpr int kLobbyTotalRows   = 6;
static constexpr int kLobbyVisibleRows = 5;
static void* g_lobbyContainerPtr = nullptr;
static void* g_lobbyRowMnu[kLobbyTotalRows] = {};
static void* g_btnLobbyScrUp   = nullptr;
static void* g_btnLobbyScrDown = nullptr;
static void* g_btnEmptyAddPlayer = nullptr;
static void* g_btnEmptyAddAi     = nullptr;
static DWORD g_lastLobbySlot0Tick = 0;
static DWORD g_lastLobbySlot1Tick = 0;
static int   g_lastEmptyLobbyShow = -1;
static bool  g_lobbySlot0IsCpu    = false;
static int   g_lobbyScrollRow  = 0;
static uint32_t g_lobbyScrollRev    = 1;
static uint32_t g_syncedLobbyVisRev = 0;
static uint32_t g_syncedLobbyTrkRev = 0;
static uint32_t g_syncedLobbyThmRev = 0;
static std::atomic<int>   g_pendingLobbyWheelSteps{ 0 };
static std::atomic<DWORD> g_lastLobbyActiveTick{ 0 };

// Native Scheme Editor (MNU_GameSettings) virtual 10-row scrolling over 15 rows (10 vanilla + 5 Extended)
static constexpr int kSchemeGameTotalRows   = 15;
static constexpr int kSchemeGameVisibleRows = 10;
static void*    g_schemeGameContainerPtr = nullptr;
static void*    g_schemeGameRowMnu[kSchemeGameTotalRows] = {};
static void*    g_btnSchemeGameScrUp     = nullptr;
static void*    g_btnSchemeGameScrDn     = nullptr;
static int      g_schemeGameScrollRow    = 0;
static uint32_t g_schemeGameScrollRev    = 1;
static uint32_t g_syncedSchemeVisRev     = 0;
static uint32_t g_syncedSchemeTrkRev     = 0;
static uint32_t g_syncedSchemeThmRev     = 0;
static std::atomic<int>   g_pendingSchemeWheelSteps{ 0 };
static std::atomic<DWORD> g_lastSchemeActiveTick{ 0 };

static void ResetSchemeGameWidgetCache(void* newContainer = nullptr) {
    g_schemeGameContainerPtr = newContainer;
    for (int i = 0; i < kSchemeGameTotalRows; ++i) g_schemeGameRowMnu[i] = nullptr;
    g_btnSchemeGameScrUp  = nullptr;
    g_btnSchemeGameScrDn  = nullptr;
    g_schemeGameScrollRow = 0;
    ++g_schemeGameScrollRev;
}

static void ResetLobbyWidgetCache(void* newContainer = nullptr) {
    g_lobbyContainerPtr = newContainer;
    for (int i = 0; i < kLobbyTotalRows; ++i) g_lobbyRowMnu[i] = nullptr;
    g_btnLobbyScrUp   = nullptr;
    g_btnLobbyScrDown = nullptr;
    g_btnEmptyAddPlayer = nullptr;
    g_btnEmptyAddAi     = nullptr;
    g_lastLobbySlot0Tick = 0;
    g_lastLobbySlot1Tick = 0;
    g_lastEmptyLobbyShow = -1;
    g_lobbySlot0IsCpu    = false;
    g_lobbyScrollRow  = 0;
    ++g_lobbyScrollRev;
}

static uint32_t g_swapRowIconFrom = 0;
static uint32_t g_swapRowIconTo   = 0;

// Captured live widget pointers for clean show/hide & dynamic layout
static void* g_btnModToggle = nullptr;
static void* g_btnModConfig = nullptr;
static void* g_btnThumbPrev = nullptr;
static void* g_btnThumbNext = nullptr;
static void* g_btnDescUp    = nullptr;
static void* g_btnDescDown  = nullptr;
static void* g_btnCfgPrev[projectwmd::kMaxVisibleModSettings] = {};
static void* g_btnCfgNext[projectwmd::kMaxVisibleModSettings] = {};
static uint32_t g_lastAppliedVisRev = 0;

// Per-widget sync caches
static void*    g_lastLblLang = nullptr;
static void*    g_lastWarnLang = nullptr;
static int      g_lastWarnState = -1;

static uint32_t g_syncedTexIconRev   = 0;
static uint32_t g_syncedTexThumbRev  = 0;
static uint32_t g_syncedTexScrTrkRev = 0;
static uint32_t g_syncedTexScrThmRev = 0;
static uint32_t g_syncedTexCfgBoxRev[projectwmd::kMaxVisibleModSettings] = {};
static uint32_t g_syncedTxtCfgDescRev[projectwmd::kMaxVisibleModSettings] = {};
static uint32_t g_syncedTxtCfgSecRev[projectwmd::kMaxVisibleModSettings] = {};
static uint32_t g_syncedRichHRev[projectwmd::kMaxRichDescHeadings] = {};
static uint32_t g_syncedRichBRev[projectwmd::kMaxRichDescBodies]   = {};

struct RichSlotLayout {
    std::string text;
    float y = -2000.0f;
    bool active = false;
};
static RichSlotLayout g_richHLayout[projectwmd::kMaxRichDescHeadings] = {};
static RichSlotLayout g_richBLayout[projectwmd::kMaxRichDescBodies]   = {};
static uint32_t       g_richLayoutRev = 0;
static float          g_richTotalH    = 0.0f;
static uint32_t g_syncedBtnTogRev   = 0;
static uint32_t g_syncedBtnCfgRev   = 0;
static uint32_t g_syncedTxtHdrRev   = 0;
static uint32_t g_syncedTxtNameRev  = 0;
static uint32_t g_syncedTxtMetaRev  = 0;
static uint32_t g_syncedTxtDescRev  = 0;
static uint32_t g_syncedTxtCfgLblRev[projectwmd::kMaxVisibleModSettings] = {};
static uint32_t g_syncedTxtCfgValRev[projectwmd::kMaxVisibleModSettings] = {};

static int FindLangIndexById(uint32_t id) {
    // Engine maps English to langId 0 (and 1 -> 0 at 0x006E3150); migrate legacy saved id=2 -> 1
    if (id == 0 || id == 2) id = 1;
    for (int i = 0; i < kNumLanguages; ++i) {
        if (kLanguages[i].id == id) return i;
    }
    return 1;
}

static uint32_t GetCurrentUiRev() {
    return (g_uiStateRev << 16) ^ g_mods.Revision();
}

static void BumpUiState() {
    ++g_uiStateRev;
}

// ============================================================================
// Runtime-Resolved Engine Addresses (Steam + GOG, ASLR-safe via core/addresses)
// ============================================================================
#define ADDR_DETECT_LANG_CALLSITE (projectwmd::addr::Get().cs_detect_lang)
#define ADDR_DETECT_LANG_FN       (projectwmd::addr::Get().fn_detect_lang)
#define ADDR_SET_CONFIG_INT_FN    (projectwmd::addr::Get().fn_set_config_int)
#define ADDR_PRELOAD_JSON_CALL    (projectwmd::addr::Get().cs_preload_json)
#define ADDR_PRELOAD_JSON_FN      (projectwmd::addr::Get().fn_preload_json)
#define ADDR_BOOT_5S_DELAY_IMM    (projectwmd::addr::Get().patch_boot_5s_delay)
#define ADDR_BOOT_FRAME_WAIT      (projectwmd::addr::Get().patch_boot_frame_wait)
// GOG-only legacy addresses (skipped on Steam)
static constexpr uintptr_t ADDR_GALAXY_SIGNIN_BLOCK  = 0x00C43292;
#define ADDR_VTABLE_ONLINEGOG_UPD (projectwmd::addr::Get().vt_onlinegog_update)
#define ADDR_ONLINEGOG_UPD_ORIG   (projectwmd::addr::Get().fn_onlinegog_upd_orig)
static constexpr uintptr_t ADDR_GALAXY_ONAUTHFAIL_FN = 0x00C432E0;
static constexpr uintptr_t ADDR_BOOT_APP_PTR         = 0x0E07BD5C;

#define ADDR_NDS_LOAD_CALLSITE    (projectwmd::addr::Get().cs_nds_load)
#define ADDR_NDS_LOAD_FN          (projectwmd::addr::Get().fn_nds_load)
#define ADDR_NDS_ADD_FIELD_FN     (projectwmd::addr::Get().fn_nds_add_field)
#define ADDR_NDS_REG_CALLSITE     (projectwmd::addr::Get().cs_nds_reg)
#define ADDR_NDS_REG_FN           (projectwmd::addr::Get().fn_nds_reg)
#define ADDR_NDS_VALIDATE_WRAPPER (projectwmd::addr::Get().fn_nds_validate_wrapper)
#define ADDR_NDS_LIST_RESERVE     (projectwmd::addr::Get().fn_nds_list_reserve)
#define ADDR_NDS_LIST_PUSH        (projectwmd::addr::Get().fn_nds_list_push)
#define ADDR_NDS_SET_RAW_TEXT     (projectwmd::addr::Get().fn_nds_set_raw_text)
#define ADDR_NDS_SET_TEX_RESID    (projectwmd::addr::Get().fn_nds_set_tex_resid)
#define ADDR_NDS_SET_BLANK_TEX    (projectwmd::addr::Get().fn_nds_set_blank_tex)
#define ADDR_NDS_OPT_ITEM_TAG     (projectwmd::addr::Get().g_nds_opt_item_tag)
#define ADDR_NDS_HTP_ITEM_TAG     (projectwmd::addr::Get().g_nds_htp_item_tag)

#define ADDR_VTABLE_TAB_ONINPUT   (projectwmd::addr::Get().vt_tab_oninput)
#define ADDR_TAB_ONINPUT_ORIG     (projectwmd::addr::Get().fn_tab_oninput_orig)
#define ADDR_TAB_CLOSETAB_FN      (projectwmd::addr::Get().fn_tab_closetab)

#define ADDR_VTABLE_BTN_ONINPUT   (projectwmd::addr::Get().vt_btn_oninput)
#define ADDR_BTN_ONINPUT_ORIG     (projectwmd::addr::Get().fn_btn_oninput_orig)
#define ADDR_VTABLE_BTN_UPDATE    (projectwmd::addr::Get().vt_btn_update)
#define ADDR_BTN_UPDATE_ORIG      (projectwmd::addr::Get().fn_btn_update_orig)
#define ADDR_BTN_SETTITLE_FN      (projectwmd::addr::Get().fn_btn_settitle)

#define ADDR_VTABLE_TXT_UPDATE    (projectwmd::addr::Get().vt_txt_update)
#define ADDR_TXT_UPDATE_ORIG      (projectwmd::addr::Get().fn_txt_update_orig)

#define ADDR_VTABLE_TEX_UPDATE    (projectwmd::addr::Get().vt_tex_update)
#define ADDR_TEX_UPDATE_ORIG      (projectwmd::addr::Get().fn_tex_update_orig)
#define ADDR_OBJ_SETRECT_FN       (projectwmd::addr::Get().fn_obj_setrect)
#define ADDR_FOCUS_REBUILD_FN     (projectwmd::addr::Get().fn_focus_rebuild)

// Fixed widget & NDS IDs (shared with tools/patch_frontend_mods.py)
static constexpr uint32_t ID_TXT_LANG_LABEL    = 0x1B5D1AF5; // key 6901
static constexpr uint32_t ID_TXT_LANG_WARN     = 0x1B5D1AF6; // key 6902

static constexpr uint32_t ID_BTN_MOD_TOGGLE    = 0x1B661AFE; // key 6910
static constexpr uint32_t ID_TXT_MOD_DESC      = 0x1B5D1AFF; // key 6911
static constexpr uint32_t ID_TEX_MOD_ICON      = 0x1B5C1B00; // key 6912
static constexpr uint32_t ID_TEX_MOD_THUMB     = 0x1B5C1B01; // key 6913
static constexpr uint32_t ID_BTN_THUMB_PREV    = 0x1B661B02; // key 6914
static constexpr uint32_t ID_BTN_THUMB_NEXT    = 0x1B661B03; // key 6915
static constexpr uint32_t ID_BTN_MOD_CONFIG    = 0x1B661B05; // key 6917
static constexpr uint32_t ID_TXT_MOD_NAME      = 0x1B5D1B06; // key 6918
static constexpr uint32_t ID_TXT_MOD_META      = 0x1B5D1B07; // key 6919
static constexpr uint32_t ID_TXT_MOD_HDR       = 0x1B5D1B08; // key 6920
static constexpr uint32_t ID_BTN_DESC_UP       = 0x1B661B09; // key 6921
static constexpr uint32_t ID_BTN_DESC_DOWN     = 0x1B661B0A; // key 6922
static constexpr uint32_t ID_TEX_SCROLL_TRK    = 0x1B5C1B0B; // key 6923
static constexpr uint32_t ID_TEX_SCROLL_THM    = 0x1B5C1B0C; // key 6924
static constexpr uint32_t ID_TEX_SP_BTN        = 0x1B5C1B4C; // key 6988

static uint32_t g_spBtnTexResId      = 0;
static uint32_t g_spBtnHoverTexResId = 0;

static constexpr uint32_t ID_TXT_CFG_LBL_0     = 0x1B5D1B12; // keys 6930..6934
static constexpr uint32_t ID_BTN_CFG_PREV_0    = 0x1B661B17; // keys 6935..6939
static constexpr uint32_t ID_BTN_CFG_NEXT_0    = 0x1B661B1C; // keys 6940..6944
static constexpr uint32_t ID_TXT_CFG_VAL_0     = 0x1B5D1B21; // keys 6945..6949
static constexpr uint32_t ID_TEX_CFG_BOX_0     = 0x1B5C1B26; // keys 6950..6954
static constexpr uint32_t ID_TXT_CFG_DESC_0    = 0x1B5D1B36; // keys 6966..6970
static constexpr uint32_t ID_TXT_CFG_SEC_0     = 0x1B5D1B3B; // keys 6971..6975
static constexpr uint32_t ID_TXT_DESC_H_0      = 0x1B5D1B40; // keys 6976..6981
static constexpr uint32_t ID_TXT_DESC_B_0      = 0x1B5D1B46; // keys 6982..6987

static constexpr uint32_t NDS_LANG_LIST_ID     = 0x2EE202D2;
static constexpr uint32_t NDS_LANG_ITEM_ID     = 0x2EE202D3;
static constexpr uint32_t NDS_MODS_LIST_ID     = 0x2EE202D4;
static constexpr uint32_t NDS_MODS_ROW_ID      = 0x2EE202D5;
static constexpr uint32_t NDS_MODS_DETAIL_ID   = 0x2EE202D6;
static constexpr uint32_t NDS_MODS_ICON_ID     = 0x2EE202D7;
static constexpr uint32_t NDS_MODE_LIST_ID     = 0x2EE202D8;
static constexpr uint32_t NDS_MODE_ITEM_ID     = 0x2EE202D9;
static constexpr uint32_t NDS_EXT_BOUNCE_LIST  = 0x2EE202DA;
static constexpr uint32_t NDS_EXT_BOUNCE_ITEM  = 0x2EE202DB;
static constexpr uint32_t NDS_EXT_GRAV_LIST    = 0x2EE202DC;
static constexpr uint32_t NDS_EXT_GRAV_ITEM    = 0x2EE202DD;
static constexpr uint32_t NDS_EXT_WIND_LIST    = 0x2EE202DE;
static constexpr uint32_t NDS_EXT_WIND_ITEM    = 0x2EE202DF;
static constexpr uint32_t NDS_EXT_DMG_LIST     = 0x2EE202E0;
static constexpr uint32_t NDS_EXT_DMG_ITEM     = 0x2EE202E1;
static constexpr uint32_t NDS_EXT_WALK_LIST    = 0x2EE202E2;
static constexpr uint32_t NDS_EXT_WALK_ITEM    = 0x2EE202E3;

// Scheme Editor native widgets (LocalLobby & FrontEnd)
static constexpr uint32_t ID_MNU_SCH_GAME_LOCAL = 0x1B5A04FF;
static constexpr uint32_t ID_MNU_SCH_GAME_FE    = 0x1B5A012E;
static constexpr uint32_t ID_TXT_SCH_NAME_LOCAL = 0x1B5D07E6;
static constexpr uint32_t ID_TXT_SCH_NAME_FE    = 0x1B5D0269;
static constexpr uint32_t ID_BTN_SCH_SAVE_LOCAL = 0x1B6607EE;
static constexpr uint32_t ID_BTN_SCH_SAVE_FE    = 0x1B6603DE;

static constexpr uint32_t ID_MNU_EXT_BOUNCE     = 0x1B5A1BBC; // key 7100
static constexpr uint32_t ID_TXT_EXT_BOUNCE     = 0x1B5D1BC0; // key 7104
static constexpr uint32_t ID_TEX_SCH_GAME_TRK   = 0x1B5C1BC6; // key 7110
static constexpr uint32_t ID_TEX_SCH_GAME_THM   = 0x1B5C1BC7; // key 7111
static constexpr uint32_t ID_BTN_SCH_GAME_UP    = 0x1B661BC8; // key 7112
static constexpr uint32_t ID_BTN_SCH_GAME_DN    = 0x1B661BC9; // key 7113
static constexpr uint16_t KEY_SCH_OTHER_MIN     = 7114;       // Time/Objects/Crates/Crafting/Forts hidden scrollbars
static constexpr uint16_t KEY_SCH_OTHER_MAX     = 7133;

static constexpr uint32_t ID_MNU_LOBBY_SETTINGS = 0x1B5A0142; // Lobby Settings container
static constexpr uint32_t ID_MNU_GAME_MODE      = 0x1B5A1B30; // key 6960 (Lobby Game Mode row)
static constexpr uint32_t ID_TXT_MODE_LABEL     = 0x1B5D1B31; // key 6961 (Lobby Game Mode label)
static constexpr uint32_t ID_TEX_LOBBY_SCR_TRK  = 0x1B5C1B32; // key 6962 (Lobby Scroll Track)
static constexpr uint32_t ID_TEX_LOBBY_SCR_THM  = 0x1B5C1B33; // key 6963 (Lobby Scroll Thumb)
static constexpr uint32_t ID_BTN_LOBBY_SCR_UP   = 0x1B661B34; // key 6964 (Lobby Scroll Up)
static constexpr uint32_t ID_BTN_LOBBY_SCR_DOWN = 0x1B661B35; // key 6965 (Lobby Scroll Down)
static constexpr uint32_t ID_BTN_REMOVE_P0      = 0x1B661BE4; // key 7140 (Slot 0 [X] Remove)
static constexpr uint32_t ID_BTN_REMOVE_P1      = 0x1B660008; // key 8    (Slot 1 [X] Remove)
static constexpr uint32_t ID_BTN_EMPTY_ADD_P    = 0x1B661BE5; // key 7141 (Empty Lobby ADD PLAYER)
static constexpr uint32_t ID_BTN_EMPTY_ADD_AI   = 0x1B661BE6; // key 7142 (Empty Lobby ADD AI)
static constexpr uint32_t ID_BTN_ONLINE_1VS1    = 0x1B6600C0; // MNU_1vs1 Ranked
static constexpr uint32_t ID_BTN_ONLINE_QUICK   = 0x1B660033; // MNU_QuickGame
static constexpr uint32_t ID_BTN_ONLINE_BROWSE  = 0x1B6600AE; // MNU_Browse Server Browser
static constexpr uint32_t ID_BTN_ONLINE_HOST    = 0x1B6600B4; // MNU_Host
static constexpr uint32_t ID_BTN_ONLINE_WARN_OK     = 0x1B661B51; // key 6993 (Online Safe Mode OK)
static constexpr uint32_t ID_BTN_ONLINE_WARN_CANCEL = 0x1B661B56; // key 6998 (Online Safe Mode CANCEL)
static constexpr uint32_t ID_BTN_PROXY_HOST         = 0x1B661B58; // key 7000
static constexpr uint32_t ID_BTN_PROXY_1VS1         = 0x1B661B59; // key 7001
static constexpr uint32_t ID_BTN_PROXY_QUICK        = 0x1B661B5A; // key 7002
static constexpr uint32_t ID_BTN_PROXY_BROWSE       = 0x1B661B5B; // key 7003
static constexpr uint32_t ID_BTN_UPDATE_OPEN        = 0x1B661B65; // key 7013 (Update DOWNLOAD)
static constexpr uint32_t ID_TXT_UPDATE_BODY        = 0x1B5D1B66; // key 7014 (Update Body Text)
static constexpr uint32_t ID_BTN_UPDATE_LATER       = 0x1B661B6A; // key 7018 (Update LATER)
static void*    g_btnOnlineWarnOk     = nullptr;
static void*    g_mnuOnlineWarn       = nullptr;
static void*    g_lastHiddenWarnPtr   = nullptr;
static void*    g_btnOnlineProxy[4]   = { nullptr, nullptr, nullptr, nullptr };
static int      g_pendingOnlineIdx    = -1;
static void*    g_pendingOnlineBtn    = nullptr;
static int      g_hideOnlineWarnTicks = 0;
static void*    g_btnUpdateOpen       = nullptr;
static void*    g_mnuUpdateDialog     = nullptr;
static void*    g_lastHiddenUpdatePtr = nullptr;
static bool     g_updatePopupShown    = false;
static ULONGLONG g_frontEndReadyMs    = 0;

static bool IsCoreCheckUpdatesEnabled() {
    for (int i = 0; i < g_mods.Count(); ++i) {
        const auto* m = g_mods.Get(i);
        if (m && m->id == "projectwmd_core") {
            const std::string v = m->GetSettingValue("check_updates");
            return v != "Off" && v != "off" && v != "false" && v != "0";
        }
    }
    return true;
}
static constexpr uint32_t ID_TXT_OFFLINE_P0_NAM = 0x1B5D01B0; // Slot 0 player/CPU name
static constexpr uint32_t ID_TEX_OFFLINE_P0_ICO = 0x1B5C01BC; // Slot 0 player/CPU portrait

static constexpr uint32_t ID_MNU_LOBBY_SET_1    = 0x1B5A02A2; // Turn Time row
static constexpr uint32_t ID_MNU_LOBBY_SET_2    = 0x1B5A03C8; // Round Time row
static constexpr uint32_t ID_MNU_LOBBY_SET_3    = 0x1B5A03F3; // Rounds to win row
static constexpr uint32_t ID_MNU_LOBBY_SET_4    = 0x1B5A069B; // Worm Health row
static constexpr uint32_t ID_MNU_LOBBY_SET_5    = 0x1B5A06B7; // Teleport In row

static constexpr uint32_t ID_TXT_LOBBY_SET_1    = 0x1B5D02AB; // Turn Time label
static constexpr uint32_t ID_TXT_LOBBY_SET_2    = 0x1B5D03C9; // Round Time label
static constexpr uint32_t ID_TXT_LOBBY_SET_3    = 0x1B5D05D6; // Rounds to win label
static constexpr uint32_t ID_TXT_LOBBY_SET_4    = 0x1B5D069C; // Worm Health label
static constexpr uint32_t ID_TXT_LOBBY_SET_5    = 0x1B5D06B8; // Teleport In label

static constexpr uint32_t ID_TAB_SINGLEPLAYER  = 0x1B67001F;
static constexpr uint32_t ID_TAB_MULTIPLAYER   = 0x1B670018;
static constexpr uint32_t ID_TAB_CUSTOMISATION = 0x1B670019;
static constexpr uint32_t ID_TAB_MODS          = 0x1B670020;
static constexpr uint32_t ID_TAB_OPTIONS       = 0x1B670022;
static constexpr uint32_t ID_TAB_PROFILE       = 0x1B670003;
static constexpr uint32_t ID_TAB_PROF_REWARDS  = 0x1B6700BE; // BTN_RewardsTab_02
static constexpr uint32_t ID_TAB_PROF_RECIPES  = 0x1B670051; // BTN_RecipesTab_03
#define ADDR_VTABLE_TAB_UPDATE (projectwmd::addr::Get().vt_tab_update)
#define ADDR_TAB_UPDATE_ORIG   (projectwmd::addr::Get().fn_tab_update_orig)

using DetectLangFn    = void(__thiscall*)(void* self, uint32_t* outLangId, void* outLangStr);
using SetConfigIntFn  = void(__cdecl*)(const char* key, int val);
using PreloadJsonFn   = uint8_t(__thiscall*)(void* self, char* cStrData);
using OnlineGogUpdFn  = void(__thiscall*)(void* onlineGog);
using NdsLoadFn       = uint8_t(__thiscall*)(void* metaMgr, void* path);
using NdsAddFieldFn   = void*(__thiscall*)(void* metaMgr, uint16_t fieldIdx);
using NdsRegisterFn   = uint8_t(__thiscall*)(void* ndsMgr, void* callbackFn, uint32_t fieldId, uint32_t extra);
using NdsValidWrapFn  = int(__thiscall*)(void* wrapper, void* wrapperArg);
using NdsGetListFn    = void*(__thiscall*)(void* wrapper);
using NdsListResFn    = void(__thiscall*)(void* list, uint32_t count, uint32_t zero);
using NdsListPushFn   = void(__thiscall*)(void* list, uint32_t* pItemKey);
using NdsSetRawTxtFn  = void(__thiscall*)(void* ndsCtx, const char* text, uint8_t isRaw);
using NdsSetTexResFn  = void(__thiscall*)(void* ndsCtx, uint32_t* pResId);
using NdsSetBlankFn   = void(__thiscall*)(void* ndsCtx);
using TabOnInputFn    = uint8_t(__thiscall*)(void* self, uint8_t pressed, uint32_t a2, uint32_t a3);
using TabCloseFn      = uint8_t(__thiscall*)(void* self);
using BtnOnInputFn    = uint8_t(__thiscall*)(void* self, uint8_t pressed, uint32_t a2, uint32_t a3);
using BtnUpdateFn     = void(__thiscall*)(void* self);
using BtnSetTitleFn   = void(__thiscall*)(void* self, const char* title, uint8_t localised);
using TxtUpdateFn     = void(__thiscall*)(void* self);
using TexUpdateFn     = void(__thiscall*)(void* self);
using ObjSetActiveFn  = void(__thiscall*)(void* obj, uint32_t active);
using ObjSetRectFn    = void(__thiscall*)(void* obj, const float rect[4]);
using FocusRebuildFn  = uint32_t(__thiscall*)(void* focusSys, void* rootObj, uint8_t restoreFocus);

static DetectLangFn    g_origDetectLang    = nullptr;
static SetConfigIntFn  g_setConfigInt      = nullptr;
static PreloadJsonFn   g_origPreloadJson   = nullptr;
static OnlineGogUpdFn  g_origOnlineGogUpd  = nullptr;
static NdsLoadFn       g_origNdsLoad       = nullptr;
static NdsAddFieldFn   g_ndsAddField       = nullptr;
static NdsRegisterFn   g_ndsRegister       = nullptr;
static NdsValidWrapFn  g_ndsValidWrapper   = nullptr;
static NdsListResFn    g_ndsListReserve    = nullptr;
static NdsListPushFn   g_ndsListPush       = nullptr;
static NdsSetRawTxtFn  g_ndsSetRawText     = nullptr;
static NdsSetTexResFn  g_ndsSetTexResId    = nullptr;
static NdsSetBlankFn   g_ndsSetBlankTex    = nullptr;
static TabOnInputFn    g_origTabOnInput    = nullptr;
static TabCloseFn      g_tabCloseTab       = nullptr;
static BtnOnInputFn    g_origBtnOnInput    = nullptr;
static BtnUpdateFn     g_origBtnUpdate     = nullptr;
static BtnSetTitleFn   g_btnSetTitle       = nullptr;
static TxtUpdateFn     g_origTxtUpdate     = nullptr;
static TexUpdateFn     g_origTexUpdate     = nullptr;
static ObjSetRectFn    g_objSetRect        = nullptr;
static FocusRebuildFn  g_focusRebuild      = nullptr;

static void ShowMatchToast(const char* text, bool immediate) {
    if (!text || !text[0]) return;
    const auto& a = projectwmd::addr::Get();
    if (!a.g_commentaryman || !a.fn_commentary_add || !a.fn_xstring_ctor || !a.fn_xstring_assign) return;

    void* commMan = *reinterpret_cast<void* const*>(a.g_commentaryman);
    if (!commMan) return;

    using XStrCtorFn   = void* (__thiscall*)(void* xs);
    using XStrAssignFn = void* (__thiscall*)(void* xs, const char* str);
    using AddCommentFn = void  (__thiscall*)(void* commMan, void* xsByVal, uint8_t flushQueue);

    void* xs = nullptr;
    reinterpret_cast<XStrCtorFn>(a.fn_xstring_ctor)(&xs);
    reinterpret_cast<XStrAssignFn>(a.fn_xstring_assign)(&xs, text);
    reinterpret_cast<AddCommentFn>(a.fn_commentary_add)(commMan, xs, immediate ? 1u : 0u);
}

static void BindResolvedFunctions() {
    g_origDetectLang   = reinterpret_cast<DetectLangFn>(ADDR_DETECT_LANG_FN);
    g_setConfigInt     = reinterpret_cast<SetConfigIntFn>(ADDR_SET_CONFIG_INT_FN);
    g_origPreloadJson  = reinterpret_cast<PreloadJsonFn>(ADDR_PRELOAD_JSON_FN);
    g_origOnlineGogUpd = reinterpret_cast<OnlineGogUpdFn>(ADDR_ONLINEGOG_UPD_ORIG);
    g_origNdsLoad      = reinterpret_cast<NdsLoadFn>(ADDR_NDS_LOAD_FN);
    g_ndsAddField      = reinterpret_cast<NdsAddFieldFn>(ADDR_NDS_ADD_FIELD_FN);
    g_ndsRegister      = reinterpret_cast<NdsRegisterFn>(ADDR_NDS_REG_FN);
    g_ndsValidWrapper  = reinterpret_cast<NdsValidWrapFn>(ADDR_NDS_VALIDATE_WRAPPER);
    g_ndsListReserve   = reinterpret_cast<NdsListResFn>(ADDR_NDS_LIST_RESERVE);
    g_ndsListPush      = reinterpret_cast<NdsListPushFn>(ADDR_NDS_LIST_PUSH);
    g_ndsSetRawText    = reinterpret_cast<NdsSetRawTxtFn>(ADDR_NDS_SET_RAW_TEXT);
    g_ndsSetTexResId   = reinterpret_cast<NdsSetTexResFn>(ADDR_NDS_SET_TEX_RESID);
    g_ndsSetBlankTex   = reinterpret_cast<NdsSetBlankFn>(ADDR_NDS_SET_BLANK_TEX);
    g_origTabOnInput   = reinterpret_cast<TabOnInputFn>(ADDR_TAB_ONINPUT_ORIG);
    g_tabCloseTab      = reinterpret_cast<TabCloseFn>(ADDR_TAB_CLOSETAB_FN);
    g_origBtnOnInput   = reinterpret_cast<BtnOnInputFn>(ADDR_BTN_ONINPUT_ORIG);
    g_origBtnUpdate    = reinterpret_cast<BtnUpdateFn>(ADDR_BTN_UPDATE_ORIG);
    g_btnSetTitle      = reinterpret_cast<BtnSetTitleFn>(ADDR_BTN_SETTITLE_FN);
    g_origTxtUpdate    = reinterpret_cast<TxtUpdateFn>(ADDR_TXT_UPDATE_ORIG);
    g_origTexUpdate    = reinterpret_cast<TexUpdateFn>(ADDR_TEX_UPDATE_ORIG);
    g_objSetRect       = reinterpret_cast<ObjSetRectFn>(ADDR_OBJ_SETRECT_FN);
    g_focusRebuild     = reinterpret_cast<FocusRebuildFn>(ADDR_FOCUS_REBUILD_FN);
}

static bool CanOpenSettings(const projectwmd::ModEntry* m) {
    return m && (m->locked || !m->settings.empty());
}

static bool IsMainMenuTabId(uint32_t id) {
    return id == ID_TAB_SINGLEPLAYER  ||
           id == ID_TAB_MULTIPLAYER   ||
           id == ID_TAB_CUSTOMISATION ||
           id == ID_TAB_MODS          ||
           id == ID_TAB_OPTIONS       ||
           id == ID_TAB_PROFILE;
}

static void SetWidgetActive(void* obj, bool active) {
    if (!obj) return;
    auto* vtbl = *reinterpret_cast<void***>(obj);
    auto fn = reinterpret_cast<ObjSetActiveFn>(vtbl[0x150 / 4]);
    fn(obj, active ? 1u : 0u);
}

static void RebuildSceneFocus(void* anyWidget) {
    if (!anyWidget) return;
    void* scene = *reinterpret_cast<void**>(reinterpret_cast<char*>(anyWidget) + 0x110);
    if (!scene) return;
    void* rootObj = *reinterpret_cast<void**>(reinterpret_cast<char*>(scene) + 0xC85C);
    if (!rootObj) return;
    void* focusSys = reinterpret_cast<char*>(scene) + 0x10;
    g_focusRebuild(focusSys, rootObj, 1);
}

static void SetWidgetRect(void* obj, float x, float y, float w, float h) {
    if (!obj) return;
    const float rect[4] = { x, y, w, h };
    g_objSetRect(obj, rect);
}

static void MarkWidgetDirty(void* obj) {
    if (!obj) return;
    *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(obj) + 0x14) |= 0x10;
    void* scene = *reinterpret_cast<void**>(reinterpret_cast<char*>(obj) + 0x110);
    if (scene) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(scene) + 0x08) |= 0x02;
    }
}

static uint32_t ResolveModIconResId(int modIdx) {
    const auto* m = g_mods.Get(modIdx);
    if (!m) return projectwmd::GetBlankTexResId();
    if (!m->iconPath.empty()) {
        uint32_t resId = projectwmd::LoadImageFileAsResId(m->iconPath);
        if (resId != 0) return resId;
    }
    return m->locked ? projectwmd::GetCoreIconResId() : projectwmd::GetDefaultModIconResId();
}

static uint32_t ResolveModThumbResId(int modIdx, int thumbIdx, int* outW = nullptr, int* outH = nullptr) {
    if (outW) *outW = 0;
    if (outH) *outH = 0;
    const auto* m = g_mods.Get(modIdx);
    if (!m || m->thumbPaths.empty()) return projectwmd::GetBlankTexResId();
    if (thumbIdx < 0 || thumbIdx >= static_cast<int>(m->thumbPaths.size())) thumbIdx = 0;
    uint32_t resId = projectwmd::LoadImageFileAsResId(
        m->thumbPaths[static_cast<size_t>(thumbIdx)], outW, outH);
    return resId ? resId : projectwmd::GetBlankTexResId();
}

static void ApplyTexWidgetResId(void* texObj, uint32_t resId) {
    auto* p = reinterpret_cast<char*>(texObj);
    *reinterpret_cast<uint32_t*>(p + 0x114) = resId;
    *reinterpret_cast<void**>(p + 0x2A8) = nullptr; // force FUN_00499ef0 to re-resolve new ResID
    *reinterpret_cast<float*>(p + 0x2AC) = 0.0f;
    *reinterpret_cast<float*>(p + 0x2B0) = 0.0f;
    *reinterpret_cast<float*>(p + 0x2B4) = 1.0f;
    *reinterpret_cast<float*>(p + 0x2B8) = 1.0f;
    MarkWidgetDirty(texObj);
}

static constexpr float kDetailViewportH = 350.0f;
static constexpr float kThumbCenterX    = 2.0f;
static constexpr float kThumbMaxW       = 608.0f;
static constexpr float kThumbMaxH       = 342.0f;
static float g_lastThumbFitW = kThumbMaxW;

static int CountWrappedLinesForText(const std::string& text, int wrapCols) {
    if (text.empty() || wrapCols < 10) return 0;
    int lines = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string para = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        if (para.empty()) {
            ++lines;
        } else {
            size_t p = 0;
            while (p < para.size()) {
                while (p < para.size() && para[p] == ' ' && p > 0) ++p;
                if (p >= para.size()) break;
                if (static_cast<int>(para.size() - p) <= wrapCols) {
                    ++lines;
                    break;
                }
                size_t cut = p + static_cast<size_t>(wrapCols);
                size_t sp = para.rfind(' ', cut);
                ++lines;
                p = (sp != std::string::npos && sp > p) ? (sp + 1) : cut;
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

static void EnsureRichDescLayout(uint32_t rev) {
    if (g_richLayoutRev == rev) return;
    g_richLayoutRev = rev;

    for (int i = 0; i < projectwmd::kMaxRichDescHeadings; ++i) g_richHLayout[i] = {};
    for (int i = 0; i < projectwmd::kMaxRichDescBodies; ++i)   g_richBLayout[i] = {};
    g_richTotalH = 0.0f;

    const auto* m = g_mods.Get(g_selectedModIdx);
    if (!m) return;

    const bool hasThumbs = !m->thumbPaths.empty();
    float cursorY = (hasThumbs ? -187.0f : 168.0f) + g_detailScrollY;
    const float startCursorY = cursorY;

    auto blocks = g_mods.ParseRichDescription(g_selectedModIdx);
    int hIdx = 0;
    int bIdx = 0;

    for (const auto& blk : blocks) {
        if (blk.kind == projectwmd::RichDescBlock::Kind::H1 || blk.kind == projectwmd::RichDescBlock::Kind::H2) {
            if (hIdx < projectwmd::kMaxRichDescHeadings) {
                std::string heading = blk.text;
                if (blk.kind == projectwmd::RichDescBlock::Kind::H1) {
                    for (char& c : heading) {
                        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                    }
                }
                g_richHLayout[hIdx].text   = std::move(heading);
                g_richHLayout[hIdx].y      = cursorY - 12.0f;
                g_richHLayout[hIdx].active = true;
                ++hIdx;
                cursorY -= (blk.kind == projectwmd::RichDescBlock::Kind::H1) ? 36.0f : 30.0f;
            }
        } else {
            if (bIdx < projectwmd::kMaxRichDescBodies) {
                const int lines = CountWrappedLinesForText(blk.text, 68);
                g_richBLayout[bIdx].text   = blk.text;
                g_richBLayout[bIdx].y      = cursorY - 300.0f; // body widget height = 600
                g_richBLayout[bIdx].active = true;
                ++bIdx;
                cursorY -= static_cast<float>(lines) * 23.0f + 14.0f;
            } else if (bIdx > 0) {
                g_richBLayout[bIdx - 1].text += "\n\n" + blk.text;
                const int extra = CountWrappedLinesForText(blk.text, 68) + 2;
                cursorY -= static_cast<float>(extra) * 23.0f;
            }
        }
    }

    const float descHeight = startCursorY - cursorY;
    g_richTotalH = (hasThumbs ? (kThumbMaxH + 20.0f) : 0.0f) + descHeight + (hasThumbs ? 120.0f : 40.0f);
}

static float ComputeDetailMaxScroll(int modIdx) {
    const auto* m = g_mods.Get(modIdx);
    if (!m) return 0.0f;
    EnsureRichDescLayout(GetCurrentUiRev());
    float maxS = g_richTotalH - kDetailViewportH;
    return (maxS > 0.0f) ? maxS : 0.0f;
}

static void SyncDynamicButtonVisibility() {
    uint32_t rev = GetCurrentUiRev();
    if (g_lastAppliedVisRev == rev) return;

    const auto* m = g_mods.Get(g_selectedModIdx);
    g_detailMaxScrollY = ComputeDetailMaxScroll(g_selectedModIdx);
    if (g_detailScrollY < 0.0f) g_detailScrollY = 0.0f;
    if (g_detailScrollY > g_detailMaxScrollY) g_detailScrollY = g_detailMaxScrollY;

    auto cfgRows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
    const int totalCfgRows = static_cast<int>(cfgRows.size());
    g_cfgMaxScrollRow = (totalCfgRows > projectwmd::kMaxVisibleModSettings)
        ? (totalCfgRows - projectwmd::kMaxVisibleModSettings) : 0;
    if (g_cfgScrollRow < 0) g_cfgScrollRow = 0;
    if (g_cfgScrollRow > g_cfgMaxScrollRow) g_cfgScrollRow = g_cfgMaxScrollRow;

    float thumbLocalY = g_detailScrollY;
    float arrowInsetX = g_lastThumbFitW * 0.5f - 26.0f;
    if (arrowInsetX < 28.0f) arrowInsetX = 28.0f;
    bool showArrows = (!g_inConfigView && m && m->thumbPaths.size() > 1 && thumbLocalY < 156.0f);
    bool showCfgBtn = CanOpenSettings(m);
    bool showScroll = g_inConfigView ? (g_cfgMaxScrollRow > 0) : (g_detailMaxScrollY > 2.0f);

    if (g_btnThumbPrev) {
        SetWidgetRect(g_btnThumbPrev, kThumbCenterX - arrowInsetX, thumbLocalY, 33.0f, 36.0f);
        SetWidgetActive(g_btnThumbPrev, showArrows);
        MarkWidgetDirty(g_btnThumbPrev);
    }
    if (g_btnThumbNext) {
        SetWidgetRect(g_btnThumbNext, kThumbCenterX + arrowInsetX, thumbLocalY, 33.0f, 36.0f);
        SetWidgetActive(g_btnThumbNext, showArrows);
        MarkWidgetDirty(g_btnThumbNext);
    }
    if (g_btnDescUp) {
        SetWidgetActive(g_btnDescUp, showScroll);
    }
    if (g_btnDescDown) {
        SetWidgetActive(g_btnDescDown, showScroll);
    }
    if (g_btnModConfig) SetWidgetActive(g_btnModConfig, showCfgBtn);
    if (g_btnModToggle) {
        SetWidgetRect(g_btnModToggle, showCfgBtn ? 116.0f : 230.0f, -222.0f, 194.0f, 66.0f);
        MarkWidgetDirty(g_btnModToggle);
    }

    bool allCaptured = (g_btnModToggle && g_btnModConfig && g_btnThumbPrev && g_btnThumbNext && g_btnDescUp && g_btnDescDown);
    for (int i = 0; i < projectwmd::kMaxVisibleModSettings; ++i) {
        const int rIdx = g_cfgScrollRow + i;
        const bool rowOn = (g_inConfigView && m && rIdx < totalCfgRows && !cfgRows[static_cast<size_t>(rIdx)].isHeader);
        if (g_btnCfgPrev[i]) SetWidgetActive(g_btnCfgPrev[i], rowOn);
        else allCaptured = false;
        if (g_btnCfgNext[i]) SetWidgetActive(g_btnCfgNext[i], rowOn);
        else allCaptured = false;
    }
    if (allCaptured) {
        g_lastAppliedVisRev = rev;
    }
    void* anchor = g_btnModToggle ? g_btnModToggle : g_btnModConfig;
    if (anchor) {
        RebuildSceneFocus(anchor);
    }
}

// ============================================================================
// Native NDS Callbacks — Settings -> Language DropDown (0x2EE202D2 / D3)
// ============================================================================
static uint32_t __cdecl NdsLangListCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    void* wrapper = *reinterpret_cast<void**>(reinterpret_cast<char*>(ndsCtx) + 0x04);
    if (!wrapper || !g_ndsValidWrapper(wrapper, wrapper)) return 0;

    auto* vtbl = *reinterpret_cast<void***>(wrapper);
    auto getList = reinterpret_cast<NdsGetListFn>(vtbl[3]);
    void* list = getList(wrapper);
    if (!list) return 0;

    g_ndsListReserve(list, static_cast<uint32_t>(kNumLanguages), 0);

    uint16_t typeTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);
    for (int i = 0; i < kNumLanguages; ++i) {
        uint32_t itemKey = (static_cast<uint32_t>(typeTag) << 16) | static_cast<uint32_t>(i + 1);
        g_ndsListPush(list, &itemKey);
    }

    void* inner = *reinterpret_cast<void**>(reinterpret_cast<char*>(wrapper) + 0x04);
    if (inner) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(inner) + 0x2C) =
            static_cast<uint32_t>(g_selectedLangIdx);
    }
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(list) + 0x04);
}

// ============================================================================
// Native NDS Callbacks — Local Lobby -> Game Mode DropDown (0x2EE202D8 / D9)
// ============================================================================
static uint32_t __cdecl NdsModeListCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    void* wrapper = *reinterpret_cast<void**>(reinterpret_cast<char*>(ndsCtx) + 0x04);
    if (!wrapper || !g_ndsValidWrapper(wrapper, wrapper)) return 0;

    auto* vtbl = *reinterpret_cast<void***>(wrapper);
    auto getList = reinterpret_cast<NdsGetListFn>(vtbl[3]);
    void* list = getList(wrapper);
    if (!list) return 0;

    auto avail = g_modes.GetAvailableModes();
    const uint32_t count = static_cast<uint32_t>(avail.size());
    g_ndsListReserve(list, count, 0);

    uint16_t typeTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t itemKey = (static_cast<uint32_t>(typeTag) << 16) | (i + 1u);
        g_ndsListPush(list, &itemKey);
    }

    void* inner = *reinterpret_cast<void**>(reinterpret_cast<char*>(wrapper) + 0x04);
    if (inner) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(inner) + 0x2C) =
            static_cast<uint32_t>(g_modes.GetSelectedIndex());
    }
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(list) + 0x04);
}

static uint32_t __cdecl NdsModeItemCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);

    auto avail = g_modes.GetAvailableModes();
    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= avail.size()) {
        int idx = static_cast<int>(lo) - 1;
        if ((*reinterpret_cast<uint8_t*>(base + 0x2888) & 1) != 0) {
            if (g_modes.GetSelectedIndex() != idx) {
                g_modes.SelectIndex(idx);
                projectwmd::core_qol::SetSandboxModeSelected(avail[static_cast<size_t>(idx)]->id == "sandbox");
                Log("[ProjectWMD] Lobby Game Mode selected -> %s (%s)",
                    avail[static_cast<size_t>(idx)]->name.c_str(),
                    avail[static_cast<size_t>(idx)]->id.c_str());
            }
        }
        g_ndsSetRawText(ndsCtx, avail[static_cast<size_t>(idx)]->name.c_str(), 1);
    } else {
        int cur = g_modes.GetSelectedIndex();
        const char* label = (!avail.empty() && cur >= 0 && cur < static_cast<int>(avail.size()))
            ? avail[static_cast<size_t>(cur)]->name.c_str()
            : "Standard";
        g_ndsSetRawText(ndsCtx, label, 1);
    }
    return 1;
}

// ============================================================================
// Native NDS Callbacks — Extended Scheme DropDowns (0x2EE202DA .. 0x2EE202E1)
// ============================================================================
template <int FieldIdx>
static uint32_t __cdecl NdsExtSchemeListCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    projectwmd::core_qol::SyncActiveSchemeFromEngine();
    void* wrapper = *reinterpret_cast<void**>(reinterpret_cast<char*>(ndsCtx) + 0x04);
    if (!wrapper || !g_ndsValidWrapper(wrapper, wrapper)) return 0;

    auto* vtbl = *reinterpret_cast<void***>(wrapper);
    auto getList = reinterpret_cast<NdsGetListFn>(vtbl[3]);
    void* list = getList(wrapper);
    if (!list) return 0;

    const int n = projectwmd::core_qol::GetExtendedSchemeOptionCount(FieldIdx);
    g_ndsListReserve(list, static_cast<uint32_t>(n), 0);
    uint16_t itemTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);
    for (int i = 0; i < n; ++i) {
        uint32_t key = (static_cast<uint32_t>(itemTag) << 16) | static_cast<uint32_t>(i + 1);
        g_ndsListPush(list, &key);
    }

    void* inner = *reinterpret_cast<void**>(reinterpret_cast<char*>(wrapper) + 0x04);
    if (inner) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(inner) + 0x2C) =
            static_cast<uint32_t>(projectwmd::core_qol::GetExtendedSchemeField(FieldIdx));
    }
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(list) + 0x04);
}

template <int FieldIdx>
static uint32_t __cdecl NdsExtSchemeItemCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    projectwmd::core_qol::SyncActiveSchemeFromEngine();
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);
    const int n = projectwmd::core_qol::GetExtendedSchemeOptionCount(FieldIdx);

    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= static_cast<uint16_t>(n)) {
        int idx = static_cast<int>(lo) - 1;
        if ((*reinterpret_cast<uint8_t*>(base + 0x2888) & 1) != 0) {
            if (projectwmd::core_qol::GetExtendedSchemeField(FieldIdx) != idx) {
                projectwmd::core_qol::SetExtendedSchemeField(FieldIdx, idx);
            }
        }
        g_ndsSetRawText(ndsCtx, projectwmd::core_qol::GetExtendedSchemeOptionLabel(FieldIdx, idx), 1);
    } else {
        int cur = projectwmd::core_qol::GetExtendedSchemeField(FieldIdx);
        g_ndsSetRawText(ndsCtx, projectwmd::core_qol::GetExtendedSchemeOptionLabel(FieldIdx, cur), 1);
    }
    return 1;
}

static uint32_t __cdecl NdsLangItemCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_OPT_ITEM_TAG);

    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= kNumLanguages) {
        int idx = static_cast<int>(lo) - 1;
        if ((*reinterpret_cast<uint8_t*>(base + 0x2888) & 1) != 0) {
            if (g_selectedLangIdx != idx) {
                g_selectedLangIdx = idx;
                g_savedLangId = kLanguages[idx].id;
                g_mods.SaveConfig(g_savedLangId);
                Log("[ProjectWMD] Language selected: %s (id=%u)", kLanguages[idx].label, g_savedLangId);
            }
        }
        g_ndsSetRawText(ndsCtx, kLanguages[idx].label, 1);
    }
    return 1;
}

// ============================================================================
// Native NDS Callbacks — MODS List, Row Name, Row Icon, Details (0x2EE202D4..D7)
// ============================================================================
static uint32_t __cdecl NdsModsListCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    void* wrapper = *reinterpret_cast<void**>(reinterpret_cast<char*>(ndsCtx) + 0x04);
    if (!wrapper || !g_ndsValidWrapper(wrapper, wrapper)) return 0;

    auto* vtbl = *reinterpret_cast<void***>(wrapper);
    auto getList = reinterpret_cast<NdsGetListFn>(vtbl[3]);
    void* list = getList(wrapper);
    if (!list) return 0;

    int count = g_mods.Count();
    g_ndsListReserve(list, static_cast<uint32_t>(count), 0);

    uint16_t typeTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_HTP_ITEM_TAG);
    for (int i = 0; i < count; ++i) {
        uint32_t itemKey = (static_cast<uint32_t>(typeTag) << 16) | static_cast<uint32_t>(i + 1);
        g_ndsListPush(list, &itemKey);
    }
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(list) + 0x04);
}

static uint32_t __cdecl NdsModsRowCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_HTP_ITEM_TAG);

    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= g_mods.Count()) {
        char rowText[256] = {};
        g_mods.FormatRowLabel(static_cast<int>(lo) - 1, rowText, sizeof(rowText));
        g_ndsSetRawText(ndsCtx, rowText, 1);
        return 1;
    }
    return 0;
}

static uint32_t __cdecl NdsModsRowIconCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_HTP_ITEM_TAG);

    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= g_mods.Count()) {
        const auto* m = g_mods.Get(static_cast<int>(lo) - 1);
        uint32_t resId = m
            ? projectwmd::GetModRowIconResId(m->id, m->iconPath, m->locked, m->locked || m->enabled)
            : projectwmd::GetBlankTexResId();
        if (resId != 0) {
            g_ndsSetTexResId(ndsCtx, &resId);
        } else {
            g_ndsSetBlankTex(ndsCtx);
        }
        return 1;
    }
    g_ndsSetBlankTex(ndsCtx);
    return 0;
}

static uint32_t __cdecl NdsModsDetailCallback(void* ndsCtx) {
    if (!ndsCtx) return 0;
    auto* base = reinterpret_cast<char*>(ndsCtx);
    uint32_t itemKey = *reinterpret_cast<uint32_t*>(base + 0x81C);
    *reinterpret_cast<uint32_t*>(base + 0x818) = itemKey;

    uint16_t lo = static_cast<uint16_t>(itemKey & 0xFFFF);
    uint16_t hi = static_cast<uint16_t>(itemKey >> 16);
    uint16_t expectedTag = *reinterpret_cast<uint16_t*>(ADDR_NDS_HTP_ITEM_TAG);

    if (hi != 0 && hi == expectedTag && lo >= 1 && lo <= g_mods.Count()) {
        int idx = static_cast<int>(lo) - 1;
        if (g_selectedModIdx != idx) {
            g_selectedModIdx = idx;
            g_selectedThumbIdx = 0;
            g_detailScrollY = 0.0f;
            g_cfgScrollRow = 0;
            g_detailMaxScrollY = ComputeDetailMaxScroll(idx);
            g_inConfigView = false;
            BumpUiState();
            const auto* sel = g_mods.Get(idx);
            Log("[ProjectWMD] Selected mod [%d]: %s (thumbs=%u, settings=%u, maxScroll=%.0f)",
                idx, sel ? sel->name.c_str() : "?",
                sel ? static_cast<unsigned>(sel->thumbPaths.size()) : 0u,
                sel ? static_cast<unsigned>(sel->settings.size()) : 0u,
                g_detailMaxScrollY);
        }
        char desc[1800] = {};
        if (!g_inConfigView) {
            g_mods.FormatDetailDesc(idx, desc, sizeof(desc));
        }
        g_ndsSetRawText(ndsCtx, desc, 1);
        return 1;
    }
    return 0;
}

// ============================================================================
// Engine Hook Handlers
// ============================================================================
static bool ContainsCaseInsensitive(const char* hay, const char* needle) {
    if (!hay || !needle) return false;
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char* p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

// Fast-Boot Optimization: During threaded boot JSON preload (FUN_00441c20), preload ONLY
// WMD_FrontEnd.bkm (~7.9 MB minified) instead of all 78 .bkm scenes (~69.7 MB)!
// Every other scene is automatically loaded & cached on-demand by FUN_00440fa0 when opened.
static uint8_t __fastcall Hook_BootPreloadJson(void* self, void*, char* cStrData) {
    if (cStrData && ContainsCaseInsensitive(cStrData, "wmd_frontend.bkm")) {
        int n = g_jsonPreloadedCount.fetch_add(1, std::memory_order_relaxed) + 1;
        ULONGLONG t0 = GetTickCount64();
        uint8_t ok = g_origPreloadJson(self, cStrData);
        Log("[ProjectWMD] FastBoot preloaded #%d: %s (%lums, deferred=%d)",
            n, cStrData, static_cast<unsigned long>(GetTickCount64() - t0),
            g_jsonDeferredCount.load(std::memory_order_relaxed));
        return ok;
    }

    // Release the by-value cString refcount incremented at 0x00441C55 (map still owns >= 1 ref)
    if (cStrData) {
        auto* refCount = reinterpret_cast<volatile LONG*>(cStrData - 0x0C);
        InterlockedDecrement(refCount);
    }
    g_jsonDeferredCount.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

// Fast-Boot Optimization: Runs on the exact XomPlatform/OnlineGOG thread where galaxy::api::ProcessData()
// normally invokes AuthListener::OnAuthFailure after 15s. Wait until boot reaches 0x007F69B0,
// BridgeOpen sets +0x5B8 == 1, and 2.5s has elapsed (saves ~12.5s while avoiding early-boot thread races).
static void __fastcall Hook_OnlineGog_Update(void* onlineGog, void*) {
    g_origOnlineGogUpd(onlineGog);
    if (onlineGog && !g_onlineAuthTriggered) {
        uintptr_t app = *reinterpret_cast<volatile uintptr_t*>(ADDR_BOOT_APP_PTR);
        uint32_t st = (app >= 0x00010000) ? *reinterpret_cast<volatile uint32_t*>(app + 0x30) : 0;
        if (st == 0x007F69B0) {
            auto* p = reinterpret_cast<char*>(onlineGog);
            if (*reinterpret_cast<uint8_t*>(p + 0x5B8) == 1) {
                ULONGLONG now = GetTickCount64();
                if (g_onlineWaitStartMs == 0) {
                    g_onlineWaitStartMs = now;
                } else if ((now - g_onlineWaitStartMs) >= 2500) {
                    void* authListener = *reinterpret_cast<void**>(p + 0x5A8);
                    if (authListener) {
                        g_onlineAuthTriggered = true;
                        using OnAuthFailFn = void(__thiscall*)(void*, uint32_t); // RET 0x4 (FailureReason)
                        reinterpret_cast<OnAuthFailFn>(ADDR_GALAXY_ONAUTHFAIL_FN)(authListener, 0);
                        Log("[ProjectWMD] FastBoot: Triggered native AuthListener::OnAuthFailure after 2.5s settle (saved ~12.5s)");
                    }
                }
            }
        }
    }
}

static void __fastcall Hook_DetectLanguage(void* self, void*, uint32_t* outLangId, void* outLangStr) {
    // Force ShowMovies = 0 natively (eliminates intro movies & DirectShow init even without /NOMOVIES!)
    g_setConfigInt("ShowMovies", 0);

    g_origDetectLang(self, outLangId, outLangStr);
    if (outLangId) {
        uint32_t origId = *outLangId;
        if (g_savedLangId != 0) {
            // Migrate legacy saved id=2 to id=1 (mapped to canonical 0/[en] so MNU_Logo[en] activates!)
            if (g_savedLangId == 2) {
                g_savedLangId = 1;
                g_mods.SaveConfig(g_savedLangId);
            }
            *outLangId = g_savedLangId;
            g_selectedLangIdx = FindLangIndexById(g_savedLangId);
            g_bootLangIdx = g_selectedLangIdx;
            Log("[ProjectWMD] Language override applied: %s (id=%u, default=%u)",
                kLanguages[g_selectedLangIdx].label, g_savedLangId, origId);
        } else {
            g_selectedLangIdx = FindLangIndexById(origId);
            g_bootLangIdx = g_selectedLangIdx;
            Log("[ProjectWMD] Active game language detected: %s (id=%u)",
                kLanguages[g_selectedLangIdx].label, origId);
        }
    }
}

static bool CloneNdsFieldMeta(void* metaMgr, uint32_t srcFlagFieldId, uint32_t srcCtxFieldId, uint32_t dstFieldId) {
    uint16_t flagIdx = static_cast<uint16_t>(srcFlagFieldId & 0xFFFF);
    uint16_t ctxIdx  = static_cast<uint16_t>(srcCtxFieldId & 0xFFFF);
    uint16_t dstIdx  = static_cast<uint16_t>(dstFieldId & 0xFFFF);

    auto** metaArray = *reinterpret_cast<void***>(reinterpret_cast<char*>(metaMgr) + 0x28);
    if (!metaArray || !metaArray[flagIdx] || !metaArray[ctxIdx]) return false;

    void* dstMeta = g_ndsAddField(metaMgr, dstIdx);
    if (!dstMeta) return false;

    auto* srcFlags = reinterpret_cast<const uint8_t*>(metaArray[flagIdx]);
    auto* srcCtx   = reinterpret_cast<const uint8_t*>(metaArray[ctxIdx]);
    auto* dst      = reinterpret_cast<uint8_t*>(dstMeta);
    memcpy(dst, srcFlags, 8);
    *reinterpret_cast<uint32_t*>(dst + 0x14) = *reinterpret_cast<const uint32_t*>(srcCtx + 0x14);
    return true;
}

static uint8_t __fastcall Hook_NdsLoadSchema(void* metaMgr, void*, void* path) {
    uint8_t ok = g_origNdsLoad(metaMgr, path);
    if (ok) {
        bool okLangL = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_LANG_LIST_ID);
        bool okLangI = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_LANG_ITEM_ID);

        bool okModsL = CloneNdsFieldMeta(metaMgr, 0x2EE20124, 0x2EE20124, NDS_MODS_LIST_ID);
        bool okModsR = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE20124, NDS_MODS_ROW_ID);
        bool okModsD = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE20124, NDS_MODS_DETAIL_ID);
        // Texture field metadata cloned directly from TEX_TopicThumbnail_01 (0x2EE20126)!
        bool okModsI = CloneNdsFieldMeta(metaMgr, 0x2EE20126, 0x2EE20124, NDS_MODS_ICON_ID);

        bool okModeL = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_MODE_LIST_ID);
        bool okModeI = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_MODE_ITEM_ID);

        bool okExt0L = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_EXT_BOUNCE_LIST);
        bool okExt0I = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_EXT_BOUNCE_ITEM);
        bool okExt1L = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_EXT_GRAV_LIST);
        bool okExt1I = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_EXT_GRAV_ITEM);
        bool okExt2L = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_EXT_WIND_LIST);
        bool okExt2I = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_EXT_WIND_ITEM);
        bool okExt3L = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_EXT_DMG_LIST);
        bool okExt3I = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_EXT_DMG_ITEM);
        bool okExt4L = CloneNdsFieldMeta(metaMgr, 0x2EE2021F, 0x2EE2021F, NDS_EXT_WALK_LIST);
        bool okExt4I = CloneNdsFieldMeta(metaMgr, 0x2EE2026F, 0x2EE2021F, NDS_EXT_WALK_ITEM);

        Log("[ProjectWMD] NDS schema extended (lang=%d/%d, mods=%d/%d/%d/%d, modes=%d/%d, extScheme=%d)",
            okLangL ? 1 : 0, okLangI ? 1 : 0,
            okModsL ? 1 : 0, okModsR ? 1 : 0, okModsD ? 1 : 0, okModsI ? 1 : 0,
            okModeL ? 1 : 0, okModeI ? 1 : 0,
            (okExt0L && okExt0I && okExt1L && okExt1I && okExt2L && okExt2I && okExt3L && okExt3I && okExt4L && okExt4I) ? 1 : 0);
    }
    return ok;
}

static uint8_t __fastcall Hook_NdsRegisterSubtitles(void* ndsMgr, void*, void* fn, uint32_t fieldId, uint32_t extra) {
    uint8_t res = g_ndsRegister(ndsMgr, fn, fieldId, extra);

    uint8_t okLangL = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsLangListCallback),    NDS_LANG_LIST_ID,   0);
    uint8_t okLangI = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsLangItemCallback),    NDS_LANG_ITEM_ID,   0);
    uint8_t okModsL = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModsListCallback),    NDS_MODS_LIST_ID,   0);
    uint8_t okModsR = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModsRowCallback),     NDS_MODS_ROW_ID,    0);
    uint8_t okModsD = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModsDetailCallback),  NDS_MODS_DETAIL_ID, 0);
    uint8_t okModsI = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModsRowIconCallback), NDS_MODS_ICON_ID,   0);
    uint8_t okModeL = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModeListCallback),    NDS_MODE_LIST_ID,   0);
    uint8_t okModeI = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsModeItemCallback),    NDS_MODE_ITEM_ID,   0);
    uint8_t okExt0L = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeListCallback<0>), NDS_EXT_BOUNCE_LIST, 0);
    uint8_t okExt0I = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeItemCallback<0>), NDS_EXT_BOUNCE_ITEM, 0);
    uint8_t okExt1L = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeListCallback<1>), NDS_EXT_GRAV_LIST,   0);
    uint8_t okExt1I = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeItemCallback<1>), NDS_EXT_GRAV_ITEM,   0);
    uint8_t okExt2L = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeListCallback<2>), NDS_EXT_WIND_LIST,   0);
    uint8_t okExt2I = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeItemCallback<2>), NDS_EXT_WIND_ITEM,   0);
    uint8_t okExt3L = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeListCallback<3>), NDS_EXT_DMG_LIST,    0);
    uint8_t okExt3I = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeItemCallback<3>), NDS_EXT_DMG_ITEM,    0);
    uint8_t okExt4L = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeListCallback<4>), NDS_EXT_WALK_LIST,   0);
    uint8_t okExt4I = g_ndsRegister(ndsMgr, reinterpret_cast<void*>(&NdsExtSchemeItemCallback<4>), NDS_EXT_WALK_ITEM,   0);

    Log("[ProjectWMD] Custom NDS callbacks registered (lang=%u/%u, mods=%u/%u/%u/%u, modes=%u/%u, extScheme=%u)",
        okLangL, okLangI, okModsL, okModsR, okModsD, okModsI, okModeL, okModeI,
        static_cast<unsigned>(okExt0L && okExt0I && okExt1L && okExt1I && okExt2L && okExt2I && okExt3L && okExt3I && okExt4L && okExt4I));
    return res;
}

static uint8_t __fastcall Hook_Tab_OnInput(void* self, void*, uint8_t pressed, uint32_t a2, uint32_t a3) {
    if (projectwmd::weapon_fusion::OnTabButtonInput(self, pressed)) {
        return 1;
    }
    if (pressed == 0 && self) {
        uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
        if (IsMainMenuTabId(id)) {
            uint8_t isOpen = *reinterpret_cast<uint8_t*>(reinterpret_cast<char*>(self) + 0x32C);
            if (isOpen != 0) {
                g_tabCloseTab(self);
                *reinterpret_cast<uint8_t*>(reinterpret_cast<char*>(self) + 0x2C4) = 0;
                MarkWidgetDirty(self);
                Log("[ProjectWMD] Main menu tab 0x%08X toggled CLOSED", id);
                return 1;
            }
        }
    }
    return g_origTabOnInput(self, pressed, a2, a3);
}

static void __fastcall Hook_Tab_Update(void* self, void*) {
    auto orig = reinterpret_cast<BtnUpdateFn>(ADDR_TAB_UPDATE_ORIG);
    orig(self);
    if (!self) return;

    // Keep Core Unlock All Rewards & Restored Content runtime flags in sync
    projectwmd::core_qol::SyncUnlockAllRewards();
    projectwmd::restored_content::SyncRuntimeFlags();

    const uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
    if (id == ID_TAB_PROF_REWARDS || id == ID_TAB_PROF_RECIPES) {
        const bool hideRewards = projectwmd::core_qol::IsUnlockAllRewardsEnabled();
        if (id == ID_TAB_PROF_REWARDS) {
            SetWidgetActive(self, hideRewards ? 0u : 1u);
        } else {
            // Slide RECIPES tab cleanly into REWARDS slot when REWARDS is hidden
            const float targetX = hideRewards ? -224.0f : 3.0f;
            float* curRect = reinterpret_cast<float*>(reinterpret_cast<char*>(self) + 0xC8);
            if (curRect[0] != targetX) {
                SetWidgetRect(self, targetX, -7.0f, 227.0f, 68.0f);
            }
        }
    }
}

static uint8_t __fastcall Hook_Btn_OnInput(void* self, void*, uint8_t pressed, uint32_t a2, uint32_t a3) {
    if (pressed == 0 && self) {
        uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
        const auto* mod = g_mods.Get(g_selectedModIdx);

        if (id == ID_BTN_MOD_TOGGLE && mod) {
            if (mod->locked) {
                Log("[ProjectWMD] '%s' is a core module and cannot be disabled.", mod->name.c_str());
            } else {
                const bool wasEnabled = mod->locked || mod->enabled;
                const uint32_t oldRowResId = projectwmd::GetModRowIconResId(
                    mod->id, mod->iconPath, mod->locked, wasEnabled);
                if (g_mods.Toggle(g_selectedModIdx, g_savedLangId)) {
                    const auto* updated = g_mods.Get(g_selectedModIdx);
                    const uint32_t newRowResId = projectwmd::GetModRowIconResId(
                        updated->id, updated->iconPath, updated->locked, updated->locked || updated->enabled);
                    g_swapRowIconFrom = oldRowResId;
                    g_swapRowIconTo   = newRowResId;
                    Log("[ProjectWMD] Mod '%s' -> %s", updated->name.c_str(), updated->enabled ? "ENABLED" : "DISABLED");
                    ResetLobbyWidgetCache(nullptr);
                    BumpUiState();
                }
            }
        } else if (id == ID_BTN_MOD_CONFIG && mod) {
            if (CanOpenSettings(mod)) {
                g_inConfigView = !g_inConfigView;
                g_cfgScrollRow = 0;
                BumpUiState();
                Log("[ProjectWMD] Mod '%s' view -> %s", mod->name.c_str(), g_inConfigView ? "SETTINGS" : "DETAILS");
            }
        } else if (id == ID_BTN_THUMB_PREV && mod && mod->thumbPaths.size() > 1) {
            int n = static_cast<int>(mod->thumbPaths.size());
            g_selectedThumbIdx = (g_selectedThumbIdx + n - 1) % n;
            BumpUiState();
        } else if (id == ID_BTN_THUMB_NEXT && mod && mod->thumbPaths.size() > 1) {
            int n = static_cast<int>(mod->thumbPaths.size());
            g_selectedThumbIdx = (g_selectedThumbIdx + 1) % n;
            BumpUiState();
        } else if (id == ID_BTN_LOBBY_SCR_UP) {
            if (g_lobbyScrollRow > 0) {
                --g_lobbyScrollRow;
                ++g_lobbyScrollRev;
            }
            return 1;
        } else if (id == ID_BTN_LOBBY_SCR_DOWN) {
            constexpr int maxScroll = kLobbyTotalRows - kLobbyVisibleRows;
            if (g_lobbyScrollRow < maxScroll) {
                ++g_lobbyScrollRow;
                ++g_lobbyScrollRev;
            }
            return 1;
        } else if (id == ID_BTN_SCH_GAME_UP) {
            if (g_schemeGameScrollRow > 0) {
                --g_schemeGameScrollRow;
                ++g_schemeGameScrollRev;
            }
            return 1;
        } else if (id == ID_BTN_SCH_GAME_DN) {
            constexpr int maxScroll = kSchemeGameTotalRows - kSchemeGameVisibleRows;
            if (g_schemeGameScrollRow < maxScroll) {
                ++g_schemeGameScrollRow;
                ++g_schemeGameScrollRev;
            }
            return 1;
        } else if (id == ID_BTN_SCH_SAVE_LOCAL || id == ID_BTN_SCH_SAVE_FE) {
            projectwmd::core_qol::OnSaveSchemeClicked();
            // Do NOT return 1 — let vanilla SAVE button execute normally!
        } else if (id == ID_BTN_DESC_UP && mod) {
            if (g_inConfigView) {
                if (g_cfgScrollRow > 0) {
                    --g_cfgScrollRow;
                    BumpUiState();
                }
            } else if (g_detailScrollY > 0.0f) {
                g_detailScrollY -= 64.0f;
                if (g_detailScrollY < 0.0f) g_detailScrollY = 0.0f;
                BumpUiState();
            }
            return 1;
        } else if (id == ID_BTN_DESC_DOWN && mod) {
            if (g_inConfigView) {
                if (g_cfgScrollRow < g_cfgMaxScrollRow) {
                    ++g_cfgScrollRow;
                    BumpUiState();
                }
            } else if (g_detailScrollY < g_detailMaxScrollY) {
                g_detailScrollY += 64.0f;
                if (g_detailScrollY > g_detailMaxScrollY) g_detailScrollY = g_detailMaxScrollY;
                BumpUiState();
            }
            return 1;
        } else if (id >= ID_BTN_CFG_PREV_0 && id < ID_BTN_CFG_PREV_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_BTN_CFG_PREV_0);
            auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
            int rIdx = g_cfgScrollRow + slot;
            if (g_inConfigView && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) && !rows[static_cast<size_t>(rIdx)].isHeader) {
                int sIdx = rows[static_cast<size_t>(rIdx)].settingIdx;
                if (g_mods.CycleModSetting(g_selectedModIdx, sIdx, -1)) {
                    const auto* m2 = g_mods.Get(g_selectedModIdx);
                    if (m2 && sIdx < static_cast<int>(m2->settings.size())) {
                        Log("[ProjectWMD] Mod '%s' setting '%s' <- '%s'",
                            m2->name.c_str(),
                            m2->settings[static_cast<size_t>(sIdx)].key.c_str(),
                            m2->settings[static_cast<size_t>(sIdx)].CurrentValue().c_str());
                    }
                    BumpUiState();
                }
            }
        } else if (id >= ID_BTN_CFG_NEXT_0 && id < ID_BTN_CFG_NEXT_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_BTN_CFG_NEXT_0);
            auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
            int rIdx = g_cfgScrollRow + slot;
            if (g_inConfigView && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) && !rows[static_cast<size_t>(rIdx)].isHeader) {
                int sIdx = rows[static_cast<size_t>(rIdx)].settingIdx;
                if (g_mods.CycleModSetting(g_selectedModIdx, sIdx, +1)) {
                    const auto* m2 = g_mods.Get(g_selectedModIdx);
                    if (m2 && sIdx < static_cast<int>(m2->settings.size())) {
                        Log("[ProjectWMD] Mod '%s' setting '%s' -> '%s'",
                            m2->name.c_str(),
                            m2->settings[static_cast<size_t>(sIdx)].key.c_str(),
                            m2->settings[static_cast<size_t>(sIdx)].CurrentValue().c_str());
                    }
                    BumpUiState();
                }
            }
        } else if (id == ID_BTN_ONLINE_1VS1 || id == ID_BTN_ONLINE_QUICK ||
                   id == ID_BTN_ONLINE_BROWSE || id == ID_BTN_ONLINE_HOST) {
            if (g_mnuOnlineWarn) {
                g_pendingOnlineBtn = self;
                int idx = 0;
                if (id == ID_BTN_ONLINE_HOST)        idx = 0;
                else if (id == ID_BTN_ONLINE_1VS1)   idx = 1;
                else if (id == ID_BTN_ONLINE_QUICK)  idx = 2;
                else if (id == ID_BTN_ONLINE_BROWSE) idx = 3;
                g_pendingOnlineIdx = idx;
                for (int i = 0; i < 4; ++i) {
                    if (g_btnOnlineProxy[i]) {
                        SetWidgetActive(g_btnOnlineProxy[i], i == idx);
                    }
                }
                SetWidgetActive(g_mnuOnlineWarn, true);
                RebuildSceneFocus(g_btnOnlineProxy[idx] ? g_btnOnlineProxy[idx] : g_btnOnlineWarnOk);
                Log("[ProjectWMD] Online Multiplayer popup shown (btn=0x%08lX idx=%d)",
                    static_cast<unsigned long>(id), idx);
                return 0;
            }
        } else if (id == ID_BTN_PROXY_HOST || id == ID_BTN_PROXY_1VS1 ||
                   id == ID_BTN_PROXY_QUICK || id == ID_BTN_PROXY_BROWSE) {
            // Let g_origBtnOnInput activate event[30], and wait 3 frames before hiding the dialog
            // so cIP2_2DScene::Animate() actually ticks event[30] (aniType 8006) on click #1!
            uint8_t ret = g_origBtnOnInput(self, pressed, a2, a3);
            g_pendingOnlineBtn = nullptr;
            g_pendingOnlineIdx = -1;
            g_hideOnlineWarnTicks = 3;
            Log("[ProjectWMD] Online Multiplayer confirmed (btn=0x%08lX); event[30] armed (auto-hide in 3 ticks).",
                static_cast<unsigned long>(id));
            return ret;
        } else if (id == ID_BTN_UPDATE_OPEN) {
            if (g_mnuUpdateDialog) {
                SetWidgetActive(g_mnuUpdateDialog, false);
            }
            RebuildSceneFocus(self);
            projectwmd::update_checker::OpenReleasePage();
            Log("[ProjectWMD] Update popup: opening GitHub Releases page.");
            return 0;
        } else if (id == ID_BTN_UPDATE_LATER) {
            if (g_mnuUpdateDialog) {
                SetWidgetActive(g_mnuUpdateDialog, false);
            }
            RebuildSceneFocus(self);
            Log("[ProjectWMD] Update popup dismissed.");
            return 0;
        } else if (id == ID_BTN_ONLINE_WARN_CANCEL) {
            if (g_mnuOnlineWarn) {
                SetWidgetActive(g_mnuOnlineWarn, false);
            }
            void* restore = g_pendingOnlineBtn ? g_pendingOnlineBtn : self;
            g_pendingOnlineBtn = nullptr;
            g_pendingOnlineIdx = -1;
            RebuildSceneFocus(restore);
            Log("[ProjectWMD] Online Multiplayer cancelled.");
            return 0;
        }
    }
    return g_origBtnOnInput(self, pressed, a2, a3);
}

static void __fastcall Hook_Btn_Update(void* self, void*) {
    g_origBtnUpdate(self);
    if (!self) return;

    uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
    g_btnUpdateCounter.fetch_add(1, std::memory_order_relaxed);
    if (!g_loggedFrontEndReady && g_jsonPreloadedCount.load(std::memory_order_relaxed) > 0) {
        g_loggedFrontEndReady = true;
        g_frontEndReadyMs = GetTickCount64();
        g_mainThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
        Log("[ProjectWMD] === MAIN MENU READY! (firstBtnId=0x%08lX, preloaded=%d, deferred=%d .bkm scenes) ===",
            static_cast<unsigned long>(id),
            g_jsonPreloadedCount.load(std::memory_order_relaxed),
            g_jsonDeferredCount.load(std::memory_order_relaxed));
        if (IsCoreCheckUpdatesEnabled()) {
            projectwmd::update_checker::StartAsyncCheck(&Log, GetActiveWindow());
        } else {
            Log("[UpdateChecker] Disabled in ProjectWMD Core settings.");
        }
    }
    uint32_t rev = GetCurrentUiRev();

    if (id == ID_BTN_UPDATE_OPEN) {
        g_btnUpdateOpen = self;
        void* panel = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        void* dialog = panel ? *reinterpret_cast<void**>(reinterpret_cast<char*>(panel) + 0xE0) : nullptr;
        if (dialog) {
            g_mnuUpdateDialog = dialog;
            if (g_mnuUpdateDialog != g_lastHiddenUpdatePtr) {
                g_lastHiddenUpdatePtr = g_mnuUpdateDialog;
                SetWidgetActive(g_mnuUpdateDialog, false);
                RebuildSceneFocus(self);
            }
        }
    }

    // Pop up the native Update Available dialog once on the Main Menu after the intro fade (~3.5s)
    if (!g_updatePopupShown && g_mnuUpdateDialog && g_btnUpdateOpen &&
        g_mnuUpdateDialog == g_lastHiddenUpdatePtr &&
        g_frontEndReadyMs != 0 && (GetTickCount64() - g_frontEndReadyMs) >= 3500 &&
        IsCoreCheckUpdatesEnabled()) {
        const auto upd = projectwmd::update_checker::GetStatus();
        if (upd.checked && upd.updateAvailable) {
            g_updatePopupShown = true;
            SetWidgetActive(g_mnuUpdateDialog, true);
            RebuildSceneFocus(g_btnUpdateOpen);
            Log("[ProjectWMD] Showing native Update Available popup (v%s -> v%s).",
                upd.currentVersion.c_str(), upd.latestVersion.c_str());
        }
    }

    if (id == ID_BTN_ONLINE_WARN_OK && g_hideOnlineWarnTicks > 0 && g_mnuOnlineWarn) {
        if (--g_hideOnlineWarnTicks == 0) {
            SetWidgetActive(g_mnuOnlineWarn, false);
            RebuildSceneFocus(self);
            Log("[ProjectWMD] Auto-hid MNU_OnlineWarnDialog after event[30] dispatch.");
        }
    }

    if (id == ID_BTN_PROXY_HOST || id == ID_BTN_PROXY_1VS1 ||
        id == ID_BTN_PROXY_QUICK || id == ID_BTN_PROXY_BROWSE) {
        const int idx = static_cast<int>(id - ID_BTN_PROXY_HOST);
        if (idx >= 0 && idx < 4) {
            g_btnOnlineProxy[idx] = self;
        }
        // Hide the dialog whenever a fresh FrontEnd scene instance loads (on boot or after leaving online lobby)
        if (g_mnuOnlineWarn && g_mnuOnlineWarn != g_lastHiddenWarnPtr &&
            g_btnOnlineProxy[0] && g_btnOnlineProxy[1] && g_btnOnlineProxy[2] && g_btnOnlineProxy[3]) {
            g_lastHiddenWarnPtr = g_mnuOnlineWarn;
            SetWidgetActive(g_mnuOnlineWarn, false);
            RebuildSceneFocus(self);
            Log("[ProjectWMD] Captured MNU_OnlineWarnDialog (0x%p) + 4 native OK buttons; hidden until online click.",
                g_mnuOnlineWarn);
        }
    } else if (id == ID_BTN_ONLINE_WARN_OK) {
        g_btnOnlineWarnOk = self;
        void* panel = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        void* dialog = panel ? *reinterpret_cast<void**>(reinterpret_cast<char*>(panel) + 0xE0) : nullptr;
        if (dialog) {
            if (dialog != g_mnuOnlineWarn) {
                g_mnuOnlineWarn = dialog;
                g_btnOnlineProxy[0] = g_btnOnlineProxy[1] = g_btnOnlineProxy[2] = g_btnOnlineProxy[3] = nullptr;
            }
            if (g_mnuOnlineWarn != g_lastHiddenWarnPtr &&
                g_btnOnlineProxy[0] && g_btnOnlineProxy[1] && g_btnOnlineProxy[2] && g_btnOnlineProxy[3]) {
                g_lastHiddenWarnPtr = g_mnuOnlineWarn;
                SetWidgetActive(g_mnuOnlineWarn, false);
                RebuildSceneFocus(self);
                Log("[ProjectWMD] Captured MNU_OnlineWarnDialog (0x%p) + 4 native OK buttons; hidden until online click.",
                    g_mnuOnlineWarn);
            }
        }
    } else if (id == ID_BTN_THUMB_PREV) {
        g_btnThumbPrev = self;
    } else if (id == ID_BTN_THUMB_NEXT) {
        g_btnThumbNext = self;
    } else if (id == ID_BTN_DESC_UP) {
        g_btnDescUp = self;
    } else if (id == ID_BTN_DESC_DOWN) {
        g_btnDescDown = self;
    } else if (id == ID_BTN_LOBBY_SCR_UP) {
        void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        if (container && container == g_lobbyContainerPtr && g_btnLobbyScrUp != self) {
            g_btnLobbyScrUp = self;
            ++g_lobbyScrollRev;
        }
    } else if (id == ID_BTN_LOBBY_SCR_DOWN) {
        void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        if (container && container == g_lobbyContainerPtr && g_btnLobbyScrDown != self) {
            g_btnLobbyScrDown = self;
            ++g_lobbyScrollRev;
        }
    } else if (id == ID_BTN_REMOVE_P0) {
        g_lastLobbySlot0Tick = GetTickCount();
    } else if (id == ID_BTN_REMOVE_P1) {
        g_lastLobbySlot1Tick = GetTickCount();
    } else if (id == ID_BTN_EMPTY_ADD_P) {
        if (g_btnEmptyAddPlayer != self) {
            g_btnEmptyAddPlayer = self;
            g_lastEmptyLobbyShow = -1;
        }
        const DWORD nowTick = GetTickCount();
        const bool slot0Active = (g_lastLobbySlot0Tick != 0 && (nowTick - g_lastLobbySlot0Tick) < 250);
        if (slot0Active || g_lastEmptyLobbyShow == 0) {
            SetWidgetActive(self, 0u);
            SetWidgetRect(self, -9999.0f, 195.0f, 219.0f, 52.0f);
        }
    } else if (id == ID_BTN_EMPTY_ADD_AI) {
        if (g_btnEmptyAddAi != self) {
            g_btnEmptyAddAi = self;
            g_lastEmptyLobbyShow = -1;
        }
        const DWORD nowTick = GetTickCount();
        const bool slot0Active = (g_lastLobbySlot0Tick != 0 && (nowTick - g_lastLobbySlot0Tick) < 250);
        if (slot0Active || g_lastEmptyLobbyShow == 0) {
            SetWidgetActive(self, 0u);
            SetWidgetRect(self, -9999.0f, 195.0f, 219.0f, 52.0f);
        }
    } else if (id == ID_BTN_SCH_GAME_UP) {
        void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        if (container && container == g_schemeGameContainerPtr && g_btnSchemeGameScrUp != self) {
            g_btnSchemeGameScrUp = self;
            ++g_schemeGameScrollRev;
        }
    } else if (id == ID_BTN_SCH_GAME_DN) {
        void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
        if (container && container == g_schemeGameContainerPtr && g_btnSchemeGameScrDn != self) {
            g_btnSchemeGameScrDn = self;
            ++g_schemeGameScrollRev;
        }
    } else if (((id >> 16) & 0xFFFFu) == 0x1B66u &&
               (id & 0xFFFFu) >= KEY_SCH_OTHER_MIN && (id & 0xFFFFu) <= KEY_SCH_OTHER_MAX) {
        // Conditional scrollbar buttons on Scheme panels with <= 10 rows stay hidden
        SetWidgetActive(self, 0u);
    } else if (id == ID_BTN_MOD_TOGGLE) {
        g_btnModToggle = self;
        if (g_syncedBtnTogRev != rev) {
            g_btnSetTitle(self, g_mods.GetToggleButtonLabel(g_selectedModIdx), 0);
            MarkWidgetDirty(self);
            g_syncedBtnTogRev = rev;
        }
    } else if (id == ID_BTN_MOD_CONFIG) {
        g_btnModConfig = self;
        if (g_syncedBtnCfgRev != rev) {
            const char* lbl = g_inConfigView ? "BACK TO DETAILS" : "SETTINGS";
            g_btnSetTitle(self, lbl, 0);
            MarkWidgetDirty(self);
            g_syncedBtnCfgRev = rev;
        }
    } else if (id >= ID_BTN_CFG_PREV_0 && id < ID_BTN_CFG_PREV_0 + projectwmd::kMaxVisibleModSettings) {
        g_btnCfgPrev[static_cast<int>(id - ID_BTN_CFG_PREV_0)] = self;
    } else if (id >= ID_BTN_CFG_NEXT_0 && id < ID_BTN_CFG_NEXT_0 + projectwmd::kMaxVisibleModSettings) {
        g_btnCfgNext[static_cast<int>(id - ID_BTN_CFG_NEXT_0)] = self;
    }
}

static void __fastcall Hook_Tex_Update(void* self, void*) {
    if (self) {
        if (g_swapRowIconFrom != 0 && g_swapRowIconTo != 0) {
            uint32_t curResId = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x114);
            if (curResId == g_swapRowIconFrom) {
                ApplyTexWidgetResId(self, g_swapRowIconTo);
                g_swapRowIconFrom = 0;
                g_swapRowIconTo   = 0;
            }
        }
        uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
        uint32_t rev = GetCurrentUiRev();
        if (id == ID_TEX_SP_BTN) {
            if (g_spBtnTexResId == 0) {
                char exePath[MAX_PATH] = {};
                GetModuleFileNameA(nullptr, exePath, MAX_PATH);
                std::string dir(exePath);
                size_t slash = dir.find_last_of("\\/");
                if (slash != std::string::npos) dir.resize(slash + 1);
                g_spBtnTexResId = projectwmd::LoadImageFileAsResId(
                    dir + "mods\\projectwmd_core\\assets\\singleplayer_button.png");
                g_spBtnHoverTexResId = projectwmd::LoadImageFileAsResId(
                    dir + "mods\\projectwmd_core\\assets\\singleplayer_button_hover.png");
            }
            void* parentBtn = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
            const bool isFocused = parentBtn &&
                ((*reinterpret_cast<const uint32_t*>(reinterpret_cast<const char*>(parentBtn) + 0x10) & 0x08u) != 0);
            const bool isOpen = parentBtn &&
                (*reinterpret_cast<const uint8_t*>(reinterpret_cast<const char*>(parentBtn) + 0x32C) != 0);
            const uint32_t targetResId = ((isFocused || isOpen) && g_spBtnHoverTexResId != 0)
                ? g_spBtnHoverTexResId
                : g_spBtnTexResId;
            if (targetResId != 0) {
                uint32_t curResId = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x114);
                if (curResId != targetResId) {
                    ApplyTexWidgetResId(self, targetResId);
                }
            }
        } else if (id == ID_TEX_MOD_ICON && g_syncedTexIconRev != rev) {
            ApplyTexWidgetResId(self, ResolveModIconResId(g_selectedModIdx));
            g_syncedTexIconRev = rev;
        } else if (id == ID_TEX_MOD_THUMB && g_syncedTexThumbRev != rev) {
            int imgW = 0, imgH = 0;
            uint32_t resId = g_inConfigView
                ? projectwmd::GetBlankTexResId()
                : ResolveModThumbResId(g_selectedModIdx, g_selectedThumbIdx, &imgW, &imgH);

            // Preserve exact natural image aspect ratio inside full-width 608x342 (16:9) & scroll with g_detailScrollY
            float fitW = kThumbMaxW;
            float fitH = kThumbMaxH;
            if (!g_inConfigView && imgW > 0 && imgH > 0) {
                float scaleW = kThumbMaxW / static_cast<float>(imgW);
                float scaleH = kThumbMaxH / static_cast<float>(imgH);
                float sc = (scaleW < scaleH) ? scaleW : scaleH;
                fitW = static_cast<float>(imgW) * sc;
                fitH = static_cast<float>(imgH) * sc;
            }
            if (g_lastThumbFitW != fitW) {
                g_lastThumbFitW = fitW;
                g_lastAppliedVisRev = 0; // re-align < / > arrows inside new image width
            }
            SetWidgetRect(self, kThumbCenterX, g_detailScrollY, fitW, fitH);
            ApplyTexWidgetResId(self, resId);
            g_syncedTexThumbRev = rev;
        } else if (id == ID_TEX_SCROLL_TRK && g_syncedTexScrTrkRev != rev) {
            bool showScroll = g_inConfigView ? (g_cfgMaxScrollRow > 0) : (g_detailMaxScrollY > 2.0f);
            ApplyTexWidgetResId(self, showScroll ? projectwmd::GetScrollTrackTexResId()
                                                 : projectwmd::GetBlankTexResId());
            g_syncedTexScrTrkRev = rev;
        } else if (id == ID_TEX_SCROLL_THM && g_syncedTexScrThmRev != rev) {
            bool showScroll = g_inConfigView ? (g_cfgMaxScrollRow > 0) : (g_detailMaxScrollY > 2.0f);
            if (showScroll) {
                constexpr float kTrackH = 266.0f;
                constexpr float kTrackTop = 120.0f;
                float ratio = 1.0f;
                float t = 0.0f;
                if (g_inConfigView) {
                    const float total = static_cast<float>(g_cfgMaxScrollRow + projectwmd::kMaxVisibleModSettings);
                    ratio = static_cast<float>(projectwmd::kMaxVisibleModSettings) / total;
                    t = (g_cfgMaxScrollRow > 0) ? (static_cast<float>(g_cfgScrollRow) / static_cast<float>(g_cfgMaxScrollRow)) : 0.0f;
                } else {
                    ratio = kDetailViewportH / (kDetailViewportH + g_detailMaxScrollY);
                    t = (g_detailMaxScrollY > 0.0f) ? (g_detailScrollY / g_detailMaxScrollY) : 0.0f;
                }
                float thumbH = kTrackH * ratio;
                if (thumbH < 36.0f) thumbH = 36.0f;
                if (thumbH > kTrackH) thumbH = kTrackH;
                float thumbY = (kTrackTop - thumbH * 0.5f) - t * (kTrackH - thumbH);
                SetWidgetRect(self, 554.0f, thumbY, 8.0f, thumbH);
                ApplyTexWidgetResId(self, projectwmd::GetScrollThumbTexResId());
            } else {
                ApplyTexWidgetResId(self, projectwmd::GetBlankTexResId());
            }
            g_syncedTexScrThmRev = rev;
        } else if (id == ID_TEX_LOBBY_SCR_TRK) {
            void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
            const DWORD nowTick = GetTickCount();
            g_lastLobbyActiveTick.store(nowTick, std::memory_order_relaxed);
            if (container && container != g_lobbyContainerPtr) {
                ResetLobbyWidgetCache(container);
            }
            // Show empty-lobby ADD PLAYER / ADD AI buttons iff Slot 0 is currently inactive (0 teams).
            // Native NDS (DirtyActionGroup 6) can re-activate cloned buttons when teams change, so when
            // hiding (wantShow == 0) we enforce SetWidgetActive(0) + off-screen rect every tick.
            const bool slot0Active = (g_lastLobbySlot0Tick != 0 && (nowTick - g_lastLobbySlot0Tick) < 250);
            const int wantShow = slot0Active ? 0 : 1;
            if (g_btnEmptyAddPlayer && g_btnEmptyAddAi) {
                if (wantShow == 0) {
                    SetWidgetActive(g_btnEmptyAddPlayer, 0u);
                    SetWidgetActive(g_btnEmptyAddAi,     0u);
                    SetWidgetRect(g_btnEmptyAddPlayer, -9999.0f, 195.0f, 219.0f, 52.0f);
                    SetWidgetRect(g_btnEmptyAddAi,     -9999.0f, 195.0f, 219.0f, 52.0f);
                    g_lastEmptyLobbyShow = 0;
                } else if (wantShow != g_lastEmptyLobbyShow) {
                    SetWidgetRect(g_btnEmptyAddPlayer, -15.0f, 195.0f, 219.0f, 52.0f);
                    SetWidgetRect(g_btnEmptyAddAi,     215.0f, 195.0f, 219.0f, 52.0f);
                    SetWidgetActive(g_btnEmptyAddPlayer, 1u);
                    SetWidgetActive(g_btnEmptyAddAi,     1u);
                    RebuildSceneFocus(g_btnEmptyAddPlayer);
                    g_lastEmptyLobbyShow = 1;
                }
            }
            projectwmd::core_qol::SetSandboxModeSelected(g_modes.GetActiveModeId() == "sandbox");
            int wheelSteps = g_pendingLobbyWheelSteps.exchange(0, std::memory_order_relaxed);
            const int totalRows = kLobbyTotalRows;
            const int maxScroll = totalRows - kLobbyVisibleRows;
            if (wheelSteps != 0 && maxScroll > 0) {
                int nextRow = g_lobbyScrollRow + wheelSteps;
                if (nextRow < 0) nextRow = 0;
                if (nextRow > maxScroll) nextRow = maxScroll;
                if (nextRow != g_lobbyScrollRow) {
                    g_lobbyScrollRow = nextRow;
                    ++g_lobbyScrollRev;
                }
            }
            if (g_syncedLobbyTrkRev != g_lobbyScrollRev) {
                ApplyTexWidgetResId(self, (maxScroll > 0) ? projectwmd::GetScrollTrackTexResId()
                                                          : projectwmd::GetBlankTexResId());
                g_syncedLobbyTrkRev = g_lobbyScrollRev;
            }
        } else if (id == ID_TEX_LOBBY_SCR_THM) {
            const int totalRows = kLobbyTotalRows;
            const int maxScroll = totalRows - kLobbyVisibleRows;
            if (g_syncedLobbyThmRev != g_lobbyScrollRev) {
                if (maxScroll > 0) {
                    constexpr float kTrackH   = 174.0f;
                    constexpr float kTrackTop = -76.0f; // center -163 + 87
                    const float total = static_cast<float>(totalRows);
                    float thumbH = kTrackH * (static_cast<float>(kLobbyVisibleRows) / total);
                    if (thumbH < 36.0f) thumbH = 36.0f;
                    if (thumbH > kTrackH) thumbH = kTrackH;
                    float t = static_cast<float>(g_lobbyScrollRow) / static_cast<float>(maxScroll);
                    float thumbY = (kTrackTop - thumbH * 0.5f) - t * (kTrackH - thumbH);
                    SetWidgetRect(self, 198.0f, thumbY, 8.0f, thumbH);
                    ApplyTexWidgetResId(self, projectwmd::GetScrollThumbTexResId());
                } else {
                    ApplyTexWidgetResId(self, projectwmd::GetBlankTexResId());
                }
                g_syncedLobbyThmRev = g_lobbyScrollRev;
            }
        } else if (id >= ID_TEX_CFG_BOX_0 && id < ID_TEX_CFG_BOX_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_TEX_CFG_BOX_0);
            if (g_syncedTexCfgBoxRev[slot] != rev) {
                const auto* m = g_mods.Get(g_selectedModIdx);
                auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
                int rIdx = g_cfgScrollRow + slot;
                bool showBox = (g_inConfigView && m && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) &&
                                !rows[static_cast<size_t>(rIdx)].isHeader);
                ApplyTexWidgetResId(self, showBox ? projectwmd::GetSettingBoxTexResId()
                                                  : projectwmd::GetBlankTexResId());
                g_syncedTexCfgBoxRev[slot] = rev;
            }
        } else if (id == ID_TEX_OFFLINE_P0_ICO) {
            // Always use native Worm portrait (0x01B9) for Slot 0 in Local Lobby so neither
            // blank (0x8D) nor the Steam profile photo ever gets forced onto Player 2 / CPU 2.
            const uint32_t curRes   = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const char*>(self) + 0x114);
            const uintptr_t tagAddr = projectwmd::addr::Get().g_tex_type_tag;
            const uint16_t tag      = tagAddr ? *reinterpret_cast<const uint16_t*>(tagAddr) : 0u;
            if (tag != 0u) {
                const uint32_t wormPortrait = (static_cast<uint32_t>(tag) << 16) | 0x01B9u;
                if (curRes != wormPortrait) {
                    ApplyTexWidgetResId(self, wormPortrait);
                }
            }
        } else if (id == ID_TEX_SCH_GAME_TRK) {
            void* container = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
            g_lastSchemeActiveTick.store(GetTickCount(), std::memory_order_relaxed);
            if (container && container != g_schemeGameContainerPtr) {
                ResetSchemeGameWidgetCache(container);
            }
            int wheelSteps = g_pendingSchemeWheelSteps.exchange(0, std::memory_order_relaxed);
            constexpr int maxScroll = kSchemeGameTotalRows - kSchemeGameVisibleRows;
            if (wheelSteps != 0 && maxScroll > 0) {
                int nextRow = g_schemeGameScrollRow + wheelSteps;
                if (nextRow < 0) nextRow = 0;
                if (nextRow > maxScroll) nextRow = maxScroll;
                if (nextRow != g_schemeGameScrollRow) {
                    g_schemeGameScrollRow = nextRow;
                    ++g_schemeGameScrollRev;
                }
            }
            if (g_syncedSchemeTrkRev != g_schemeGameScrollRev) {
                ApplyTexWidgetResId(self, (maxScroll > 0) ? projectwmd::GetScrollTrackTexResId()
                                                          : projectwmd::GetBlankTexResId());
                g_syncedSchemeTrkRev = g_schemeGameScrollRev;
            }
        } else if (id == ID_TEX_SCH_GAME_THM) {
            constexpr int maxScroll = kSchemeGameTotalRows - kSchemeGameVisibleRows;
            if (g_syncedSchemeThmRev != g_schemeGameScrollRev) {
                if (maxScroll > 0) {
                    constexpr float kTrackH   = 416.0f;
                    constexpr float kTrackTop = 184.0f; // center -24 + 208
                    const float total = static_cast<float>(kSchemeGameTotalRows);
                    float thumbH = kTrackH * (static_cast<float>(kSchemeGameVisibleRows) / total);
                    if (thumbH < 44.0f) thumbH = 44.0f;
                    if (thumbH > kTrackH) thumbH = kTrackH;
                    float t = static_cast<float>(g_schemeGameScrollRow) / static_cast<float>(maxScroll);
                    float thumbY = (kTrackTop - thumbH * 0.5f) - t * (kTrackH - thumbH);
                    SetWidgetRect(self, 314.0f, thumbY, 8.0f, thumbH);
                    ApplyTexWidgetResId(self, projectwmd::GetScrollThumbTexResId());
                } else {
                    ApplyTexWidgetResId(self, projectwmd::GetBlankTexResId());
                }
                g_syncedSchemeThmRev = g_schemeGameScrollRev;
            }
        } else if (((id >> 16) & 0xFFFFu) == 0x1B5Cu &&
                   (id & 0xFFFFu) >= KEY_SCH_OTHER_MIN && (id & 0xFFFFu) <= KEY_SCH_OTHER_MAX) {
            // Conditional scrollbar track/thumb on Scheme panels with <= 10 rows stay hidden
            ApplyTexWidgetResId(self, projectwmd::GetBlankTexResId());
        }
    }
    g_origTexUpdate(self);
}

static void __fastcall Hook_Txt_Update(void* self, void*) {
    if (self) {
        uint32_t id = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(self) + 0x04);
        char* buf = reinterpret_cast<char*>(self) + 0x2A8;
        uint32_t rev = GetCurrentUiRev();

        if (id == ID_TXT_UPDATE_BODY) {
            const auto upd = projectwmd::update_checker::GetStatus();
            if (upd.updateAvailable && !upd.latestVersion.empty()) {
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "ProjectWMD v%s is available (you have v%s). Click DOWNLOAD to open GitHub Releases.",
                              upd.latestVersion.c_str(), upd.currentVersion.c_str());
                if (std::strcmp(buf, msg) != 0) {
                    std::strncpy(buf, msg, 255);
                    buf[255] = '\0';
                    MarkWidgetDirty(self);
                }
            }
        } else if (id == ID_TXT_OFFLINE_P0_NAM) {
            // Detect whether Slot 0 holds an AI/CPU team (name starts with "CPU") vs Human
            g_lobbySlot0IsCpu = (strncmp(buf, "CPU", 3) == 0);
            projectwmd::core_qol::SetLobbySlot0IsCpu(g_lobbySlot0IsCpu);
        } else if (id == ID_TXT_SCH_NAME_LOCAL || id == ID_TXT_SCH_NAME_FE) {
            if (buf[0] != '\0') {
                projectwmd::core_qol::OnSchemeSelected(buf);
            }
        } else {
            // Virtual 10-row scrolling for Scheme -> Game Settings (10 vanilla + 4 Extended Scheme rows)
            void* parentMnu = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
            void* container = parentMnu ? *reinterpret_cast<void**>(reinterpret_cast<char*>(parentMnu) + 0xE0) : nullptr;
            if (parentMnu && container) {
                const uint32_t containerId = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(container) + 0x04);
                if (containerId == ID_MNU_SCH_GAME_LOCAL || containerId == ID_MNU_SCH_GAME_FE) {
                    int schRowIdx = -1;
                    if (id >= ID_TXT_EXT_BOUNCE && id < ID_TXT_EXT_BOUNCE + 5) {
                        schRowIdx = 10 + static_cast<int>(id - ID_TXT_EXT_BOUNCE);
                    } else {
                        static constexpr uint32_t kLocalGameTxts[10] = {
                            0x1B5D0503, 0x1B5D0511, 0x1B5D051F, 0x1B5D052D, 0x1B5D053B,
                            0x1B5D0549, 0x1B5D0557, 0x1B5D0565, 0x1B5D0573, 0x1B5D0581
                        };
                        static constexpr uint32_t kFeGameTxts[10] = {
                            0x1B5D0362, 0x1B5D037A, 0x1B5D0386, 0x1B5D0392, 0x1B5D03EB,
                            0x1B5D03F7, 0x1B5D0403, 0x1B5D040F, 0x1B5D041B, 0x1B5D0427
                        };
                        const uint32_t* tbl = (containerId == ID_MNU_SCH_GAME_LOCAL) ? kLocalGameTxts : kFeGameTxts;
                        for (int i = 0; i < 10; ++i) {
                            if (tbl[i] == id) { schRowIdx = i; break; }
                        }
                    }

                    if (schRowIdx >= 0 && schRowIdx < kSchemeGameTotalRows) {
                        g_lastSchemeActiveTick.store(GetTickCount(), std::memory_order_relaxed);
                        if (container != g_schemeGameContainerPtr ||
                            (g_schemeGameRowMnu[schRowIdx] != nullptr && g_schemeGameRowMnu[schRowIdx] != parentMnu)) {
                            ResetSchemeGameWidgetCache(container);
                        }
                        if (g_schemeGameRowMnu[schRowIdx] != parentMnu) {
                            g_schemeGameRowMnu[schRowIdx] = parentMnu;
                            ++g_schemeGameScrollRev;
                        }
                        if (g_syncedSchemeVisRev != g_schemeGameScrollRev) {
                            constexpr int maxScroll = kSchemeGameTotalRows - kSchemeGameVisibleRows;
                            if (g_schemeGameScrollRow < 0) g_schemeGameScrollRow = 0;
                            if (g_schemeGameScrollRow > maxScroll) g_schemeGameScrollRow = maxScroll;

                            for (int i = 0; i < kSchemeGameTotalRows; ++i) {
                                void* row = g_schemeGameRowMnu[i];
                                if (!row) continue;
                                const int slot = i - g_schemeGameScrollRow;
                                if (slot >= 0 && slot < kSchemeGameVisibleRows) {
                                    SetWidgetRect(row, -16.0f, 201.0f - static_cast<float>(slot) * 50.0f, 612.0f, 45.0f);
                                    SetWidgetActive(row, 1u);
                                    MarkWidgetDirty(row);
                                } else {
                                    SetWidgetActive(row, 0u);
                                }
                            }
                            if (g_btnSchemeGameScrUp) SetWidgetActive(g_btnSchemeGameScrUp, (maxScroll > 0) ? 1u : 0u);
                            if (g_btnSchemeGameScrDn) SetWidgetActive(g_btnSchemeGameScrDn, (maxScroll > 0) ? 1u : 0u);
                            g_syncedSchemeVisRev = g_schemeGameScrollRev;
                        }
                    }
                }
            }
        }

        if (!g_loggedFrontEndReady && id == ID_TXT_MOD_HDR) {
            g_loggedFrontEndReady = true;
            Log("[ProjectWMD] === MAIN MENU READY! (preloaded=%d, deferred=%d .bkm scenes) ===",
                g_jsonPreloadedCount.load(std::memory_order_relaxed),
                g_jsonDeferredCount.load(std::memory_order_relaxed));
        }
        if (id == ID_TXT_LANG_LABEL && g_lastLblLang != self) {
            snprintf(buf, 255, "%s", kLanguages[g_bootLangIdx].uiSettingLbl);
            MarkWidgetDirty(self);
            g_lastLblLang = self;
        } else if (id == ID_TXT_MODE_LABEL || id == ID_TXT_LOBBY_SET_1 || id == ID_TXT_LOBBY_SET_2 ||
                   id == ID_TXT_LOBBY_SET_3 || id == ID_TXT_LOBBY_SET_4 || id == ID_TXT_LOBBY_SET_5) {
            // Strict hierarchy check: MUST belong to WMD_LocalLobby's Lobby Settings container (0x1B5A0142)
            // to prevent cross-scene widget ID collisions (e.g. WMD_FrontEnd's TXT_Weapon_08 shares 0x1B5D069C!)
            void* parentMnu = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + 0xE0);
            void* container = parentMnu ? *reinterpret_cast<void**>(reinterpret_cast<char*>(parentMnu) + 0xE0) : nullptr;
            if (parentMnu && container) {
                const uint32_t parentId    = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(parentMnu) + 0x04);
                const uint32_t containerId = *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(container) + 0x04);
                int rowIdx = -1;
                if (containerId == ID_MNU_LOBBY_SETTINGS) {
                    if (id == ID_TXT_MODE_LABEL && parentId == ID_MNU_GAME_MODE)      rowIdx = 0;
                    else if (id == ID_TXT_LOBBY_SET_1 && parentId == ID_MNU_LOBBY_SET_1) rowIdx = 1;
                    else if (id == ID_TXT_LOBBY_SET_2 && parentId == ID_MNU_LOBBY_SET_2) rowIdx = 2;
                    else if (id == ID_TXT_LOBBY_SET_3 && parentId == ID_MNU_LOBBY_SET_3) rowIdx = 3;
                    else if (id == ID_TXT_LOBBY_SET_4 && parentId == ID_MNU_LOBBY_SET_4) rowIdx = 4;
                    else if (id == ID_TXT_LOBBY_SET_5 && parentId == ID_MNU_LOBBY_SET_5) rowIdx = 5;
                }

                if (rowIdx >= 0) {
                    g_lastLobbyActiveTick.store(GetTickCount(), std::memory_order_relaxed);
                    if (container != g_lobbyContainerPtr ||
                        (g_lobbyRowMnu[rowIdx] != nullptr && g_lobbyRowMnu[rowIdx] != parentMnu)) {
                        ResetLobbyWidgetCache(container);
                    }

                    if (rowIdx == 0) {
                        const char* modeLbl = (kLanguages[g_bootLangIdx].id == 10) ? "Modo de Jogo" : "Game Mode";
                        if (strcmp(buf, modeLbl) != 0) {
                            snprintf(buf, 255, "%s", modeLbl);
                            MarkWidgetDirty(self);
                        }
                    }

                    if (g_lobbyRowMnu[rowIdx] != parentMnu) {
                        g_lobbyRowMnu[rowIdx] = parentMnu;
                        ++g_lobbyScrollRev;
                    }

                    if (g_syncedLobbyVisRev != g_lobbyScrollRev) {
                        const int totalRows = kLobbyTotalRows;
                        const int maxScroll = totalRows - kLobbyVisibleRows;
                        if (g_lobbyScrollRow < 0) g_lobbyScrollRow = 0;
                        if (g_lobbyScrollRow > maxScroll) g_lobbyScrollRow = maxScroll;

                        static constexpr float kSlotY[kLobbyVisibleRows] = { -73.0f, -118.0f, -163.0f, -208.0f, -253.0f };
                        if (g_lobbyRowMnu[0]) {
                            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(g_lobbyRowMnu[0]) + 0x10) &= ~0x02u;
                        }
                        for (int i = 0; i < kLobbyTotalRows; ++i) {
                            void* row = g_lobbyRowMnu[i];
                            if (!row) continue;
                            const int slot = i - g_lobbyScrollRow;
                            if (slot >= 0 && slot < kLobbyVisibleRows) {
                                SetWidgetActive(row, 1u);
                                SetWidgetRect(row, -8.0f, kSlotY[slot], 384.0f, 38.0f);
                            } else {
                                SetWidgetActive(row, 0u);
                            }
                        }
                        if (g_btnLobbyScrUp)   SetWidgetActive(g_btnLobbyScrUp,   (maxScroll > 0) ? 1u : 0u);
                        if (g_btnLobbyScrDown) SetWidgetActive(g_btnLobbyScrDown, (maxScroll > 0) ? 1u : 0u);
                        g_syncedLobbyVisRev = g_lobbyScrollRev;
                    }
                }
            }
        } else if (id == ID_TXT_LANG_WARN) {
            int wantWarn = (g_selectedLangIdx != g_bootLangIdx) ? 1 : 0;
            if (g_lastWarnLang != self || g_lastWarnState != wantWarn) {
                snprintf(buf, 255, "%s", wantWarn ? kLanguages[g_bootLangIdx].uiRestartMsg : "");
                MarkWidgetDirty(self);
                g_lastWarnLang = self;
                g_lastWarnState = wantWarn;
            }
        } else if (id == ID_TXT_MOD_HDR) {
            if (g_lobbyContainerPtr != nullptr) {
                ResetLobbyWidgetCache(nullptr);
            }
            g_lastModsActiveTick.store(GetTickCount(), std::memory_order_relaxed);
            int wheelSteps = g_pendingWheelSteps.exchange(0, std::memory_order_relaxed);
            if (wheelSteps != 0) {
                if (g_inConfigView) {
                    int nextRow = g_cfgScrollRow + wheelSteps;
                    if (nextRow < 0) nextRow = 0;
                    if (nextRow > g_cfgMaxScrollRow) nextRow = g_cfgMaxScrollRow;
                    if (nextRow != g_cfgScrollRow) {
                        g_cfgScrollRow = nextRow;
                        BumpUiState();
                        rev = GetCurrentUiRev();
                    }
                } else {
                    g_detailMaxScrollY = ComputeDetailMaxScroll(g_selectedModIdx);
                    float nextY = g_detailScrollY + static_cast<float>(wheelSteps) * 48.0f;
                    if (nextY < 0.0f) nextY = 0.0f;
                    if (nextY > g_detailMaxScrollY) nextY = g_detailMaxScrollY;
                    if (nextY != g_detailScrollY) {
                        g_detailScrollY = nextY;
                        BumpUiState();
                        rev = GetCurrentUiRev();
                    }
                }
            }
            SyncDynamicButtonVisibility();
            if (g_syncedTxtHdrRev != rev) {
                snprintf(buf, 128, "%s", g_inConfigView ? "SETTINGS" : "DETAILS");
                MarkWidgetDirty(self);
                g_syncedTxtHdrRev = rev;
            }
        } else if (id == ID_TXT_MOD_NAME && g_syncedTxtNameRev != rev) {
            g_mods.FormatDetailName(g_selectedModIdx, buf, 255);
            MarkWidgetDirty(self);
            g_syncedTxtNameRev = rev;
        } else if (id == ID_TXT_MOD_META && g_syncedTxtMetaRev != rev) {
            g_mods.FormatDetailMeta(g_selectedModIdx, buf, 512);
            MarkWidgetDirty(self);
            g_syncedTxtMetaRev = rev;
        } else if (id == ID_TXT_MOD_DESC && g_syncedTxtDescRev != rev) {
            const auto* m = g_mods.Get(g_selectedModIdx);
            if (g_inConfigView && m && m->settings.empty()) {
                SetWidgetRect(self, 2.0f, -432.0f, 600.0f, 1200.0f);
                snprintf(buf, 1800,
                         "No configurable settings for %s.",
                         m->name.c_str());
            } else {
                // Rich description blocks (ID_TXT_DESC_H_0..5 / ID_TXT_DESC_B_0..5) render the formatted text
                buf[0] = '\0';
            }
            MarkWidgetDirty(self);
            g_syncedTxtDescRev = rev;
        } else if (id >= ID_TXT_DESC_H_0 && id < ID_TXT_DESC_H_0 + projectwmd::kMaxRichDescHeadings) {
            int hIdx = static_cast<int>(id - ID_TXT_DESC_H_0);
            if (g_syncedRichHRev[hIdx] != rev) {
                EnsureRichDescLayout(rev);
                if (!g_inConfigView && g_richHLayout[hIdx].active) {
                    SetWidgetRect(self, 2.0f, g_richHLayout[hIdx].y, 600.0f, 34.0f);
                    snprintf(buf, 255, "%s", g_richHLayout[hIdx].text.c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedRichHRev[hIdx] = rev;
            }
        } else if (id >= ID_TXT_DESC_B_0 && id < ID_TXT_DESC_B_0 + projectwmd::kMaxRichDescBodies) {
            int bIdx = static_cast<int>(id - ID_TXT_DESC_B_0);
            if (g_syncedRichBRev[bIdx] != rev) {
                EnsureRichDescLayout(rev);
                if (!g_inConfigView && g_richBLayout[bIdx].active) {
                    SetWidgetRect(self, 2.0f, g_richBLayout[bIdx].y, 600.0f, 600.0f);
                    snprintf(buf, 1600, "%s", g_richBLayout[bIdx].text.c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedRichBRev[bIdx] = rev;
            }
        } else if (id >= ID_TXT_CFG_SEC_0 && id < ID_TXT_CFG_SEC_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_TXT_CFG_SEC_0);
            if (g_syncedTxtCfgSecRev[slot] != rev) {
                auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
                int rIdx = g_cfgScrollRow + slot;
                if (g_inConfigView && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) &&
                    rows[static_cast<size_t>(rIdx)].isHeader) {
                    std::string sec = rows[static_cast<size_t>(rIdx)].title;
                    for (char& c : sec) {
                        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                    }
                    snprintf(buf, 255, "%s", sec.c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedTxtCfgSecRev[slot] = rev;
            }
        } else if (id >= ID_TXT_CFG_LBL_0 && id < ID_TXT_CFG_LBL_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_TXT_CFG_LBL_0);
            if (g_syncedTxtCfgLblRev[slot] != rev) {
                const auto* m = g_mods.Get(g_selectedModIdx);
                auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
                int rIdx = g_cfgScrollRow + slot;
                if (g_inConfigView && m && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) &&
                    !rows[static_cast<size_t>(rIdx)].isHeader) {
                    int sIdx = rows[static_cast<size_t>(rIdx)].settingIdx;
                    snprintf(buf, 255, "%s", m->settings[static_cast<size_t>(sIdx)].label.c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedTxtCfgLblRev[slot] = rev;
            }
        } else if (id >= ID_TXT_CFG_DESC_0 && id < ID_TXT_CFG_DESC_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_TXT_CFG_DESC_0);
            if (g_syncedTxtCfgDescRev[slot] != rev) {
                const auto* m = g_mods.Get(g_selectedModIdx);
                auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
                int rIdx = g_cfgScrollRow + slot;
                if (g_inConfigView && m && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) &&
                    !rows[static_cast<size_t>(rIdx)].isHeader) {
                    int sIdx = rows[static_cast<size_t>(rIdx)].settingIdx;
                    snprintf(buf, 255, "%s", m->settings[static_cast<size_t>(sIdx)].description.c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedTxtCfgDescRev[slot] = rev;
            }
        } else if (id >= ID_TXT_CFG_VAL_0 && id < ID_TXT_CFG_VAL_0 + projectwmd::kMaxVisibleModSettings) {
            int slot = static_cast<int>(id - ID_TXT_CFG_VAL_0);
            if (g_syncedTxtCfgValRev[slot] != rev) {
                const auto* m = g_mods.Get(g_selectedModIdx);
                auto rows = g_mods.BuildSettingsDisplayRows(g_selectedModIdx);
                int rIdx = g_cfgScrollRow + slot;
                if (g_inConfigView && m && rIdx >= 0 && rIdx < static_cast<int>(rows.size()) &&
                    !rows[static_cast<size_t>(rIdx)].isHeader) {
                    int sIdx = rows[static_cast<size_t>(rIdx)].settingIdx;
                    snprintf(buf, 128, "%s", m->settings[static_cast<size_t>(sIdx)].CurrentValue().c_str());
                } else {
                    buf[0] = '\0';
                }
                MarkWidgetDirty(self);
                g_syncedTxtCfgValRev[slot] = rev;
            }
        }
    }
    g_origTxtUpdate(self);
}

// ============================================================================
// Safe Patch Helpers (byte-verified before writing)
// ============================================================================
static bool PatchBytes(uintptr_t addr, const uint8_t* expected, const uint8_t* replacement, size_t len) {
    if (!addr) return false;
    auto* ptr = reinterpret_cast<uint8_t*>(addr);
    if (memcmp(ptr, expected, len) != 0) {
        Log("[ProjectWMD] WARN: PatchBytes 0x%08lX mismatch", static_cast<unsigned long>(addr));
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(ptr, len, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    memcpy(ptr, replacement, len);
    VirtualProtect(ptr, len, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), ptr, len);
    return true;
}

static bool PatchCallSite(uintptr_t addr, const uint8_t expected[5], void* targetFn) {
    if (!addr) return false;
    auto* ptr = reinterpret_cast<uint8_t*>(addr);
    if (expected) {
        if (memcmp(ptr, expected, 5) != 0) {
            Log("[ProjectWMD] WARN: Callsite 0x%08lX bytes mismatch", static_cast<unsigned long>(addr));
            return false;
        }
    } else if (ptr[0] != 0xE8) {
        Log("[ProjectWMD] WARN: Callsite 0x%08lX not E8 (got 0x%02X)", static_cast<unsigned long>(addr), ptr[0]);
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(ptr, 5, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(targetFn) - (addr + 5));
    ptr[0] = 0xE8;
    memcpy(ptr + 1, &rel, 4);
    VirtualProtect(ptr, 5, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), ptr, 5);
    return true;
}

static bool PatchVtableEntry(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn) {
    if (!slotAddr || !expectedFn) return false;
    auto* slot = reinterpret_cast<uintptr_t*>(slotAddr);
    if (*slot != expectedFn) {
        Log("[ProjectWMD] WARN: VTable slot 0x%08lX mismatch (expected 0x%08lX, got 0x%08lX)",
            static_cast<unsigned long>(slotAddr),
            static_cast<unsigned long>(expectedFn),
            static_cast<unsigned long>(*slot));
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(slot, sizeof(uintptr_t), PAGE_READWRITE, &oldProt)) return false;
    *slot = reinterpret_cast<uintptr_t>(newFn);
    VirtualProtect(slot, sizeof(uintptr_t), oldProt, &oldProt);
    return true;
}

static LONG WINAPI ProjectWmdCrashHandler(EXCEPTION_POINTERS* ep) {
    if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    // Only log fatal faults (ignore benign C++ / MSVC thread-name / DBG exceptions)
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
        code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_STACK_OVERFLOW) {
        uintptr_t eip = static_cast<uintptr_t>(ep->ContextRecord->Eip);
        uintptr_t fault = ep->ExceptionRecord->NumberParameters >= 2
            ? static_cast<uintptr_t>(ep->ExceptionRecord->ExceptionInformation[1]) : 0;
        uintptr_t esp = static_cast<uintptr_t>(ep->ContextRecord->Esp);
        uintptr_t ret0 = 0, ret1 = 0, ret2 = 0;
        if (esp > 0x10000) {
            auto* sp = reinterpret_cast<const uintptr_t*>(esp);
            ret0 = sp[0]; ret1 = sp[1]; ret2 = sp[2];
        }
        Log("[ProjectWMD] FATAL CRASH code=0x%08lX eip=0x%08lX fault=0x%08lX eax=0x%08lX ecx=0x%08lX esp=0x%08lX stack=[0x%08lX, 0x%08lX, 0x%08lX]",
            static_cast<unsigned long>(code),
            static_cast<unsigned long>(eip),
            static_cast<unsigned long>(fault),
            static_cast<unsigned long>(ep->ContextRecord->Eax),
            static_cast<unsigned long>(ep->ContextRecord->Ecx),
            static_cast<unsigned long>(esp),
            static_cast<unsigned long>(ret0),
            static_cast<unsigned long>(ret1),
            static_cast<unsigned long>(ret2));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static bool LoadRealDInput8();
static projectwmd::controls_fix::RealDirectInput8CreateFn GetRealDi8Create() {
    if (!LoadRealDInput8()) return nullptr;
    return reinterpret_cast<projectwmd::controls_fix::RealDirectInput8CreateFn>(
        reinterpret_cast<void*>(GetProcAddress(g_realDInput8, "DirectInput8Create")));
}

static void InstallHooks() {
    AddVectoredExceptionHandler(1, ProjectWmdCrashHandler);

    projectwmd::addr::ResolveAll(&Log);
    BindResolvedFunctions();
    const auto& a = projectwmd::addr::Get();

    const uint8_t expectedBoot5s[5]      = { 0x05, 0x88, 0x13, 0x00, 0x00 }; // ADD EAX, 5000
    const uint8_t patchBoot0s[5]         = { 0x05, 0x00, 0x00, 0x00, 0x00 }; // ADD EAX, 0
    const uint8_t expectedFrameWait[7]   = { 0x83, 0xBE, 0x84, 0x00, 0x00, 0x00, 0x0A }; // CMP [ESI+0x84], 10
    const uint8_t patchFrameWait[7]      = { 0x83, 0xBE, 0x84, 0x00, 0x00, 0x00, 0x01 }; // CMP [ESI+0x84], 1

    bool okLang  = PatchCallSite(ADDR_DETECT_LANG_CALLSITE, nullptr, reinterpret_cast<void*>(&Hook_DetectLanguage));
    bool okLoad  = PatchCallSite(ADDR_NDS_LOAD_CALLSITE,    nullptr, reinterpret_cast<void*>(&Hook_NdsLoadSchema));
    bool okNds   = PatchCallSite(ADDR_NDS_REG_CALLSITE,     nullptr, reinterpret_cast<void*>(&Hook_NdsRegisterSubtitles));
    bool okFast  = PatchCallSite(ADDR_PRELOAD_JSON_CALL,    nullptr, reinterpret_cast<void*>(&Hook_BootPreloadJson));
    bool okBoot5 = PatchBytes(ADDR_BOOT_5S_DELAY_IMM, expectedBoot5s, patchBoot0s, sizeof(patchBoot0s));
    bool okFrmW  = PatchBytes(ADDR_BOOT_FRAME_WAIT, expectedFrameWait, patchFrameWait, sizeof(patchFrameWait));
    bool okGal1  = false;
    bool okGal2  = false;
    if (!a.isSteamBuild && a.vt_onlinegog_update != 0) {
        const uint8_t expectedSignIn[17] = {
            0xFF, 0x15, 0x2C, 0xE0, 0xF9, 0x00,
            0x8B, 0x10, 0x6A, 0x00, 0x6A, 0x00,
            0x8B, 0xC8, 0xFF, 0x52, 0x18
        };
        const uint8_t patchSignInNops[17] = {
            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90
        };
        okGal1 = PatchBytes(ADDR_GALAXY_SIGNIN_BLOCK, expectedSignIn, patchSignInNops, sizeof(patchSignInNops));
        okGal2 = PatchVtableEntry(ADDR_VTABLE_ONLINEGOG_UPD, ADDR_ONLINEGOG_UPD_ORIG, reinterpret_cast<void*>(&Hook_OnlineGog_Update));
    }
    bool okTab   = PatchVtableEntry(ADDR_VTABLE_TAB_ONINPUT, ADDR_TAB_ONINPUT_ORIG, reinterpret_cast<void*>(&Hook_Tab_OnInput));
    bool okTabU  = PatchVtableEntry(ADDR_VTABLE_TAB_UPDATE,  ADDR_TAB_UPDATE_ORIG,  reinterpret_cast<void*>(&Hook_Tab_Update));
    bool okBtnI  = PatchVtableEntry(ADDR_VTABLE_BTN_ONINPUT, ADDR_BTN_ONINPUT_ORIG, reinterpret_cast<void*>(&Hook_Btn_OnInput));
    bool okBtnU  = PatchVtableEntry(ADDR_VTABLE_BTN_UPDATE,  ADDR_BTN_UPDATE_ORIG,  reinterpret_cast<void*>(&Hook_Btn_Update));
    bool okTxtU  = PatchVtableEntry(ADDR_VTABLE_TXT_UPDATE,  ADDR_TXT_UPDATE_ORIG,  reinterpret_cast<void*>(&Hook_Txt_Update));
    bool okTexU  = PatchVtableEntry(ADDR_VTABLE_TEX_UPDATE,  ADDR_TEX_UPDATE_ORIG,  reinterpret_cast<void*>(&Hook_Tex_Update));
    bool okCore  = projectwmd::core_qol::InstallHooks(&PatchCallSite, &PatchVtableEntry, &PatchBytes);
    bool okShake = projectwmd::camera_shake::InstallHooks(&PatchCallSite, &PatchVtableEntry);
    bool okHitst = projectwmd::hitstop::InstallHooks(&PatchCallSite, &PatchVtableEntry);
    bool okRapid = projectwmd::rapid_play::InstallHooks(&PatchCallSite, &PatchVtableEntry);
    bool okRest  = projectwmd::restored_content::InstallHooks(&PatchCallSite);
    bool okWild  = projectwmd::wild_modes::InstallHooks(&PatchCallSite, &PatchVtableEntry);
    bool okFuse  = projectwmd::weapon_fusion::InstallHooks(&PatchCallSite, &PatchVtableEntry);
    bool okVis   = projectwmd::visual_remaster::InstallHooks();
    bool okAi    = projectwmd::smart_ai::InstallHooks(&PatchCallSite);
    bool okCtrl  = projectwmd::controls_fix::Install(&Log, GetRealDi8Create());

    Log("[ProjectWMD] Hooks installed: Lang=%d NdsLoad=%d NdsReg=%d FastBoot=%d BootOpt=%d/%d/%d/%d Tab=%d/%d Btn=%d/%d Txt=%d Tex=%d Core=%d Shake=%d Hitstop=%d Rapid=%d Restored=%d Wild=%d Fuse=%d Vis=%d SmartAI=%d Ctrl=%d",
        okLang, okLoad, okNds, okFast, okBoot5, okFrmW, okGal1, okGal2, okTab, okTabU, okBtnI, okBtnU, okTxtU, okTexU, okCore, okShake, okHitst, okRapid, okRest, okWild, okFuse, okVis, okAi, okCtrl);
}

static DWORD WINAPI DeferredSteamInitThread(LPVOID) {
    Log("[ProjectWMD] SteamStub detected (.text not yet plaintext) — waiting for Steam startup...");
    for (int i = 0; i < 3000; ++i) {
        if (projectwmd::addr::IsTextDecrypted()) {
            Log("[ProjectWMD] .text ready in memory (~%dms) — resolving & installing hooks!", i * 2);
            InstallHooks();
            return 0;
        }
        Sleep(2);
    }
    Log("[ProjectWMD] ERROR: Timed out waiting for .text to become ready!");
    return 0;
}

// ============================================================================
// DirectInput8 Proxy Forwarding
// ============================================================================
static bool LoadRealDInput8() {
    if (g_realDInput8) return true;
    char sysDir[MAX_PATH] = {};
    UINT len = GetSystemDirectoryA(sysDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) return false;

    char dllPath[MAX_PATH] = {};
    snprintf(dllPath, sizeof(dllPath), "%s\\dinput8.dll", sysDir);
    g_realDInput8 = LoadLibraryA(dllPath);
    return g_realDInput8 != nullptr;
}

extern "C" HRESULT WINAPI proxy_DirectInput8Create(
    HINSTANCE hinst,
    DWORD dwVersion,
    REFIID riidltf,
    LPVOID* ppvOut,
    LPUNKNOWN punkOuter)
{
    if (!LoadRealDInput8()) {
        Log("[ProjectWMD] ERROR: Failed to load real dinput8.dll");
        return E_FAIL;
    }
    using FnType = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    static FnType realFn = nullptr;
    if (!realFn) {
        realFn = reinterpret_cast<FnType>(
            reinterpret_cast<void*>(GetProcAddress(g_realDInput8, "DirectInput8Create")));
    }
    if (!realFn) {
        Log("[ProjectWMD] ERROR: DirectInput8Create not found in real dinput8.dll");
        return E_FAIL;
    }
    Log("[ProjectWMD] DirectInput8Create forwarded (ver=0x%04lX)", dwVersion);
    return realFn(hinst, dwVersion, riidltf, ppvOut, punkOuter);
}

// ============================================================================
// Window Title Tagging Thread
// ============================================================================
struct FindWindowCtx {
    DWORD pid;
    HWND hwnd;
};

static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindWindowCtx*>(lParam);
    DWORD winPid = 0;
    GetWindowThreadProcessId(hwnd, &winPid);
    if (winPid == ctx->pid && IsWindowVisible(hwnd)) {
        char title[256] = {};
        if (GetWindowTextA(hwnd, title, sizeof(title)) > 0) {
            ctx->hwnd = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

static LRESULT CALLBACK ProjectWmdWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEWHEEL) {
        const DWORD now = GetTickCount();
        DWORD lastSchemeTick = g_lastSchemeActiveTick.load(std::memory_order_relaxed);
        if (lastSchemeTick != 0 && (now - lastSchemeTick) < 250) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            // Right-hand Scheme Settings panel
            if (rc.right > 0 && pt.x > (rc.right * 35) / 100) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                if (delta != 0) {
                    g_pendingSchemeWheelSteps.fetch_add(delta > 0 ? -1 : 1, std::memory_order_relaxed);
                    return 0;
                }
            }
        }
        DWORD lastLobbyTick = g_lastLobbyActiveTick.load(std::memory_order_relaxed);
        if (lastLobbyTick != 0 && (now - lastLobbyTick) < 250) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            // Left half of Local Lobby = Lobby Settings panel
            if (rc.right > 0 && pt.x < (rc.right * 48) / 100) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                if (delta != 0) {
                    g_pendingLobbyWheelSteps.fetch_add(delta > 0 ? -1 : 1, std::memory_order_relaxed);
                    return 0;
                }
            }
        }
        {
            DWORD lastTick = g_lastModsActiveTick.load(std::memory_order_relaxed);
            if (lastTick != 0 && (now - lastTick) < 250) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                // Right-hand side of screen = DETAILS / SETTINGS panel (leave left list wheel scrolling intact!)
                if (rc.right > 0 && pt.x > (rc.right * 52) / 100) {
                    short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                    if (delta != 0) {
                        g_pendingWheelSteps.fetch_add(delta > 0 ? -1 : 1, std::memory_order_relaxed);
                        return 0;
                    }
                }
            }
        }
    }
    if (msg == WM_RBUTTONUP) {
        projectwmd::core_qol::OnRightMouseUp();
    }
    projectwmd::controls_fix::OnWindowMessage(msg, wParam, lParam);
    return CallWindowProcA(g_origWndProc, hwnd, msg, wParam, lParam);
}

static DWORD WINAPI InitWindowTitleThread(LPVOID) {
    for (int i = 0; i < 120; ++i) {
        Sleep(250);
        FindWindowCtx ctx{ GetCurrentProcessId(), nullptr };
        EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
        if (ctx.hwnd) {
            g_gameHwnd = ctx.hwnd;
            if (!g_origWndProc) {
                g_origWndProc = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrA(ctx.hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ProjectWmdWndProc)));
            }
            char title[256] = {};
            GetWindowTextA(ctx.hwnd, title, sizeof(title));
            if (strstr(title, "[ProjectWMD") == nullptr) {
                char newTitle[320] = {};
                snprintf(newTitle, sizeof(newTitle), "%s [ProjectWMD v0.6]", title);
                SetWindowTextA(ctx.hwnd, newTitle);
                Log("[ProjectWMD] Window found (HWND=%p) -> title set to: %s", ctx.hwnd, newTitle);
            }
            break;
        }
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_bootStartMs = GetTickCount64();
        char exePath[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exePath, MAX_PATH);
        Log("[ProjectWMD] ============================================");
        Log("[ProjectWMD] ProjectWMD Core v0.6 (x86) loaded!");
        Log("[ProjectWMD] Process: %s (PID %lu)", exePath, GetCurrentProcessId());
        Log("[ProjectWMD] Exe base: 0x%08lX", reinterpret_cast<unsigned long>(GetModuleHandleA(nullptr)));
        Log("[ProjectWMD] ============================================");

        g_mods.Init(g_savedLangId);
        if (g_savedLangId != 0) {
            g_selectedLangIdx = FindLangIndexById(g_savedLangId);
        }
        Log("[ProjectWMD] ModRegistry initialized: %d entries", g_mods.Count());
        for (int i = 0; i < g_mods.Count(); ++i) {
            const auto* m = g_mods.Get(i);
            Log("[ProjectWMD]   [%d] %s v%s (%s) icons=%d thumbs=%d settings=%d [%s]",
                i, m->name.c_str(), m->version.c_str(), m->type.c_str(),
                m->iconPath.empty() ? 0 : 1,
                static_cast<int>(m->thumbPaths.size()),
                static_cast<int>(m->settings.size()),
                m->locked ? "CORE" : (m->enabled ? "ON" : "OFF"));
        }

        g_modes.Init(&g_mods);
        projectwmd::core_qol::Init(&g_mods, &Log, &ShowMatchToast);
        projectwmd::camera_shake::Init(&g_mods, &Log);
        projectwmd::hitstop::Init(&g_mods, &Log);
        projectwmd::rapid_play::Init(&g_mods, &Log);
        projectwmd::restored_content::Init(&g_mods, &Log);
        projectwmd::wild_modes::Init(&g_mods, &g_modes, &Log, &ShowMatchToast);
        projectwmd::weapon_fusion::Init(&g_mods, &Log, &ShowMatchToast);
        projectwmd::visual_remaster::Init(&g_mods, &Log);
        projectwmd::smart_ai::Init(&g_mods, &Log);
        projectwmd::lua_runtime::Init(
            &g_mods,
            &g_modes,
            &Log,
            { &projectwmd::camera_shake::AddExternalTrauma,
              &projectwmd::hitstop::TriggerExternalHitstop,
              &ShowMatchToast });
        if (projectwmd::addr::IsTextDecrypted()) {
            InstallHooks();
        } else {
            HANDLE hInit = CreateThread(nullptr, 0, DeferredSteamInitThread, nullptr, 0, nullptr);
            if (hInit) {
                SetThreadPriority(hInit, THREAD_PRIORITY_HIGHEST);
                CloseHandle(hInit);
            }
        }
        LoadRealDInput8();

        HANDLE hThread = CreateThread(nullptr, 0, InitWindowTitleThread, nullptr, 0, nullptr);
        if (hThread) CloseHandle(hThread);
    } else if (reason == DLL_PROCESS_DETACH) {
        projectwmd::lua_runtime::Shutdown();
        projectwmd::ShutdownTextureLoader();
        if (g_logFile) {
            Log("[ProjectWMD] Unloading.");
            fclose(g_logFile);
            g_logFile = nullptr;
        }
        if (g_realDInput8) {
            FreeLibrary(g_realDInput8);
            g_realDInput8 = nullptr;
        }
    }
    return TRUE;
}
