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
#define EMU_IMPORT
#include "emu.h"

#include <thread>
#include <atomic>
#include <string.h>
#include <math.h>
#include "geargrafx.h"
#include "sound_queue.h"
#include "config.h"
#include "utils.h"
#include "rewind.h"
#include "runahead.h"
#include "video_recorder.h"
#include "ogl_renderer.h"
#include "events.h"
#include "gui_debug_trace_logger.h"
#include "mcp/mcp_manager.h"
#include "turbolink/turbolink_manager.h"
#if defined(GG_ENABLE_PHYSICAL_CDROM)
#include "cdrom_drive.h"
#endif

#define STB_IMAGE_WRITE_IMPLEMENTATION
#if defined(_WIN32)
#define STBIW_WINDOWS_UTF8
#endif
#include "stb_image_write.h"

static GeargrafxCore* geargrafx;
static s16* audio_buffer;
static bool host_audio_enabled;
static McpManager* mcp_manager;
static TurboLinkManager* turbolink_manager;
static bool turbolink_hardware_applied;
static bool turbolink_hardware_suspended;
static bool turbolink_peripherals_locked;
static u64 turbolink_last_safe_tick;
static Uint64 rewind_last_counter = 0;
static double rewind_pop_accumulator = 0.0;
static bool video_recording_output = false;
static bool ffwd_loads = false;
static bool load_ffwd = false;

enum Loading_State
{
    Loading_State_None = 0,
    Loading_State_Loading,
    Loading_State_Finished
};

enum Loading_Request_Type
{
    Loading_Request_File = 0,
    Loading_Request_PhysicalCdRom
};

static bool debug_start_override = false;
static bool debug_start_override_paused = false;
static config_ResetValues reset_values;

static std::atomic<int> loading_state(Loading_State_None);
static std::thread loading_thread;
static bool loading_thread_active;
static bool loading_result;
static char loading_file_path[4096];
static bool loading_softpatching;
static Loading_Request_Type loading_request_type;

static void save_ram(void);
static void load_ram(void);
static void save_mb128(void);
static void load_mb128(void);
static void reset_mcp_audio(void);
static void reset_buffers(void);
static void set_debug_start_state(void);
static const char* get_configurated_dir(int option, const char* path); 
static void init_debug(void);
static void destroy_debug(void);
static void update_debug(void);
static void update_debug_background(void);
static void update_debug_sprites(void);
static void update_debug_tiles(void);
static void draw_sprite_checkerboard(const u8* source, u8* destination, int width, int height);
static void get_video_recording_size(const GG_Runtime_Info& runtime, int* width, int* height);
static void reset_rewind_timing(void);
static int get_rewind_pop_budget(void);
static void turbolink_publish_callback(u64 tick, u8 drive_mask, u8 value_mask, void* user_data);
static u8 turbolink_sample_callback(u64 tick, void* user_data);
static void turbolink_sync_callback(u64 tick, bool exact, void* user_data);
static void suspend_turbolink_hardware_for_media_load(void);
static void resume_turbolink_hardware_after_media_load(void);
static void apply_turbolink_peripherals(void);
static void restore_turbolink_peripherals(void);
#if defined(GG_ENABLE_PHYSICAL_CDROM)
static bool unload_physical_cdrom(char* device_id, size_t device_id_size);
static void stop_physical_cdrom_after_error(void);
#endif

bool emu_init(GG_Input_Pump_Fn input_pump_fn, bool host_audio)
{
    emu_frame_buffer = new u8[2048 * 512 * 4];
    audio_buffer = new s16[GG_AUDIO_BUFFER_SIZE];

    init_debug();
    reset_buffers();

    geargrafx = new GeargrafxCore();
    geargrafx->Init(input_pump_fn);
    emu_set_reset_values(config_debug.reset);
    geargrafx->GetMedia()->SetTempPath(config_temp_path);

    turbolink_manager = new TurboLinkManager();
    turbolink_manager->SetNormalBarrierStallUs((u32)config_emulator.turbolink_stall_us);
    turbolink_hardware_applied = false;
    turbolink_hardware_suspended = false;
    turbolink_peripherals_locked = false;
    turbolink_last_safe_tick = 0;
    geargrafx->SetTurboLinkCallbacks(turbolink_publish_callback,
        turbolink_sample_callback, turbolink_sync_callback, turbolink_manager);

    host_audio_enabled = host_audio;
    if (host_audio_enabled)
        sound_queue_init();

    for (int i = 0; i < 5; i++)
        InitPointer(emu_savestates_screenshots[i].data);

    emu_audio_sync = true;
    emu_audio_rate_control = false;
    emu_audio_ratio = 1.0f;
    emu_debug_disable_breakpoints = false;
    emu_debug_irq_breakpoints = false;
    emu_debug_command = Debug_Command_None;
    emu_debug_pc_changed = false;
    emu_debug_step_frames_pending = 0;
    emu_frame_counter = 0;
    emu_video_frame_counter = 0;

    mcp_manager = new McpManager();
    mcp_manager->Init(geargrafx);

    rewind_init();
    runahead_init();

    return true;
}

void emu_destroy(void)
{
    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }
    loading_state.store(Loading_State_None);

    emu_stop_video_recording();
    save_ram();
    save_mb128();
    rewind_destroy();
    runahead_destroy();
    SafeDelete(mcp_manager);
    emu_turbolink_stop();
    geargrafx->SetTurboLinkCallbacks(NULL, NULL, NULL, NULL);
    SafeDelete(turbolink_manager);
    SafeDeleteArray(audio_buffer);
    sound_queue_destroy();
    SafeDelete(geargrafx);
    SafeDeleteArray(emu_frame_buffer);
    destroy_debug();

    for (int i = 0; i < 5; i++)
        SafeDeleteArray(emu_savestates_screenshots[i].data);
}

static void load_media_thread_func(void)
{
#if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (loading_request_type == Loading_Request_PhysicalCdRom)
    {
        Debug("Physical CD-ROM loading thread started: %s", loading_file_path);
        loading_result = geargrafx->LoadPhysicalCdRom(loading_file_path);
        Debug("Physical CD-ROM loading thread finished: %s (%s)", loading_file_path, loading_result ? "success" : "failure");
    }
    else
#endif
        loading_result = geargrafx->LoadMedia(loading_file_path, loading_softpatching);

    loading_state.store(Loading_State_Finished);
}

void emu_load_media_async(const char* file_path)
{
    if (loading_state.load() != Loading_State_None)
        return;

    gui_debug_trace_logger_reset("media_change");
    emu_debug_command = Debug_Command_None;
    emu_reset_load_ffwd();
    reset_buffers();

    save_ram();
    save_mb128();

    strncpy(loading_file_path, file_path, sizeof(loading_file_path) - 1);
    loading_file_path[sizeof(loading_file_path) - 1] = '\0';
    loading_request_type = Loading_Request_File;
    loading_result = false;
    loading_softpatching = config_emulator.softpatching;
    suspend_turbolink_hardware_for_media_load();
    loading_state.store(Loading_State_Loading);
    if (loading_thread_active)
        loading_thread.join();
    loading_thread = std::thread(load_media_thread_func);
    loading_thread_active = true;
}

void emu_load_physical_cdrom_async(const char* device_id)
{
    #if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (loading_state.load() != Loading_State_None)
    {
        Debug("Ignoring physical CD-ROM async load request while another media load is active: %s", device_id);
        return;
    }

    gui_debug_trace_logger_reset("media_change");
    Log("Queueing physical CD-ROM async load: %s", device_id);
    emu_debug_command = Debug_Command_None;
    emu_reset_load_ffwd();
    reset_buffers();

    save_ram();
    save_mb128();

    strncpy(loading_file_path, device_id, sizeof(loading_file_path) - 1);
    loading_file_path[sizeof(loading_file_path) - 1] = '\0';
    loading_request_type = Loading_Request_PhysicalCdRom;
    loading_result = false;
    suspend_turbolink_hardware_for_media_load();
    loading_state.store(Loading_State_Loading);
    if (loading_thread_active)
        loading_thread.join();
    loading_thread = std::thread(load_media_thread_func);
    loading_thread_active = true;
    Debug("Physical CD-ROM async load thread launched: %s", loading_file_path);
    #else
    UNUSED(device_id);
    #endif
}

bool emu_is_media_loading(void)
{
    return loading_state.load() == Loading_State_Loading;
}

