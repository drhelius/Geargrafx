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

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <string>
#include <vector>
#include "libretro.h"
#include "geargrafx.h"
#include "media_file.h"
#include "libretro_core_options.h"
#include "libretro_vfs_file.h"
#include "mmi_archive.h"

#ifdef _WIN32
static const char slash = '\\';
#else
static const char slash = '/';
#endif

#define RETRO_DEVICE_PCE_PAD            RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 0)
#define RETRO_DEVICE_PCE_AVENUE_PAD_3   RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 1)
#define RETRO_DEVICE_PCE_AVENUE_PAD_6   RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 2)
#define RETRO_DEVICE_PCE_MOUSE          RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_MOUSE, 0)

#define MAX_PADS GG_MAX_GAMEPADS
#define MAX_BUTTONS 14

#define MAX_SCREEN_WIDTH 1176
#define MAX_SCREEN_HEIGHT 263

#define MAX_MEMORY_DESCRIPTORS 8
#define FFWD_MESSAGE_FRAMES 120

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;

static struct retro_log_callback logging;
retro_log_printf_t log_cb;

static char retro_system_directory[4096];
static char retro_save_directory[4096];
static char retro_game_path[4096];
static unsigned initial_mmi_image_index = 0;
static char initial_mmi_image_path[4096] = {};

static s16 audio_buf[GG_AUDIO_BUFFER_SIZE];
static int audio_sample_count = 0;

static int current_screen_width = 0;
static int current_screen_height = 0;
static int current_width_scale = 1;
static float current_aspect_ratio = 0.0f;
static float aspect_ratio = 0.0f;
static float laseractive_aspect_ratio = 4.0f / 3.0f;
static int laseractive_scanline_mode = 0;
static double current_fps = 0.0;

static bool allow_up_down = false;
static bool allow_soft_reset = false;
static int cdrom_bios = 3;
static bool deterministic_netplay = false;
static bool lowpass_filter = false;
static float lowpass_intensity = 1.0f;
static float lowpass_cutoff_mhz = 5.0f;
static bool lowpass_speed_536 = false;
static bool lowpass_speed_716 = true;
static bool lowpass_speed_108 = true;

static bool turbo_toggle_hotkey = false;
static bool ffwd_loads = false;
static bool ffwd_notification = true;
static bool ffwd_override_supported = false;
static bool ffwd_override_active = false;
static int ffwd_message_frames = FFWD_MESSAGE_FRAMES;
static int mouse_sensitivity = 5;
static bool libretro_supports_bitmasks = false;
static bool save_ram_check_pending = false;
static bool save_ram_exposed = false;
static GG_Keys avenue_pad_3_button = GG_KEY_NONE;
static int joypad_current[MAX_PADS][MAX_BUTTONS];
static int joypad_old[MAX_PADS][MAX_BUTTONS];

struct MouseState
{
    int delta_x;
    int delta_y;
    float remainder_x;
    float remainder_y;
    int button_i;
    int button_ii;
    int button_select;
    int button_run;
    bool delta_applied;
};

static MouseState mouse_current[MAX_PADS];
static unsigned input_device[MAX_PADS] = {
    RETRO_DEVICE_PCE_PAD,
    RETRO_DEVICE_PCE_PAD,
    RETRO_DEVICE_PCE_PAD,
    RETRO_DEVICE_PCE_PAD,
    RETRO_DEVICE_PCE_PAD
};

static GG_Keys keymap[MAX_BUTTONS] = {
    GG_KEY_UP,
    GG_KEY_DOWN,
    GG_KEY_LEFT,
    GG_KEY_RIGHT,
    GG_KEY_I,
    GG_KEY_II,
    GG_KEY_SELECT,
    GG_KEY_RUN,
    GG_KEY_III,
    GG_KEY_IV,
    GG_KEY_V,
    GG_KEY_VI
};

static GeargrafxCore* core;
static GG_Runtime_Info runtime_info;
static u8* frame_buffer;
static const retro_vfs_interface* vfs_interface = NULL;
static std::vector<std::string> libretro_cheats;

static void load_bios(void);
static bool load_pac_bios_file(const char* path, GG_LaserActive_Region region);
static void load_pac_bios(void);
static void save_mb128(void);
static void load_mb128(void);
static void set_controller_info(void);
static int get_mouse_port(void);
static void clear_input_state(void);
static void restore_input_state(void);
static void reset_controller_devices(void);
static void apply_controller_device(unsigned port, unsigned device, bool log_device);
static void release_controller_input(unsigned port);
static void poll_input(void);
static void apply_input(void);
static void set_memory_maps(void);
static void apply_cheats(void);
static void clear_cheats(void);
static bool categories_supported = false;
static bool adpcm_clock_speed_visible = true;
static bool update_core_options_display(void);
static void check_variables(void);
static void update_load_ffwd(bool visible);
static void set_ffwd_override(bool enabled);
static bool is_normal_state_load(void);
static float get_aspect_ratio(void);
static bool path_has_extension(const char* path, const char* extension);
static bool path_is_cdrom_uri(const char* path);
static bool path_is_cd_content(const char* path);
static bool disk_set_eject_state(bool ejected);
static bool disk_get_eject_state(void);
static unsigned disk_get_image_index(void);
static bool disk_set_image_index(unsigned index);
static unsigned disk_get_num_images(void);
static bool disk_replace_image_index(unsigned index, const struct retro_game_info* info);
static bool disk_add_image_index(void);
static bool disk_set_initial_image(unsigned index, const char* path);
static bool disk_get_image_path(unsigned index, char* path, size_t length);
static bool disk_get_image_label(unsigned index, char* label, size_t length);

static void fallback_log(enum retro_log_level level, const char *fmt, ...)
{
    (void)level;
    va_list va;
    va_start(va, fmt);
    vfprintf(stderr, fmt, va);
    va_end(va);
}

static int IsButtonPressed(int joypad_bits, int button)
{
    return (joypad_bits & (1 << button)) ? 1 : 0;
}

static bool IsJoypadDevice(unsigned device)
{
    return ((device == RETRO_DEVICE_JOYPAD) || (device == RETRO_DEVICE_PCE_PAD) ||
            (device == RETRO_DEVICE_PCE_AVENUE_PAD_3) || (device == RETRO_DEVICE_PCE_AVENUE_PAD_6));
}

static GG_Keys get_avenue_pad_3_button(void)
{
    if (avenue_pad_3_button != GG_KEY_NONE)
        return avenue_pad_3_button;

    if (core)
        return core->GetMedia()->GetAvenuePad3Button();

    return GG_KEY_RUN;
}

unsigned retro_api_version(void)
{
    return RETRO_API_VERSION;
}

void retro_set_audio_sample(retro_audio_sample_t cb)
{
    (void)cb;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb)
{
    audio_batch_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb)
{
    input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb)
{
    input_state_cb = cb;
}

void retro_set_video_refresh(retro_video_refresh_t cb)
{
    video_cb = cb;
}

void retro_set_environment(retro_environment_t cb)
{
    environ_cb = cb;

    static const struct retro_system_content_info_override content_overrides[] = {
        {
            "pce|sgx|hes",  // extensions
            false,          // need_fullpath
            false           // persistent_data
        },
        { NULL, false, false }
    };

    environ_cb(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, (void*)content_overrides);

    static const struct retro_disk_control_ext_callback disk_control = {
        disk_set_eject_state,
        disk_get_eject_state,
        disk_get_image_index,
        disk_set_image_index,
        disk_get_num_images,
        disk_replace_image_index,
        disk_add_image_index,
        disk_set_initial_image,
        disk_get_image_path,
        disk_get_image_label
    };

    if (!environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE, (void*)&disk_control))
    {
        static const struct retro_disk_control_callback disk_control_basic = {
            disk_set_eject_state,
            disk_get_eject_state,
            disk_get_image_index,
            disk_set_image_index,
            disk_get_num_images,
            disk_replace_image_index,
            disk_add_image_index
        };
        environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, (void*)&disk_control_basic);
    }

    set_controller_info();
    libretro_set_core_options(environ_cb, &categories_supported);

    adpcm_clock_speed_visible = true;
    struct retro_core_options_update_display_callback display_callback = { update_core_options_display };
    environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK, &display_callback);
    update_core_options_display();

    ffwd_override_supported = environ_cb(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, NULL);

    if (!ffwd_override_supported)
    {
        struct retro_core_option_display display = { "geargrafx_cdrom_fast_forward", false };
        environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
        display.key = "geargrafx_cdrom_fast_forward_notification";
        environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
    }
}

