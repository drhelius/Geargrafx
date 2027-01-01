/*
 * Geargrafx - PC Engine / TurboGrafx Emulator
 * Copyright (C) 2024  Ignacio Sanchez

 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see http://www.gnu.org/licenses/
 *
 */

#include <math.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "implot.h"
#include "fonts/RobotoMedium.h"
#include "fonts/MaterialIcons.h"
#include "fonts/IconsMaterialDesign.h"
#include "config.h"
#include "application.h"
#include "emu.h"
#include "ogl_renderer.h"
#include "utils.h"
#include "geargrafx.h"
#include "mmi_archive.h"

#define GUI_IMPORT
#include "gui.h"
#include "gui_menus.h"
#include "gui_shader.h"
#include "gui_popups.h"
#include "gui_actions.h"
#include "gui_notifications.h"
#include "gui_drive_activity.h"
#include "gui_colors.h"
#include "gui_hes.h"
#include "gui_cheats.h"
#include "gui_debug.h"
#include "gui_debug_memory.h"
#include "gui_debug_disassembler.h"
#include "gui_debug_psg.h"

static bool error_window_active = false;
static ImGuiID restore_focus_window = 0;
static char error_message[4096] = "";
static bool loading_rom_active = false;
static gui_RomLoadMode rom_load_mode = gui_RomLoadNoAutoState;
static u64 rom_start_frame = 0;
static int pending_state_slot = 0;
static std::string pending_state_path;
static char loading_rom_path[4096] = "";
static char loading_symbol_path[4096] = "";
static bool loading_physical_cdrom = false;
static void main_window(void);
static void show_error_window(void);
static void show_loading_popup(void);
static void select_save_slot(int slot);
static bool finish_loading_rom(void);
static void save_auto_state(void);
static void load_pending_state(void);
static void update_window_visibility_padding(void);
static void set_style(void);
static void set_style_light(ImGuiStyle& style);
static void set_style_dark(ImGuiStyle& style);
static ImVec4 make_color(unsigned int rgb, float alpha = 1.0f);
static void load_custom_palette_from_settings(void);
static ImVec4 lerp(const ImVec4& a, const ImVec4& b, float t);

bool gui_init(void)
{
    gui_main_window_width = 0;
    gui_main_window_height = 0;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui::StyleColorsDark();
    ImGuiIO& io = ImGui::GetIO();

    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigDockingWithShift = true;
    io.IniFilename = config_imgui_file_path;

#if defined(__APPLE__) || defined(_WIN32)
    if (config_debug.multi_viewport)
        io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
#endif

    gui_roboto_font = io.Fonts->AddFontFromMemoryCompressedTTF(RobotoMedium_compressed_data, RobotoMedium_compressed_size, 17.0f, NULL, io.Fonts->GetGlyphRangesCyrillic());

    float iconFontSize = 20.0f;
    static const ImWchar icons_ranges[] = { ICON_MIN_MD, ICON_MAX_16_MD, 0 };
    ImFontConfig icons_config;
    icons_config.MergeMode = true;
    icons_config.PixelSnapH = true;
    icons_config.GlyphMinAdvanceX = iconFontSize;
    icons_config.GlyphOffset = { 0.0f, 5.0f };
    gui_material_icons_font = io.Fonts->AddFontFromMemoryCompressedTTF(MaterialIcons_compressed_data, MaterialIcons_compressed_size, iconFontSize, &icons_config, icons_ranges);

    ImFontConfig font_cfg;

    for (int i = 0; i < 4; i++)
    {
        font_cfg.SizePixels = (13.0f + (i * 3));
        font_cfg.GlyphMinAdvanceX = font_cfg.SizePixels * 7.0f / 13.0f;
        font_cfg.GlyphMaxAdvanceX = font_cfg.GlyphMinAdvanceX;
        gui_default_fonts[0][i] = io.Fonts->AddFontDefaultVector(&font_cfg);
        gui_default_fonts[1][i] = io.Fonts->AddFontDefaultBitmap(&font_cfg);
    }

    gui_custom_palette_loaded = false;
    gui_apply_settings();

    if (strlen(gui_syscard_bios_path) > 0)
        gui_load_bios(gui_syscard_bios_path, true);
    if (strlen(gui_gameexpress_bios_path) > 0)
        gui_load_bios(gui_gameexpress_bios_path, false);
    if (strlen(gui_pac_japan_bios_path) > 0)
        gui_load_pac_bios(gui_pac_japan_bios_path, GG_LASERACTIVE_REGION_JAPAN);
    if (strlen(gui_pac_us_bios_path) > 0)
        gui_load_pac_bios(gui_pac_us_bios_path, GG_LASERACTIVE_REGION_US);

    load_custom_palette_from_settings();

    gui_hes_init();
    gui_cheats_init();
    gui_debug_init();
    gui_init_menus();

    return true;
}

