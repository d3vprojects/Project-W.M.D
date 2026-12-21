#pragma once

#include <cstdint>
#include <vector>

namespace projectwmd::addr {

struct GameAddresses {
    uintptr_t imageBase = 0;
    bool isSteamBuild   = false;
    bool resolved       = false;

    // --- Core / Global Singletons & Type Tags ---
    uintptr_t g_rewardsman         = 0;
    uintptr_t g_teamman            = 0;
    uintptr_t g_turnstats          = 0;
    uintptr_t g_payloadman         = 0;
    uintptr_t g_gadgetman          = 0;
    uintptr_t g_xor_key            = 0;
    uintptr_t g_cameraman          = 0;
    uintptr_t g_frame_dt           = 0;
    uintptr_t g_tex_type_tag       = 0;
    uintptr_t g_tab_typetag        = 0;
    uintptr_t g_nds_opt_item_tag   = 0;
    uintptr_t g_nds_htp_item_tag   = 0;
    uintptr_t g_prize_gold_bazooka = 0;
    uintptr_t g_prize_silv_grenade = 0;

    // --- Core Texture Loader ---
    uintptr_t fn_get_resmgr        = 0;
    uintptr_t fn_create_res        = 0;
    uintptr_t fn_upload_rgba       = 0;
    uintptr_t fn_create_preloaded_tex = 0;

    // --- Proxy / Boot / Language / NDS / Native UI ---
    uintptr_t cs_detect_lang          = 0;
    uintptr_t fn_detect_lang          = 0;
    uintptr_t fn_set_config_int       = 0;
    uintptr_t cs_preload_json         = 0;
    uintptr_t fn_preload_json         = 0;
    uintptr_t patch_boot_5s_delay     = 0;
    uintptr_t patch_boot_frame_wait   = 0;
    uintptr_t cs_nds_load             = 0;
    uintptr_t fn_nds_load             = 0;
    uintptr_t fn_nds_add_field        = 0;
    uintptr_t cs_nds_reg              = 0;
    uintptr_t fn_nds_reg              = 0;
    uintptr_t fn_nds_validate_wrapper = 0;
    uintptr_t fn_nds_list_reserve     = 0;
    uintptr_t fn_nds_list_push        = 0;
    uintptr_t fn_nds_set_raw_text     = 0;
    uintptr_t fn_nds_set_tex_resid    = 0;
    uintptr_t fn_nds_set_blank_tex    = 0;
    uintptr_t fn_btn_settitle         = 0;
    uintptr_t fn_obj_setrect          = 0;
    uintptr_t fn_focus_rebuild        = 0;

    // UI Vtable slots & originals (via RTTI)
    uintptr_t vt_tab_update           = 0;
    uintptr_t fn_tab_update_orig      = 0;
    uintptr_t vt_tab_oninput          = 0;
    uintptr_t fn_tab_oninput_orig     = 0;
    uintptr_t vt_btn_update           = 0;
    uintptr_t fn_btn_update_orig      = 0;
    uintptr_t vt_btn_oninput          = 0;
    uintptr_t fn_btn_oninput_orig     = 0;
    uintptr_t vt_txt_update           = 0;
    uintptr_t fn_txt_update_orig      = 0;
    uintptr_t vt_tex_update           = 0;
    uintptr_t fn_tex_update_orig      = 0;

    // GOG-only optional FastBoot OnlineGOG vtable (0 on Steam)
    uintptr_t vt_onlinegog_update     = 0;
    uintptr_t fn_onlinegog_upd_orig   = 0;