void retro_init(void)
{
    struct retro_vfs_interface_info vfs_interface_info = { };
    vfs_interface_info.required_interface_version = 1;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &vfs_interface_info) && vfs_interface_info.iface)
        vfs_interface = vfs_interface_info.iface;
    else
        vfs_interface = NULL;

    MediaFile::SetVfsInterface(vfs_interface, vfs_interface_info.required_interface_version);

    if (environ_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging))
        log_cb = logging.log;
    else
        log_cb = fallback_log;

    const char *dir = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &dir) && dir)
        snprintf(retro_system_directory, sizeof(retro_system_directory), "%s", dir);
    else
        snprintf(retro_system_directory, sizeof(retro_system_directory), "%s", ".");

    dir = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &dir) && dir)
        snprintf(retro_save_directory, sizeof(retro_save_directory), "%s", dir);
    else
        snprintf(retro_save_directory, sizeof(retro_save_directory), "%s", ".");

    log_cb(RETRO_LOG_INFO, "%s (%s) libretro\n", GG_TITLE, GG_VERSION);

    core = new GeargrafxCore();
    core->Init(apply_input, GG_PIXEL_RGB565);
    core->GetRuntimeInfo(runtime_info);

    frame_buffer = new u8[2048 * 512 * 2];

    clear_input_state();

    for (int i = 0; i < MAX_PADS; i++)
        apply_controller_device(i, input_device[i], false);

    libretro_supports_bitmasks = environ_cb(RETRO_ENVIRONMENT_GET_INPUT_BITMASKS, NULL);
}

void retro_deinit(void)
{
    SafeDeleteArray(frame_buffer);
    SafeDelete(core);
    vfs_interface = NULL;
    MediaFile::SetVfsInterface(NULL);

    audio_sample_count = 0;
    current_screen_width = 0;
    current_screen_height = 0;
    current_width_scale = 1;
    current_aspect_ratio = 0.0f;
    aspect_ratio = 0.0f;
    laseractive_aspect_ratio = 4.0f / 3.0f;
    laseractive_scanline_mode = 0;
    initial_mmi_image_index = 0;
    initial_mmi_image_path[0] = 0;
    current_fps = 0.0;
    libretro_supports_bitmasks = false;
    avenue_pad_3_button = GG_KEY_NONE;
    ffwd_loads = false;
    ffwd_notification = true;
    ffwd_override_active = false;
    ffwd_message_frames = FFWD_MESSAGE_FRAMES;

    reset_controller_devices();
    clear_input_state();
}

void retro_reset(void)
{
    log_cb(RETRO_LOG_DEBUG, "Resetting...\n");

    check_variables();
    if (core->GetMedia()->IsCDROM())
        load_bios();
    core->ResetMedia(true);
    set_memory_maps();
}

void retro_set_controller_port_device(unsigned port, unsigned device)
{
    if (port >= MAX_PADS)
    {
        if (log_cb)
            log_cb(RETRO_LOG_DEBUG, "retro_set_controller_port_device invalid port number: %u\n", port);
        return;
    }

    if ((port != 0) && (device == RETRO_DEVICE_PCE_MOUSE))
    {
        if (log_cb)
            log_cb(RETRO_LOG_WARN, "Mouse is only supported on port 1. Using a standard PCE pad on port %u.\n", port + 1);
        device = RETRO_DEVICE_PCE_PAD;
    }

    if ((input_device[port] != device) && core)
        release_controller_input(port);

    input_device[port] = device;

    apply_controller_device(port, device, true);
}

void retro_get_system_info(struct retro_system_info *info)
{
    memset(info, 0, sizeof(*info));
    info->library_name     = GG_TITLE;
    info->library_version  = GG_VERSION;
    info->need_fullpath    = true;
    info->valid_extensions = "pce|sgx|hes|cue|chd|mmi";
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
    core->GetRuntimeInfo(runtime_info);
    current_fps = runtime_info.fps;

    info->geometry.base_width   = runtime_info.screen_width;
    info->geometry.base_height  = runtime_info.screen_height;
    info->geometry.max_width    = MAX_SCREEN_WIDTH;
    info->geometry.max_height   = MAX_SCREEN_HEIGHT;
    info->geometry.aspect_ratio = get_aspect_ratio();
    info->timing.fps            = current_fps;
    info->timing.sample_rate    = 44100.0;
}

void retro_run(void)
{
    bool core_options_updated = false;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &core_options_updated) && core_options_updated)
        check_variables();

    poll_input();
    apply_input();

    bool visible = true;
    int av_enable = 0;

    if (environ_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &av_enable))
        visible = (av_enable & 1) != 0;

    audio_sample_count = 0;
    core->RunToVBlank(frame_buffer, audio_buf, &audio_sample_count);
    update_load_ffwd(visible);

    if (save_ram_check_pending || !save_ram_exposed)
    {
        save_ram_check_pending = false;
        save_ram_exposed = core->GetMemory()->IsBackupRamUsed();
    }

    core->GetRuntimeInfo(runtime_info);

    float effective_aspect_ratio = get_aspect_ratio();
    bool fps_changed = runtime_info.fps < current_fps - 0.000001 || runtime_info.fps > current_fps + 0.000001;
    bool geometry_changed = (runtime_info.screen_width != current_screen_width) ||
                            (runtime_info.screen_height != current_screen_height) ||
                            (runtime_info.width_scale != current_width_scale) ||
                            (effective_aspect_ratio != current_aspect_ratio);

    if (fps_changed || geometry_changed)
    {
        current_screen_width = runtime_info.screen_width;
        current_screen_height = runtime_info.screen_height;
        current_width_scale = runtime_info.width_scale;
        current_aspect_ratio = effective_aspect_ratio;
        current_fps = runtime_info.fps;

        retro_system_av_info info;
        info.geometry.base_width   = runtime_info.screen_width;
        info.geometry.base_height  = runtime_info.screen_height;
        info.geometry.max_width    = MAX_SCREEN_WIDTH;
        info.geometry.max_height   = MAX_SCREEN_HEIGHT;
        info.geometry.aspect_ratio = effective_aspect_ratio;
        info.timing.fps            = current_fps;
        info.timing.sample_rate    = 44100.0;

        if (fps_changed)
            environ_cb(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &info);
        else
            environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &info.geometry);
    }

    video_cb((uint8_t*)frame_buffer, runtime_info.screen_width, runtime_info.screen_height, runtime_info.screen_width * sizeof(u8) * 2);

    if (audio_sample_count > 0)
        audio_batch_cb(audio_buf, audio_sample_count / 2);
}

static bool load_hucard(const struct retro_game_info* info, const char* path)
{
    if (IsValidPointer(info->data) && (info->size > 0))
        return core->LoadHuCardFromBuffer((const u8*)info->data, info->size, path);

    if (!path || !path[0])
        return false;

    if (!vfs_interface)
        return core->LoadMedia(path);

    LibretroVfsFile file(vfs_interface);
    if (!file.Open(path, RETRO_VFS_FILE_ACCESS_READ))
        return false;

    s64 size = file.GetSize();
    if ((size <= 0) || (size > 0x7FFFFFFF))
        return false;

    u8* buffer = new u8[(int)size];
    bool loaded = file.ReadAll(buffer, size);
    loaded = file.Close() && loaded;
    loaded = loaded && core->LoadHuCardFromBuffer(buffer, (int)size, path);
    SafeDeleteArray(buffer);
    return loaded;
}