void gui_apply_settings(void)
{
    gui_default_font = gui_default_fonts[config_debug.font_type][config_debug.font_size];
    set_style();

    gui_audio_mute_cdrom = false;
    gui_audio_mute_psg = false;
    gui_audio_mute_adpcm = false;

    emu_audio_sync = config_audio.sync;
    emu_audio_mute(!config_audio.enable);
    emu_audio_psg_revision(config_audio.psg_revision);
    emu_audio_adpcm_clock_speed(config_audio.adpcm_clock_mode, config_audio.adpcm_clock_speed);
    emu_audio_set_master_volume(config_audio.master_volume);
    emu_audio_psg_volume(config_audio.psg_volume);
    emu_audio_cdrom_volume(config_audio.cdrom_volume);
    emu_audio_adpcm_volume(config_audio.adpcm_volume);
    emu_set_palette(config_video.palette);
    emu_set_black_and_white(config_video.black_and_white);
    emu_video_no_sprite_limit(config_video.sprite_limit);
    emu_set_safe_vdc_defaults(config_video.safe_vdc_defaults);
    emu_set_overscan(config_debug.debug ? config_debug.overscan : config_video.overscan);
    emu_set_scanline_start_end(
                config_debug.debug ? config_debug.scanline_start : config_video.scanline_start,
                config_debug.debug ? config_debug.scanline_end : config_video.scanline_end);
    emu_set_laseractive_scanlines(config_video.laseractive_scanline_mode,
                config_video.laseractive_scanline_start, config_video.laseractive_scanline_end);
    emu_set_laseractive_pixels(config_video.laseractive_width_mode,
                config_video.laseractive_pixel_start, config_video.laseractive_pixel_end);
    emu_set_lowpass_filter(config_video.lowpass_filter, config_video.lowpass_intensity, config_video.lowpass_cutoff_mhz,
                config_video.lowpass_speed[0], config_video.lowpass_speed[1], config_video.lowpass_speed[2]);
    emu_set_console_type((GG_Console_Type)config_emulator.console_type);
    emu_set_cpu_overclock(config_emulator.cpu_overclock);
    emu_set_cdrom_type((GG_CDROM_Type)config_emulator.cdrom_type);
    emu_set_cdrom_speed(config_emulator.cdrom_speed);
    emu_set_laseractive_region((GG_LaserActive_Region)config_emulator.laseractive_region);
    emu_set_preload_cdrom(config_emulator.preload_cdrom);
    emu_set_ffwd_loads(config_emulator.ffwd_loads);
    emu_set_backup_ram(config_emulator.backup_ram);
    emu_set_mb128_mode((GG_MB128_Mode)config_emulator.mb128_mode);
    emu_set_disassembler_syntax(config_debug.dis_syntax);
    emu_turbolink_set_normal_barrier_stall_us((u32)config_emulator.turbolink_stall_us);
    emu_set_turbo_tap(config_input.turbo_tap);
    for (int i = 0; i < GG_MAX_GAMEPADS; i++)
    {
        emu_set_pad_type((GG_Controllers)i, (GG_Controller_Type)config_input.controller_type[i]);
        GG_Keys key = GG_KEY_NONE;
        if (config_input.avenue_pad_3_button[i] == 1)
            key = GG_KEY_SELECT;
        else if (config_input.avenue_pad_3_button[i] == 2)
            key = GG_KEY_RUN;
        emu_set_avenue_pad_3_button((GG_Controllers)i, key);

        emu_set_turbo((GG_Controllers)i, GG_KEY_I, config_input.turbo_enabled[i][0]);
        emu_set_turbo_speed((GG_Controllers)i, GG_KEY_I, config_input.turbo_speed[i][0]);
        emu_set_turbo((GG_Controllers)i, GG_KEY_II, config_input.turbo_enabled[i][1]);
        emu_set_turbo_speed((GG_Controllers)i, GG_KEY_II, config_input.turbo_speed[i][1]);
    }

    strncpy_fit(gui_savefiles_path, config_emulator.savefiles_path.c_str(), sizeof(gui_savefiles_path));
    strncpy_fit(gui_savestates_path, config_emulator.savestates_path.c_str(), sizeof(gui_savestates_path));
    strncpy_fit(gui_screenshots_path, config_emulator.screenshots_path.c_str(), sizeof(gui_screenshots_path));
    strncpy_fit(gui_video_recordings_path, config_emulator.video_recordings_path.c_str(), sizeof(gui_video_recordings_path));
    strncpy_fit(gui_backup_ram_path, config_emulator.backup_ram_path.c_str(), sizeof(gui_backup_ram_path));
    strncpy_fit(gui_mb128_path, config_emulator.mb128_path.c_str(), sizeof(gui_mb128_path));
    strncpy_fit(gui_syscard_bios_path, config_emulator.syscard_bios_path.c_str(), sizeof(gui_syscard_bios_path));
    strncpy_fit(gui_gameexpress_bios_path, config_emulator.gameexpress_bios_path.c_str(), sizeof(gui_gameexpress_bios_path));
    strncpy_fit(gui_pac_japan_bios_path, config_emulator.pac_japan_bios_path.c_str(), sizeof(gui_pac_japan_bios_path));
    strncpy_fit(gui_pac_us_bios_path, config_emulator.pac_us_bios_path.c_str(), sizeof(gui_pac_us_bios_path));
    strncpy_fit(gui_mcp_http_address, config_emulator.mcp_http_address.c_str(), sizeof(gui_mcp_http_address));
}

void gui_destroy(void)
{
    save_auto_state();
    gui_debug_auto_save_settings();
    gui_hes_destroy();
    gui_debug_destroy();
    ImPlot::DestroyContext();
    if (!ImGui::GetIO().BackendRendererUserData)
        ImGui::DestroyContext();
}

void gui_render(void)
{
    ImGui::NewFrame();

    update_window_visibility_padding();

    if (config_debug.debug)
        ImGui::DockSpaceOverViewport();

    gui_entry_popup_active = gui_entry_popup_active && (ImGui::IsKeyDown(ImGuiKey_Enter) ||
        ImGui::IsKeyDown(ImGuiKey_KeypadEnter) || ImGui::IsKeyDown(ImGuiKey_Escape));
    gui_in_use = gui_dialog_in_use || gui_entry_popup_active;

    gui_main_menu();

    gui_main_window_hovered = false;

    if((!config_debug.debug && !emu_is_empty()) || (config_debug.debug && config_debug.show_screen))
        main_window();

    gui_debug_windows();
    if (restore_focus_window)
    {
        ImGuiWindow* source = ImGui::FindWindowByID(restore_focus_window);
        if (source && source->Active)
            ImGui::FocusWindow(source);
        restore_focus_window = 0;
    }
    gui_shader_parameters_window();

    gui_cheats_window();

    if (config_emulator.show_info)
        gui_show_info();

    show_loading_popup();
    gui_notifications_render();
    show_error_window();

    ImGui::Render();
}