    // --- Camera Shake ---
    uintptr_t cs_explosion_copy       = 0;
    uintptr_t fn_explosion_copy_orig  = 0;
    uintptr_t cs_cam_updateshake      = 0;
    uintptr_t fn_cam_updateshake_orig = 0;
    uintptr_t cs_cam_get_trackable    = 0;
    uintptr_t fn_cam_get_trackable_orig = 0;
    uintptr_t vt_laser_charge         = 0;
    uintptr_t fn_laser_charge_orig    = 0;
    uintptr_t vt_laser_fire           = 0;
    uintptr_t fn_laser_fire_orig      = 0;
    uintptr_t fn_trigger_explosion    = 0;
    std::vector<uintptr_t> cs_trigger_explosion_all;
    uintptr_t cs_missile_baseupd      = 0;
    uintptr_t fn_basepayload_upd_orig = 0;
    uintptr_t cs_explosion_fx         = 0;
    uintptr_t fn_explosion_fx_orig    = 0;
    uintptr_t cs_particle_init        = 0;
    uintptr_t fn_particle_init_orig   = 0;
    uintptr_t g_wind_root             = 0;

    // --- Hitstop ---
    uintptr_t cs_step_particles       = 0;
    uintptr_t fn_step_particles_orig  = 0;
    uintptr_t cs_run_simtree          = 0;
    uintptr_t fn_run_simtree_orig     = 0;
    uintptr_t vt_worm_adddamage       = 0;
    uintptr_t fn_worm_adddamage_orig  = 0;
    uintptr_t vt_worm_impulse         = 0;
    uintptr_t fn_worm_impulse_orig    = 0;
    uintptr_t vt_worm_rebound         = 0;
    uintptr_t fn_worm_rebound_orig    = 0;
    uintptr_t vt_worm_gfx             = 0;
    uintptr_t fn_worm_gfx_orig        = 0;
    uintptr_t vt_taskman_ticksim      = 0;
    uintptr_t fn_taskman_ticksim_orig = 0;
    uintptr_t g_physicsman            = 0;
    uintptr_t g_temporary_scheme      = 0;

    // --- Core Local Lobby Freedom (Empty Lobby + Remove Slot 0 + AI-vs-AI / Solo Start) ---
    uintptr_t patch_lobby_auto_add_p1  = 0;
    uintptr_t patch_lobby_min_teams    = 0;
    uintptr_t cs_lobby_start_getnum    = 0;
    uintptr_t fn_netsetup_getnum_orig  = 0;
    uintptr_t patch_lobby_alliance_jnz = 0;
    uintptr_t patch_avatar_slot0_fb    = 0;
    uintptr_t patch_avatar_force_worm  = 0;
    uintptr_t cs_wp_get_user_team      = 0;
    uintptr_t fn_wp_get_user_team_orig = 0;
    uintptr_t g_wp_opened_team         = 0; // UICBInterface_ALL_SCENE::g_uTeamOpenedWeaponPanel (GOG 0x01420B9C)
    uintptr_t dg_last_cmd = 0, dg_hud_state = 0, dg_wp_frame = 0, dg_gate_obj = 0, fn_dg_gate = 0, fn_dg_flagobj = 0;
    uintptr_t dg_input_mgr = 0;
    uintptr_t fn_is_team_ai            = 0;
    uintptr_t g_netman                 = 0;
    uintptr_t fn_is_online             = 0;

    // --- Core Solo Sandbox (1 Human Player: No-Victory, Infinite Timer, Infinite Ammo, Free Worm Select) ---
    uintptr_t vt_roundender_upd        = 0;
    uintptr_t fn_roundender_upd_orig   = 0;
    uintptr_t g_logic_dt               = 0;
    uintptr_t cs_wormselect_start      = 0;
    uintptr_t cs_wormselect_upd        = 0;
    uintptr_t fn_wormselect_en_orig    = 0;
    uintptr_t cs_start_crafting        = 0;
    uintptr_t fn_start_crafting_orig   = 0;
    uintptr_t fn_crafttask_complete    = 0;
    uintptr_t g_disable_weapons_end_turn = 0;

    // --- Rapid Play ---
    uintptr_t vt_turnlogic_upd        = 0;
    uintptr_t fn_turnlogic_upd_orig   = 0;
    uintptr_t fn_turnlogic_adv_react  = 0;
    uintptr_t fn_turnlogic_is_busy    = 0;
    uintptr_t cs_crate_drop_height    = 0;
    uintptr_t cs_crate_drop_speed     = 0;
    uintptr_t fn_read_script_float    = 0;

