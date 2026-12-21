# ProjectWMD — Ghidra-Verified Offsets, Structs & VTables

**Reference Binary (Ghidra):** `Worms W.M.D.exe` (GOG Win32 x86, `FinalQT_GOG`, base `0x00400000`, 20,459,520 bytes)
**Runtime Targets:** Steam Win32 (`Worms W.M.D.exe` with SteamStub `.bind`) & GOG Win32 — all addresses are resolved dynamically at runtime via AOB/RTTI in `src/core/addresses.cpp` (never hardcoded in C++).
**Ghidra Project:** `re/ghidra/worms_wmd.gpr` (`worms_wmd:/Worms W.M.D.exe`)

> Every entry in this document lists the canonical Ghidra reference address (GOG base `0x00400000`) verified via `tools/ghidra_decompile.py`, and is resolved dynamically on Steam/GOG by `projectwmd::addr::ResolveAll()`.

---

## 1. Language Detection & Loading

| Symbol / Role | Address | Signature / Notes |
| :--- | :--- | :--- |
| `DetectLanguage` | `0x006E0F60` | `void __thiscall (void* self, uint32_t* outLangId, void* outLangStr)` (`ret 8`) |
| `DetectLanguage` single call site | `0x006E3146` | Bytes: `E8 15 DE FF FF`. Hooked by ProjectWMD to apply `language_id` from `projectwmd.ini`. |
| `GetLanguageFilename` | `0x006E0EA0` | `void __thiscall (void* self, uint32_t langId, char* outBuf)`. Switch jump table at `0x006E0F28`. |

### Language ID Enum (`0x006E0EA0`)
| ID | File | Display Name |
| :-: | :--- | :--- |
| `0` / `1` | `AllTextEng.bin` / `AllTextUsa.bin` | English (canonical `[en]` tag — `id=1` maps to `0` at `0x006E3150`, keeps `MNU_Logo[en]` visible!) |
| `2` | `AllTextEng.bin` | Legacy/non-`[en]` slot (do NOT use — hides `MNU_Logo[en]`) |
| `3` | `AllTextFra.bin` | Français |
| `4` | `AllTextGer.bin` | Deutsch |
| `5` | `AllTextIta.bin` | Italiano |
| `6` | `AllTextJpn.bin` | Japanese |
| `7` | `AllTextPol.bin` | Polski |
| `8` | `AllTextRus.bin` | Russian |
| `9` | `AllTextSpa.bin` | Español |
| `10` | `AllTextBra.bin` | Português (BR) (`/LANGUAGE:BRAZILIANPORTUGESE`) |
| `11` | `AllTextChs.bin` | Chinese (Simplified) |

---

## 2. Named Data System (`cNDS_System`)

Global `cNDS_System*` pointer: `DAT_0e467a5c` (`0x0E467A5C`).
- `+0x28`: `cNDS_Field** metaArray` (capacity `0x2712` = 10,002 entries, allocated via `0x009FD0F6` in `0x004733A0`)
- `+0x2C`: bitset tracking populated `metaArray` indices (`0x2712` bits)
- `+0x4C`: embedded `NdsCallbackRegistry` (`+0x50` = bitset, `+0x70` = callback function pointer array of 10,002 entries)
- Global category tag for fields: `*(uint16_t*)0x0F4680BE` (`0x2EE2`)
- Global item key high-word tag: `*(uint16_t*)0x0F4680C4`

### `cNDS_Field` Struct (`0x18` = 24 bytes, verified via `FUN_004736e0` & `FUN_004bdaf0`)
```cpp
struct cNDS_Field {
    uint8_t  m_bSettable;   // +0x00
    uint8_t  m_bCustom;     // +0x01
    uint8_t  m_bTable;      // +0x02
    uint8_t  m_bString;     // +0x03
    uint8_t  m_bValue;      // +0x04
    uint8_t  m_bTexture;    // +0x05
    uint8_t  m_bID;         // +0x06
    uint8_t  m_bMoney;      // +0x07
    uint32_t m_ID;          // +0x08 (0x2EE20000 | idx)
    char*    m_Name;        // +0x0C (heap string freed on shutdown; keep nullptr for cloned fields)
    char*    m_Description; // +0x10 (heap string freed on shutdown; keep nullptr for cloned fields)
    uint32_t m_ContextID;   // +0x14
};
```

### Verified NDS Functions
| Function | Address | Signature |
| :--- | :--- | :--- |
| `cNDS_System::Init` | `0x004733A0` | `uint8_t __thiscall (void* metaMgr, void* arg)` — calls callback reg (`0x0046E040`) **before** `Load` (`0x00473F10`)! |
| `cNDS_System::Load` | `0x00473F10` | `uint8_t __thiscall (void* metaMgr, void* path)` (`ret 4`) — loads `/system/nds.jsn`. Call site hooked at **`0x0047344C`** (`E8 BF 0A 00 00`). |
| `cNDS_System::AddField` | `0x004736E0` | `void* __thiscall (void* metaMgr, uint16_t fieldIdx)` (`ret 4`) — allocates `0x18`-byte `cNDS_Field` and registers in `metaArray`. |
| `NdsRegistry::RegisterCallback` | `0x0046E130` | `uint8_t __thiscall (void* ndsMgr, void* cbFn, uint32_t fieldId, uint32_t extra)` (`ret 0xC`). Subtitles hook site at **`0x005021CA`** (`E8 61 BF F6 FF`). |
| `NdsDispatch` | `0x004BAC70` | Dispatches NDS primer/select callback; looks up `metaArray[idx]` first, then `callbackArray[meta->m_ID & 0xFFFF]`. |
| `NdsEnsureListWrapper` | `0x004BDF00` | `int __thiscall (void* wrapper, void* wrapperArg)` (`ret 4`) — **MUST pass `wrapper` in `ECX` AND on stack!** |
| `NdsList::Reserve` | `0x0047FEC0` | `uint32_t __thiscall (void* list, uint32_t count, uint32_t zero)` (`ret 8`) |
| `NdsList::PushItem` | `0x00480040` | `uint32_t __thiscall (void* list, uint32_t* pItemKey)` (`ret 4`) |
| `NdsCtx::SetRawText` | `0x0049D710` | `void __thiscall (void* ndsCtx, const char* text, uint8_t isRaw)` (`ret 8`) — writes raw UTF-8 string to `[ndsCtx+0x288C]` and flag to `[ndsCtx+0x3090]`. |
| `NdsCtx::SetLocToken` | `0x005DC300` | `void* __thiscall (void* strBufAtPlus8, const char* token)` (`ret 4`) — sets localization token at `ndsCtx + 0x08`. |