void gui_shortcut(gui_ShortCutEvent event)
{
    switch (event)
    {  
    case gui_ShortcutOpenROM:
        gui_shortcut_open_rom = true;
        break;
    case gui_ShortcutReloadROM:
        gui_action_reload_rom();
        break;
    case gui_ShortcutReset:
        gui_action_reset();
        break;
    case gui_ShortcutPause:
        gui_action_pause();
        break;
    case gui_ShortcutFFWD:
        config_emulator.ffwd = !config_emulator.ffwd;
        gui_action_ffwd();
        break;
    case gui_ShortcutMute:
        config_audio.enable = !config_audio.enable;
        emu_audio_mute(!config_audio.enable);
        gui_notify(gui_NotificationInfo, config_audio.enable ? ICON_MD_VOLUME_UP : ICON_MD_VOLUME_OFF,
            config_audio.enable ? "Audio unmuted" : "Audio muted", NULL, "mute", gui_NotificationDurationShort);
        break;
    case gui_ShortcutSaveState:
        gui_action_save_state(NULL);
        break;
    case gui_ShortcutLoadState:
        gui_action_load_state(NULL);
        break;
    case gui_ShortcutSelectSlot1:
        select_save_slot(0);
        break;
    case gui_ShortcutSelectSlot2:
        select_save_slot(1);
        break;
    case gui_ShortcutSelectSlot3:
        select_save_slot(2);
        break;
    case gui_ShortcutSelectSlot4:
        select_save_slot(3);
        break;
    case gui_ShortcutSelectSlot5:
        select_save_slot(4);
        break;
    case gui_ShortcutScreenshot:
        gui_action_save_screenshot(NULL);
        break;
    case gui_ShortcutVideoRecording:
        gui_action_toggle_video_recording();
        break;
    case gui_ShortcutFullscreen:
        if (emu_is_video_recording())
            break;
        config_emulator.fullscreen = !config_emulator.fullscreen;
        application_trigger_fullscreen(config_emulator.fullscreen);
        break;
    case gui_ShortcutCaptureMouse:
        config_emulator.capture_mouse = !config_emulator.capture_mouse;
        gui_notify(gui_NotificationInfo, ICON_MD_MOUSE,
            config_emulator.capture_mouse ? "Mouse captured" : "Mouse released", NULL, "mouse", gui_NotificationDurationShort);
        break;
    case gui_ShortcutDebugStepOver:
        if (config_debug.debug)
            emu_debug_step_over();
        break;
    case gui_ShortcutDebugStepInto:
        if (config_debug.debug)
            emu_debug_step_into();
        break;
    case gui_ShortcutDebugStepOut:
        if (config_debug.debug)
            emu_debug_step_out();
        break;
    case gui_ShortcutDebugStepFrame:
        if (config_debug.debug)
        {
            emu_debug_step_frame();
            gui_debug_memory_step_frame();
        }
        break;
    case gui_ShortcutDebugBreak:
        if (config_debug.debug)
            emu_debug_break();
        break;
    case gui_ShortcutDebugContinue:
        if (config_debug.debug)
            emu_debug_continue();
        break;
    case gui_ShortcutDebugRuntocursor:
        if (config_debug.debug)
            gui_debug_runtocursor();
        break;
    case gui_ShortcutDebugGoBack:
        if (config_debug.debug)
            gui_debug_go_back();
        break;
    case gui_ShortcutDebugBreakpoint:
        if (config_debug.debug)
            gui_debug_toggle_breakpoint();
        break;
    case gui_ShortcutDebugCopy:
        gui_debug_memory_copy();
        break;
    case gui_ShortcutDebugPaste:
        gui_debug_memory_paste();
        break;
    case gui_ShortcutDebugSelectAll:
        gui_debug_memory_select_all();
        break;
    case gui_ShortcutShowMainMenu:
        config_emulator.always_show_menu = !config_emulator.always_show_menu;
        break;
    default:
        break;
    }
}

void gui_load_bios(const char* path, bool syscard)
{
    using namespace std;
    string fullpath(path);
    string filename;

    size_t pos = fullpath.find_last_of("/\\");
    if (pos != string::npos)
        filename = fullpath.substr(pos + 1);
    else
        filename = fullpath;

    if (!emu_load_bios(path, syscard))
    {
        std::string message("Error loading BIOS:\n");
        message += filename;
        gui_set_error_message(message.c_str());
        gui_action_reset();
        return;
    }

    Media* media = emu_get_core()->GetMedia();
    bool known_bios = syscard ? media->IsSyscardBiosValid() : media->IsGameExpressBiosValid();

    gui_action_reset();

    if (!known_bios)
        gui_notify(gui_NotificationInfo, ICON_MD_MEMORY, "Custom or unknown BIOS loaded", filename.c_str());
}

void gui_load_pac_bios(const char* path, GG_LaserActive_Region region)
{
    std::string fullpath(path);
    size_t position = fullpath.find_last_of("/\\");
    std::string filename = position == std::string::npos ? fullpath : fullpath.substr(position + 1);
    if (!emu_load_pac_bios(path, region))
    {
        std::string message("Error loading LaserActive BIOS:\n");
        message += filename;
        gui_set_error_message(message.c_str());
        return;
    }

    Media* media = emu_get_core()->GetMedia();
    bool known_bios = media->IsPacBiosValid(region);

    gui_action_reset();

    if (!known_bios)
        gui_notify(gui_NotificationInfo, ICON_MD_MEMORY, "Custom or unknown BIOS loaded", filename.c_str());
}

void gui_load_palette(const char* path)
{
    using namespace std;
    string fullpath(path);
    string filename;

    size_t pos = fullpath.find_last_of("/\\");
    if (pos != string::npos)
        filename = fullpath.substr(pos + 1);
    else
        filename = fullpath;

    ifstream file(path, ios::binary | ios::ate);
    if (!file.is_open())
    {
        std::string message("Error opening palette file:\n");
        message += filename;
        gui_set_error_message(message.c_str());
        return;
    }

    streamsize size = file.tellg();
    if (size != 0x600 && size != 0xC00)
    {
        file.close();
        std::string message("Invalid palette file size:\n");
        message += filename;
        message += "\n\nPalette files must be exactly 1536 bytes (0x600) or 3072 bytes (0xC00).";
        gui_set_error_message(message.c_str());
        return;
    }

    file.seekg(0, ios::beg);
    u8 palette_data[0xC00];
    if (!file.read(reinterpret_cast<char*>(palette_data), size))
    {
        file.close();
        std::string message("Error reading palette file:\n");
        message += filename;
        gui_set_error_message(message.c_str());
        return;
    }
    file.close();

    emu_set_custom_palette(palette_data, (int)(size / 3));

    std::string dest_path = config_root_path;
    dest_path += "custom_palette.pal";

    ofstream dest_file(dest_path, ios::binary);
    if (dest_file.is_open())
    {
        dest_file.write(reinterpret_cast<const char*>(palette_data), size);
        dest_file.close();
    }
    else
    {
        Log("Warning: Could not save custom palette to %s", dest_path.c_str());
    }

    config_video.palette = 3;
    emu_set_palette(config_video.palette);
    gui_custom_palette_loaded = true;

    gui_notify(gui_NotificationSuccess, ICON_MD_PALETTE, "Custom palette loaded", filename.c_str());
}

bool gui_load_rom(const char* path, const char* symbol_path, gui_RomLoadMode mode)
{
    if (loading_rom_active)
        return false;

    save_auto_state();
    rom_load_mode = config_debug.debug ? gui_RomLoadNoAutoState : mode;
    rom_start_frame = emu_video_frame_counter;

    loading_physical_cdrom = false;

    gui_debug_auto_save_settings();
    config_push_recent_media(path);
    emu_resume();

    strncpy(loading_rom_path, path, sizeof(loading_rom_path) - 1);
    loading_rom_path[sizeof(loading_rom_path) - 1] = '\0';
    if (IsValidPointer(symbol_path) && (strlen(symbol_path) > 0))
    {
        strncpy(loading_symbol_path, symbol_path, sizeof(loading_symbol_path) - 1);
        loading_symbol_path[sizeof(loading_symbol_path) - 1] = '\0';
    }
    else
        loading_symbol_path[0] = '\0';
    gui_debug_disassembler_reset();
    loading_rom_active = true;

    emu_load_media_async(path);

    return true;
}

bool gui_is_rom_loading(void)
{
    return loading_rom_active;
}