bool retro_load_game(const struct retro_game_info *info)
{
    if (!info)
    {
        log_cb(RETRO_LOG_ERROR, "retro_load_game received NULL info.\n");
        return false;
    }

    check_variables();

    const char* load_path = info->path;
    const struct retro_game_info_ext* info_ext = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &info_ext) && info_ext && info_ext->full_path && info_ext->full_path[0])
        load_path = info_ext->full_path;

    if (!load_path)
        load_path = "";

    snprintf(retro_game_path, sizeof(retro_game_path), "%s", load_path);
    log_cb(RETRO_LOG_INFO, "retro_load_game: %s\n", retro_game_path);

    bool is_cd_content = path_is_cd_content(retro_game_path);
    bool is_mmi_content = path_has_extension(retro_game_path, "mmi");

    if (is_mmi_content && (sizeof(void*) < 8))
    {
        log_cb(RETRO_LOG_ERROR, "MMI requires a 64-bit libretro target.\n");
        return false;
    }

    if (path_is_cdrom_uri(retro_game_path))
        log_cb(RETRO_LOG_INFO, "Loading CD-ROM through libretro VFS: %s\n", retro_game_path);

    if (is_cd_content)
        load_bios();

    if (is_mmi_content)
        load_pac_bios();

    if (is_cd_content)
    {
        log_cb(RETRO_LOG_INFO, "retro_load_game CD-ROM from file.\n");

        if (!core->LoadMedia(retro_game_path))
        {
            if (info_ext && info_ext->file_in_archive && path_has_extension(retro_game_path, "cue"))
            {
                struct retro_message msg = {};
                msg.msg = "Zipped CD-ROM images are not supported, use CHD instead";
                msg.frames = 360;
                environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &msg);
                log_cb(RETRO_LOG_ERROR, "%s\n", msg.msg);
            }
            else if (core->GetMedia()->IsChdParentMissing())
            {
                struct retro_message msg = {};
                msg.msg = "Parent CHD not found in the same folder";
                msg.frames = 360;
                environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &msg);
                log_cb(RETRO_LOG_ERROR, "%s\n", msg.msg);
            }
            else
                log_cb(RETRO_LOG_ERROR, "Invalid or corrupted CD-ROM media.\n");

            return false;
        }

        if (is_mmi_content && !core->GetMedia()->IsBiosReady())
        {
            Media* media = core->GetMedia();
            const GG_MmiInfo* mmi = core->GetCDROMMedia()->GetMmiInfo();

            if (media->IsLaserActive() && mmi && mmi->card.empty())
                log_cb(RETRO_LOG_ERROR, "A PAC BIOS for the selected LaserActive region is required.\n");
            else if (media->IsGameExpress())
                log_cb(RETRO_LOG_ERROR, "A Game Express BIOS is required by this MMI.\n");
            else
                log_cb(RETRO_LOG_ERROR, "A System Card BIOS is required by this MMI.\n");

            core->GetMedia()->Reset();

            return false;
        }

        if (is_mmi_content && initial_mmi_image_path[0] && strcmp(initial_mmi_image_path, retro_game_path) != 0)
            initial_mmi_image_index = 0;

        if (is_mmi_content && (initial_mmi_image_index != core->GetCDROMMedia()->GetSelectedMmiMediaIndex()))
        {
            if (!core->EjectLaserDisc() || !core->SelectLaserDiscMedia(initial_mmi_image_index) || !core->InsertLaserDisc())
            {
                log_cb(RETRO_LOG_ERROR, "Invalid initial MMI media index %u.\n", initial_mmi_image_index);
                core->GetMedia()->Reset();
                return false;
            }
        }
    }
    else
    {
        log_cb(RETRO_LOG_INFO, "retro_load_game HuCard.\n");

        if (!load_hucard(info, retro_game_path))
        {
            log_cb(RETRO_LOG_ERROR, "Invalid or corrupted HuCard file.\n");
            return false;
        }
    }

    enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
    if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))
    {
        log_cb(RETRO_LOG_ERROR, "RGB565 is not supported.\n");
        return false;
    }

    set_memory_maps();

    save_ram_exposed = true;
    save_ram_check_pending = true;

    bool achievements = true;
    environ_cb(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &achievements);

    load_mb128();

    core->GetRuntimeInfo(runtime_info);

    return true;
}

void retro_unload_game(void)
{
    save_mb128();
    initial_mmi_image_index = 0;
    initial_mmi_image_path[0] = 0;
    clear_cheats();
    set_ffwd_override(false);
    if (core && core->GetCDROMMedia()->IsMmi())
        core->GetMedia()->Reset();
    audio_sample_count = 0;
}

unsigned retro_get_region(void)
{
    return RETRO_REGION_NTSC;
}

bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info, size_t num_info)
{
    (void)game_type;
    (void)info;
    (void)num_info;
    return false;
}

size_t retro_serialize_size(void)
{
    size_t size = 0;
    core->SaveState(NULL, size);
    return size;
}

bool retro_serialize(void *data, size_t size)
{
    return core->SaveState(reinterpret_cast<u8*>(data), size);
}

bool retro_unserialize(const void *data, size_t size)
{
    if (!core->LoadState(reinterpret_cast<const u8*>(data), size))
        return false;

    restore_input_state();

    if (is_normal_state_load())
    {
        core->ResetLoadDetection();
        set_ffwd_override(false);
    }

    return true;
}

void *retro_get_memory_data(unsigned id)
{
    switch (id)
    {
        case RETRO_MEMORY_SAVE_RAM:
            return core->GetMemory()->GetBackupRAM();
        case RETRO_MEMORY_SYSTEM_RAM:
            return core->GetMemory()->GetWorkingRAM();
        case RETRO_MEMORY_VIDEO_RAM:
            return (u8*)core->GetHuC6270_1()->GetVRAM();
    }

    return NULL;
}

size_t retro_get_memory_size(unsigned id)
{
    switch (id)
    {
        case RETRO_MEMORY_SAVE_RAM:
            if (!save_ram_exposed)
                save_ram_exposed = core->GetMemory()->IsBackupRamUsed();
            return save_ram_exposed ? core->GetMemory()->GetBackupRAMSize() : 0;
        case RETRO_MEMORY_SYSTEM_RAM:
            return core->GetMemory()->GetWorkingRAMSize();
        case RETRO_MEMORY_VIDEO_RAM:
            return HUC6270_VRAM_SIZE * 2;
    }

    return 0;
}

static void add_memory_descriptor(struct retro_memory_descriptor* descriptors, unsigned* count, u8* ptr, size_t start,
    size_t length, uint64_t flags)
{
    size_t offset = 0;

    while ((offset < length) && (*count < MAX_MEMORY_DESCRIPTORS))
    {
        size_t address = start + offset;
        size_t size = 1;

        while (((address & ((size << 1) - 1)) == 0) && ((size << 1) <= length - offset))
            size <<= 1;

        struct retro_memory_descriptor* descriptor = &descriptors[(*count)++];
        memset(descriptor, 0, sizeof(*descriptor));
        descriptor->flags = flags;
        descriptor->ptr = ptr + offset;
        descriptor->start = address;
        descriptor->len = size;
        offset += size;
    }
}

static void set_memory_maps(void)
{
    struct retro_memory_descriptor descriptors[MAX_MEMORY_DESCRIPTORS];
    unsigned count = 0;
    Memory* memory = core->GetMemory();

    add_memory_descriptor(descriptors, &count, memory->GetWorkingRAM(), 0x1F0000, memory->GetWorkingRAMSize(),
        RETRO_MEMDESC_SYSTEM_RAM);
    add_memory_descriptor(descriptors, &count, memory->GetCDROMRAM(), 0x100000, memory->GetCDROMRAMSize(),
        RETRO_MEMDESC_SYSTEM_RAM);
    add_memory_descriptor(descriptors, &count, memory->GetCardRAM(), memory->GetCardRAMStart() * 0x2000,
        memory->GetCardRAMSize(), RETRO_MEMDESC_SYSTEM_RAM);
    add_memory_descriptor(descriptors, &count, memory->GetBackupRAM(), 0x1EE000, memory->GetBackupRAMSize(),
        RETRO_MEMDESC_SAVE_RAM);

    struct retro_memory_map memory_map = { descriptors, count };
    environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &memory_map);
}

static void apply_cheats(void)
{
    if (!core)
        return;

    core->ClearCheats();

    for (size_t i = 0; i < libretro_cheats.size(); i++)
    {
        if (!libretro_cheats[i].empty() && !core->SetCheat(libretro_cheats[i].c_str()))
            log_cb(RETRO_LOG_WARN, "Invalid cheat code: %s\n", libretro_cheats[i].c_str());
    }
}

static void clear_cheats(void)
{
    libretro_cheats.clear();

    if (core)
        core->ClearCheats();
}

void retro_cheat_reset(void)
{
    clear_cheats();
}

void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    if (enabled)
    {
        if (index >= libretro_cheats.size())
            libretro_cheats.resize(index + 1);

        libretro_cheats[index] = code ? code : "";
    }
    else if (index < libretro_cheats.size())
    {
        libretro_cheats[index].clear();
    }

    apply_cheats();
}

static bool load_bios_file(const char* path, bool syscard)
{
    core->UnloadBios(syscard);

    if (!vfs_interface)
        return core->LoadBios(path, syscard);

    LibretroVfsFile file(vfs_interface);
    if (!file.Open(path, RETRO_VFS_FILE_ACCESS_READ))
    {
        log_cb(RETRO_LOG_ERROR, "There was a problem opening the file %s\n", path);
        return false;
    }

    s64 size = file.GetSize();
    if ((size <= 0) || (size > 0x7FFFFFFF))
    {
        log_cb(RETRO_LOG_ERROR, "Invalid BIOS size %lld: %s\n", (long long)size, path);
        return false;
    }

    u8* buffer = new u8[(int)size];
    bool loaded = file.ReadAll(buffer, size);
    loaded = file.Close() && loaded;
    loaded = loaded && core->LoadBiosFromBuffer(buffer, (int)size, syscard);
    SafeDeleteArray(buffer);

    if (!loaded)
    {
        log_cb(RETRO_LOG_ERROR, "There was a problem reading the BIOS file %s\n", path);
        return false;
    }

    log_cb(RETRO_LOG_INFO, "BIOS %s loaded (%lld bytes)\n", path, (long long)size);
    return true;
}