bool emu_finish_media_loading(void)
{
    if (loading_state.load() != Loading_State_Finished)
        return false;

    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }

    loading_state.store(Loading_State_None);
    resume_turbolink_hardware_after_media_load();

    if (!loading_result)
    {
#if defined(GG_ENABLE_PHYSICAL_CDROM)
        if (loading_request_type == Loading_Request_PhysicalCdRom)
            Debug("Physical CD-ROM async load failed: %s", loading_file_path);
#endif
        return false;
    }

    emu_audio_reset();
    load_ram();
    load_mb128();

    if (config_debug.debug && (config_debug.dis_look_ahead_count > 0))
        geargrafx->GetHuC6280()->DisassembleAhead(config_debug.dis_look_ahead_count);

    update_savestates_data();

    rewind_reset();
    set_debug_start_state();

    return true;
}

void emu_reset_rewind_timing(void)
{
    reset_rewind_timing();
}

void emu_update(void)
{
    emu_turbolink_pump();

    if (loading_state.load() != Loading_State_None)
        return;

    emu_mcp_pump_commands();

    if (loading_state.load() != Loading_State_None)
        return;

#if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (geargrafx->GetMedia()->HasPhysicalCdRomError())
    {
        stop_physical_cdrom_after_error();
        return;
    }
#endif

    if (emu_is_empty())
        return;

    int sampleCount = 0;
    bool frame_executed = false;
    bool frame_completed = false;

    if (!emu_turbolink_is_active() && rewind_is_active())
    {
        int to_pop = get_rewind_pop_budget();

        for (int i = 0; i < to_pop; i++)
        {
            if (!rewind_pop())
                break;
            emu_video_frame_counter++;
        }

        int silence_count = GG_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
        return;
    }

    reset_rewind_timing();

    if (config_debug.debug)
    {
        bool breakpoint_hit = false;
        GeargrafxCore::GG_Debug_Run debug_run;
        debug_run.step_debugger = (emu_debug_command == Debug_Command_Step);
        debug_run.stop_on_breakpoint = !emu_debug_disable_breakpoints;
        debug_run.stop_on_run_to_breakpoint = true;
        debug_run.stop_on_irq = emu_debug_irq_breakpoints;
        debug_run.stop_on_brk = config_debug.pause_on_brk && !emu_debug_disable_breakpoints;
        debug_run.brk_value = (u8)(config_debug.pause_on_brk_value & 0xFF);
        debug_run.brk_trigger_irq = config_debug.pause_on_brk_trigger_irq;

        bool executed = (emu_debug_command != Debug_Command_None) && !geargrafx->IsPaused();

        if (executed)
        {
            Debug_Command debug_command = emu_debug_command;

            if (debug_command == Debug_Command_Step)
                geargrafx->GetHuC6280()->ClearRunToBreakpoint();

            rewind_commit_seek();
            breakpoint_hit = geargrafx->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount, &debug_run);
            frame_executed = true;

            if (!breakpoint_hit && (debug_command == Debug_Command_StepFrame || debug_command == Debug_Command_Continue))
                frame_completed = true;
        }

        if (executed && (breakpoint_hit || emu_debug_command == Debug_Command_StepFrame || emu_debug_command == Debug_Command_Step))
        {
            emu_debug_pc_changed = true;

            if (config_debug.dis_look_ahead_count > 0)
                geargrafx->GetHuC6280()->DisassembleAhead(config_debug.dis_look_ahead_count);
        }

        if (breakpoint_hit)
        {
            emu_debug_command = Debug_Command_None;
            emu_debug_step_frames_pending = 0;
        }

        if (executed && emu_debug_command == Debug_Command_StepFrame && emu_debug_step_frames_pending > 0)
        {
            emu_debug_step_frames_pending--;
            if (emu_debug_step_frames_pending > 0)
                emu_debug_command = Debug_Command_StepFrame;
            else
                emu_debug_command = Debug_Command_None;
        }
        else if (executed && emu_debug_command != Debug_Command_Continue)
            emu_debug_command = Debug_Command_None;

        if (executed && emu_debug_command == Debug_Command_None)
            geargrafx->GetHuC6280()->ClearRunToBreakpoint();

        update_debug();
    }
    else
    {
        if (!geargrafx->IsPaused())
        {
            rewind_commit_seek();

            int runahead = emu_turbolink_is_active() ? 0 : runahead_get_frames();
            if (runahead > 0)
                runahead_run(runahead, emu_frame_buffer, audio_buffer, &sampleCount);
            else
            {
                geargrafx->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount);
                emu_update_load_ffwd();
            }

            frame_executed = true;
            frame_completed = true;
        }
    }

#if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (geargrafx->GetMedia()->HasPhysicalCdRomError())
    {
        stop_physical_cdrom_after_error();
        return;
    }
#endif

    if (frame_executed)
    {
        if (frame_completed)
        {
            emu_frame_counter++;
            emu_video_frame_counter++;
        }
        if (!emu_turbolink_is_active())
            rewind_push();

        if (emu_mcp_is_running())
            mcp_manager->GetAudio().Push(audio_buffer, sampleCount, emu_frame_counter, frame_completed);

        if (video_recorder_is_recording())
        {
            video_recorder_add_audio(audio_buffer, sampleCount);
            if (frame_completed)
            {
                if (video_recording_output)
                    emu_video_recording_frame_pending = true;
                else
                {
                    GG_Runtime_Info runtime;
                    emu_get_runtime(runtime);
                    video_recorder_add_video(emu_frame_buffer, runtime.screen_width, runtime.screen_height, 4);
                }
            }
        }
    }

    if ((sampleCount > 0) && !geargrafx->IsPaused())
    {
        bool cable_connected = emu_turbolink_is_cable_connected();
        bool sync_audio = emu_audio_sync && (!cable_connected || turbolink_manager->IsPacingPeer());
        sound_queue_write(audio_buffer, sampleCount, sync_audio, emu_audio_rate_control, emu_audio_ratio, !emu_audio_sync);
    }
    else if (geargrafx->IsPaused())
    {
        int silence_count = GG_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
    }
}

static void reset_rewind_timing(void)
{
    rewind_last_counter = 0;
    rewind_pop_accumulator = 0.0;
}

static int get_rewind_pop_budget(void)
{
    Uint64 now = SDL_GetPerformanceCounter();

    if (rewind_last_counter == 0)
    {
        rewind_last_counter = now;
        return 0;
    }

    double elapsed = (double)(now - rewind_last_counter) / (double)SDL_GetPerformanceFrequency();
    rewind_last_counter = now;

    if (elapsed < 0.0)
        elapsed = 0.0;
    else if (elapsed > 0.25)
        elapsed = 0.25;

    int frames_per_snapshot = rewind_get_frames_per_snapshot();
    if (frames_per_snapshot < 1)
        frames_per_snapshot = 1;

    double snapshots_per_second = (60.0 * (double)config_rewind.speed) / (double)frames_per_snapshot;
    rewind_pop_accumulator += elapsed * snapshots_per_second;

    int to_pop = (int)rewind_pop_accumulator;
    if (to_pop > 0)
        rewind_pop_accumulator -= (double)to_pop;

    return to_pop;
}

#if defined(GG_ENABLE_PHYSICAL_CDROM)
static bool unload_physical_cdrom(char* device_id, size_t device_id_size)
{
    if (loading_state.load() != Loading_State_None)
        return false;

    if (emu_is_empty() || !geargrafx->GetMedia()->IsPhysicalCdRom())
        return false;

    if (IsValidPointer(device_id) && (device_id_size > 0))
        strncpy_fit(device_id, geargrafx->GetMedia()->GetPhysicalCdRomDeviceId(), device_id_size);

    gui_debug_trace_logger_reset("media_change");

    emu_debug_command = Debug_Command_None;
    reset_buffers();
    emu_audio_reset();
    save_ram();
    save_mb128();

    geargrafx->GetMedia()->Reset();

    rewind_reset();
    update_savestates_data();

    return true;
}

static void stop_physical_cdrom_after_error(void)
{
    if (!geargrafx->GetMedia()->HasPhysicalCdRomError())
        return;

    char device_id[256];
    device_id[0] = 0;

    if (!unload_physical_cdrom(device_id, sizeof(device_id)))
        return;

    Error("Physical CD-ROM media error on %s, stopping emulation", device_id);
}
#endif

void emu_key_pressed(GG_Controllers controller, GG_Keys key)
{
    geargrafx->KeyPressed(controller, key);
}

void emu_key_released(GG_Controllers controller, GG_Keys key)
{
    geargrafx->KeyReleased(controller, key);
}

void emu_pause(void)
{
    geargrafx->Pause(true);
}

void emu_resume(void)
{
    geargrafx->Pause(false);
}

bool emu_is_paused(void)
{
    return geargrafx->IsPaused();
}

bool emu_is_debug_idle(void)
{
    return config_debug.debug && (emu_debug_command == Debug_Command_None);
}