bool gui_finish_loading_rom(void)
{
    if (!loading_rom_active || emu_is_media_loading())
        return false;

    loading_rom_active = false;
    gui_dialog_in_use = false;
    bool success = emu_finish_media_loading();

    if (success)
        success = finish_loading_rom();
    else
    {
        std::string message("Error loading media:\n");
        message += loading_rom_path;

        if (emu_get_core()->GetMedia()->IsChdParentMissing())
            message += "\n\nParent CHD not found in the same folder.";

        gui_set_error_message(message.c_str());

        emu_get_core()->GetMedia()->Reset();
        gui_action_reset();
        loading_physical_cdrom = false;
    }

    load_pending_state();
    return success;
}

void gui_load_state_after_media(int slot, const char* path)
{
    pending_state_slot = slot;
    pending_state_path = IsValidPointer(path) ? path : "";

    if (!loading_rom_active)
        load_pending_state();
}

void gui_load_physical_cdrom(const char* device_id)
{
    #if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (loading_rom_active)
    {
        Debug("Ignoring physical CD-ROM load request while another media load is active: %s", device_id);
        return;
    }

    rom_load_mode = gui_RomLoadNoAutoState;
    Log("Starting physical CD-ROM load from %s", device_id);
    loading_physical_cdrom = true;
    gui_debug_auto_save_settings();
    emu_resume();

    strncpy(loading_rom_path, device_id, sizeof(loading_rom_path) - 1);
    loading_rom_path[sizeof(loading_rom_path) - 1] = '\0';
    loading_symbol_path[0] = '\0';
    gui_debug_disassembler_reset();
    loading_rom_active = true;

    emu_load_physical_cdrom_async(device_id);

    #else
    UNUSED(device_id);
    #endif
}

void gui_set_error_message(const char* message)
{
    strncpy_fit(error_message, message, sizeof(error_message));
    error_window_active = true;
}

void gui_center_next_window(void)
{
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
}

void gui_request_entry_popup(gui_PopupAnchor& anchor)
{
    ImGuiWindow* source = ImGui::GetCurrentWindow();
    while ((source->Flags & ImGuiWindowFlags_Popup) && source->ParentWindow)
        source = source->ParentWindow;

    anchor.source = source->RootWindow->ID;
    anchor.viewport = source->Viewport->ID;
    anchor.position = ImGui::GetMousePos();
    anchor.top = anchor.position.y;
    ImGuiID item = ImGui::GetItemID();
    if (!ImGui::IsMousePosValid() || (item && ImGui::GetCurrentContext()->NavActivateId == item))
    {
        if (item)
        {
            anchor.position = ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y);
            anchor.top = ImGui::GetItemRectMin().y;
        }
        else
            anchor.viewport = 0;
    }
    anchor.requested = true;
    gui_entry_popup_active = true;
    gui_in_use = true;
}

bool gui_begin_entry_popup(const char* title, gui_PopupAnchor& anchor)
{
    bool opening = anchor.requested;
    if (opening)
    {
        anchor.requested = false;
        ImGui::OpenPopup(title);
    }
    if (!ImGui::IsPopupOpen(title))
        return false;

    gui_entry_popup_active = true;
    gui_in_use = true;
    if (anchor.viewport)
    {
        ImGuiViewport* viewport = ImGui::FindViewportByID(anchor.viewport);
        if (viewport && viewport->WorkSize.x > 0 && viewport->WorkSize.y > 0)
        {
            ImVec2 position = anchor.position;
            ImGuiWindow* popup = opening ? NULL : ImGui::FindWindowByName(title);
            if (!popup)
                ImGui::SetNextWindowViewport(viewport->ID);
            else
            {
                ImVec2 size = ImGui::CalcWindowNextAutoFitSize(popup);
                ImVec2 min_pos = viewport->WorkPos;
                ImVec2 work_size = viewport->WorkSize;
                ImRect bounds(min_pos, min_pos + work_size);
                if ((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) &&
                    (size.x > work_size.x || size.y > work_size.y || !bounds.Contains(position)))
                {
                    const ImGuiPlatformMonitor* monitor = ImGui::GetViewportPlatformMonitor(viewport);
                    min_pos = monitor->WorkPos;
                    work_size = monitor->WorkSize;
                }
                ImVec2 max_pos = ImMax(min_pos, min_pos + work_size - size);
                float gap = ImGui::GetFontSize() * 0.5f;
                position.x += position.x + gap <= max_pos.x ? gap : -size.x - gap;
                position.y = position.y + gap <= max_pos.y ? position.y + gap : anchor.top - size.y - gap;
                position = ImClamp(position, min_pos, max_pos);
                anchor.viewport = 0;
            }
            ImGui::SetNextWindowPos(position);
        }
        else
        {
            anchor.viewport = 0;
            ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        }
    }
    else if (opening)
        gui_center_next_window();

    return ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize);
}

float gui_entry_text_width(float address_width)
{
    float width = address_width + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize("Enter a hex address").x;
    return ImMax(200.0f, width);
}