static void load_bios(void)
{
    char bios_path[4113];
    const char *syscard1 = "syscard1.pce";
    const char *syscard2 = "syscard2.pce";
    const char *syscard3 = "syscard3.pce";
    const char *gameexpress = "gexpress.pce";
    const char *selected_bios = NULL;

    switch (cdrom_bios)
    {
        case 1:
            selected_bios = syscard1;
            break;
        case 2:
            selected_bios = syscard2;
            break;
        case 3:
            selected_bios = syscard3;
            break;
        default:
            selected_bios = syscard3;
            break;
    }

    log_cb(RETRO_LOG_INFO, "Loading BIOS: %s\n", selected_bios);

    snprintf(bios_path, 4113, "%s%c%s", retro_system_directory, slash, selected_bios);
    if (!load_bios_file(bios_path, true))
    {
        struct retro_message msg = {};
        char msg_buf[128];
        snprintf(msg_buf, sizeof(msg_buf), "CD-ROM BIOS not found: %s", selected_bios);
        msg.msg = msg_buf;
        msg.frames = 360;
        environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &msg);
        log_cb(RETRO_LOG_ERROR, "%s\n", msg_buf);
    }

    snprintf(bios_path, 4113, "%s%c%s", retro_system_directory, slash, gameexpress);
    load_bios_file(bios_path, false);
}

static bool load_pac_bios_file(const char* path, GG_LaserActive_Region region)
{
    core->UnloadPacBios(region);

    if (!vfs_interface)
        return core->LoadPacBios(path, region);

    LibretroVfsFile file(vfs_interface);
    if (!file.Open(path, RETRO_VFS_FILE_ACCESS_READ))
        return false;

    s64 size = file.GetSize();
    if ((size <= 0) || (size > (GG_BIOS_LASERACTIVE_SIZE + 512)))
        return false;

    u8* buffer = new u8[(size_t)size];
    bool loaded = file.ReadAll(buffer, (u64)size);
    loaded = file.Close() && loaded;
    loaded = loaded && core->LoadPacBiosFromBuffer(buffer, (int)size, region);
    SafeDeleteArray(buffer);
    return loaded;
}

static void load_pac_bios(void)
{
    char path[4113];
    GG_LaserActive_Region region = core->GetMedia()->GetLaserActiveRegion();

    if ((region == GG_LASERACTIVE_REGION_AUTO) || (region == GG_LASERACTIVE_REGION_JAPAN))
    {
        snprintf(path, sizeof(path), "%s%c%s", retro_system_directory, slash, "pac-n1.bin");
        bool loaded = load_pac_bios_file(path, GG_LASERACTIVE_REGION_JAPAN);

        if (!loaded)
        {
            snprintf(path, sizeof(path), "%s%c%s", retro_system_directory, slash, "pce-lp1.bin");
            load_pac_bios_file(path, GG_LASERACTIVE_REGION_JAPAN);
        }
    }

    if ((region == GG_LASERACTIVE_REGION_AUTO) || (region == GG_LASERACTIVE_REGION_US))
    {
        snprintf(path, sizeof(path), "%s%c%s", retro_system_directory, slash, "pac-n10.bin");
        load_pac_bios_file(path, GG_LASERACTIVE_REGION_US);
    }
}

static void save_mb128(void)
{
    MB128* mb128 = core->GetInput()->GetMB128();
    if (mb128->IsDirty())
    {
        char mb128_path[4120];
        snprintf(mb128_path, sizeof(mb128_path), "%s%cgeargrafx_mb128.sav", retro_save_directory, slash);

        if (!vfs_interface)
        {
            core->SaveMB128(mb128_path, true);
            return;
        }

        LibretroVfsFile file(vfs_interface);
        if (!file.Open(mb128_path, RETRO_VFS_FILE_ACCESS_WRITE))
        {
            log_cb(RETRO_LOG_ERROR, "Failed to open MB128 file for writing: %s\n", mb128_path);
            return;
        }

        s64 size = mb128->GetRAMSize();
        bool saved = file.WriteAll(mb128->GetRAM(), size) && file.Flush();
        saved = file.Close() && saved;

        if (!saved)
        {
            log_cb(RETRO_LOG_ERROR, "Failed to save MB128 file: %s\n", mb128_path);
            return;
        }

        mb128->ClearDirty();
        log_cb(RETRO_LOG_INFO, "MB128 %s saved (%lld bytes)\n", mb128_path, (long long)size);
    }
}

static void load_mb128(void)
{
    MB128* mb128 = core->GetInput()->GetMB128();
    if (mb128->IsConnected())
    {
        char mb128_path[4120];
        snprintf(mb128_path, sizeof(mb128_path), "%s%cgeargrafx_mb128.sav", retro_save_directory, slash);

        if (!vfs_interface)
        {
            core->LoadMB128(mb128_path, true);
            return;
        }

        LibretroVfsFile file(vfs_interface);
        if (!file.Open(mb128_path, RETRO_VFS_FILE_ACCESS_READ))
        {
            log_cb(RETRO_LOG_INFO, "MB128 file doesn't exist: %s\n", mb128_path);
            return;
        }

        s64 size = file.GetSize();
        if (size != mb128->GetRAMSize())
        {
            log_cb(RETRO_LOG_ERROR, "Invalid MB128 size %lld (expected %u): %s\n",
                (long long)size, mb128->GetRAMSize(), mb128_path);
            return;
        }

        u8* buffer = new u8[mb128->GetRAMSize()];
        bool loaded = file.ReadAll(buffer, size);
        loaded = file.Close() && loaded;
        if (!loaded)
        {
            SafeDeleteArray(buffer);
            log_cb(RETRO_LOG_ERROR, "Failed to load MB128 file: %s\n", mb128_path);
            return;
        }

        memcpy(mb128->GetRAM(), buffer, mb128->GetRAMSize());
        SafeDeleteArray(buffer);
        mb128->ClearDirty();
        log_cb(RETRO_LOG_INFO, "MB128 %s loaded (%lld bytes)\n", mb128_path, (long long)size);
    }
}

static void set_controller_info(void)
{
    static const struct retro_controller_description port[] = {
        { "PC Engine Pad", RETRO_DEVICE_PCE_PAD },
        { "Avenue Pad 3", RETRO_DEVICE_PCE_AVENUE_PAD_3 },
        { "Avenue Pad 6", RETRO_DEVICE_PCE_AVENUE_PAD_6 },
        { "Mouse", RETRO_DEVICE_PCE_MOUSE }
    };

    static const struct retro_controller_info ports[] = {
        { port, 4 },
        { port, 3 },
        { port, 3 },
        { port, 3 },
        { port, 3 },
        { NULL, 0 }
    };

    environ_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);

    struct retro_input_descriptor joypad[] = {
        #define button_ids(INDEX) \
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,     "Up" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,   "Down" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,   "Left" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT,  "Right" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A,      "I" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B,      "II" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START,  "Run" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y,      "III" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X,      "IV" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L,      "V" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R,      "VI" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2,     "Toggle Turbo II" },\
        { INDEX, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2,     "Toggle Turbo I" },
        #define mouse_ids(INDEX) \
        { INDEX, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT,     "Mouse Left (II)" },\
        { INDEX, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT,    "Mouse Right (I)" },\
        { INDEX, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_MIDDLE,   "Mouse Middle (Run)" },\
        { INDEX, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_BUTTON_4, "Mouse Button 4 (Select)" },\
        { INDEX, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_BUTTON_5, "Mouse Button 5 (Run)" },
        button_ids(0)
        mouse_ids(0)
        button_ids(1)
        button_ids(2)
        button_ids(3)
        button_ids(4)
        { 0, 0, 0, 0, NULL }
    };

    environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, joypad);
}

static int get_mouse_port(void)
{
    for (int i = 0; i < MAX_PADS; i++)
    {
        if (input_device[i] == RETRO_DEVICE_PCE_MOUSE)
            return i;
    }

    return -1;
}