bool emu_is_empty(void)
{
    if (loading_state.load() != Loading_State_None)
        return true;
    return !geargrafx->GetMedia()->IsReady();
}

void emu_save_persistent_data(void)
{
    save_ram();
    save_mb128();
}

void emu_reset(bool save_persistent_data)
{
    gui_debug_trace_logger_reset("reset");
    set_debug_start_state();
    emu_debug_step_frames_pending = 0;
    emu_debug_pc_changed = true;
    emu_frame_counter = 0;
    emu_reset_load_ffwd();
    reset_buffers();
    reset_rewind_timing();
    emu_audio_reset();
    if (save_persistent_data)
        emu_save_persistent_data();
    geargrafx->ResetMedia(false);
    load_ram();
    load_mb128();

    rewind_reset();
}

bool emu_eject_physical_cdrom(void)
{
    #if defined(GG_ENABLE_PHYSICAL_CDROM)
    if (loading_state.load() != Loading_State_None)
    {
        Debug("Ignoring physical CD-ROM eject request while media is loading");
        return false;
    }

    if (emu_is_empty() || !geargrafx->GetMedia()->IsPhysicalCdRom())
    {
        Debug("Ignoring physical CD-ROM eject request because no physical CD-ROM is loaded");
        return false;
    }

    char device_id[256];
    device_id[0] = 0;

    strncpy_fit(device_id, geargrafx->GetMedia()->GetPhysicalCdRomDeviceId(), sizeof(device_id));
    Log("Ejecting physical CD-ROM: %s", device_id);

    if (!unload_physical_cdrom(NULL, 0))
        return false;

    bool ejected = CdRomDrive::Eject(device_id);
    Debug("Physical CD-ROM eject finished: %s (%s)", device_id, ejected ? "success" : "failure");

    return ejected;

    #else
    return false;
    #endif
}

void emu_audio_adpcm_clock_speed(int mode, float clock_speed)
{
    geargrafx->SetADPCMClockSpeed(mode == 0 ? 0.0f : clock_speed);
}

void emu_audio_psg_revision(int revision)
{
    geargrafx->SetPSGRevision((GG_PSG_Revision)revision);
}

void emu_audio_mute(bool mute)
{
    geargrafx->GetAudio()->Mute(mute);
}

void emu_audio_set_master_volume(float volume)
{
    geargrafx->GetAudio()->SetMasterVolume(volume);
}

void emu_audio_psg_volume(float volume)
{
    geargrafx->GetAudio()->SetPSGVolume(volume);
}

void emu_audio_adpcm_volume(float volume)
{
    geargrafx->GetAudio()->SetADPCMVolume(volume);
}

void emu_audio_cdrom_volume(float volume)
{
    geargrafx->GetAudio()->SetCDROMVolume(volume);
}

void emu_audio_reset(void)
{
    if (sound_queue_is_open())
        sound_queue_flush();
    else
        emu_audio_restart();
}

void emu_audio_restart(void)
{
    if (!host_audio_enabled)
        return;

    sound_queue_stop();
    sound_queue_start(GG_AUDIO_SAMPLE_RATE, 2, GG_AUDIO_QUEUE_SIZE, config_audio.buffer_count);
}

bool emu_is_audio_open(void)
{
    return sound_queue_is_open();
}

void emu_save_ram(const char* file_path)
{
    if (!emu_is_empty())
        geargrafx->SaveRam(file_path, true);
}

void emu_load_ram(const char* file_path)
{
    if (!emu_is_empty())
    {
        reset_mcp_audio();

        save_ram();
        gui_debug_trace_logger_reset("media_change");
        geargrafx->ResetMedia(false);
        geargrafx->LoadRam(file_path, true);
        rewind_reset();
    }
}

bool emu_save_state_slot(int index)
{
    if (emu_is_empty())
        return false;

    const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
    bool saved = geargrafx->SaveState(dir, index, true);
    if (index > 0)
        update_savestates_data();
    return saved;
}

bool emu_load_state_slot(int index)
{
    if (emu_is_empty() || emu_turbolink_is_active())
        return false;

    const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
    GG_SaveState_Header header = {};
    if (index == 0 && !geargrafx->GetSaveStateHeader(index, dir, &header))
        return false;

    if (!geargrafx->LoadState(dir, index))
        return false;

    if (index == 0 && emu_is_paused() && header.screenshot_size > 0)
    {
        GG_Runtime_Info runtime;
        geargrafx->GetRuntimeInfo(runtime);
        if (header.screenshot_width == runtime.screen_width && header.screenshot_height == runtime.screen_height &&
            header.screenshot_size == (u32)(runtime.screen_width * runtime.screen_height * 4))
        {
            GG_SaveState_Screenshot screenshot = {};
            screenshot.data = emu_frame_buffer;
            screenshot.size = header.screenshot_size;
            geargrafx->GetSaveStateScreenshot(index, dir, &screenshot);
        }
    }

    emu_debug_state_restored();
    events_sync_input();
    emu_reset_load_ffwd();
    rewind_reset();
    return true;
}

bool emu_save_state_file(const char* file_path)
{
    if (emu_is_empty())
        return false;

    return geargrafx->SaveState(file_path, -1, true);
}

bool emu_load_state_file(const char* file_path)
{
    if (emu_is_empty() || emu_turbolink_is_active())
        return false;

    if (!geargrafx->LoadState(file_path))
        return false;

    emu_debug_state_restored();
    events_sync_input();
    emu_reset_load_ffwd();
    rewind_reset();
    return true;
}

void update_savestates_data(void)
{
    emu_savestates_generation++;

    for (int i = 0; i < 5; i++)
    {
        emu_savestates[i].rom_name[0] = 0;
        SafeDeleteArray(emu_savestates_screenshots[i].data);
        emu_savestates_screenshots[i].size = 0;
    }

    if (emu_is_empty())
        return;

    for (int i = 0; i < 5; i++)
    {
        const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());

        if (!geargrafx->GetSaveStateHeader(i + 1, dir, &emu_savestates[i]))
            continue;

        size_t screenshot_expected_size = (size_t)emu_savestates[i].screenshot_width *
            emu_savestates[i].screenshot_height * 4;

        if ((emu_savestates[i].screenshot_size > 0) && (emu_savestates[i].screenshot_size == screenshot_expected_size) &&
            (emu_savestates[i].screenshot_size <= 0x4000000))
        {
            emu_savestates_screenshots[i].data = new u8[emu_savestates[i].screenshot_size];
            emu_savestates_screenshots[i].size = emu_savestates[i].screenshot_size;
            bool loaded = geargrafx->GetSaveStateScreenshot(i + 1, dir, &emu_savestates_screenshots[i]);
            size_t expected_size = (size_t)emu_savestates_screenshots[i].width * emu_savestates_screenshots[i].height * 4;

            if (!loaded || (emu_savestates_screenshots[i].size != expected_size))
                SafeDeleteArray(emu_savestates_screenshots[i].data);
        }
    }
}


bool emu_add_cheat(const char* cheat)
{
    if (emu_is_media_loading())
        return false;

    return geargrafx->SetCheat(cheat);
}

void emu_clear_cheats(void)
{
    if (emu_is_media_loading())
        return;

    geargrafx->ClearCheats();
}

void emu_get_runtime(GG_Runtime_Info& runtime)
{
    geargrafx->GetRuntimeInfo(runtime);
}

double emu_get_frame_rate(void)
{
    if (!IsValidPointer(geargrafx))
        return 60.0;

    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);
    return runtime.fps;
}

void emu_get_info(char* info, int buffer_size)
{
    if (!emu_is_empty())
    {
        Media* media = geargrafx->GetMedia();
        GG_Runtime_Info runtime;
        geargrafx->GetRuntimeInfo(runtime);

        const char* filename = media->GetFileName();
        u32 crc = media->GetCRC();
        int rom_size = media->GetROMSize();
        const char* is_in_database = media->IsInGameDatabase() ? "YES" : "NO";
        const char* is_sgx = media->IsSGX() ? "YES" : "NO";
        const char* is_cdrom = media->IsCDROM() ? "YES" : "NO";

        snprintf(info, buffer_size, "File Name: %s\nCRC: %08X\nInternal DB: %s\nROM Size: %d bytes, %d KB\nSuperGrafx: %s\nCD-ROM: %s\nScreen Resolution: %dx%d", filename, crc, is_in_database, rom_size, rom_size / 1024, is_sgx, is_cdrom, runtime.screen_width, runtime.screen_height);
    }
    else
    {
        snprintf(info, buffer_size, "There is no ROM loaded!");
    }
}

GeargrafxCore* emu_get_core(void)
{
    return geargrafx;
}