bool gui_end_entry_popup(const gui_PopupAnchor& anchor, bool valid, bool handle_keys)
{
    handle_keys = handle_keys && !ImGui::IsWindowAppearing();
    bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    ImGui::Separator();
    ImGui::BeginDisabled(!valid);
    bool accept = ImGui::Button("OK", ImVec2(90, 0)) || (handle_keys && enter && valid);
    ImGui::EndDisabled();
    ImGui::SameLine();
    bool cancel = ImGui::Button("Cancel", ImVec2(90, 0)) || (handle_keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    if (accept || cancel)
    {
        ImGui::CloseCurrentPopup();
        restore_focus_window = anchor.source;
        gui_entry_popup_active = enter || ImGui::IsKeyDown(ImGuiKey_Escape);
    }
    ImGui::EndPopup();
    return accept && !cancel;
}

bool gui_has_open_window(void)
{
    ImGuiContext* context = ImGui::GetCurrentContext();

    for (int i = 0; i < context->Windows.Size; i++)
    {
        ImGuiWindow* window = context->Windows[i];

        if (window->Active && (window->Flags & ImGuiWindowFlags_NoTitleBar) == 0)
            return true;
    }

    return false;
}

void gui_set_style(void)
{
    set_style();
}

static void update_window_visibility_padding(void)
{
    static bool initialized = false;
    static ImVec2 previous_work_size(0.0f, 0.0f);

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (!viewport || viewport->WorkSize.x <= 0.0f || viewport->WorkSize.y <= 0.0f)
        return;

    ImGuiStyle& style = ImGui::GetStyle();
    bool viewport_shrank = initialized && ((viewport->WorkSize.x < previous_work_size.x) || (viewport->WorkSize.y < previous_work_size.y));

    style.DisplayWindowPadding = viewport_shrank ? ImVec2(100.0f, 70.0f) : ImVec2(19.0f, 19.0f);

    previous_work_size = viewport->WorkSize;
    initialized = true;
}

static void main_window(void)
{
    if (emu_get_core()->GetMedia()->IsHES())
    {
        gui_draw_hes_visualization();
        return;
    }

    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);

    ImGuiIO& io = ImGui::GetIO();

    float framebuffer_scale_x = io.DisplayFramebufferScale.x;
    float framebuffer_scale_y = io.DisplayFramebufferScale.y;

    if (framebuffer_scale_x <= 0.0f)
        framebuffer_scale_x = 1.0f;
    if (framebuffer_scale_y <= 0.0f)
        framebuffer_scale_y = 1.0f;

    float logical_w = io.DisplaySize.x;
    float logical_h = io.DisplaySize.y - (application_show_menu ? (float)gui_main_menu_height : 0.0f);
    int w = (int)logical_w;
    int h = (int)logical_h;
    int physical_w = (int)floorf(logical_w * framebuffer_scale_x);
    int physical_h = (int)floorf(logical_h * framebuffer_scale_y);

    bool laseractive = runtime.aspect_ratio > 0.0f;
    int selected_ratio = laseractive ? config_video.laseractive_ratio : (config_debug.debug ? 0 : config_video.ratio);
    float ratio = 0;

    switch (selected_ratio)
    {
        case 1:
            ratio = 4.0f / 3.0f;
            break;
        case 2:
            ratio = 16.0f / 9.0f;
            break;
        case 3:
            ratio = 16.0f / 10.0f;
            break;
        case 4:
            ratio = 6.0f / 5.0f;
            break;
        case 5:
            ratio = ((float)runtime.screen_width / (float)runtime.width_scale) * runtime.pixel_aspect_ratio / (float)runtime.screen_height;
            break;
        default:
            ratio = ((float)runtime.screen_width / (float)runtime.width_scale) / (float)runtime.screen_height;
    }

    if (!config_debug.debug && config_video.scale == 3)
    {
        ratio = logical_w / logical_h;
    }

    int base_width = (int)(runtime.screen_width / runtime.width_scale);
    int base_height = (int)(runtime.screen_height);

    int w_corrected, h_corrected;
    int scale_multiplier = 0;

    if (config_debug.debug)
    {
        scale_multiplier = config_debug.scale;
        w_corrected = laseractive && selected_ratio != 0 ? (int)round(base_height * ratio) : base_width;
        h_corrected = base_height;
    }
    else
    {
        if (selected_ratio == 0)
        {
            w_corrected = base_width;
            h_corrected = base_height;
        }
        else
        {
            w_corrected = (int)round(base_height * ratio);
            h_corrected = base_height;
        }

        switch (config_video.scale)
        {
        case 0:
        {
            int factor_w = physical_w / w_corrected;
            int factor_h = physical_h / h_corrected;
            scale_multiplier = (factor_w < factor_h) ? factor_w : factor_h;
            break;
        }
        case 1:
            scale_multiplier = config_video.scale_manual;
            break;
        case 2:
            scale_multiplier = 1;
            h_corrected = h;
            w_corrected = (int)round(h * ratio);
            break;
        case 3:
            scale_multiplier = 1;
            w_corrected = w;
            h_corrected = h;
            break;
        default:
            scale_multiplier = 1;
            break;
        }

        if (config_video.scale <= 1)
        {
            if (scale_multiplier < 1)
                scale_multiplier = 1;
        }
    }

    float image_w = (float)(w_corrected * scale_multiplier);
    float image_h = (float)(h_corrected * scale_multiplier);

    if (config_debug.debug || config_video.scale <= 1)
    {
        image_w /= framebuffer_scale_x;
        image_h /= framebuffer_scale_y;
    }

    int image_logical_width = (int)ceilf(image_w);
    int image_logical_height = (int)ceilf(image_h);
    int image_physical_width = (int)roundf(image_w * framebuffer_scale_x);
    int image_physical_height = (int)roundf(image_h * framebuffer_scale_y);

    if (image_physical_width < 1)
        image_physical_width = 1;
    if (image_physical_height < 1)
        image_physical_height = 1;

    gui_main_window_width = image_logical_width;
    gui_main_window_height = image_logical_height;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar;
    bool window_visible = false;

    if (config_debug.debug)
    {
        flags |= ImGuiWindowFlags_AlwaysAutoResize;

        ImGui::SetNextWindowPos(ImVec2(631, 26), ImGuiCond_FirstUseEver);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

        window_visible = ImGui::Begin("Output###debug_output", &config_debug.show_screen, flags);
        gui_main_window_hovered = ImGui::IsWindowHovered();
    }
    else
    {
        float window_x = (logical_w - image_w) * 0.5f;
        float window_y = ((logical_h - image_h) * 0.5f) + (application_show_menu ? (float)gui_main_menu_height : 0.0f);

        window_x = roundf(window_x * framebuffer_scale_x) / framebuffer_scale_x;
        window_y = roundf(window_y * framebuffer_scale_y) / framebuffer_scale_y;

        ImGui::SetNextWindowSize(ImVec2(image_w, image_h));
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->Pos + ImVec2(window_x, window_y));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

        flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus;

        window_visible = ImGui::Begin(GG_TITLE, 0, flags);
        gui_main_window_hovered = ImGui::IsWindowHovered();
    }

    OglRendererScreenGeometry screen_geometry;
    screen_geometry.physical_width = image_physical_width;
    screen_geometry.physical_height = image_physical_height;
    screen_geometry.framebuffer_scale = framebuffer_scale_x;
    ogl_renderer_set_screen_geometry(&screen_geometry);

    float tex_h = 1.0f;
    float tex_v = 1.0f;
    ogl_renderer_get_screen_uv(&tex_h, &tex_v);

    ImVec2 image_size(image_w, image_h);
    ImVec2 layout_max = ImGui::GetCursorScreenPos() + image_size;
    ImVec2 image_min = gui_snap_to_physical_pixel(ImGui::GetCursorScreenPos());
    ImVec2 image_max = image_min + image_size;

    if (image_w > 0.0f && image_h > 0.0f)
    {
        ImGui::InvisibleButton("##output_image", image_size, ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

        if (ImGui::IsItemActive())
            gui_main_window_hovered = true;
    }
    else
        ImGui::Dummy(image_size);

    if (window_visible)
    {
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 clip_min = draw_list->GetClipRectMin();
        ImVec2 clip_max = draw_list->GetClipRectMax();

        if (!ImGui::IsWindowDocked())
        {
            if (clip_max.x > layout_max.x - 1.0f)
                clip_max.x = fmaxf(clip_max.x, image_max.x);
            if (clip_max.y > layout_max.y - 1.0f)
                clip_max.y = fmaxf(clip_max.y, image_max.y);
        }

        draw_list->PushClipRect(clip_min, clip_max, false);
        draw_list->AddImage((ImTextureID)(intptr_t)ogl_renderer_get_screen_texture(), image_min, image_max, ImVec2(0, 0), ImVec2(tex_h, tex_v));
        draw_list->PopClipRect();
        gui_notifications_render_output(image_min, image_max);
        gui_drive_activity_render_output(image_min, image_max);

        if (config_video.fps)
            gui_show_fps(image_min, image_max);
    }

    ImGui::End();

    ImGui::PopStyleVar();
    ImGui::PopStyleVar();
    ImGui::PopStyleVar();
}