static void clear_input_state(void)
{
    for (int i = 0; i < MAX_PADS; i++)
    {
        for (int j = 0; j < MAX_BUTTONS; j++)
        {
            joypad_current[i][j] = 0;
            joypad_old[i][j] = 0;
        }

        mouse_current[i].delta_x = 0;
        mouse_current[i].delta_y = 0;
        mouse_current[i].remainder_x = 0.0f;
        mouse_current[i].remainder_y = 0.0f;
        mouse_current[i].button_i = 0;
        mouse_current[i].button_ii = 0;
        mouse_current[i].button_select = 0;
        mouse_current[i].button_run = 0;
        mouse_current[i].delta_applied = false;
    }
}

static void restore_input_state(void)
{
    static const int k_exclusive_buttons[] = { 0, 1, 2, 3, 6, 7 };

    for (int i = 0; i < MAX_PADS; i++)
    {
        for (int j = 0; j < 6; j++)
        {
            int button = k_exclusive_buttons[j];
            joypad_current[i][button] = core->GetInput()->IsKeyPressed((GG_Controllers)i, keymap[button]) ? 1 : 0;
        }

        if (joypad_current[i][6] && joypad_current[i][7])
        {
            joypad_current[i][6] = 0;
            joypad_current[i][7] = 0;
        }
    }
}

static void reset_controller_devices(void)
{
    for (int i = 0; i < MAX_PADS; i++)
        input_device[i] = RETRO_DEVICE_PCE_PAD;
}

static void apply_controller_device(unsigned port, unsigned device, bool log_device)
{
    if (!core)
        return;

    switch (device)
    {
        case RETRO_DEVICE_NONE:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_INFO, "Controller %u: Unplugged\n", port);
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_STANDARD);
            break;
        case RETRO_DEVICE_PCE_PAD:
        case RETRO_DEVICE_JOYPAD:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_INFO, "Controller %u: Standard PCE Pad\n", port);
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_STANDARD);
            break;
        case RETRO_DEVICE_PCE_AVENUE_PAD_3:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_INFO, "Controller %u: Avenue Pad 3\n", port);
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_AVENUE_PAD_3);
            break;
        case RETRO_DEVICE_PCE_AVENUE_PAD_6:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_INFO, "Controller %u: Avenue Pad 6\n", port);
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_AVENUE_PAD_6);
            break;
        case RETRO_DEVICE_PCE_MOUSE:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_INFO, "Controller %u: Mouse\n", port);
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_MOUSE);
            break;
        default:
            if (log_device && log_cb)
                log_cb(RETRO_LOG_DEBUG, "Setting descriptors for unsupported device.\n");
            core->GetInput()->SetControllerType((GG_Controllers)port, GG_CONTROLLER_STANDARD);
            break;
    }
}

static void release_controller_input(unsigned port)
{
    if (core)
    {
        for (int i = 0; i < 12; i++)
            core->KeyReleased((GG_Controllers)port, keymap[i]);
    }

    for (int i = 0; i < MAX_BUTTONS; i++)
    {
        joypad_current[port][i] = 0;
        joypad_old[port][i] = 0;
    }

    mouse_current[port].delta_x = 0;
    mouse_current[port].delta_y = 0;
    mouse_current[port].remainder_x = 0.0f;
    mouse_current[port].remainder_y = 0.0f;
    mouse_current[port].button_i = 0;
    mouse_current[port].button_ii = 0;
    mouse_current[port].button_select = 0;
    mouse_current[port].button_run = 0;
    mouse_current[port].delta_applied = false;

    if ((input_device[port] == RETRO_DEVICE_PCE_MOUSE) && core)
        core->GetInput()->SetMouseDelta(0, 0);
}

static void poll_input(void)
{
    int16_t joypad_bits[MAX_PADS];

    input_poll_cb();

    if (libretro_supports_bitmasks)
    {
        for (int j = 0; j < MAX_PADS; j++)
        {
            if (IsJoypadDevice(input_device[j]))
                joypad_bits[j] = input_state_cb(j, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK);
            else
                joypad_bits[j] = 0;
        }
    }
    else
    {
        for (int j = 0; j < MAX_PADS; j++)
        {
            joypad_bits[j] = 0;
            if (IsJoypadDevice(input_device[j]))
            {
                for (int i = 0; i < (RETRO_DEVICE_ID_JOYPAD_R3+1); i++)
                    joypad_bits[j] |= input_state_cb(j, RETRO_DEVICE_JOYPAD, 0, i) ? (1 << i) : 0;
            }
        }
    }

    for (int j = 0; j < MAX_PADS; j++)
    {
        mouse_current[j].delta_x = 0;
        mouse_current[j].delta_y = 0;
        mouse_current[j].button_i = 0;
        mouse_current[j].button_ii = 0;
        mouse_current[j].button_select = 0;
        mouse_current[j].button_run = 0;
        mouse_current[j].delta_applied = false;

        if (input_device[j] == RETRO_DEVICE_PCE_MOUSE)
        {
            int mouse_x = input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X);
            int mouse_y = input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y);
            int sen = MAX(mouse_sensitivity, 1);

            mouse_current[j].remainder_x += (float)mouse_x * ((float)sen / 6.0f);
            mouse_current[j].remainder_y += (float)mouse_y * ((float)sen / 6.0f);
            mouse_current[j].delta_x = (int)mouse_current[j].remainder_x;
            mouse_current[j].delta_y = (int)mouse_current[j].remainder_y;
            mouse_current[j].remainder_x -= (float)mouse_current[j].delta_x;
            mouse_current[j].remainder_y -= (float)mouse_current[j].delta_y;
            mouse_current[j].button_i = input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT) ? 1 : 0;
            mouse_current[j].button_ii = input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT) ? 1 : 0;
            mouse_current[j].button_select = input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_BUTTON_4) ? 1 : 0;
            mouse_current[j].button_run = (input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_MIDDLE) ||
                input_state_cb(j, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_BUTTON_5)) ? 1 : 0;
        }
    }

    // Copy previous state
    for (int j = 0; j < MAX_PADS; j++)
    {
        for (int i = 0; i < MAX_BUTTONS; i++)
            joypad_old[j][i] = joypad_current[j][i];
    }

    // Get current state
    for (int j = 0; j < MAX_PADS; j++)
    {
        int up_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_UP);
        int down_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_DOWN);
        int left_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_LEFT);
        int right_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_RIGHT);

        if (allow_up_down)
        {
            joypad_current[j][0] = up_pressed;
            joypad_current[j][1] = down_pressed;
            joypad_current[j][2] = left_pressed;
            joypad_current[j][3] = right_pressed;
        }
        else
        {
            int up = up_pressed;
            int down = down_pressed;
            int left = left_pressed;
            int right = right_pressed;

            if (up_pressed && down_pressed)
            {
                if (joypad_old[j][0])
                {
                    up = 1;
                    down = 0;
                }
                else if (joypad_old[j][1])
                {
                    up = 0;
                    down = 1;
                }
                else
                {
                    up = 1;
                    down = 0;
                }
            }

            if (left_pressed && right_pressed)
            {
                if (joypad_old[j][2])
                {
                    left = 1;
                    right = 0;
                }
                else if (joypad_old[j][3])
                {
                    left = 0;
                    right = 1;
                }
                else
                {
                    left = 1;
                    right = 0;
                }
            }

            joypad_current[j][0] = up;
            joypad_current[j][1] = down;
            joypad_current[j][2] = left;
            joypad_current[j][3] = right;
        }

        int select_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_SELECT);
        int start_pressed  = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_START);
        int third_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_Y);
        int fourth_pressed = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_X);

        if (input_device[j] == RETRO_DEVICE_PCE_AVENUE_PAD_3)
        {
            if (get_avenue_pad_3_button() == GG_KEY_SELECT)
            {
                select_pressed |= third_pressed;
                start_pressed |= fourth_pressed;
            }
            else
            {
                start_pressed |= third_pressed;
                select_pressed |= fourth_pressed;
            }

            third_pressed = 0;
            fourth_pressed = 0;
        }

        if (allow_soft_reset)
        {
            joypad_current[j][6] = select_pressed;
            joypad_current[j][7] = start_pressed;
        }
        else
        {
            joypad_current[j][6] = (select_pressed && (!start_pressed || joypad_old[j][6])) ? 1 : 0;
            joypad_current[j][7] = (start_pressed && (!select_pressed || joypad_old[j][7])) ? 1 : 0;
        }

        joypad_current[j][4] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_A);
        joypad_current[j][5] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_B);
        joypad_current[j][8] = third_pressed;
        joypad_current[j][9] = fourth_pressed;
        joypad_current[j][10] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_L);
        joypad_current[j][11] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_R);
        joypad_current[j][12] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_L2);
        joypad_current[j][13] = IsButtonPressed(joypad_bits[j], RETRO_DEVICE_ID_JOYPAD_R2);
    }

    // Handle turbo toggle hotkeys
    for (int j = 0; j < MAX_PADS; j++)
        for (int i = 12; i < MAX_BUTTONS; i++)
        {
            if (turbo_toggle_hotkey && joypad_current[j][i] && !joypad_old[j][i])
            {
                GG_Keys key = (i == 12) ? GG_KEY_II : GG_KEY_I;
                bool turbo_enabled = core->GetInput()->IsTurboEnabled((GG_Controllers)j, key);
                bool new_turbo_enabled = !turbo_enabled;

                char option_key[64];
                snprintf(option_key, sizeof(option_key), "geargrafx_turbo_p%d_%s", j + 1, (key == GG_KEY_I) ? "i" : "ii");

                struct retro_variable var = {};
                var.key = option_key;
                var.value = new_turbo_enabled ? "Enabled" : "Disabled";
                environ_cb(RETRO_ENVIRONMENT_SET_VARIABLE, &var);

                core->GetInput()->EnableTurbo((GG_Controllers)j, key, new_turbo_enabled);

                struct retro_message msg = {};
                char msg_buf[64];
                snprintf(msg_buf, sizeof(msg_buf), "P%d Turbo %s %s", j + 1,
                    (key == GG_KEY_I) ? "I" : "II", new_turbo_enabled ? "ON" : "OFF");
                msg.msg = msg_buf;
                msg.frames = 180;
                environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &msg);
            }
        }
}