### ProjectWMD Custom NDS Field IDs
- `0x2EE202D2` — Settings Language DropDown list provider (cloned from `0x2EE2021F` SubtitlesList, item tag `*(uint16_t*)0x0F4680C4`)
- `0x2EE202D3` — Settings Language DropDown item text & selection callback (flags cloned from `0x2EE2026F` ResolutionItem, `m_ContextID` matched to `0x2EE2021F`)
- `0x2EE202D4` — Native Mods scrollable `cIP2_2DList` provider (cloned from `0x2EE20124` HowToPlay list, item tag `*(uint16_t*)0x0F468118`)
- `0x2EE202D5` — Native Mods row label callback (flags from `0x2EE2026F`, `m_ContextID` from `0x2EE20124`)
- `0x2EE202D6` — Native Mods selected item details callback (flags from `0x2EE2026F`, `m_ContextID` from `0x2EE20124`)
- `0x2EE202D7` — Native Mods row icon texture callback (cloned from `0x2EE20126` `TEX_TopicThumbnail_01`, `m_ContextID` matched to `0x2EE20124`)

---

## 3. Native 2D UI Engine (`cIP2_2D*`)

### Base `cIP2_2DObject` Fields
- `+0x04`: `uint32_t m_id` (`(TYPE_TAG << 16) | bkm_key`)
- `+0x14`: `uint32_t m_dirtyFlags` (`|= 0x10` marks widget dirty for redraw)
- `+0x110`: `void* m_pScene` (`*(uint32_t*)(m_pScene + 0x08) |= 0x02` marks scene dirty)
- `+0xC8`: `float m_Rect[4]` (`x, y, w, h`) — returned by `vtbl[0x90/4]` (`0x00470230`), updated by `vtbl[0x98/4]` (`0x00487EE0` `SetRect`, sets dirty `|= 1` + scene `|= 2`)
- VTable slot `0x150 / 4 = 84`: `void __thiscall SetActive(void* self, uint32_t active)` (`ret 4`)

### Verified UI VTables & Methods
| Class | VTable | Method / Slot | Address | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `cIP2_2DMenu` | `0x012A1C64` | — | — | Menu container (`TYPE_TAG = 0x1B5A`) |
| `cIP2_2DTabButton` | `0x012A20BC` | `OnInput` (slot at `0x012A22B0`) | `0x00471650` | `uint8_t __thiscall (void* self, uint8_t pressed, uint32_t a2, uint32_t a3)` (`ret 0xC`). `+0x308` = `m_TabMenuID`, `+0x32C` = `m_bTabOpen`, `+0x2C4` = `m_bSelected`. |
| `cIP2_2DTabButton` | — | `OpenTab` | `0x00472500` | `void __thiscall (void* self)` |
| `cIP2_2DTabButton` | — | `CloseTab` | `0x004726C0` | `uint8_t __thiscall (void* self)` (`ret 0`) |
| `cIP2_2DTex` | `0x012A43FC` | `Update` (slot 64 at `0x012A44FC`) | `0x00499FA0` | `void __thiscall (void* self)` (`ret 0`). `m_ResID` at `+0x114`; cached `cRM_Texture*` at `+0x2A8` (clear to `nullptr` when swapping `+0x114`); UV rect `[0,0,1,1]` at `+0x2AC..+0x2B8`. |
| `cIP2_2DTxt` | `0x012A4804` | `Update` (slot 64 at `0x012A4904`) | `0x0049AB60` | `void __thiscall (void* self)` (`ret 0`). Inline UTF-8 text buffer at `+0x2A8`. |
| `cIP2_2DButton` | `0x012A55B4` | `OnInput` (slot at `0x012A57A8`) | `0x004A2090` | `uint8_t __thiscall (void* self, uint8_t pressed, uint32_t a2, uint32_t a3)` (`ret 0xC`) |
| `cIP2_2DButton` | `0x012A55B4` | `Update` (slot 64 at `0x012A56B4`) | `0x004A10F0` | `void __thiscall (void* self)` (`ret 0`) |
| `cIP2_2DButton` | — | `SetTitle` | `0x004A1D10` | `void __thiscall (void* self, const char* title, uint8_t localised)` (`ret 8`) |
| `cIP2_2DDropDown` | `0x012A3D34` | `OnFocus` / `Draw` / `Update` | `0x00497680` / `0x00497BA0` / `0x00497F00` | Native dropdown widget (`TYPE_TAG = 0x1B6A`) |
| `cIP2_2DTickBox` | `0x012A525C` | `Update` (slot 64 at `0x012A535C`) | `0x0049F160` | Native checkbox widget (`TYPE_TAG = 0x1B65`) |