ImVec2 gui_snap_to_physical_pixel(const ImVec2& pos)
{
    ImGuiViewport* viewport = ImGui::GetWindowViewport();
    ImVec2 scale = viewport->FramebufferScale;

    if (scale.x <= 0.0f || scale.y <= 0.0f)
        scale = ImGui::GetIO().DisplayFramebufferScale;

    float x = ceilf(((pos.x - viewport->Pos.x) * scale.x) - 0.5f - 0.01f);
    float y = ceilf(((pos.y - viewport->Pos.y) * scale.y) - 0.5f - 0.01f);

    return ImVec2(viewport->Pos.x + (x / scale.x), viewport->Pos.y + (y / scale.y));
}

static void show_loading_popup(void)
{
    if (!loading_rom_active)
        return;

    if (!emu_is_media_loading())
    {
        gui_finish_loading_rom();
        return;
    }

    gui_dialog_in_use = true;

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImVec4 loading_highlight = style.Colors[ImGuiCol_HeaderHovered];
    ImVec4 loading_background = style.Colors[ImGuiCol_PopupBg];
    ImVec4 loading_border = loading_highlight;
    loading_background.w = 0.95f;
    loading_border.w = 0.80f;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(30.0f, 20.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 12.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, loading_background);
    ImGui::PushStyleColor(ImGuiCol_Border, loading_border);
    ImGui::OpenPopup("##loading");

    if (ImGui::BeginPopupModal("##loading", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove))
    {
        ImGui::PushFont(gui_roboto_font);

        ImGui::PushStyleColor(ImGuiCol_Text, loading_highlight);
        ImGui::TextUnformatted(ICON_MD_HOURGLASS_EMPTY);
        ImGui::PopStyleColor();

        ImGui::SameLine();
        ImGui::Text("LOADING...");

        ImGui::PopFont();
        ImGui::EndPopup();
    }

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

static void select_save_slot(int slot)
{
    config_emulator.save_slot = slot;

    char message[32];
    snprintf(message, sizeof(message), "Save slot %d selected", slot + 1);
    gui_notify(gui_NotificationInfo, ICON_MD_SAVE, message, NULL, "slot", gui_NotificationDurationShort);
}

static bool finish_loading_rom(void)
{
    if (emu_get_core()->GetMedia()->IsCDROM() && !emu_get_core()->GetMedia()->IsBiosReady())
    {
        Media* media = emu_get_core()->GetMedia();
        std::string bios_name = media->IsGameExpress() ? "Game Express BIOS" : "System Card BIOS";

        if (media->IsLaserActive())
        {
            const GG_MmiInfo* info = emu_get_core()->GetCDROMMedia()->GetMmiInfo();

            if (info && info->card.empty())
                bios_name = "LaserActive NEC PAC BIOS";
        }

        std::string message;
        message += bios_name;
        message += " is required to run this ROM!!\n";
        message += "Make sure you have loaded a BIOS file in 'Menu->Emulator->BIOS'.";
        gui_set_error_message(message.c_str());

        emu_get_core()->GetMedia()->Reset();
        gui_action_reset();
        return false;
    }

    gui_cheats_clear();

    gui_debug_reset();

#if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (!loading_physical_cdrom)
#endif
    {
        if (loading_symbol_path[0] != '\0')
            gui_debug_load_symbols_file(loading_symbol_path);
        else
        {
            std::string str(loading_rom_path);
            str = str.substr(0, str.find_last_of("."));
            if (!gui_debug_load_symbols_file((str + ".sym").c_str()))
                if (!gui_debug_load_symbols_file((str + ".lbl").c_str()))
                    gui_debug_load_symbols_file((str + ".noi").c_str());
        }
    }

    gui_debug_auto_load_settings();

    if (emu_get_start_paused() && !config_debug.debug)
    {
        emu_pause();

        for (int i = 0; i < SYSTEM_TEXTURE_WIDTH * SYSTEM_TEXTURE_HEIGHT * 4; i++)
        {
            emu_frame_buffer[i] = 0;
        }
    }

    if (!emu_is_empty())
    {
        Media* media = emu_get_core()->GetMedia();
        application_update_title_with_rom(media->GetFileName());
        gui_notify(gui_NotificationSuccess, media->IsCDROM() ? ICON_MD_ALBUM : ICON_MD_VIDEOGAME_ASSET,
            media->IsCDROM() ? "CD-ROM loaded" : "ROM loaded", media->GetFileName());
    }

    return true;
}

static void save_auto_state(void)
{
    if (!config_emulator.auto_save_state || rom_load_mode == gui_RomLoadNoAutoState ||
        emu_video_frame_counter == rom_start_frame || emu_is_empty())
        return;

    if (!emu_save_state_slot(0))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, GG_TITLE, "Unable to save auto state", application_sdl_window);
}

static void load_pending_state(void)
{
    if (!pending_state_path.empty())
        gui_action_load_state(pending_state_path.c_str());
    else if (pending_state_slot > 0)
        gui_action_load_state_slot(pending_state_slot);
    else if (config_emulator.auto_load_state && rom_load_mode == gui_RomLoadNormal && !emu_turbolink_is_active())
    {
        if (emu_load_state_slot(0))
            gui_notify(gui_NotificationSuccess, ICON_MD_RESTORE, "Auto state loaded");
    }

    pending_state_slot = 0;
    pending_state_path.clear();
}