static void apply_input(void)
{
    int mouse_port = get_mouse_port();

    for (int j = 0; j < MAX_PADS; j++)
    {
        if (j == mouse_port)
        {
            if (!mouse_current[j].delta_applied)
            {
                core->GetInput()->SetMouseDelta(mouse_current[j].delta_x, mouse_current[j].delta_y);
                mouse_current[j].delta_applied = true;
            }

            if (mouse_current[j].button_i)
                core->KeyPressed((GG_Controllers)j, GG_KEY_I);
            else
                core->KeyReleased((GG_Controllers)j, GG_KEY_I);

            if (mouse_current[j].button_ii)
                core->KeyPressed((GG_Controllers)j, GG_KEY_II);
            else
                core->KeyReleased((GG_Controllers)j, GG_KEY_II);

            if (joypad_current[j][6] || mouse_current[j].button_select)
                core->KeyPressed((GG_Controllers)j, GG_KEY_SELECT);
            else
                core->KeyReleased((GG_Controllers)j, GG_KEY_SELECT);

            if (joypad_current[j][7] || mouse_current[j].button_run)
                core->KeyPressed((GG_Controllers)j, GG_KEY_RUN);
            else
                core->KeyReleased((GG_Controllers)j, GG_KEY_RUN);
        }
        else
        {
            for (int i = 0; i < 12; i++)
            {
                if (joypad_current[j][i])
                    core->KeyPressed((GG_Controllers)j, keymap[i]);
                else
                    core->KeyReleased((GG_Controllers)j, keymap[i]);
            }
        }
    }
}

static bool update_core_options_display(void)
{
    struct retro_variable var = { "geargrafx_adpcm_clock_mode", NULL };
    bool visible = environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value &&
        (strcmp(var.value, "Manual") == 0);

    if (visible == adpcm_clock_speed_visible)
        return false;

    struct retro_core_option_display display = { "geargrafx_adpcm_clock_speed", visible };
    if (!environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display))
        return false;

    adpcm_clock_speed_visible = visible;
    return true;
}

static void update_load_ffwd(bool visible)
{
    if (!ffwd_loads || !visible)
        return;

    bool loading = core->UpdateLoadDetection();

    if (!ffwd_override_active && (ffwd_message_frames < FFWD_MESSAGE_FRAMES))
        ffwd_message_frames++;

    if (loading == ffwd_override_active)
        return;

    bool fastforwarding = false;

    if (loading && environ_cb(RETRO_ENVIRONMENT_GET_FASTFORWARDING, &fastforwarding) && fastforwarding)
        return;

    set_ffwd_override(loading);

    if (loading && ffwd_notification && (ffwd_message_frames >= FFWD_MESSAGE_FRAMES))
    {
        struct retro_message msg = {};
        msg.msg = "Fast forwarding CD-ROM load";
        msg.frames = 120;
        environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &msg);
    }

    ffwd_message_frames = 0;
}

static void set_ffwd_override(bool enabled)
{
    if (enabled == ffwd_override_active)
        return;

    struct retro_fastforwarding_override ffwd = { 0.0f, enabled, false, false };
    environ_cb(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &ffwd);
    ffwd_override_active = enabled;
}

static bool is_normal_state_load(void)
{
    enum retro_savestate_context context = RETRO_SAVESTATE_CONTEXT_UNKNOWN;

    if (environ_cb(RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT, &context))
        return context == RETRO_SAVESTATE_CONTEXT_NORMAL;

    int av_enable = 0;

    if (environ_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &av_enable))
        return (av_enable & RETRO_AV_ENABLE_FAST_SAVESTATES) == 0;

    return true;
}