---

## 4. Runtime Texture Loading (`cRM_Texture` & Resource Manager)

| Symbol / Role | Address | Signature / Notes |
| :--- | :--- | :--- |
| `GetResourceManager` | `0x0044CCA0` | `void* __cdecl ()` — returns `&DAT_0f46edc0` (global pointer also at `*(void**)0x0E46750C`). |
| `cRM::CreateResource` | `0x0044D2A0` | `void* __thiscall (void* resMgr, uint32_t typeTag, int fixedIdx)` (`ret 8`) — pass `typeTag = *(uint16_t*)0x0F468094` and `fixedIdx = -1` to allocate a `0xD8`-byte `cRM_Texture` with a fresh `m_ResID`. |
| `cRM_Texture::UploadRgba` | `0x00450C00` | `uint8_t __thiscall (void* cRM_Tex, const void* rgba, int w, int h, int bpp, const char* uniqueName)` (`ret 0x14`) — copies RGBA (`bpp = 4`) via `0x009FD0F6`, marks `m_bIsDynamic = 1` (`+0x69`), stores `w`/`h`/`bpp`, sets unique name via `vtbl[0x60/4]`. |
| `CreatePreloadedTexture` | `0x006E4BD0` | **Engine quirk:** sets BOTH `XImage.m_Width` and `XImage.m_Height` to `cRM_Texture.m_Width` (`+0x70`) and copies `w * w * 4` bytes! Always upload square `(sq x sq)` RGBA buffers and set sub-texture UV crop (`+0x65 = 1`, `+0xC0..+0xCC = {0, 0, w/sq, h/sq}`) for non-square images. |

---

## 5. Fast-Boot & Startup Pipeline

| Symbol / Role | Address | Signature / Notes |
| :--- | :--- | :--- |
| `SetConfigInt` | `0x006E6520` | `void __cdecl (const char* key, int val)` — called with `("ShowMovies", 0)` natively at boot to skip DirectShow/WMV movie player even without `/NOMOVIES`. |
| `BootCheckMovies` | `0x007F70C0` | Checks `"?ShowMovies"` (`0x006E5D30`); skips `0x007F6390` straight to `0x007F56B0` when `0`. |
| `LegalScreen` scene callback | `0x005259B0` | `CB 0x2AFB0011` — signals `LoadingDone` (`0x00553EA0`) & sets `*(DAT_0e07bd5c + 0x89) = 1`. Keep in `system.flw` with 1-frame fade! |
| `Autosave` scene callback | `0x00529900` / `0x00529A20` | `CB 0x2AFB001A` — starts threaded JSON preload (`0x00441C20`) & exits when `DAT_0f46819e == 1`. Keep in `system.flw` with 1-frame fade! |
| `UiJsonCache::PreloadAllThread` | `0x00441C20` | Loops over all 78 `.bkm` scenes (`69.71 MB`!) calling `0x00440FA0` at **`0x00441C5D`** (`E8 3E F3 FF FF`). Hooked to preload only minified `WMD_FrontEnd.bkm` (`7.94 MB`), deferring the other 77 scenes to on-demand loading. |
| `UiJsonCache::LoadSceneJson` | `0x00440FA0` | `uint8_t __thiscall (void* cache, char* cStrData)` (`ret 4`, refcount at `cStrData - 0x0C`) — cache-on-miss RapidJSON loader (`0x00406CC0`). |
| `BootSuperBundleTimer` (`FUN_007f7030`) | `0x007F7039` | Bytes: `05 88 13 00 00` (`ADD EAX, 5000ms` hardcoded minimum splash wait before `FUN_007f5dd0` advances!). Patched to `05 00 00 00 00` (`+0ms`). |
| `BootSuperBundleWait` (`FUN_007f5dd0`) | `0x007F5DD3` | Bytes: `83 BE 84 00 00 00 0A` (`CMP [ESI+0x84], 10` idle frames before & after `SuperBundle.bdl`). Patched to `0x01` (1 frame). |
| `OnlineGOG::SignInGalaxy` / `Update` | `0x00C43292` (17B) + vtable `0x01259DF4` (`0x00C455A0`) → `0x00C432E0` (`ret 4`) | NOPs the 15s `User()->SignInGalaxy(0,0)` call while keeping `galaxy::api::Init` and all 12 listeners intact, then hooks `OnlineGOG::Update` on its native thread to invoke `AuthListener::OnAuthFailure(authListener, 0)` after a 2.5s settle once boot reaches `0x007F69B0` and `BridgeOpen` sets `+0x5B8 == 1` (saves ~12.5s with 100% intact `"Player"` profile/saves and zero Qt5 race). |
| `DAT_0e07bd5c` (Boot App Pointer) | `0x0E07BD5C` | Global boot state machine pointer (`+0x30` = active state function: `0x007F64E0` Lang → `0x007F65B0` 3x `.bdl` → `0x007F6720` Input → `0x007F69B0` Online poll → `0x007F7030`/`0x007F5DD0` `SuperBundle.bdl` → `0x007F5E40` Scripts/`EquipDataInit` → `0x007F5B60` `GameBooted=1`; `+0x89` = `LegalScreen` done flag). |
| `cRM_Texture::GetResId` | `vtbl[0x20/4]` | `uint32_t* __thiscall (void* cRM_Tex)` — returns pointer to official `m_ResID`. |
| `NdsCtx::SetTexResId` | `0x004C29C0` | `void __thiscall (void* ndsCtx, uint32_t* pResId)` (`ret 4`) — binds a `cRM_Texture` resource ID to an NDS texture field. |
| `NdsCtx::SetBlankTex` | `0x004C2A50` | `void __thiscall (void* ndsCtx)` (`ret 0`) — binds blank texture `(typeTag << 16) | 0x008D`. |
| Texture Type Tag Global | `0x0F468094` | `uint16_t` resource type tag for `cRM_Texture`. |
| List Item Tag Global (`HowToPlay` / `Mods`) | `0x0F468118` | `uint16_t` item key high-word tag used by `0x2EE20124` and `0x2EE202D4`. |

