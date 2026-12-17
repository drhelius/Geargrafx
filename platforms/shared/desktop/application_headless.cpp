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

#include <SDL3/SDL.h>
#include <signal.h>
#include "application_headless.h"
#include "config.h"
#include "emu.h"
#include "gui.h"
#include "gui_debug.h"
#include "gui_debug_disassembler.h"
#include "gui_debug_profiler.h"
#include "log.h"

static volatile bool headless_running = true;

static void headless_signal_handler(int sig)
{
    (void)sig;
    headless_running = false;
}

int application_headless_init(const ApplicationParams& params)
{
    Log("\n%s", GG_TITLE_ASCII);
    Log("%s %s Headless Mode", GG_TITLE, GG_VERSION);

    if (params.mcp_mode < 0 && !params.turbolink_session_set)
    {
        Error("Headless mode requires MCP or TurboLink");
        return 1;
    }

    if (!SDL_Init(0))
    {
        Error("Failed to initialize SDL (headless)");
        SDL_Quit();
        return 1;
    }

    if (!emu_init(NULL, false))
    {
        Error("Failed to initialize emulator");
        SDL_Quit();
        return 2;
    }

    emu_set_overscan(config_debug.debug ? config_debug.overscan : config_video.overscan);
    emu_set_scanline_start_end(config_debug.debug ? config_debug.scanline_start : config_video.scanline_start,
        config_debug.debug ? config_debug.scanline_end : config_video.scanline_end);
    emu_set_laseractive_scanlines(config_video.laseractive_scanline_mode, config_video.laseractive_scanline_start, config_video.laseractive_scanline_end);
    emu_set_laseractive_pixels(config_video.laseractive_width_mode, config_video.laseractive_pixel_start, config_video.laseractive_pixel_end);
    emu_audio_psg_revision(config_audio.psg_revision);
    emu_audio_adpcm_clock_speed(config_audio.adpcm_clock_mode, config_audio.adpcm_clock_speed);

    gui_debug_init();

    if (!config_emulator.syscard_bios_path.empty())
    {
        Log("Loading System Card BIOS: %s", config_emulator.syscard_bios_path.c_str());
        emu_load_bios(config_emulator.syscard_bios_path.c_str(), true);
    }

    if (!config_emulator.gameexpress_bios_path.empty())
    {
        Log("Loading Game Express BIOS: %s", config_emulator.gameexpress_bios_path.c_str());
        emu_load_bios(config_emulator.gameexpress_bios_path.c_str(), false);
    }

    emu_set_laseractive_region((GG_LaserActive_Region)config_emulator.laseractive_region);

    if (!config_emulator.pac_japan_bios_path.empty())
    {
        Log("Loading Japanese LaserActive BIOS: %s", config_emulator.pac_japan_bios_path.c_str());
        emu_load_pac_bios(config_emulator.pac_japan_bios_path.c_str(), GG_LASERACTIVE_REGION_JAPAN);
    }

    if (!config_emulator.pac_us_bios_path.empty())
    {
        Log("Loading US LaserActive BIOS: %s", config_emulator.pac_us_bios_path.c_str());
        emu_load_pac_bios(config_emulator.pac_us_bios_path.c_str(), GG_LASERACTIVE_REGION_US);
    }

    bool rom_file_argument = IsValidPointer(params.rom_file) && (strlen(params.rom_file) > 0);
    bool symbol_file_argument = IsValidPointer(params.symbol_file) && (strlen(params.symbol_file) > 0);

    if (rom_file_argument)
    {
        Log("Rom file argument: %s", params.rom_file);
        if (symbol_file_argument)
            Log("Symbol file argument: %s", params.symbol_file);
        gui_load_rom(params.rom_file, params.symbol_file, gui_RomLoadNoAutoState);
    }

    if (!rom_file_argument && symbol_file_argument)
    {
        Log("Symbol file argument: %s", params.symbol_file);
        gui_debug_reset_symbols();
        gui_debug_load_symbols_file(params.symbol_file);
    }

    if ((params.state_slot > 0) || IsValidPointer(params.state_file))
        gui_load_state_after_media(params.state_slot, params.state_file);

    if (params.mcp_mode >= 0)
    {
        const char* mcp_http_address = params.mcp_http_address.empty() ? "127.0.0.1" : params.mcp_http_address.c_str();

        if (params.mcp_mode == 0)
            Log("Starting MCP server (mode: stdio)...");
        else
            Log("Starting MCP server (mode: http, address: %s, port: %d)...",
                mcp_http_address, params.mcp_tcp_port);

        emu_mcp_set_transport(params.mcp_mode, params.mcp_tcp_port, mcp_http_address);
        emu_mcp_start();
    }

    if (params.turbolink_session_set)
        emu_turbolink_connect(params.turbolink_session);

    signal(SIGINT, headless_signal_handler);
    signal(SIGTERM, headless_signal_handler);

    return 0;
}

void application_headless_destroy(void)
{
    gui_debug_destroy();
    emu_destroy();
    SDL_Quit();
}

void application_headless_mainloop(void)
{
    Log("Running headless main loop...");

    while (headless_running)
    {
        Uint64 frame_start = SDL_GetPerformanceCounter();

        emu_update();
        gui_debug_update();
        gui_debug_profiler_update_headless();
        gui_finish_loading_rom();

        if (!emu_mcp_is_running() && !emu_turbolink_is_active())
        {
            Log("No service running, exiting headless mode");
            break;
        }

        Uint64 frame_end = SDL_GetPerformanceCounter();
        float elapsed_ms = (float)(frame_end - frame_start) / (float)SDL_GetPerformanceFrequency() * 1000.0f;

        float target_ms = 16.666f;

        if (elapsed_ms < target_ms)
            SDL_Delay((Uint32)(target_ms - elapsed_ms));
    }
}