void emu_debug_state_restored(void)
{
    reset_mcp_audio();

    emu_get_core()->GetHuC6280()->ResetDebuggerExecutionState();
    emu_debug_command = Debug_Command_None;
    emu_debug_step_frames_pending = 0;
    emu_debug_pc_changed = true;
}

void emu_debug_step_over(void)
{
    emu_debug_step_frames_pending = 0;
    HuC6280* processor = emu_get_core()->GetHuC6280();
    HuC6280::HuC6280_State* proc_state = processor->GetState();
    Memory* memory = emu_get_core()->GetMemory();
    u16 pc = proc_state->PC->GetValue();
    GG_Disassembler_Record* record = memory->GetDisassemblerRecord(proc_state->PC->GetValue());

    if (IsValidPointer(record) && record->subroutine)
    {
        u16 return_address = pc + record->size;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
        emu_debug_command = Debug_Command_Step;

    geargrafx->Pause(false);
}

void emu_debug_step_into(void)
{
    emu_debug_step_frames_pending = 0;
    geargrafx->Pause(false);
    emu_debug_command = Debug_Command_Step;
}

void emu_debug_step_out(void)
{
    emu_debug_step_frames_pending = 0;
    HuC6280* processor = emu_get_core()->GetHuC6280();
    std::stack<HuC6280::GG_CallStackEntry>* call_stack = processor->GetDisassemblerCallStack();

    if (call_stack->size() > 0)
    {
        HuC6280::GG_CallStackEntry entry = call_stack->top();
        u16 return_address = entry.back;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
        emu_debug_command = Debug_Command_Step;

    geargrafx->Pause(false);
}

void emu_debug_step_frame(void)
{
    emu_debug_step_frames(1);
}

void emu_debug_step_frames(int frames)
{
    if (frames < 1)
        frames = 1;

    geargrafx->Pause(false);
    geargrafx->GetHuC6280()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending += frames;
    emu_debug_command = Debug_Command_StepFrame;
}

void emu_debug_break(void)
{
    geargrafx->Pause(false);
    geargrafx->GetHuC6280()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending = 0;
    if (emu_debug_command == Debug_Command_Continue || emu_debug_command == Debug_Command_StepFrame)
    {
        emu_debug_command = Debug_Command_Step;
    }
}

void emu_debug_continue(void)
{
    geargrafx->Pause(false);
    emu_debug_step_frames_pending = 0;
    emu_debug_command = Debug_Command_Continue;
}

void emu_debug_enable(void)
{
    if (config_debug.debug)
        return;

    config_debug.debug = true;
    emu_debug_step_frames_pending = 0;
    emu_set_overscan(config_debug.overscan);
    emu_set_scanline_start_end(config_debug.scanline_start, config_debug.scanline_end);

    if (emu_is_paused())
    {
        geargrafx->Pause(false);
        emu_debug_command = Debug_Command_None;
    }
    else
        emu_debug_command = Debug_Command_Continue;
}

void emu_debug_cancel_step(void)
{
    geargrafx->GetHuC6280()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending = 0;

    if (emu_debug_command != Debug_Command_Continue)
        emu_debug_command = Debug_Command_None;
}

void emu_debug_override_start(bool paused)
{
    debug_start_override = true;
    debug_start_override_paused = paused;
}

void emu_debug_clear_start_override(void)
{
    debug_start_override = false;
}

bool emu_get_start_paused(void)
{
    return debug_start_override ? debug_start_override_paused : config_emulator.start_paused;
}

static void set_debug_start_state(void)
{
    bool paused = emu_get_start_paused();

    emu_debug_command = (config_debug.debug && !paused) ? Debug_Command_Continue : Debug_Command_None;
    emu_debug_step_frames_pending = 0;
}

void emu_set_disassembler_syntax(int syntax)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    if (IsValidPointer(geargrafx))
        geargrafx->GetHuC6280()->SetDisassemblerSyntax((GG_Disassembler_Syntax)syntax);
#else
    UNUSED(syntax);
#endif
}

void emu_set_palette(int palette)
{
    geargrafx->GetHuC6260()->SetPalette(palette);
}

void emu_set_custom_palette(const u8* data, int count)
{
    geargrafx->GetHuC6260()->SetCustomPalette(data, count);
}

void emu_set_black_and_white(bool enabled)
{
    geargrafx->GetHuC6260()->SetBlackAndWhiteEnabled(enabled);
}

void emu_video_no_sprite_limit(bool enabled)
{
    geargrafx->GetHuC6270_1()->SetNoSpriteLimit(enabled);
    geargrafx->GetHuC6270_2()->SetNoSpriteLimit(enabled);
}

void emu_set_safe_vdc_defaults(bool enabled)
{
    geargrafx->GetHuC6270_1()->SetSafeDefaults(enabled);
    geargrafx->GetHuC6270_2()->SetSafeDefaults(enabled);
}

void emu_set_overscan(int overscan)
{
    geargrafx->GetHuC6260()->SetOverscan(overscan);
}

void emu_set_scanline_start_end(int start, int end)
{
    geargrafx->GetHuC6260()->SetScanlineStart(start);
    geargrafx->GetHuC6260()->SetScanlineEnd(end);
}

void emu_set_laseractive_scanlines(int mode, int start, int end)
{
    if (mode == 0)
    {
        start = HUC6260_LASERACTIVE_SCANLINE_START;
        end = HUC6260_LASERACTIVE_SCANLINE_END;
    }
    else if (mode == 1)
    {
        start = 0;
        end = HUC6260_LINES - 1;
    }
    geargrafx->GetHuC6260()->SetLaserActiveScanlines(start, end);
}

void emu_set_laseractive_pixels(int mode, int start, int end)
{
    if (mode == 0)
    {
        start = HUC6260_LASERACTIVE_PIXEL_START;
        end = HUC6260_LASERACTIVE_PIXEL_END;
    }
    else if (mode == 1)
    {
        start = 0;
        end = HUC6260_LASERACTIVE_PIXEL_WIDTH - 1;
    }

    geargrafx->GetHuC6260()->SetLaserActivePixels(start, end);
}

void emu_set_lowpass_filter(bool enabled, float intensity, float cutoff_mhz, bool speed_5_36, bool speed_7_16, bool speed_10_8)
{
    geargrafx->GetHuC6260()->SetLowPassFilter(enabled, intensity, cutoff_mhz, speed_5_36, speed_7_16, speed_10_8);
}

const config_ResetValues& emu_get_reset_values(void)
{
    return reset_values;
}

void emu_set_reset_values(const config_ResetValues& values)
{
    reset_values = values;
    geargrafx->GetMemory()->SetResetValues(get_reset_value(values.mpr), get_reset_value(values.ram),
        get_reset_value(values.card_ram), get_reset_value(values.arcade_card));
    geargrafx->GetHuC6260()->SetResetValue(get_reset_value(values.color_table));
    geargrafx->GetHuC6260()->SetDotPhase(values.dot_phase - 1);
    geargrafx->GetHuC6260()->SetStartLine(values.start_line - 1);
    geargrafx->GetHuC6280()->SetResetValue(get_reset_value(values.registers));
    geargrafx->GetHuC6280()->SetTimerPhase(values.timer_phase - 1);
    geargrafx->GetScsiController()->SetResetValue(values.scsi_read_delay == 1 ? 0 : -1);
}

void emu_set_console_type(GG_Console_Type console_type)
{
    geargrafx->GetMedia()->SetConsoleType(console_type);
}

void emu_set_cpu_overclock(int percent)
{
    geargrafx->GetHuC6280()->SetOverclock(percent);
}

void emu_set_cdrom_type(GG_CDROM_Type cdrom_type)
{
    geargrafx->GetMedia()->SetCDROMType(cdrom_type);
}

void emu_set_cdrom_speed(int speed_index)
{
    static const int speeds[] = { 1, 2, 3, 4, 6 };
    geargrafx->GetScsiController()->SetReadSpeed(speeds[CLAMP(speed_index, 0, 4)]);
}

void emu_set_preload_cdrom(bool enabled)
{
    geargrafx->GetMedia()->PreloadCdRom(enabled);
}

void emu_set_ffwd_loads(bool enabled)
{
    ffwd_loads = enabled;
    emu_reset_load_ffwd();
}

void emu_reset_load_ffwd(void)
{
    load_ffwd = false;

    if (IsValidPointer(geargrafx))
        geargrafx->ResetLoadDetection();
}

void emu_update_load_ffwd(void)
{
    bool active = emu_is_load_ffwd();
    load_ffwd = ffwd_loads && geargrafx->UpdateLoadDetection();

    if (active && !load_ffwd && !config_emulator.ffwd)
        emu_audio_reset();
}

bool emu_is_load_ffwd(void)
{
    return load_ffwd && !config_debug.debug && !rewind_is_active() && !emu_is_paused() && !emu_turbolink_is_active();
}

bool emu_is_ffwd(void)
{
    return config_emulator.ffwd || emu_is_load_ffwd();
}

void emu_set_backup_ram(bool enabled)
{
    geargrafx->GetMedia()->ForceBackupRAM(enabled);
}

void emu_set_turbo_tap(bool enabled)
{
    if (emu_turbolink_is_active() && enabled)
        return;

    geargrafx->GetInput()->EnableTurboTap(enabled);
}

void emu_set_mb128_mode(GG_MB128_Mode mode)
{
    if (emu_turbolink_is_active() && mode != GG_MB128_DISABLED)
        return;

    bool was_connected = geargrafx->GetInput()->GetMB128()->IsConnected();

    geargrafx->EnableMB128(mode);

    bool is_connected = geargrafx->GetInput()->GetMB128()->IsConnected();

    if (is_connected && !was_connected)
        load_mb128();
    else if (!is_connected && was_connected)
        save_mb128();
}

void emu_set_pad_type(GG_Controllers controller, GG_Controller_Type type)
{
    if (emu_turbolink_is_active() && type != GG_CONTROLLER_STANDARD)
        return;

    geargrafx->GetInput()->SetControllerType(controller, type);
}

GG_Controller_Type emu_get_pad_type(GG_Controllers controller)
{
    return geargrafx->GetInput()->GetControllerType(controller);
}

void emu_set_avenue_pad_3_button(GG_Controllers controller, GG_Keys button)
{
    geargrafx->GetInput()->SetAvenuePad3Button(controller, button);
}

void emu_set_mouse_delta(int x, int y)
{
    geargrafx->GetInput()->SetMouseDelta(x, y);
}

void emu_set_turbo(GG_Controllers controller, GG_Keys button, bool enabled)
{
    geargrafx->GetInput()->EnableTurbo(controller, button, enabled);
}

void emu_set_turbo_speed(GG_Controllers controller, GG_Keys button, u8 speed)
{
    geargrafx->GetInput()->SetTurboSpeed(controller, button, speed);
}

bool emu_save_screenshot(const char* file_path)
{
    if (!geargrafx->GetMedia()->IsReady())
        return false;

    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);

    if (!stbi_write_png(file_path, runtime.screen_width, runtime.screen_height, 4, emu_frame_buffer,
        runtime.screen_width * 4))
        return false;

    Log("Screenshot saved to %s", file_path);
    return true;
}