static void check_variables(void)
{
    struct retro_variable var = { };

    var.key = "geargrafx_turbotap";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetInput()->EnableTurboTap(strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_mb128";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        bool was_connected = core->GetInput()->GetMB128()->IsConnected();

        GG_MB128_Mode mode = GG_MB128_AUTO;
        if (strcmp(var.value, "Enabled") == 0)
            mode = GG_MB128_ENABLED;
        else if (strcmp(var.value, "Disabled") == 0)
            mode = GG_MB128_DISABLED;
        core->EnableMB128(mode);

        bool is_connected = core->GetInput()->GetMB128()->IsConnected();

        if (is_connected && !was_connected)
            load_mb128();
        else if (!is_connected && was_connected)
            save_mb128();
    }

    var.key = "geargrafx_mouse_sensitivity";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        mouse_sensitivity = CLAMP(atoi(var.value), 1, 15);
    }

    var.key = "geargrafx_aspect_ratio";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        if (strcmp(var.value, "1:1 PAR") == 0)
            aspect_ratio = 0.0f;
        else if (strcmp(var.value, "4:3 DAR") == 0)
            aspect_ratio = 4.0f / 3.0f;
        else if (strcmp(var.value, "6:5 DAR") == 0)
            aspect_ratio = 6.0f / 5.0f;
        else if (strcmp(var.value, "16:9 DAR") == 0)
            aspect_ratio = 16.0f / 9.0f;
        else if (strcmp(var.value, "16:10 DAR") == 0)
            aspect_ratio = 16.0f / 10.0f;
        else if (strcmp(var.value, "Dot Clock PAR") == 0)
            aspect_ratio = -1.0f;
        else
            aspect_ratio = 0.0f;
    }

    var.key = "geargrafx_overscan";
    var.value = NULL;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        int overscan = 0;
        if (strcmp(var.value, "Enabled") == 0)
            overscan = 1;
        else if (strcmp(var.value, "Auto") == 0)
            overscan = 2;
        core->GetHuC6260()->SetOverscan(overscan);
    }

    int scanline_start = 0;
    int scanline_end = 241;

    var.key = "geargrafx_scanline_start";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        scanline_start = atoi(var.value);
        core->GetHuC6260()->SetScanlineStart(scanline_start);
    }

    var.key = "geargrafx_scanline_end";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        scanline_end = atoi(var.value);
        core->GetHuC6260()->SetScanlineEnd(scanline_end);
    }

    var.key = "geargrafx_scanline_count";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        if (strcmp(var.value, "224p") == 0)
        {
            core->GetHuC6260()->SetScanlineStart(11);
            core->GetHuC6260()->SetScanlineEnd(234);
        }
        else if (strcmp(var.value, "240p") == 0)
        {
            core->GetHuC6260()->SetScanlineStart(2);
            core->GetHuC6260()->SetScanlineEnd(241);
        }
        else
        {
            core->GetHuC6260()->SetScanlineStart(scanline_start);
            core->GetHuC6260()->SetScanlineEnd(scanline_end);
        }
    }

    var.key = "geargrafx_palette";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        if (strcmp(var.value, "Turboxray") == 0)
            core->GetHuC6260()->SetPalette(HuC6260::HuC6260_PALETTE_TURBOXRAY);
        else if (strcmp(var.value, "Kitrinx") == 0)
            core->GetHuC6260()->SetPalette(HuC6260::HuC6260_PALETTE_KITRINX);
        else
            core->GetHuC6260()->SetPalette(HuC6260::HuC6260_PALETTE_STANDARD_RGB);
    }
    else
    {
        var.key = "geargrafx_composite_colors";
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            core->GetHuC6260()->SetPalette(strcmp(var.value, "Enabled") == 0 ?
                HuC6260::HuC6260_PALETTE_KITRINX : HuC6260::HuC6260_PALETTE_STANDARD_RGB);
        }
    }

    var.key = "geargrafx_black_and_white";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetHuC6260()->SetBlackAndWhiteEnabled(strcmp(var.value, "Disabled") != 0);
    }

    var.key = "geargrafx_lowpass_filter";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        lowpass_filter = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_lowpass_intensity";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        int intensity = atoi(var.value);
        if (intensity < 0 || intensity > 100)
            intensity = 100;
        lowpass_intensity = (float)intensity / 100.0f;
    }

    var.key = "geargrafx_lowpass_cutoff";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        lowpass_cutoff_mhz = (float)atof(var.value);
        if (lowpass_cutoff_mhz < 3.0f || lowpass_cutoff_mhz > 7.0f)
            lowpass_cutoff_mhz = 5.0f;
    }

    var.key = "geargrafx_lowpass_speed_536";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        lowpass_speed_536 = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_lowpass_speed_716";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        lowpass_speed_716 = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_lowpass_speed_108";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        lowpass_speed_108 = (strcmp(var.value, "Enabled") == 0);
    }

    core->GetHuC6260()->SetLowPassFilter(lowpass_filter, lowpass_intensity, lowpass_cutoff_mhz,
        lowpass_speed_536, lowpass_speed_716, lowpass_speed_108);

    var.key = "geargrafx_backup_ram";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        bool enabled = (strcmp(var.value, "Enabled") == 0);
        core->GetMedia()->ForceBackupRAM(enabled);
    }

    var.key = "geargrafx_deterministic_netplay";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        deterministic_netplay = (strcmp(var.value, "Enabled") == 0);

        if (deterministic_netplay)
        {
            core->GetMemory()->SetResetValues(0, 0, 0, 0);
            core->GetHuC6260()->SetResetValue(0);
            core->GetHuC6260()->SetDotPhase(0);
            core->GetHuC6260()->SetStartLine(0);
            core->GetHuC6280()->SetResetValue(0);
            core->GetHuC6280()->SetTimerPhase(0);
            core->GetScsiController()->SetResetValue(0);
        }
        else
        {
            core->GetMemory()->SetResetValues(-1, 0, 0, 0);
            core->GetHuC6260()->SetResetValue(-1);
            core->GetHuC6260()->SetDotPhase(-1);
            core->GetHuC6260()->SetStartLine(-1);
            core->GetHuC6280()->SetResetValue(-1);
            core->GetHuC6280()->SetTimerPhase(-1);
            core->GetScsiController()->SetResetValue(-1);
        }
    }

    var.key = "geargrafx_console_type";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        GG_Console_Type console_type = GG_CONSOLE_AUTO;

        if (strcmp(var.value, "Auto") == 0)
            console_type = GG_CONSOLE_AUTO;
        else if (strcmp(var.value, "PC Engine (JAP)") == 0)
            console_type = GG_CONSOLE_PCE;
        else if (strcmp(var.value, "SuperGrafx (JAP)") == 0)
            console_type = GG_CONSOLE_SGX;
        else if (strcmp(var.value, "TurboGrafx-16 (USA)") == 0)
            console_type = GG_CONSOLE_TG16;
        else
            console_type = GG_CONSOLE_AUTO;

        core->GetMedia()->SetConsoleType(console_type);
    }

    var.key = "geargrafx_cdrom_type";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        GG_CDROM_Type cdrom_type = GG_CDROM_AUTO;

        if (strcmp(var.value, "Auto") == 0)
            cdrom_type = GG_CDROM_AUTO;
        else if (strcmp(var.value, "Standard") == 0)
            cdrom_type = GG_CDROM_STANDARD;
        else if (strcmp(var.value, "Super CD-ROM") == 0)
            cdrom_type = GG_CDROM_SUPER_CDROM;
        else if (strcmp(var.value, "Arcade CD-ROM") == 0)
            cdrom_type = GG_CDROM_ARCADE_CARD;
        else
            cdrom_type = GG_CDROM_AUTO;

        core->GetMedia()->SetCDROMType(cdrom_type);
    }

    var.key = "geargrafx_cdrom_speed";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetScsiController()->SetReadSpeed(atoi(var.value));
    }

    var.key = "geargrafx_cdrom_bios";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        bool force_gameexpress = false;

        if (strcmp(var.value, "System Card 1") == 0)
            cdrom_bios = 1;
        else if (strcmp(var.value, "System Card 2") == 0)
            cdrom_bios = 2;
        else if ((strcmp(var.value, "System Card 3") == 0) ||
                 (strcmp(var.value, "Auto") == 0))
            cdrom_bios = 3;
        else if ((strcmp(var.value, "Force Game Express") == 0) ||
                 (strcmp(var.value, "Game Express") == 0))
        {
            cdrom_bios = 3;
            force_gameexpress = true;
        }
        else
            cdrom_bios = 3;

        core->GetMedia()->ForceGameExpress(force_gameexpress);
    }

    var.key = "geargrafx_cdrom_preload";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        bool preload_cdrom = (strcmp(var.value, "Enabled") == 0);
        core->GetMedia()->PreloadCdRom(preload_cdrom);
    }

    var.key = "geargrafx_cdrom_fast_forward";
    var.value = NULL;

    bool loads = false;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        loads = ffwd_override_supported && (strcmp(var.value, "Enabled") == 0);
    }

    if (loads != ffwd_loads)
    {
        ffwd_loads = loads;
        ffwd_message_frames = FFWD_MESSAGE_FRAMES;
        core->ResetLoadDetection();
        set_ffwd_override(false);
    }

    var.key = "geargrafx_cdrom_fast_forward_notification";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        ffwd_notification = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_laseractive_region";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        GG_LaserActive_Region region = GG_LASERACTIVE_REGION_AUTO;
        if (strcmp(var.value, "Japan") == 0)
            region = GG_LASERACTIVE_REGION_JAPAN;
        else if (strcmp(var.value, "US") == 0)
            region = GG_LASERACTIVE_REGION_US;
        core->SetLaserActiveRegion(region);
    }

    var.key = "geargrafx_laseractive_aspect_ratio";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        laseractive_aspect_ratio = 4.0f / 3.0f;
        if (strcmp(var.value, "1:1 PAR") == 0)
            laseractive_aspect_ratio = 0.0f;
        else if (strcmp(var.value, "16:9 DAR") == 0)
            laseractive_aspect_ratio = 16.0f / 9.0f;
        else if (strcmp(var.value, "16:10 DAR") == 0)
            laseractive_aspect_ratio = 16.0f / 10.0f;
    }

    var.key = "geargrafx_laseractive_framing";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        laseractive_scanline_mode = 0;
        if (strcmp(var.value, "Full Field") == 0)
            laseractive_scanline_mode = 1;
        else if (strcmp(var.value, "Manual") == 0)
            laseractive_scanline_mode = 2;
    }

    int laseractive_start = HUC6260_LASERACTIVE_SCANLINE_START;
    int laseractive_end = HUC6260_LASERACTIVE_SCANLINE_END;

    if (laseractive_scanline_mode == 1)
    {
        laseractive_start = 0;
        laseractive_end = HUC6260_LINES - 1;
    }
    else if (laseractive_scanline_mode == 2)
    {
        var.key = "geargrafx_laseractive_scanline_start";
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
            laseractive_start = atoi(var.value);

        var.key = "geargrafx_laseractive_scanline_end";
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
            laseractive_end = atoi(var.value);
    }

    core->GetHuC6260()->SetLaserActiveScanlines(laseractive_start, laseractive_end);

    int laseractive_pixel_start = HUC6260_LASERACTIVE_PIXEL_START;
    int laseractive_pixel_end = HUC6260_LASERACTIVE_PIXEL_END;
    var.key = "geargrafx_laseractive_horizontal_framing";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        if (strcmp(var.value, "Full Width") == 0)
        {
            laseractive_pixel_start = 0;
            laseractive_pixel_end = HUC6260_LASERACTIVE_PIXEL_WIDTH - 1;
        }
        else if (strcmp(var.value, "Manual") == 0)
        {
            var.key = "geargrafx_laseractive_pixel_start";
            var.value = NULL;

            if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
                laseractive_pixel_start = atoi(var.value);

            var.key = "geargrafx_laseractive_pixel_end";
            var.value = NULL;

            if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
                laseractive_pixel_end = atoi(var.value);
        }
    }

    core->GetHuC6260()->SetLaserActivePixels(laseractive_pixel_start, laseractive_pixel_end);

    var.key = "geargrafx_psg_huc6280a";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        GG_PSG_Revision revision = GG_PSG_REVISION_AUTO;

        if ((strcmp(var.value, "HuC6280") == 0) || (strcmp(var.value, "Disabled") == 0))
            revision = GG_PSG_REVISION_HUC6280;
        else if ((strcmp(var.value, "HuC6280A") == 0) || (strcmp(var.value, "Enabled") == 0))
            revision = GG_PSG_REVISION_HUC6280A;

        core->SetPSGRevision(revision);
    }

    var.key = "geargrafx_adpcm_clock_mode";
    var.value = NULL;
    bool manual_adpcm_clock = environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value &&
        (strcmp(var.value, "Manual") == 0);

    float adpcm_clock_speed = 0.0f;
    if (manual_adpcm_clock)
    {
        adpcm_clock_speed = GG_ADPCM_DEFAULT_CLOCK_SPEED;
        var.key = "geargrafx_adpcm_clock_speed";
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            int clock_speed = atoi(var.value);
            if (clock_speed >= 32000 && clock_speed <= 32200)
                adpcm_clock_speed = (float)clock_speed;
        }
    }
    core->SetADPCMClockSpeed(adpcm_clock_speed);
    update_core_options_display();

    var.key = "geargrafx_no_sprite_limit";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetHuC6270_1()->SetNoSpriteLimit(strcmp(var.value, "Enabled") == 0);
        core->GetHuC6270_2()->SetNoSpriteLimit(strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_safe_vdc_defaults";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetHuC6270_1()->SetSafeDefaults(strcmp(var.value, "Enabled") == 0);
        core->GetHuC6270_2()->SetSafeDefaults(strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_cpu_overclock";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        core->GetHuC6280()->SetOverclock(atoi(var.value));
    }

    var.key = "geargrafx_avenue_pad_3_switch";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        if (strcmp(var.value, "Auto") == 0)
            avenue_pad_3_button = GG_KEY_NONE;
        else if (strcmp(var.value, "SELECT") == 0)
            avenue_pad_3_button = GG_KEY_SELECT;
        else if (strcmp(var.value, "RUN") == 0)
            avenue_pad_3_button = GG_KEY_RUN;
        else
            avenue_pad_3_button = GG_KEY_NONE;

        for (int i = 0; i < MAX_PADS; i++)
            core->GetInput()->SetAvenuePad3Button((GG_Controllers)i, avenue_pad_3_button);
    }

    var.key = "geargrafx_soft_reset";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        allow_soft_reset = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_up_down_allowed";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        allow_up_down = (strcmp(var.value, "Enabled") == 0);
    }

    var.key = "geargrafx_psg_volume";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        int volume = atoi(var.value);
        if (volume < 0 || volume > 200)
            volume = 100;
        float volume_f = (float)volume / 100.0f;
        core->GetAudio()->SetPSGVolume(volume_f);
    }

    var.key = "geargrafx_cdrom_volume";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        int volume = atoi(var.value);
        if (volume < 0 || volume > 200)
            volume = 100;
        float volume_f = (float)volume / 100.0f;
        core->GetAudio()->SetCDROMVolume(volume_f);
    }

    var.key = "geargrafx_adpcm_volume";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        int volume = atoi(var.value);
        if (volume < 0 || volume > 200)
            volume = 100;
        float volume_f = (float)volume / 100.0f;
        core->GetAudio()->SetADPCMVolume(volume_f);
    }

    var.key = "geargrafx_turbo_toggle_hotkey";
    var.value = NULL;

    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
    {
        turbo_toggle_hotkey = (strcmp(var.value, "Enabled") == 0);
    }

    for (int i = 0; i < 5; i++)
    {
        char key[64];
        snprintf(key, sizeof(key), "geargrafx_turbo_p%d_i", i + 1);
        var.key = key;
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            bool enabled = (strcmp(var.value, "Enabled") == 0);
            core->GetInput()->EnableTurbo((GG_Controllers)i, GG_KEY_I, enabled);
        }

        snprintf(key, sizeof(key), "geargrafx_turbo_p%d_ii", i + 1);
        var.key = key;
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            bool enabled = (strcmp(var.value, "Enabled") == 0);
            core->GetInput()->EnableTurbo((GG_Controllers)i, GG_KEY_II, enabled);
        }

        snprintf(key, sizeof(key), "geargrafx_turbo_speed_p%d_i", i + 1);
        var.key = key;
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            int speed = atoi(var.value);
            if (speed < 0)
                speed = 1;
            core->GetInput()->SetTurboSpeed((GG_Controllers)i, GG_KEY_I, speed);
        }

        snprintf(key, sizeof(key), "geargrafx_turbo_speed_p%d_ii", i + 1);
        var.key = key;
        var.value = NULL;

        if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        {
            int speed = atoi(var.value);
            if (speed < 0)
                speed = 1;
            core->GetInput()->SetTurboSpeed((GG_Controllers)i, GG_KEY_II, speed);
        }
    }
}