## Weapon / Equip System (Phase 3 RE)

| Name | Address | Notes |
| :--- | :--- | :--- |
| `g_EquipTable` | `0x011E6160` | Static `.rdata` array of **132 (`0x84`)** entries, stride **`0x1C`** (28 B). Fixed compile-time enum: index 0 = `Bazooka`, 1 = `Grenade`, ... 39 = `Nothing`, 40 = `GoldenBazooka`, 131 = `StaticDubstepGun`. |
| `EquipEntry` layout | — | `+0x00 const char* name`, `+0x04 gadgetType` (1 = launcher/thrown, 0xB = gun, ...), `+0x08 payloadType` (Bazooka=1, GoldenBazooka=0x51), `+0x0C flags` (`0x1` base weapon, `0x9` crafted, `0x41/0x49` animal, `0x81` prize/hidden, `0x8` fragment, `0x4/0x20` vehicle/static), `+0x10` packed u16 pair (text/icon IDs), `+0x14` packed (hi u16 = panel/scheme index, `0x2710` = none), `+0x18` (`0x1` normal, `0x7FE` utility/hidden). |
| `EquipNameToId` (`FUN_00701e50`) | `0x00701E50` | Builds name→id map from `g_EquipTable` once (`DAT_013f406c` guard; loop `< 0xE70` = `0x84*0x1C`), returns id or `0x84` if unknown. Swaps `Bazooka`→`GoldenBazooka` when `DAT_0E075ABC != 0` and `Grenade`→`SilverGrenade` when `DAT_0E075ABD != 0`. |
| Name→id map storage | `0x0E075B48` | 0x84 × 8-byte nodes (`+4` = id). |
| Second name table | `0x0121FDD0` | 50 (`0x32`) entries × 8 B, searched by `FUN_0094a4a0` (payload/gadget name table). |
| `0x84` bound checks | — | ~66 `cmp r32, 0x84` + 89 `push 0x84` in `.text`: equip count is hardcoded throughout (inventories, schemes, crates, network). **Growing the table is high risk.** |
| Golden Bazooka slot | index **40** | Real launcher slot (`gadget 1`, own payload `0x51` `GoldenBazookaPayload`, own text/icon IDs `0x192`/`0x1DD`), normally hidden and only swapped in for Bazooka when the prize flag `0x0E075ABC` is set. Prime candidate for the first modded weapon. |

### Weapon System Sidecar Overflow Architecture (`id >= 0x84`) — Ghidra-Verified Sites

Because `TeamInventory` (`0x698`B, XOR-obfuscated), `MatchSpec` (serialized schemes), `GadgetMan` (`+0xC0`), `CraftingMan` (`+0x3F0`), `AIWeaponSelector`, and `AchievementTracker` embed tightly-packed `[0x84]` arrays followed immediately by other fields, shifting struct layouts is unsafe. Instead, all vanilla structs stay untouched for `0..0x83`, while **`id >= 0x84`** (up to `254` / `0xFE`) routes to C++ sidecar tables in `dinput8.dll`:

| Subsystem | Address | Signature / Notes |
| :--- | :--- | :--- |
| `EquipTable` accessors | `0x00701DB0`, `0x00701E20`, `0x00701E50`, `0x00701FC0`, `0x00702010`, `0x00702040`, `0x00702090`, `0x007020B0`, `0x007021E0`, `0x007022B0`, `0x007022D0`, `0x00702390`, `0x007023B0`, `0x00702400`, `0x00702480`, `0x007024D0`, `0x00702520`, `0x00702570`, `0x007025F0`, `0x00702640`, `0x00702670`, `0x007026C0`, `0x00702710` | **All** accesses to `g_EquipTable` (`0x011E6160`) go through these functions! `+0x10/+0x12/+0x14` hold `uint16_t` `cRM_Texture` low-word icon IDs (combined with `DAT_0f468094 << 16`), so `LoadImageFileAsResId()` PNG icons work natively everywhere (Weapon Panel, Scheme Editor, Crate HUD, Selection HUD). |
| `g_EquipScripts` | `0x0E0780D8` | `void*[0x84]` — ONLY accessed by `0x0073C0C0` (shutdown), `0x0073C120` (`GetEquipScript(id)`), `0x0073C140` (loader for `scripts:/Scripts/Equip/%s.txt`). |
| `ExplosionParams::InitFromScript` | `0x00703AC0` (call site `0x008D17FD` in `FUN_008D1060`) | `void* __thiscall (ExplosionParams* out, void* script, float x, float y)`. Fields: `+0x1C` `LandGougeRadius`, `+0x28/+0x2C` `ShockRangeMin/Max`, `+0x30/+0x34` `ShockDamageMin/Max`, `+0x38/+0x3C` `PushRangeMin/Max`, `+0x40/+0x44` `PushForceMin/Max`, `+0x100` `MaxRange`. |
| `TeamInventory` (XOR-obfuscated) | `0x0070F1B0` (un-XOR copy), `0x00712090` (re-XOR store) | Only 9 functions touch `+0x15D` (`ammo[0x84]`) or `+0x1E1` (`delay[0x84]`): `0x0070E480` (`AddAmmo`), `0x0070F290` (`GetAmmo`), `0x0070F320` (`GetActiveAmmo`), `0x0070F530` (`GetDelay`), `0x0070F5B0` (`GetActiveDelay`), `0x007117F0`, `0x00711F60`, `0x00712880` (`ConsumeAmmo`), `0x00712A90` (`TickDelay`). `0xFF` = Infinite ammo. |
| `GadgetMan` posers (`+0xC0`) | `0x00755FE0`, `0x00757030`, `0x00758600`, `0x00758690`, `0x007589D0` | `this + 0xC0 + equipId*4` holds per-equip poser object; for `id >= 0x84` map to `baseEquipId` (or sidecar poser array). |
| `cIP2_WP_Frame` / `cIP2_WP_Cell` | `0x007FBA80` (Init), `0x007FE5E0` (Layout), `0x0096C750` (Cell Update), `0x0096D4E0` (Cell Icon) | Dynamic `std::vector<cIP2_WP_Cell*>` at `this + 0x2B0`; creates `0x84` cells, parses `WeaponPanel.txt` `EquipOrder`. `0x0096C7CB` checks `cell[0xB4] < 0x84`. |
| Scheme Editor weapon list | `0x004ECC10`, `0x004ECE70`, `0x004EC9E0`, `0x0050DB80` | `0x004ECC10` collects all equips with `FUN_00702090(id) != 10000`, sorts by that u16 key, outputs `0x27` (39) NDS handles. `0x0050DBCC` checks `uVar1 < 0x85`. |
| Worm hold pose & AI switches | `0x00747400` (hold pose), `0x00950500`, `0x00956290`, `0x00993B80` (AI) | Max switch case `0x83`; remap `id >= 0x84` -> `baseEquipId` so worm holds Bazooka animation and AI fires it cleanly. |
| Achievement tracker guard | `0x009B4480` | `u8[0x84]` at `this + 0x1C`; guard `equipId >= 0x84` to prevent OOB write into `+0xA0`. |