int emu_get_screenshot_png(unsigned char** out_buffer)
{
    if (!geargrafx->GetMedia()->IsReady())
        return 0;

    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);

    int stride = runtime.screen_width * 4;
    int len = 0;

    *out_buffer = stbi_write_png_to_mem(emu_frame_buffer, stride, 
                                         runtime.screen_width, runtime.screen_height, 
                                         4, &len);

    return len;
}

int emu_get_sprite_png(int vdc, int sprite_index, bool checkerboard, unsigned char** out_buffer)
{
    if (!geargrafx->GetMedia()->IsReady())
        return 0;

    if (vdc < 0 || vdc > 1 || sprite_index < 0 || sprite_index > 63)
        return 0;

    update_debug_sprites();

    int width = emu_debug_sprite_widths[vdc][sprite_index];
    int height = emu_debug_sprite_heights[vdc][sprite_index];
    u8* buffer = emu_debug_sprite_buffers[vdc][sprite_index];

    if (!buffer || width == 0 || height == 0)
        return 0;

    u8 checker_buffer[HUC6270_MAX_SPRITE_WIDTH * HUC6270_MAX_SPRITE_HEIGHT * 4];

    if (checkerboard)
    {
        draw_sprite_checkerboard(buffer, checker_buffer, width, height);
        buffer = checker_buffer;
    }

    int len = 0;
    *out_buffer = stbi_write_png_to_mem(buffer, width * 4, width, height, 4, &len);

    return len;
}

bool emu_save_sprite(const char* file_path, int vdc, int index, bool checkerboard)
{
    if (!geargrafx->GetMedia()->IsReady())
        return false;

    update_debug_sprites();

    int width = emu_debug_sprite_widths[vdc][index];
    int height = emu_debug_sprite_heights[vdc][index];
    u8* buffer = emu_debug_sprite_buffers[vdc][index];
    u8 checker_buffer[HUC6270_MAX_SPRITE_WIDTH * HUC6270_MAX_SPRITE_HEIGHT * 4];

    if (checkerboard)
    {
        draw_sprite_checkerboard(buffer, checker_buffer, width, height);
        buffer = checker_buffer;
    }

    if (!stbi_write_png(file_path, width, height, 4, buffer, width * 4))
        return false;

    Log("Sprite saved to %s", file_path);
    return true;
}

bool emu_save_background(const char* file_path, int vdc)
{
    if (!geargrafx->GetMedia()->IsReady())
        return false;

    update_debug_background();

    int width = emu_debug_background_buffer_width[vdc];
    int height = emu_debug_background_buffer_height[vdc];
    u8* buffer = emu_debug_background_buffer[vdc];

    if (!stbi_write_png(file_path, width, height, 4, buffer, width * 4))
        return false;

    Log("Background saved to %s", file_path);
    return true;
}

bool emu_load_bios(const char* file_path, bool syscard)
{
    return geargrafx->LoadBios(file_path, syscard);
}

bool emu_load_pac_bios(const char* file_path, GG_LaserActive_Region region)
{
    return geargrafx->LoadPacBios(file_path, region);
}

void emu_set_laseractive_region(GG_LaserActive_Region region)
{
    geargrafx->SetLaserActiveRegion(region);
}

static void save_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.backup_ram_dir_option, config_emulator.backup_ram_path.c_str());
    geargrafx->SaveRam(dir);
}

static void load_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.backup_ram_dir_option, config_emulator.backup_ram_path.c_str());
    geargrafx->LoadRam(dir);
}

static void save_mb128(void)
{
    if (geargrafx->GetInput()->GetMB128()->IsDirty())
    {
        const char* dir = (config_emulator.mb128_dir_option == 0) ? config_root_path : config_emulator.mb128_path.c_str();
        geargrafx->SaveMB128(dir);
    }
}

static void load_mb128(void)
{
    const char* dir = (config_emulator.mb128_dir_option == 0) ? config_root_path : config_emulator.mb128_path.c_str();
    geargrafx->LoadMB128(dir);
}

static void reset_mcp_audio(void)
{
    if (emu_mcp_is_running())
        mcp_manager->GetAudio().Reset();
}

static void reset_buffers(void)
{
    reset_mcp_audio();

    emu_debug_background_buffer_width[0] = 32;
    emu_debug_background_buffer_height[0] = 32;
    emu_debug_background_buffer_width[1] = 32;
    emu_debug_background_buffer_height[1] = 32;

    for (int i = 0; i < 2048 * 256 * 4; i++)
        emu_frame_buffer[i] = 0;

    for (int i = 0; i < GG_AUDIO_BUFFER_SIZE; i++)
        audio_buffer[i] = 0;

    for (int i = 0; i < HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4; i++)
        emu_debug_background_buffer[0][i] = 0;

    for (int i = 0; i < HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4; i++)
        emu_debug_background_buffer[1][i] = 0;

    for (int i = 0; i < 2; i++)
        for (int s = 0; s < 64; s++)
        {
            for (int j = 0; j < HUC6270_MAX_SPRITE_WIDTH * HUC6270_MAX_SPRITE_HEIGHT * 4; j++)
                emu_debug_sprite_buffers[i][s][j] = 0;

            emu_debug_sprite_widths[i][s] = 16;
            emu_debug_sprite_heights[i][s] = 16;
        }

    for (int i = 0; i < 2; i++)
        for (int j = 0; j < EMU_DEBUG_SPRITE_LAYER_WIDTH * EMU_DEBUG_SPRITE_LAYER_HEIGHT * 4; j++)
            emu_debug_sprite_layer_buffer[i][j] = 0;

    int tile_buf_size = 32 * 8 * 64 * 8 * 4;
    for (int i = 0; i < tile_buf_size; i++)
        emu_debug_tiles_buffer[0][i] = 0;
    for (int i = 0; i < tile_buf_size; i++)
        emu_debug_tiles_buffer[1][i] = 0;
}

static const char* get_configurated_dir(int location, const char* path)
{
    switch ((Directory_Location)location)
    {
        default:
        case Directory_Location_Default:
            return config_root_path;
        case Directory_Location_ROM:
#if defined(GG_ENABLE_PHYSICAL_CDROM)
            if (!emu_is_empty() && geargrafx->GetMedia()->IsPhysicalCdRom())
                return config_root_path;
#endif
            return NULL;
        case Directory_Location_Custom:
            return path;
    }
}