static void show_error_window(void)
{
    if (error_window_active)
    {
        error_window_active = false;
        ImGui::OpenPopup("Error");
    }

    gui_center_next_window();
    if (ImGui::BeginPopupModal("Error", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("%s\n\n", error_message);
        ImGui::Separator();
        if (ImGui::Button("OK"))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

static void set_style(void)
{
    ImGuiStyle& style = ImGui::GetStyle();

    style.Alpha = 1.0f;
    style.DisabledAlpha = 0.6000000238418579f;
    style.WindowPadding = ImVec2(8.0f, 8.0f);
    style.WindowRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.WindowMinSize = ImVec2(32.0f, 32.0f);
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    style.WindowMenuButtonPosition = ImGuiDir_Left;
    style.ChildRounding = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupRounding = 4.0f;
    style.PopupBorderSize = 1.0f;
    style.FramePadding = ImVec2(4.0f, 3.0f);
    style.FrameRounding = 2.5f;
    style.FrameBorderSize = 0.0f;
    style.ItemSpacing = ImVec2(8.0f, 4.0f);
    style.ItemInnerSpacing = ImVec2(4.0f, 4.0f);
    style.CellPadding = ImVec2(4.0f, 2.0f);
    style.IndentSpacing = 21.0f;
    style.ColumnsMinSpacing = 6.0f;
    style.ScrollbarSize = 11.0f;
    style.ScrollbarRounding = 2.5f;
    style.GrabMinSize = 10.0f;
    style.GrabRounding = 2.0f;
    style.TabRounding = 3.5f;
    style.TabBorderSize = 0.0f;
    style.TabCloseButtonMinWidthUnselected = 0.0f;
    style.ColorButtonPosition = ImGuiDir_Right;
    style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
    style.SelectableTextAlign = ImVec2(0.0f, 0.0f);

    if (config_emulator.theme == config_Theme_Light)
        set_style_light(style);
    else
        set_style_dark(style);
}

static void set_style_light(ImGuiStyle& style)
{
    ImGui::StyleColorsLight();

    const ImVec4 text = make_color(0x21201C);
    const ImVec4 text_secondary = make_color(0x63635E);
    const ImVec4 window = make_color(0xF9F9F8);
    const ImVec4 child = make_color(0xFDFDFC);
    const ImVec4 popup = make_color(0xFDFDFC);
    const ImVec4 control = make_color(0xF1F0EF);
    const ImVec4 neutral_active = make_color(0xE2E1DE);
    const ImVec4 border_subtle = make_color(0xDAD9D6);
    const ImVec4 border = make_color(0xCFCECA);
    const ImVec4 grab = make_color(0xBCBBB5);
    const ImVec4 grab_hover = make_color(0x82827C);
    const ImVec4 slider_grab = make_color(0x8D8D86);
    const ImVec4 accent_soft = make_color(0xFFE0E5);
    const ImVec4 accent_hover = make_color(0xFFDCE1);
    const ImVec4 accent_selected = make_color(0xFFCED6);
    const ImVec4 accent_edge = make_color(0xE592A3);
    const ImVec4 accent_ink = make_color(0xCA244D);
    const ImVec4 accent_strong = make_color(0x64172B);
    const ImVec4 accent_bright = make_color(0xDF0263);

    style.Colors[ImGuiCol_Text] = text;
    style.Colors[ImGuiCol_TextDisabled] = text_secondary;
    style.Colors[ImGuiCol_WindowBg] = window;
    style.Colors[ImGuiCol_ChildBg] = child;
    style.Colors[ImGuiCol_PopupBg] = popup;
    style.Colors[ImGuiCol_Border] = border;
    style.Colors[ImGuiCol_BorderShadow] = make_color(0x000000, 0.0f);
    style.Colors[ImGuiCol_FrameBg] = control;
    style.Colors[ImGuiCol_FrameBgHovered] = accent_soft;
    style.Colors[ImGuiCol_FrameBgActive] = accent_selected;
    style.Colors[ImGuiCol_TitleBg] = control;
    style.Colors[ImGuiCol_TitleBgActive] = accent_bright;
    style.Colors[ImGuiCol_TitleBgCollapsed] = control;
    style.Colors[ImGuiCol_MenuBarBg] = window;
    style.Colors[ImGuiCol_ScrollbarBg] = window;
    style.Colors[ImGuiCol_ScrollbarGrab] = grab;
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = grab_hover;
    style.Colors[ImGuiCol_ScrollbarGrabActive] = accent_ink;
    style.Colors[ImGuiCol_CheckMark] = accent_ink;
    style.Colors[ImGuiCol_SliderGrab] = slider_grab;
    style.Colors[ImGuiCol_SliderGrabActive] = accent_ink;
    style.Colors[ImGuiCol_Button] = control;
    style.Colors[ImGuiCol_ButtonHovered] = accent_soft;
    style.Colors[ImGuiCol_ButtonActive] = accent_selected;
    style.Colors[ImGuiCol_Header] = control;
    style.Colors[ImGuiCol_HeaderHovered] = accent_soft;
    style.Colors[ImGuiCol_HeaderActive] = accent_selected;
    style.Colors[ImGuiCol_Separator] = border_subtle;
    style.Colors[ImGuiCol_SeparatorHovered] = accent_ink;
    style.Colors[ImGuiCol_SeparatorActive] = accent_ink;
    style.Colors[ImGuiCol_ResizeGrip] = make_color(0xBCBBB5, 0.55f);
    style.Colors[ImGuiCol_ResizeGripHovered] = make_color(0xE592A3, 0.80f);
    style.Colors[ImGuiCol_ResizeGripActive] = make_color(0xCA244D, 0.95f);
    style.Colors[ImGuiCol_Tab] = control;
    style.Colors[ImGuiCol_TabHovered] = accent_soft;
    style.Colors[ImGuiCol_TabActive] = accent_selected;
    style.Colors[ImGuiCol_TabUnfocused] = window;
    style.Colors[ImGuiCol_TabUnfocusedActive] = neutral_active;
    style.Colors[ImGuiCol_PlotLines] = accent_ink;
    style.Colors[ImGuiCol_PlotLinesHovered] = accent_strong;
    style.Colors[ImGuiCol_PlotHistogram] = accent_ink;
    style.Colors[ImGuiCol_PlotHistogramHovered] = accent_strong;
    style.Colors[ImGuiCol_TableHeaderBg] = control;
    style.Colors[ImGuiCol_TableBorderStrong] = border;
    style.Colors[ImGuiCol_TableBorderLight] = border_subtle;
    style.Colors[ImGuiCol_TableRowBg] = make_color(0x000000, 0.0f);
    style.Colors[ImGuiCol_TableRowBgAlt] = make_color(0x21201C, 0.03f);
    style.Colors[ImGuiCol_TextSelectedBg] = accent_hover;
    style.Colors[ImGuiCol_DragDropTarget] = accent_bright;
    style.Colors[ImGuiCol_NavHighlight] = make_color(0xDF0263, 0.90f);
    style.Colors[ImGuiCol_NavWindowingHighlight] = make_color(0x21201C, 0.70f);
    style.Colors[ImGuiCol_NavWindowingDimBg] = make_color(0x21201C, 0.20f);
    style.Colors[ImGuiCol_ModalWindowDimBg] = make_color(0x21201C, 0.30f);

    style.Colors[ImGuiCol_DockingPreview] = make_color(0xDF0263, 0.45f);
    style.Colors[ImGuiCol_DockingEmptyBg] = ImVec4(
        config_video.background_color_debugger[config_Theme_Light][0],
        config_video.background_color_debugger[config_Theme_Light][1],
        config_video.background_color_debugger[config_Theme_Light][2], 1.0f);
    style.Colors[ImGuiCol_TabSelected] = accent_selected;
    style.Colors[ImGuiCol_TabSelectedOverline] = accent_bright;
    style.Colors[ImGuiCol_TabDimmed] = window;
    style.Colors[ImGuiCol_TabDimmedSelected] = control;
    style.Colors[ImGuiCol_TabDimmedSelectedOverline] = accent_edge;
}

static void set_style_dark(ImGuiStyle& style)
{
    ImGui::StyleColorsDark();

    style.Colors[ImGuiCol_Text] = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.5921568870544434f, 0.5921568870544434f, 0.5921568870544434f, 1.0f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.060085229575634f, 0.060085229575634f, 0.06008583307266235f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.05882352963089943f, 0.05882352963089943f, 0.05882352963089943f, 1.0f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(0.1176470592617989f, 0.1176470592617989f, 0.1176470592617989f, 1.0f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.1802574992179871f, 0.1802556961774826f, 0.1802556961774826f, 1.0f);
    style.Colors[ImGuiCol_BorderShadow] = ImVec4(0.3058823645114899f, 0.3058823645114899f, 0.3058823645114899f, 1.0f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.1843137294054031f, 0.1843137294054031f, 0.1843137294054031f, 1.0f);
    style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.270386278629303f, 0.2703835666179657f, 0.2703848779201508f, 1.0f);
    style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_TitleBg] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.1176470592617989f, 0.1176470592617989f, 0.1176470592617989f, 1.0f);
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.1176470592617989f, 0.1176470592617989f, 0.1176470592617989f, 1.0f);
    style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.6266094446182251f, 0.6266031861305237f, 0.6266063451766968f, 1.0f);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.9999899864196777f, 0.9999899864196777f, 1.0f, 1.0f);
    style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.9999899864196777f, 0.9999899864196777f, 1.0f, 1.0f);
    style.Colors[ImGuiCol_CheckMark] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(1.0f, 0.4f, 0.75f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.184547483921051f, 0.184547483921051f, 0.1845493316650391f, 1.0f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.1843137294054031f, 0.1843137294054031f, 0.1843137294054031f, 1.0f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_Separator] = ImVec4(0.1803921610116959f, 0.1803921610116959f, 0.1803921610116959f, 1.0f);
    style.Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.1803921610116959f, 0.1803921610116959f, 0.1803921610116959f, 1.0f);
    style.Colors[ImGuiCol_SeparatorActive] = ImVec4(0.1803921610116959f, 0.1803921610116959f, 0.1803921610116959f, 1.0f);
    style.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.2489270567893982f, 0.2489245682954788f, 0.2489245682954788f, 1.0f);
    style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(1.0f, 0.9999899864196777f, 0.9999899864196777f, 1.0f);
    style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(1.0f, 0.9999899864196777f, 0.9999899864196777f, 1.0f);
    style.Colors[ImGuiCol_Tab] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_TabHovered] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_TabActive] = ImVec4(0.8755365014076233f, 0.00751531170681119f, 0.3875076174736023f, 1.0f);
    style.Colors[ImGuiCol_TabUnfocused] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_PlotLines] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_TableHeaderBg] = ImVec4(0.1882352977991104f, 0.1882352977991104f, 0.2000000029802322f, 1.0f);
    style.Colors[ImGuiCol_TableBorderStrong] = ImVec4(0.3098039329051971f, 0.3098039329051971f, 0.3490196168422699f, 1.0f);
    style.Colors[ImGuiCol_TableBorderLight] = ImVec4(0.2274509817361832f, 0.2274509817361832f, 0.2470588237047195f, 1.0f);
    style.Colors[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.05999999865889549f);
    style.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.8745098114013672f, 0.007843137718737125f, 0.3882353007793427f, 1.0f);
    style.Colors[ImGuiCol_DragDropTarget] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_NavHighlight] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 1.0f);
    style.Colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.0f, 1.0f, 1.0f, 0.699999988079071f);
    style.Colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.800000011920929f, 0.800000011920929f, 0.800000011920929f, 0.2000000029802322f);
    style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.1450980454683304f, 0.1450980454683304f, 0.1490196138620377f, 0.7f);

    style.Colors[ImGuiCol_DockingPreview] = style.Colors[ImGuiCol_HeaderActive] * ImVec4(1.0f, 1.0f, 1.0f, 0.7f);
    style.Colors[ImGuiCol_DockingEmptyBg] = ImVec4(config_video.background_color_debugger[config_emulator.theme][0], config_video.background_color_debugger[config_emulator.theme][1], config_video.background_color_debugger[config_emulator.theme][2], 1.00f);
    style.Colors[ImGuiCol_TabHovered] = style.Colors[ImGuiCol_HeaderHovered];
    //style.Colors[ImGuiCol_Tab] = lerp(style.Colors[ImGuiCol_Header], style.Colors[ImGuiCol_TitleBgActive], 0.80f);
    style.Colors[ImGuiCol_TabSelected] = lerp(style.Colors[ImGuiCol_HeaderActive], style.Colors[ImGuiCol_TitleBgActive], 0.60f);
    style.Colors[ImGuiCol_TabSelectedOverline] = style.Colors[ImGuiCol_HeaderActive];
    style.Colors[ImGuiCol_TabDimmed] = lerp(style.Colors[ImGuiCol_Tab], style.Colors[ImGuiCol_TitleBg], 0.60f);
    style.Colors[ImGuiCol_TabDimmedSelected] = lerp(style.Colors[ImGuiCol_TabSelected], style.Colors[ImGuiCol_TitleBg], 0.40f);
    style.Colors[ImGuiCol_TabDimmedSelectedOverline] = lerp(style.Colors[ImGuiCol_TabSelected], style.Colors[ImGuiCol_TitleBg], 0.20f);
}

static void load_custom_palette_from_settings(void)
{
    using namespace std;
    string palette_path = config_root_path;
    palette_path += "custom_palette.pal";

    ifstream file(palette_path, ios::binary | ios::ate);
    if (!file.is_open())
    {
        return;
    }

    streamsize size = file.tellg();
    if (size != 0x600 && size != 0xC00)
    {
        file.close();
        Log("Invalid custom palette file size: %s", palette_path.c_str());
        return;
    }

    file.seekg(0, ios::beg);
    u8 palette_data[0xC00];
    if (!file.read(reinterpret_cast<char*>(palette_data), size))
    {
        file.close();
        Log("Error reading custom palette file: %s", palette_path.c_str());
        return;
    }
    file.close();

    emu_set_custom_palette(palette_data, (int)(size / 3));
    gui_custom_palette_loaded = true;
    Log("Custom palette loaded from: %s", palette_path.c_str());
}

static ImVec4 make_color(unsigned int rgb, float alpha)
{
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f,
                  ((rgb >> 8) & 0xFF) / 255.0f,
                  (rgb & 0xFF) / 255.0f,
                  alpha);
}

static ImVec4 lerp(const ImVec4& a, const ImVec4& b, float t)
{
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}