---

## 6. Camera & Explosion System (`CameraMan` & `ExplosionMan` — Camera Shake Mod)

All addresses below were verified in Ghidra (`worms_wmd.gpr`, fixed base `0x00400000`):

### `CameraMan` (`vftable` `0x011F3174`, Singleton `0x0E07C290`)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `CameraMan::vftable` | `0x011F3174` | 39 virtual slots. Slot 9 (`+0x24`) = `CameraMan::Update` (`0x008026A0`); Slot 10 (`+0x28`) = `CameraMan::PreRender` (`0x00801180`). |
| `g_CameraMan` (`FUN_00801030`) | `0x0E07C290` | Global `CameraMan*` singleton pointer. |
| `g_FrameDeltaTime` | `0x0E083B68` | Global `float` frame delta time (`dt` in seconds). |
| `CameraMan::Update` | `0x008026A0` | Calls `CameraMan::UpdateShake` (`0x008027F0`) at callsite `0x00802796` (`E8 55 00 00 00`), then sets `m_bDirtyCamera` (`+0x2E5 = 1`) whenever `shakeOffset` squared length > 0. |
| `CameraMan::UpdateShake` | `0x008027F0` | `void __thiscall (CameraMan* this)` (`RET`, 0 stack args). Computes render-only shake offset into `+0x13C/+0x140/+0x144`. |
| `CameraMan::ApplyCameraToScene` | `0x00806570` | `void __fastcall (CameraMan* this)`. Adds `shakeOffset` (`+0x13C..+0x144`) to real `eye` (`+0x124..+0x12C`) and `target` (`+0x130..+0x138`) before submitting to `XSceneCamera*` (`+0x348`). Never mutates real camera coordinates or 2D GUI/HUD projection. |
| `CameraMan::TriggerShake` | `0x00805440` | `void __thiscall (CameraMan* this, float* magXY, float* freqXY, float duration, float fadeOff)`. |
| | `+0x114/+0x118` | Tracking lerp weights (`float`, `0..1`; lower = smoother glide). |
| | `+0x124/+0x128/+0x12C` | Real camera eye `(X, Y, Z)` (`float[3]`). |
| | `+0x130/+0x134/+0x138` | Real camera target `(X, Y, Z)` (`float[3]`). |
| | `+0x13C/+0x140/+0x144` | Render-only shake offset `(shakeX, shakeY, shakeZ)` (`float[3]`). |
| | `+0x1A0` | `float m_manualCameraTimer` (verified on Steam via `cs_cam_updateshake`). |
| | `+0x1B0` | `float m_trackSpeed` (camera tracking move speed). |
| | `+0x28C/+0x290` | Camera zoom bounds `minZ` / `maxZ` (`float`). |
| | `+0x2CC` | `int32_t m_shakeState` (0=off, 1=hold, 2=fade). Zeroed to suppress vanilla's resetting cosine shake. |
| | `+0x2E5` | `uint8_t m_bDirtyCamera` — forces `ApplyCameraToScene` on next `PreRender`. |
| | `+0x7F4` | `int32_t m_trackingMode` (`0`=snap, `1`=soft follow, `2`=manual; verified on Steam). |
| `CameraMan::UpdateEntityTracking` | `0x00805830` | Calls `ActivityMan::GetTrackableObjects` (`0x0083EB60`) at callsite `0x00805993` (`cs_cam_get_trackable`). Hooked by `Camera` mod (`Ignore Events`) to filter `InterestEnum` (`3..12`). |
| Renderer GUI Cameras | `*(0x0E2F53EC) + 0x1F8`, `+0x3B0` | `XSceneCamera*` for 2D/GUI layers (verified via `0x006E2E70` & `0x00800E10`). COM-style `__stdcall` vtable slots: `+0x30 SetEye(self, Vec3*)`, `+0x34 SetTarget(self, Vec3*)`, `+0x3C GetEye(self)`, `+0x40 GetTarget(self)`. |