static void init_debug(void)
{
    emu_debug_background_buffer[0] = new u8[HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4];
    for (int i = 0; i < HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4; i++)
        emu_debug_background_buffer[0][i] = 0;

    emu_debug_background_buffer[1] = new u8[HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4];
    for (int i = 0; i < HUC6270_MAX_BACKGROUND_WIDTH * HUC6270_MAX_BACKGROUND_HEIGHT * 4; i++)
        emu_debug_background_buffer[1][i] = 0;

    for (int i = 0; i < 2; i++)
        for (int s = 0; s < 64; s++)
        {
            emu_debug_sprite_buffers[i][s] = new u8[HUC6270_MAX_SPRITE_WIDTH * HUC6270_MAX_SPRITE_HEIGHT * 4];
            for (int j = 0; j < HUC6270_MAX_SPRITE_WIDTH * HUC6270_MAX_SPRITE_HEIGHT * 4; j++)
                emu_debug_sprite_buffers[i][s][j] = 0;
        }

    for (int i = 0; i < 2; i++)
    {
        emu_debug_sprite_layer_buffer[i] = new u8[EMU_DEBUG_SPRITE_LAYER_WIDTH * EMU_DEBUG_SPRITE_LAYER_HEIGHT * 4];
        for (int j = 0; j < EMU_DEBUG_SPRITE_LAYER_WIDTH * EMU_DEBUG_SPRITE_LAYER_HEIGHT * 4; j++)
            emu_debug_sprite_layer_buffer[i][j] = 0;
    }

    int tile_buf_size = 32 * 8 * 64 * 8 * 4;
    emu_debug_tiles_buffer[0] = new u8[tile_buf_size];
    for (int i = 0; i < tile_buf_size; i++)
        emu_debug_tiles_buffer[0][i] = 0;

    emu_debug_tiles_buffer[1] = new u8[tile_buf_size];
    for (int i = 0; i < tile_buf_size; i++)
        emu_debug_tiles_buffer[1][i] = 0;

    emu_debug_tiles_palette[0] = 0;
    emu_debug_tiles_palette[1] = 0;
}

static void destroy_debug(void) 
{
    SafeDeleteArray(emu_debug_background_buffer[0]);
    SafeDeleteArray(emu_debug_background_buffer[1]);

    for (int i = 0; i < 2; i++)
        for (int s = 0; s < 64; s++)
            SafeDeleteArray(emu_debug_sprite_buffers[i][s]);

    SafeDeleteArray(emu_debug_sprite_layer_buffer[0]);
    SafeDeleteArray(emu_debug_sprite_layer_buffer[1]);

    SafeDeleteArray(emu_debug_tiles_buffer[0]);
    SafeDeleteArray(emu_debug_tiles_buffer[1]);
}

static void update_debug(void)
{
    if (config_debug.show_huc6270_1_background || config_debug.show_huc6270_2_background)
        update_debug_background();
    if (config_debug.show_huc6270_1_sprites || config_debug.show_huc6270_2_sprites)
        update_debug_sprites();
    if (config_debug.show_huc6270_1_tiles || config_debug.show_huc6270_2_tiles)
        update_debug_tiles();
}

static void update_debug_background(void)
{
    bool is_sgx = geargrafx->GetMedia()->IsSGX();
    int vdc_min = 0;
    int vdc_max = is_sgx ? 1 : 0;

    for (int vdc = vdc_min; vdc <= vdc_max; vdc++)
    {
        HuC6260* huc6260 = geargrafx->GetHuC6260();
        HuC6270* huc6270 = vdc == 0 ? geargrafx->GetHuC6270_1() : geargrafx->GetHuC6270_2();
        HuC6270::HuC6270_State* huc6270_state = huc6270->GetState();
        u16* vram = huc6270->GetVRAM();
        int screen_reg = (huc6270_state->R[HUC6270_REG_MWR] >> 4) & 0x07;
        int screen_size_x = k_huc6270_screen_size_x[screen_reg];
        int screen_size_y = k_huc6270_screen_size_y[screen_reg];
        emu_debug_background_buffer_width[vdc] = screen_size_x * 8;
        emu_debug_background_buffer_height[vdc] = screen_size_y * 8;
        int bat_size = screen_size_x * screen_size_y;
        int pixels = bat_size * 8 * 8;

        for (int pixel = 0; pixel < pixels; pixel++)
        {
            int x = pixel % emu_debug_background_buffer_width[vdc];
            int y = pixel / emu_debug_background_buffer_width[vdc];

            int bat_entry_index = (x / 8) + ((y / 8) * screen_size_x);
            u16 bat_entry = vram[bat_entry_index];
            int tile_index = bat_entry & 0x07FF;
            int color_table = (bat_entry >> 12) & 0x0F;

            int tile_data = tile_index * 16;
            int tile_y =  (y % 8);
            int tile_x = (pixel % 8);

            int line_start_a = (tile_data + tile_y);
            int line_start_b = (tile_data + tile_y + 8);

            u8 byte1 = vram[line_start_a] & 0xFF;
            u8 byte2 = vram[line_start_a] >> 8;
            u8 byte3 = vram[line_start_b] & 0xFF;
            u8 byte4 = vram[line_start_b] >> 8;

            int color = ((byte1 >> (7 - tile_x)) & 0x01) | (((byte2 >> (7 - tile_x)) & 0x01) << 1) | (((byte3 >> (7 - tile_x)) & 0x01) << 2) | (((byte4 >> (7 - tile_x)) & 0x01) << 3);

            if (color == 0)
                color_table = 0;

            u16 color_value = huc6260->GetColorTable()[(color_table * 16) + color];

            // convert to 8 bit color
            int blue = (color_value & 0x07) * 255 / 7;
            int red = ((color_value >> 3) & 0x07) * 255 / 7;
            int green = ((color_value >> 6) & 0x07) * 255 / 7;

            int index = (pixel * 4);
            emu_debug_background_buffer[vdc][index + 0] = red;
            emu_debug_background_buffer[vdc][index + 1] = green;
            emu_debug_background_buffer[vdc][index + 2] = blue;
            emu_debug_background_buffer[vdc][index + 3] = 255;
        }
    }
}