    // --- Restored Content ---
    uintptr_t fn_parse_platform       = 0;
    std::vector<uintptr_t> cs_parse_platform_all;

    // --- Wild Modes ---
    uintptr_t cs_drop_crate           = 0;
    uintptr_t fn_drop_crate_orig      = 0;
    uintptr_t cs_replay_check         = 0;
    uintptr_t fn_replay_check_orig    = 0;
    uintptr_t cs_craft_en_match       = 0;
    uintptr_t cs_craft_en_ui          = 0;
    uintptr_t fn_craft_en_orig        = 0;
    uintptr_t fn_match_craft_orig     = 0;
    uintptr_t fn_read_teamdata        = 0;
    uintptr_t g_commentaryman         = 0;
    uintptr_t fn_commentary_add       = 0;
    uintptr_t fn_xstring_ctor         = 0;
    uintptr_t fn_xstring_assign       = 0;
    std::vector<uintptr_t> cs_match_craft_all;

    // --- Weapon Fusion ---
    uintptr_t fn_spawndesc_init       = 0;
    uintptr_t fn_spawn_payload        = 0;
    uintptr_t fn_get_equip_script     = 0;
    uintptr_t fn_equip_name_to_id     = 0;
    uintptr_t g_equiptable            = 0;
    uintptr_t g_equipscripts          = 0;
    std::vector<uintptr_t> cs_spawn_payload_all;
    uintptr_t fn_create_widget        = 0;
    uintptr_t fn_cstr_assign          = 0;
    uintptr_t fn_apply_style          = 0;
    uintptr_t fn_tab_setfont          = 0;
    uintptr_t fn_tab_settitle         = 0;
    uintptr_t fn_set_width            = 0;
    uintptr_t fn_set_height           = 0;
    uintptr_t fn_tab_opentab          = 0;
    uintptr_t fn_tab_closetab         = 0;
    uintptr_t fn_wp_set_craftmode     = 0;
    uintptr_t fn_local_team           = 0;
    uintptr_t fn_equip_displayname    = 0;
    uintptr_t fn_equip_promptkey      = 0;
    std::vector<uintptr_t> cs_equip_displayname_all;
    std::vector<uintptr_t> cs_equip_promptkey_all;
    uintptr_t vt_wp_frame_tick        = 0;
    uintptr_t fn_wp_frame_tick_orig   = 0;
    uintptr_t vt_wp_frame_render      = 0;
    uintptr_t fn_wp_frame_render_orig = 0;
    uintptr_t vt_wp_cell_tick         = 0;
    uintptr_t fn_wp_cell_tick_orig    = 0;
    uintptr_t vt_wp_cell_input        = 0;
    uintptr_t fn_wp_cell_input_orig   = 0;
    uintptr_t vt_goldenbaz_expl       = 0;
    uintptr_t fn_goldenbaz_expl_orig  = 0;
    uintptr_t vt_bazooka_expl         = 0;
    uintptr_t fn_bazooka_expl_orig    = 0;
    uintptr_t vt_grenade_expl         = 0;
    uintptr_t fn_grenade_expl_orig    = 0;
    uintptr_t vt_homing_expl          = 0;
    uintptr_t fn_homing_expl_orig     = 0;
    uintptr_t vt_holygrenade_upd      = 0;
    uintptr_t fn_holygrenade_upd_orig = 0;
    uintptr_t vt_bombdrop_upd         = 0;
    uintptr_t fn_bombdrop_upd_orig    = 0;

    // Generic Payload OnExplode (+0x128) vtable slots for Weapon Fusion precedence hooks
    struct PayloadExplSlot {
        int       equipId = -1;
        uintptr_t vtBase  = 0;
        uintptr_t vtSlot  = 0;
        uintptr_t origFn  = 0;
    };
    std::vector<PayloadExplSlot> payload_expl_slots;