### `ExplosionMan` (`vftable` `0x011E77AC`) & `ExplosionDesc` (`0x104` bytes)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `ExplosionMan::CreateExplosion` | `0x00705090` | `void __thiscall (ExplosionMan* this, ExplosionDesc* desc)`. Central entry point for all gameplay explosions (grenades, mines, bazookas, dynamite, bounce/cluster blasts, etc.). |
| `ExplosionDesc::CopyCtor` | `0x00703A40` | `void* __thiscall (ExplosionDesc* dst, const ExplosionDesc* src)` (`RET 0x4`, returns `dst`). Hooked at callsite `0x007054F3` (`E8 48 E5 FF FF`) inside `ExplosionMan::CreateExplosion`. |
| `ExplosionDesc` coordinates | `+0x10` / `+0x14` | `float EpicentreX`, `float EpicentreY` (physics space; world/camera Y = `-EpicentreY`, verified via `FUN_00829AA0` multiplying by `DAT_012B6734 = -1.0f`). |
| `ExplosionDesc` blast stats | `+0x1C` / `+0x2C` / `+0x34` / `+0x44` | `LandGougeRadius`, `ShockRangeMax`, `ShockDamageMax`, `PushForceMax` (`float`). |

### `BasePayload` & `MissilePayload` (Incoming / Falling Whistle Tracking)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `MissilePayload::Update` | `0x00857BF0` | Shared base `Update` called by `BazookaPayload` (`0x00856180`), `HomingMissilePayload` (`0x00861490`), `AirStrikePayload` (`0x0087D810`), `HolyHandGrenadePayload` (`0x008597E0`), `BunkerBusterPayload` (`0x008E1A90`), `MortarPayload`, `GrenadePayload`, `ClusterBombPayload`, `BananaBombPayload`, `DonkeyPayload`, `ArmageddonPayload`, `TankGunPayload`, `HelicopterGunPayload`, etc. |
| `BasePayload::Update` | `0x008D19C0` | `float __stdcall (BasePayload* payload, float dt)` (`RET 0x8`). Hooked at callsite `0x00857C0A` (`E8 B1 9D 07 00`) inside `MissilePayload::Update`. |
| `BasePayload` flags | `+0x70` | `uint32_t` flags (`bit 0` = active, `bit 1` = dead/removed). |
| `BasePayload` physics pos/vel | `+0x2A8/+0x2AC`, `+0x2C0/+0x2C4` | `float posX, posY` (world Y = `-posY`, verified via `0x008CDAD0`) and `float velX, velY` (verified via `0x008CDBF0`). |
| `BasePayload` falling whistle | `+0x8F8` (`uint8_t`), `+0xCA0` (`const char*`) | Physics sets `+0x8F8 = 1` when a projectile descends fast from high up; `BasePayload::Update` clears it and plays the weapon's `DropSound` string at `+0xCA0` (loaded in `BasePayload::InitFromScript` `0x008D1060`). |

---

## 7. Simulation Tick & Worm Combat (`TaskMan` & `Worm` — Hitstop Mod)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `TaskMan::vftable` | `0x011EB150` | Slot 8 (`+0x20`, `0x011EB170`) = `TaskMan::TickSimulation` (`0x0074C110`); Slot 9 (`+0x24`) = `TaskMan::TickRender` (`0x0074B930`). |
| `TaskMan::TickSimulation` | `0x0074C110` | `void __stdcall (void* taskMan, float gameTime)` (`RET 0x8`). Calls `StepParticles(float dt)` (`0x00C2C6C0`) at `0x0074C38A` (`E8 31 03 4E 00`) and `TaskMan::RunSimTree(rootTask)` (`0x0074CC70`) at `0x0074C3AC` (`E8 BF 08 00 00`). Hooking ONLY those two callsites keeps UI input, thread sync (`0x009D0C50`/`0x009D1050`), and housekeeping running every frame (deadlock-free). |
| `Worm::vftable` | `0x011EA47C` | Slot `+0x114` (`0x011EA590`) = `Worm::AddPendingDamage` (`0x0073F7E0`); Slot `+0x2D4` (`0x011EA750`) = `PhysicsEntity::ApplyImpulse` (`0x008C9E20`); Slot `+0x2E4` = `Worm::OnExplosion` (`0x00740B70`). |
| `Worm::AddPendingDamage` | `0x0073F7E0` | `void __thiscall (Worm* self, int damage, uint32_t flags)` (`RET 0x8`). |
| `Worm::GetHealth` | `0x007078A0` | `int __thiscall (Worm* self)` (`RET`). Reads `*(uint32_t*)(worm + 0x44) ^ *(uint32_t*)0x013F3B90`. |
| `PhysicsEntity::ApplyImpulse` | `0x008C9E20` | `uint8_t __thiscall (PhysicsEntity* self, float ix, float iy, float rot)` (`RET 0xC`). Adds `ix/mass` and `iy/mass` (`mass` = `float` at `+0x2E8`) to velocity (`+0x2C0/+0x2C4`). |

---