static void update_debug_sprites(void)
{
    bool is_sgx = geargrafx->GetMedia()->IsSGX();
    int vdc_min = 0;
    int vdc_max = is_sgx ? 1 : 0;

    for (int vdc = vdc_min; vdc <= vdc_max; vdc++)
    {
        HuC6260* huc6260 = geargrafx->GetHuC6260();
        HuC6270* huc6270 = vdc == 0 ? geargrafx->GetHuC6270_1() : geargrafx->GetHuC6270_2();
        u16* vram = huc6270->GetVRAM();
        u16* sat = huc6270->GetSAT();
        u16* color_table = huc6260->GetColorTable();
        bool show = (vdc == 0) ? config_debug.show_huc6270_1_sprites : config_debug.show_huc6270_2_sprites;
        bool layer = show && config_debug.huc6270_sprites_only[vdc];
        u8* layer_buffer = emu_debug_sprite_layer_buffer[vdc];

        if (layer)
            memset(layer_buffer, 0, EMU_DEBUG_SPRITE_LAYER_WIDTH * EMU_DEBUG_SPRITE_LAYER_HEIGHT * 4);

        for (int i = 63; i >= 0; i--)
        {
            int sprite_offset = i << 2;
            int sprite_x = sat[sprite_offset + 1] & 0x3FF;
            int sprite_y = sat[sprite_offset] & 0x3FF;
            u16 flags = sat[sprite_offset + 3] & 0xB98F;
            bool x_flip = (flags & 0x0800);
            bool y_flip = (flags & 0x8000);
            int palette = flags & 0x0F;
            int cgx = (flags >> 8) & 0x01;
            int cgy = (flags >> 12) & 0x03;
            int width = k_huc6270_sprite_width[cgx];
            int height = k_huc6270_sprite_height[cgy];
            u16 pattern = (sat[sprite_offset + 2] >> 1) & 0x3FF;
            pattern &= k_huc6270_sprite_mask_width[cgx];
            pattern &= k_huc6270_sprite_mask_height[cgy];
            u16 sprite_address = pattern << 6;
            bool mode1 = ((huc6270->GetState()->R[HUC6270_REG_MWR] >> 2) & 0x03) == 1;
            int mode1_offset = mode1 ? (sat[sprite_offset + 2] & 1) << 5 : 0;

            emu_debug_sprite_widths[vdc][i] = width;
            emu_debug_sprite_heights[vdc][i] = height;

            for (int y = 0; y < height; y++)
            {
                int flipped_y = y_flip ? (height - 1 - y) : y;
                int tile_y = flipped_y >> 4;
                int tile_line_offset = tile_y * 2 * 64;
                int offset_y = flipped_y & 0xF;
                u16 line_start = sprite_address + tile_line_offset + offset_y;

                for (int x = 0; x < width; x++)
                {
                    int flipped_x = x_flip ? (width - 1 - x) : x;
                    int tile_x = flipped_x >> 4;
                    int tile_x_offset = tile_x * 64;
                    int line = line_start + tile_x_offset + mode1_offset;

                    bool mapped = line < HUC6270_VRAM_SIZE;
                    u16 plane1 = mapped ? vram[line + 0] : 0;
                    u16 plane2 = mapped ? vram[line + 16] : 0;
                    u16 plane3 = mapped && !mode1 ? vram[line + 32] : 0;
                    u16 plane4 = mapped && !mode1 ? vram[line + 48] : 0;

                    int pixel_x = 15 - (flipped_x & 0xF);
                    u16 pixel = ((plane1 >> pixel_x) & 0x01) | (((plane2 >> pixel_x) & 0x01) << 1) | (((plane3 >> pixel_x) & 0x01) << 2) | (((plane4 >> pixel_x) & 0x01) << 3);
                    pixel |= (palette << 4);
                    pixel |= 0x100;

                    int color = color_table[pixel & 0x1FF];
                    u8 green = ((color >> 6) & 0x07) * 255 / 7;
                    u8 red = ((color >> 3) & 0x07) * 255 / 7;
                    u8 blue = (color & 0x07) * 255 / 7;
                    u8 alpha = 255;

                    if (!(pixel & 0x0F))
                    {
                        red = 0;
                        green = 0;
                        blue = 0;
                        alpha = 0;
                    }
                    else if (layer)
                    {
                        int layer_x = sprite_x + x;
                        int layer_y = sprite_y + y;

                        if ((layer_x < EMU_DEBUG_SPRITE_LAYER_WIDTH) && (layer_y < EMU_DEBUG_SPRITE_LAYER_HEIGHT))
                        {
                            int layer_index = ((layer_y * EMU_DEBUG_SPRITE_LAYER_WIDTH) + layer_x) << 2;
                            layer_buffer[layer_index + 0] = red;
                            layer_buffer[layer_index + 1] = green;
                            layer_buffer[layer_index + 2] = blue;
                            layer_buffer[layer_index + 3] = 255;
                        }
                    }

                    int pixel_index = ((y * width) + x) << 2;
                    emu_debug_sprite_buffers[vdc][i][pixel_index + 0] = red;
                    emu_debug_sprite_buffers[vdc][i][pixel_index + 1] = green;
                    emu_debug_sprite_buffers[vdc][i][pixel_index + 2] = blue;
                    emu_debug_sprite_buffers[vdc][i][pixel_index + 3] = alpha;
                }
            }
        }
    }
}

static void draw_sprite_checkerboard(const u8* source, u8* destination, int width, int height)
{
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            int index = ((y * width) + x) << 2;

            if (source[index + 3] != 0)
            {
                memcpy(destination + index, source + index, 4);
                continue;
            }

            bool dark = (((x / EMU_DEBUG_CHECKER_SIZE) + (y / EMU_DEBUG_CHECKER_SIZE)) & 1) != 0;
            memset(destination + index, dark ? EMU_DEBUG_CHECKER_DARK : EMU_DEBUG_CHECKER_LIGHT, 3);
            destination[index + 3] = 255;
        }
    }
}

static void update_debug_tiles(void)
{
    bool is_sgx = geargrafx->GetMedia()->IsSGX();
    int vdc_min = 0;
    int vdc_max = is_sgx ? 1 : 0;

    int tiles_across = 32;
    int tile_w = 8;
    int total_tiles = 2048;
    int row_stride = tiles_across * tile_w * 4;

    for (int vdc = vdc_min; vdc <= vdc_max; vdc++)
    {
        HuC6260* huc6260 = geargrafx->GetHuC6260();
        HuC6270* huc6270 = vdc == 0 ? geargrafx->GetHuC6270_1() : geargrafx->GetHuC6270_2();
        u16* vram = huc6270->GetVRAM();
        u16* color_table_data = huc6260->GetColorTable();
        int palette = emu_debug_tiles_palette[vdc];

        for (int tile = 0; tile < total_tiles; tile++)
        {
            int tile_data = tile * 16;
            int grid_x = tile % tiles_across;
            int grid_y = tile / tiles_across;

            for (int py = 0; py < 8; py++)
            {
                int line_a = tile_data + py;
                int line_b = tile_data + py + 8;

                u8 byte1 = vram[line_a] & 0xFF;
                u8 byte2 = vram[line_a] >> 8;
                u8 byte3 = vram[line_b] & 0xFF;
                u8 byte4 = vram[line_b] >> 8;

                for (int px = 0; px < 8; px++)
                {
                    int color = ((byte1 >> (7 - px)) & 0x01) |
                                (((byte2 >> (7 - px)) & 0x01) << 1) |
                                (((byte3 >> (7 - px)) & 0x01) << 2) |
                                (((byte4 >> (7 - px)) & 0x01) << 3);

                    int color_table_index = (color == 0) ? 0 : palette;
                    u16 color_value = color_table_data[(color_table_index * 16) + color];

                    int blue = (color_value & 0x07) * 255 / 7;
                    int red = ((color_value >> 3) & 0x07) * 255 / 7;
                    int green = ((color_value >> 6) & 0x07) * 255 / 7;

                    int pixel_x = grid_x * 8 + px;
                    int pixel_y = grid_y * 8 + py;
                    int idx = (pixel_y * row_stride) + (pixel_x * 4);

                    emu_debug_tiles_buffer[vdc][idx + 0] = red;
                    emu_debug_tiles_buffer[vdc][idx + 1] = green;
                    emu_debug_tiles_buffer[vdc][idx + 2] = blue;
                    emu_debug_tiles_buffer[vdc][idx + 3] = 255;
                }
            }
        }
    }
}

bool emu_start_vgm_recording(const char* file_path)
{
    if (!geargrafx->GetMedia()->IsReady())
        return false;

    if (geargrafx->GetAudio()->IsVgmRecording())
    {
        emu_stop_vgm_recording();
    }

    // PC Engine audio chip always runs at 3.579545 MHz
    int clock_rate = 3579545;
    Media* media = geargrafx->GetMedia();
    VgmMetadata metadata;
    metadata.system_name = "NEC PC Engine / TurboGrafx-16";
    if (media->IsSGX())
        metadata.system_name = "NEC PC Engine SuperGrafx";
    else if (media->IsCDROMHardwareEnabled())
        metadata.system_name = "NEC PC Engine CD-ROM";

    metadata.game_name = media->IsInGameDatabase() ? media->GetGameDatabaseName() : media->GetFileName();
    metadata.comment = "Created with " GG_TITLE " " GG_VERSION;

    if (!geargrafx->GetAudio()->StartVgmRecording(file_path, clock_rate, metadata))
        return false;

    Log("VGM recording started: %s", file_path);
    return true;
}

void emu_stop_vgm_recording(void)
{
    if (geargrafx->GetAudio()->IsVgmRecording())
    {
        geargrafx->GetAudio()->StopVgmRecording();
        Log("VGM recording stopped");
    }
}

bool emu_is_vgm_recording(void)
{
    return geargrafx->GetAudio()->IsVgmRecording();
}

bool emu_start_video_recording(const char* file_path)
{
    if (!geargrafx->GetMedia()->IsReady())
        return false;

    if (video_recorder_is_recording() && !emu_stop_video_recording())
        return false;

    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);

    int width = 0;
    int height = 0;
    video_recording_output = ogl_renderer_get_output_size(&width, &height) && (width > 1) && (height > 1);
    emu_video_recording_frame_pending = false;

    if (video_recording_output)
    {
        width &= ~1;
        height &= ~1;
    }
    else
        get_video_recording_size(runtime, &width, &height);

    if (!video_recorder_start(file_path, width, height, emu_get_frame_rate(), GG_AUDIO_SAMPLE_RATE, (Video_Recorder_Quality)config_video.recording_quality))
        return false;

    Log("Video recording started: %s (%dx%d%s)", file_path, width, height, video_recording_output ? ", shader output" : "");
    return true;
}

bool emu_stop_video_recording(void)
{
    if (!video_recorder_is_recording())
        return false;

    ogl_renderer_flush_recording();
    if (!video_recorder_stop())
        return false;

    Log("Video recording stopped");
    return true;
}

bool emu_is_video_recording(void)
{
    return video_recorder_is_recording();
}