static float get_aspect_ratio(void)
{
    float ratio = runtime_info.aspect_ratio > 0.0f ? laseractive_aspect_ratio : aspect_ratio;

    if (ratio > 0.0f)
        return ratio;

    float width = (float)runtime_info.screen_width / (float)runtime_info.width_scale;

    if (ratio < 0.0f)
        width *= runtime_info.pixel_aspect_ratio;

    return width / (float)runtime_info.screen_height;
}

static bool path_has_extension(const char* path, const char* extension)
{
    if (!path || !extension)
        return false;

    const char* dot = strrchr(path, '.');
    if (!dot || !dot[1])
        return false;

    dot++;

    while (*dot && *extension)
    {
        if (tolower((unsigned char)*dot) != tolower((unsigned char)*extension))
            return false;

        dot++;
        extension++;
    }

    return (*dot == 0) && (*extension == 0);
}

static bool path_is_cdrom_uri(const char* path)
{
    return path && (strncmp(path, "cdrom://", 8) == 0);
}

static bool path_is_cd_content(const char* path)
{
    return path_is_cdrom_uri(path) || path_has_extension(path, "cue") || path_has_extension(path, "chd") || path_has_extension(path, "mmi");
}

static bool disk_set_eject_state(bool ejected)
{
    if (!core || !core->GetCDROMMedia()->IsMmi())
        return false;

    if (ejected == core->GetCDROMMedia()->IsMmiEjected())
        return true;

    return ejected ? core->EjectLaserDisc() : core->InsertLaserDisc();
}

static bool disk_get_eject_state(void)
{
    return core && core->GetCDROMMedia()->IsMmiEjected();
}

static unsigned disk_get_image_index(void)
{
    return core && core->GetCDROMMedia()->IsMmi() ? core->GetCDROMMedia()->GetSelectedMmiMediaIndex() : 0;
}

static bool disk_set_image_index(unsigned index)
{
    return core && core->GetCDROMMedia()->IsMmiEjected() && core->SelectLaserDiscMedia(index);
}

static unsigned disk_get_num_images(void)
{
    if (!core)
        return 0;

    const GG_MmiInfo* info = core->GetCDROMMedia()->GetMmiInfo();
    return info ? (unsigned)info->media.size() : 0;
}

static bool disk_replace_image_index(unsigned index, const struct retro_game_info* info)
{
    UNUSED(index);
    UNUSED(info);
    return false;
}

static bool disk_add_image_index(void)
{
    return false;
}

static bool disk_set_initial_image(unsigned index, const char* path)
{
    if (path && strlen(path) >= sizeof(initial_mmi_image_path))
        return false;

    initial_mmi_image_index = index;
    strncpy_fit(initial_mmi_image_path, path ? path : "", sizeof(initial_mmi_image_path));

    return true;
}

static bool disk_get_image_path(unsigned index, char* path, size_t length)
{
    if (!core || !path || (length == 0))
        return false;

    const GG_MmiInfo* info = core->GetCDROMMedia()->GetMmiInfo();
    size_t count = info ? info->media.size() : 1;

    if ((index >= count) || strlen(retro_game_path) >= length)
        return false;

    strncpy_fit(path, retro_game_path, length);

    return true;
}

static bool disk_get_image_label(unsigned index, char* label, size_t length)
{
    if (!core || !label || (length == 0))
        return false;
    
    const GG_MmiInfo* info = core->GetCDROMMedia()->GetMmiInfo();

    if (!info || (index >= info->media.size()) || info->media[index].name.length() >= length)
        return false;

    strncpy_fit(label, info->media[index].name.c_str(), length);

    return true;
}