    // --- Weapon Fusion Phase 2 (Worm tracking & Overhead HUD) ---
    uintptr_t g_wormman               = 0;
    uintptr_t fn_wormman_get_current  = 0;
    uintptr_t fn_wormman_get_by_handle = 0;
    uintptr_t fn_xgraph_set_scale     = 0;
    uintptr_t g_wormhudman            = 0;
    uintptr_t fn_get_rendermgr        = 0;
    uintptr_t fn_world_to_hud         = 0;
    uintptr_t fn_hud_begin_list       = 0;
    uintptr_t fn_hud_end_list         = 0;
    uintptr_t fn_hud_submit_list      = 0;
    uintptr_t fn_hud_alloc_quad       = 0;
    uintptr_t fn_get_fontmgr          = 0;
    uintptr_t fn_get_font             = 0;
    uintptr_t fn_create_xom_obj       = 0;
    uintptr_t g_xfindbyname_cls       = 0;
    uintptr_t fn_ani_load             = 0;
    uintptr_t fn_ani_play             = 0;
    uintptr_t vt_wormhudpanel_gfx     = 0;
    uintptr_t fn_wormhudpanel_gfx_orig = 0;

    // --- Core Extended Scheme: Worm Walk Speed ---
    uintptr_t cs_worm_walk_controls      = 0;
    uintptr_t fn_worm_walk_controls_orig = 0;

    // --- Smart AI Overhaul ---
    uintptr_t fn_aiman_check_timeout          = 0;
    uintptr_t cs_aisearch_timeout_1           = 0;
    uintptr_t cs_aisearch_timeout_2           = 0;
    uintptr_t cs_aishotman_parse_char         = 0;
    uintptr_t fn_aishotman_parse_char_orig    = 0;
    uintptr_t cs_ainodeman_parse_char         = 0;
    uintptr_t fn_ainodeman_parse_char_orig    = 0;
    uintptr_t cs_aishotman_choose_shot        = 0;
    uintptr_t fn_aishotman_choose_shot_orig   = 0;
    uintptr_t cs_aishotman_perform_crafting      = 0;
    uintptr_t fn_aishotman_perform_crafting_orig = 0;
    uintptr_t fn_craftingman_get              = 0;
    uintptr_t fn_craftingman_can_dismantle    = 0;
    uintptr_t fn_craftingman_start_dismantle  = 0;
    uintptr_t cs_aiequip_build_1              = 0;
    uintptr_t cs_aiequip_build_2              = 0;
    uintptr_t fn_aiequip_build_orig           = 0;
    uintptr_t cs_ai_craft_en_1                = 0;
    uintptr_t cs_ai_craft_en_2                = 0;
    uintptr_t cs_ai_craft_en_3                = 0;
    uintptr_t fn_ai_craft_en_orig             = 0;
    uintptr_t fn_equip_is_usable              = 0;

    // --- Controls Fix & Mouse Keybindings ---
    uintptr_t vt_inputmgr_update              = 0;
    uintptr_t fn_inputmgr_update_orig         = 0;
    uintptr_t vt_inputmgr_upd_conn            = 0;
    uintptr_t fn_inputmgr_upd_conn_orig       = 0;
    uintptr_t fn_inputsys_get_device          = 0;
    uintptr_t cs_kbd_device_ctor              = 0;
    uintptr_t fn_inputdevice_ctor_orig        = 0;
    uintptr_t fn_datum_add_action             = 0;
    uintptr_t fn_nds_list_control_types       = 0;
    uintptr_t patch_reg_binding_name_imm      = 0;
    uintptr_t fn_nds_binding_name_orig        = 0;
};

using LogFn = void (*)(const char* fmt, ...);

// Returns true if the main executable's .text section is already plaintext in memory
// (immediately true on GOG; becomes true on Steam once SteamStub finishes startup).
bool IsTextDecrypted();

// Resolves all engine functions, callsites, RTTI vtables, and globals in memory.
bool ResolveAll(LogFn logFn);

const GameAddresses& Get();

} // namespace projectwmd::addr