## 8. Rewards, Rapid Play & Restored Content (`RewardsMan`, `TurnLogic`, `CrateMan`, Platform Locks)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `g_RewardsMan` (`RewardsMan::vftable` `0x011EDB80`) | `0x0E0793F0` | Singleton initialized in `0x0078CCA0`. Holds 12 `std::vector<RewardEntry*>` at `+0x34 + cat * 0x0C` (`cat = 0..11`). Each `RewardEntry*` has `uint8_t m_bUnlocked` at `+0x30` and `uint8_t m_bSeenInFrontEnd` at `+0x33` (verified via `0x0078F250` & `0x0078F540`). |
| `cIP2_2DTabButton::Update` | `0x012A21BC` → `0x00470CE0` | `void __thiscall (void* self)` (`RET`). Used to auto-hide `BTN_RewardsTab_02` (`0x1B6700BE`) and slide `BTN_RecipesTab_03` (`0x1B670051`) to `x = -224.0f` when `Unlock All Rewards` is ON. |
| `TurnLogic::Update` (`TurnLogic::vftable` `0x011F6F3C`) | `0x011F6F60` → `0x00851CB0` | `float __stdcall (void* turnLogic, float dt)` (`RET 0x8`). `+0x48` = `m_MainState` (`0x10` = `kMainState_WaitReactions`), `+0x4C` = `m_SubState` (`1` = `kSubState_PreApplyDamageDelay`), `+0x60` = sub-state countdown `float`. `0x008537E0` (`void __thiscall`) advances from `WaitReactions`. |
| `CrateMan::Init` drop params (`0x0074E6D0`) | `0x0074E7E0`, `0x0074E7FC` | Calls to `ReadScriptFloat` (`0x00C26CB0`) for `"ParachuteDropHeight"` (`E8 CB 84 4D 00`) and `"ParachuteDropSpeed"` (`E8 AF 84 4D 00`). |
| `ParseExclusivePlatform` | `0x007B8410` | `uint32_t __cdecl (const char* platformStr)` (`RET`). Returns `4` = `ALL_PLATFORMS`. Hooked at all 7 callsites (`0x007A66BC` Schemes, `0x007B8FC1` Fanfares, `0x007B90D1` Dances, `0x007B9233` Speech, `0x007B9540` Gravestones, `0x007B971A` Hats, `0x007DC1D8` Forts). |

---

## 9. Game Modes System & Wild Modes (`Gun Game`)

| Name | Address / Offset | Signature / Notes |
| :--- | :--- | :--- |
| `g_TeamMan` | `0x0E0765B8` | Singleton holding 6 XOR-obfuscated `TeamData` structs (`0x698` bytes = `0x1A6` dwords each, XORed with `*(uint32_t*)0x013F3B90`). Un-XORed fields: `+0x04` `uint32_t wormCount`, `+0xC8[8]` `uint8_t wormAlive`, `+0x15C` `uint8_t bSurrendered`, `+0x15D[0x84]` `uint8_t ammo` (`0xFF` = infinite), `+0x1E1[0x84]` `uint8_t delay`. Dirty flags at `TeamMan + 0x291C + team*0x84 + equipId`. |
| `g_TurnStats` (`FUN_00735C00`) | `0x0E077E5C` | `+0x40` = `int32_t activeTeamIdx`. |
| `TurnLogic::StartMain_CrateDrop` (`0x00852B50`) | `0x00852CC4` | `CALL 0x0074DEC0` (`E8 F7 B1 EF FF`, `CrateMan::DropCrate`). Gated when Gun Game `disable_crates` is ON. |
| Custom Lobby NDS Fields | `0x2EE202D8` / `0x2EE202D9` | `NDS_MODE_LIST_ID` / `NDS_MODE_ITEM_ID` powering the native `Game Mode` `cIP2_2DDropDown` (`MNU_GameMode_Offline` `0x1B5A1B30`, `TXT_GameModeLabel` `0x1B5D1B31`) + native scroll slider (`0x1B5C1B32`..`0x1B661B35`) patched into `uidata/menus/WMD_LocalLobby.bkm`. |
| `TeamLogic` `TeamData[6]` Base | `TeamLogic + 0x6C` | Verified via `TeamLogic` ctor (`0x0070E040`, `param_1 + 0x1b`) and `AddAmmo` (`0x0070E480`, `lea ecx, [eax+0x6c]` before `CALL 0x0070F1B0`). Each `TeamData` is `0x698` bytes on GOG and **`0x6AC` bytes on Steam** (`fn_read_teamdata` @ `0x00727BC0` Steam VA), XORed with `g_xor_key` (`0x013F3B90` GOG). Dirty array shifts by `6 * (stride - 0x698)` (`0x291C` -> `0x2994` on Steam). |
| `Scheme::GetCraftingEnabled` | `0x00770E60` | `__thiscall` returning `bool`; called at `0x0076433D` (`E8 1E CB 00 00`, match config load) and `0x007EFBDB` (`E8 80 12 F8 FF`, UI check). Hooked by `Wild Modes` to natively disable crafting for both players and AI in Gun Game. |
| `MatchConfig::IsCraftingEnabled` | `0x006C7700` | `__cdecl` reading `DAT_05474c94`; called at 8 sites across `cIP2_WP_Frame` (`0x007FB8F6`, `0x007FCC85`, `0x007FCE47`, `0x007FD3E7`, `0x007FDF2E`, `0x007FE52A`, `0x007FEFDA`) and `CraftingMan` (`0x00728027`). Returning `0` completely hides the `CRAFTING` tab and bottom crafting bar in the Weapon Panel. |
| `CommentaryMan::c_pTheInstance` | `0x0E076444` | Singleton for the in-match top toast/commentary banner (`CommentaryMan::vftable` @ `0x011E818C`). |
| `CommentaryMan::AddComment` | `0x0070BAC0` | `void __thiscall (void* this, void* xstrByVal, uint8_t flushQueue)`. Pushes an `XString` toast into the 4-slot circular commentary queue (`QueuePush` @ `0x0070C1E0`) and flushes prior messages if `flushQueue != 0`. |
| `XString::XString` / `XString::operator=` | `0x009CAA30` / `0x009CBEA0` | Empty ctor + C-string assignment (`void* __thiscall (void* xs, const char* str)`), used to construct refcounted `XString` instances for `AddComment`. |
| `GetEquipScript` (`fn_get_equip_script`) | `0x0073C120` | `void* __cdecl (int32_t equipId)`. Returns `g_EquipScripts[EquipTableIndex(equipId)]` (`0x0E0780D8`). Required at `SpawnDesc + 0x38` when spawning payloads. |
| `SpawnDesc` (`0xB0`B, init `0x00736E30`) | — | Verified via `BasePayload::Drop` (`0x008D02B0`), `TimedPayload::Drop` (`0x00857170`), and `BasePayload::SpawnChainedPayloads` (`0x008D27A0`): `+0x00` payloadType, `+0x04` posVel[4], `+0x14` spawnerCollisionID (`payload+0x294`), `+0x20` ownerMeta[3] (`payload+0x810`), `+0x30` isChained (`1`), `+0x31` ownerFlag (`payload+0x83D`), `+0x38` equipScript, `+0x40` dropTime (`payload+0x820`), `+0x6C` fuseTimeSecs (`float`, default `-1.0f`). |
| `TeamData::craftSlots[0x84]` | `+0x278` (GOG) / `+0x27C` (Steam) | Verified at runtime on Steam (`stride=0x6AC`, +4B before `craftSlots`, +16B after; `0x28C` was `slot[2]`!). Each entry is 8B: `{ int32_t equipId; uint8_t ready; uint8_t pad[3]; }` (`0x27` = empty, `ready=0` = crafting-in-progress with native gears overlay, `ready=1` = usable). |
| `VisualNode::SetColour` (`0x011F5360`) | `0x00838470` | `void __thiscall (void* node, const XColor4f* rgba)`. Writes `float[4]` RGBA at `node + 0x138` and sets dirty flag `*(uint32_t*)(node + 0x38) |= 0x20`. Shared by `BasePayload + 0xB5C` (`param_1[0x2d7]`) and `BombDropGadget + 0x300` (`piVar1[0xc0]`, AirStrike plane). |
| `BombDropGadget::LogicUpdate` | `0x011FEB3C` (+`0x24` → `0x0087BAC0`) | `float __stdcall (void* gadget, float dt)` via `.?AVBombDropGadget@@` RTTI vtable. `gadget + 0x300` holds the AirStrike plane visual node. |