static void get_video_recording_size(const GG_Runtime_Info& runtime, int* width, int* height)
{
    bool laseractive = runtime.aspect_ratio > 0.0f;
    int selected_ratio = laseractive ? config_video.laseractive_ratio : (config_debug.debug ? 0 : config_video.ratio);
    float ratio = 0.0f;

    if (config_video.recording_ratio > 0)
        selected_ratio = config_video.recording_ratio - 1;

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

    *height = runtime.screen_height * config_video.recording_scale;
    *width = (int)roundf((float)*height * ratio);
    *width += *width & 1;
    *height += *height & 1;
}

void emu_mcp_set_transport(int mode, int tcp_port, const char* tcp_address)
{
    if (mcp_manager)
    mcp_manager->SetTransportMode((McpTransportMode)mode, tcp_port, tcp_address);
}

void emu_mcp_start(void)
{
    if (mcp_manager)
        mcp_manager->Start();
}

void emu_mcp_stop(void)
{
    if (mcp_manager)
        mcp_manager->Stop();
}

bool emu_mcp_is_running(void)
{
    return mcp_manager && mcp_manager->IsRunning();
}

int emu_mcp_get_transport_mode(void)
{
    return mcp_manager ? mcp_manager->GetTransportMode() : -1;
}

const char* emu_mcp_get_http_address(void)
{
    return mcp_manager ? mcp_manager->GetTcpAddress() : "";
}

int emu_mcp_get_http_port(void)
{
    return mcp_manager ? mcp_manager->GetTcpPort() : 0;
}

void emu_mcp_pump_commands(void)
{
    if (mcp_manager && mcp_manager->IsRunning())
        mcp_manager->PumpCommands(geargrafx);
}

bool emu_turbolink_connect(int session)
{
    if (!turbolink_manager || !geargrafx || session < 1 || session > 255)
        return false;

    config_emulator.ffwd = false;
    config_audio.sync = true;
    emu_audio_sync = true;
    config_input.turbo_tap = false;
    config_input.controller_type[0] = GG_CONTROLLER_STANDARD;
    rewind_reset();
    reset_rewind_timing();

    bool hardware_safe = !turbolink_hardware_suspended && loading_state.load() == Loading_State_None;

    if (hardware_safe)
    {
        turbolink_last_safe_tick = turbolink_make_tick(geargrafx->GetTurboLinkCycle(), GG_TURBOLINK_TICK_BEFORE_PORT_ACCESS);
    }

    bool started = turbolink_manager->Connect((u8)session, turbolink_last_safe_tick);

    if (started)
    {
        turbolink_peripherals_locked = true;
        if (hardware_safe)
            apply_turbolink_peripherals();
    }

    emu_turbolink_pump();
    return started;
}

void emu_turbolink_stop(void)
{
    if (turbolink_manager)
        turbolink_manager->Stop();

    if (geargrafx && turbolink_hardware_applied && !turbolink_hardware_suspended)
    {
        geargrafx->SetTurboLinkCableConnected(false);
        turbolink_hardware_applied = false;
    }

    if (!turbolink_hardware_suspended)
        restore_turbolink_peripherals();
}

void emu_turbolink_pump(void)
{
    if (!turbolink_manager || !geargrafx)
        return;

    bool hardware_safe = !turbolink_hardware_suspended && loading_state.load() == Loading_State_None;

    if (hardware_safe)
    {
        turbolink_last_safe_tick = turbolink_make_tick(geargrafx->GetTurboLinkCycle(), GG_TURBOLINK_TICK_BEFORE_PORT_ACCESS);
    }

    turbolink_manager->Pump(turbolink_last_safe_tick);

    if (!hardware_safe)
        return;

    bool emulation_running = !emu_is_empty() && !geargrafx->IsPaused() &&
        (!config_debug.debug || emu_debug_command != Debug_Command_None);
    bool hardware_ready = turbolink_manager->IsActive() && emulation_running;

    if (hardware_ready && !turbolink_manager->IsHardwareReady())
    {
        apply_turbolink_peripherals();
        GG_TurboLink_Drive drive = geargrafx->GetTurboLinkDrive();
        turbolink_manager->SetHardwareReady(true, turbolink_last_safe_tick, drive.drive_mask, drive.value_mask);
    }
    else if (!hardware_ready && turbolink_manager->IsHardwareReady())
    {
        turbolink_manager->SetHardwareReady(false, turbolink_last_safe_tick);
    }

    bool local_attachment_changed = turbolink_manager->ConsumeLocalAttachmentChanged();
    bool remote_identity_changed = turbolink_manager->ConsumeRemoteIdentityChanged();

    if (local_attachment_changed && turbolink_hardware_applied)
    {
        geargrafx->SetTurboLinkCableConnected(false);
        turbolink_hardware_applied = false;
    }

    bool apply_hardware = turbolink_manager->IsHardwareReady();

    if (apply_hardware != turbolink_hardware_applied)
    {
        geargrafx->SetTurboLinkCableConnected(apply_hardware);
        turbolink_hardware_applied = apply_hardware;
    }
    else if (remote_identity_changed && turbolink_hardware_applied)
    {
        geargrafx->InvalidateTurboLinkSample();
    }

    if (!turbolink_manager->IsActive())
    {
        if (turbolink_hardware_applied)
        {
            geargrafx->SetTurboLinkCableConnected(false);
            turbolink_hardware_applied = false;
        }
        restore_turbolink_peripherals();
    }
}

bool emu_turbolink_is_active(void)
{
    return turbolink_manager && turbolink_manager->IsActive();
}

bool emu_turbolink_is_core_suspended(void)
{
    return turbolink_hardware_suspended;
}

bool emu_turbolink_is_cable_connected(void)
{
    return turbolink_manager && turbolink_manager->IsCableConnected();
}

TurboLinkStatus emu_turbolink_get_status(void)
{
    if (turbolink_manager)
        return turbolink_manager->GetStatus();

    TurboLinkStatus status = {};
    status.mode = TurboLinkModeDisabled;
    status.last_sampled_lines = GG_TURBOLINK_LINE_MASK;
    return status;
}

void emu_turbolink_reset_metrics(void)
{
    if (turbolink_manager)
        turbolink_manager->ResetMetrics();
}

void emu_turbolink_set_normal_barrier_stall_us(u32 stall_us)
{
    if (turbolink_manager)
        turbolink_manager->SetNormalBarrierStallUs(stall_us);
}

static void turbolink_publish_callback(u64 tick, u8 drive_mask, u8 value_mask, void* user_data)
{
    TurboLinkManager* manager = (TurboLinkManager*)user_data;
    if (manager)
        manager->PublishDrive(tick, drive_mask, value_mask);
}

static u8 turbolink_sample_callback(u64 tick, void* user_data)
{
    TurboLinkManager* manager = (TurboLinkManager*)user_data;
    return manager ? manager->SampleLines(tick) : GG_TURBOLINK_LINE_MASK;
}

static void turbolink_sync_callback(u64 tick, bool exact, void* user_data)
{
    TurboLinkManager* manager = (TurboLinkManager*)user_data;
    if (manager)
        manager->Synchronize(tick, exact);
}

static void suspend_turbolink_hardware_for_media_load(void)
{
    if (turbolink_hardware_suspended || !turbolink_manager || !geargrafx || !turbolink_manager->IsActive())
    {
        return;
    }

    turbolink_last_safe_tick = turbolink_make_tick(geargrafx->GetTurboLinkCycle(), GG_TURBOLINK_TICK_BEFORE_PORT_ACCESS);
    turbolink_manager->SetHardwareReady(false, turbolink_last_safe_tick);

    if (turbolink_hardware_applied)
    {
        geargrafx->SetTurboLinkCableConnected(false);
        turbolink_hardware_applied = false;
    }

    turbolink_hardware_suspended = true;
}

static void resume_turbolink_hardware_after_media_load(void)
{
    if (!turbolink_hardware_suspended || !turbolink_manager || !geargrafx)
        return;

    turbolink_hardware_suspended = false;

    if (!turbolink_manager->IsActive())
        restore_turbolink_peripherals();
}

static void apply_turbolink_peripherals(void)
{
    if (!geargrafx)
        return;

    emu_set_turbo_tap(false);
    emu_set_pad_type(GG_CONTROLLER_1, GG_CONTROLLER_STANDARD);
    emu_set_mb128_mode(GG_MB128_DISABLED);
    turbolink_peripherals_locked = true;
}

static void restore_turbolink_peripherals(void)
{
    if (!geargrafx || !turbolink_peripherals_locked)
        return;

    turbolink_peripherals_locked = false;
    emu_set_mb128_mode((GG_MB128_Mode)config_emulator.mb128_mode);
}