## Weapon Panel open gate (verified 2026-12-14)
| Symbol | GOG ref | Notes |
| :-- | :-- | :-- |
| `HudScene` weapon-panel input handler | `0x0051C890` | When last input cmd `DAT_0E467A50 == 0x19` (open panel): `team = UserTeamMan::GetUserTeam(0x007238C0)` (hooked call site `cs_wp_get_user_team`); refuses to open if `g_uTeamOpenedWeaponPanel != team && != -1`. Then `cIP2_WP_Frame::Open(0x007FD560)` (state `+0x320`: 0=Closed 1=Open 2=Opening 3=Closing; Open only from 0/3). |
| `UICBInterface_ALL_SCENE::g_uTeamOpenedWeaponPanel` | `0x01420B9C` | `g_wp_opened_team`; resolved from `A1 <addr> 3B C6` right after the hooked call. Not cleared on turn handoff -> next team locked out. Reset to -1 in `Hook_WP_GetUserTeam`. |
| `BaseTurnStats::GetCurrentTeamIndex` | `0x00735C00` | `__fastcall`, returns `[turnStats+0x40]`. |
| `XGraphBasedInstance::SetScale` | `0x00AF3CC0` | `uint32_t __stdcall (void* sgNode, const float vec3[3], uint8_t force)` (`RET 0xC`); `sgNode = *(*((void**)(worm + 0x20B0)) + 0x40)`. |
| `Worm::GetTeamIndex` | `0x00741620` | `Worm::vftable + 0xF8`; returns `*(int*)(worm + 0x88C) - 1`. |

## Smart AI & Crafting Gate (verified 2026-12-15)
| Symbol | GOG ref | Notes |
| :-- | :-- | :-- |
| `CraftingMan::IsCraftingEnabled` (`fn_ai_craft_en_orig`) | `0x00728000` | `uint8_t __thiscall (void* craftMan, uint32_t teamIdx)`. Returns `1` for game types 3/4 without calling `MatchConfig::IsCraftingEnabled`. Hooked at 3 AI callsites (`0x0094FB7B`, `0x0094CEA6`, `0x009577AA`) to enforce `IsCraftingDisabledForMatch()`. |
| `TeamLogic::IsEquipUsable` (`fn_equip_is_usable`) | `0x007112F0` | `uint8_t __thiscall (void* teamMan, int teamIdx, int equipId, uint8_t checkAmmo)`. Skips ammo check when `g_EquipTable[eq].flags` has bit 2 or 5 set. |
| `AIEquipPriorityList::BuildEquipList` | `0x009A4E00` | GOG `entries=+0x948`, `count=+0xD68`; Steam `entries=+0x970`, `count=+0xDA0` (auto-detected from `MOV [ESI+idx*8+disp32], reg` and `MOV [ESI+disp32], 0`). |
| `AIShotMan::ChooseShot` / `Shot` | `0x0094CF30` | `Shot` stride `0x2F0` (`0xBC` dwords); `Shot+0x04` = `equipId` (`0x1D` = Skip Go), `Shot+0xA4` = `float score`. |
