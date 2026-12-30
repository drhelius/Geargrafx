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

#ifndef HUC6270_H
#define HUC6270_H

#include <iostream>
#include <fstream>
#include "huc6270_defines.h"
#include "common.h"

class HuC6202;
class HuC6260;
class HuC6280;
class TraceLogger;

class HuC6270
{
public:
    enum HuC6270_Vertical_State
    {
        HuC6270_VERTICAL_STATE_VDS,
        HuC6270_VERTICAL_STATE_VDW,
        HuC6270_VERTICAL_STATE_VCR,
        HuC6270_VERTICAL_STATE_VSW,
        HuC6270_VERTICAL_STATE_COUNT
    };

    enum HuC6270_Horizontal_State
    {
        HuC6270_HORIZONTAL_STATE_HDS,
        HuC6270_HORIZONTAL_STATE_HDW,
        HuC6270_HORIZONTAL_STATE_HDE,
        HuC6270_HORIZONTAL_STATE_HSW,
        HuC6270_HORIZONTAL_STATE_COUNT
    };

    enum HuC6270_Line_Event
    {
        HuC6270_EVENT_LOOK,
        HuC6270_EVENT_CLEAR,
        HuC6270_EVENT_TAKE,
        HuC6270_EVENT_BLANK,
        HuC6270_EVENT_DISPLAY,
        HuC6270_EVENT_VBLANK,
        HuC6270_EVENT_OVERFLOW,
        HuC6270_EVENT_COMPARE,
        HuC6270_EVENT_ENABLE,
        HuC6270_EVENT_RASTER,
        HuC6270_EVENT_RESTART,
        HuC6270_EVENT_NONE,
        HuC6270_EVENT_COUNT
    };

    enum HuC6270_Access
    {
        HuC6270_ACCESS_NONE,
        HuC6270_ACCESS_READ,
        HuC6270_ACCESS_WRITE,
        HuC6270_ACCESS_DONE
    };

    enum HuC6270_Transfer
    {
        HuC6270_TRANSFER_NONE,
        HuC6270_TRANSFER_START,
        HuC6270_TRANSFER_READ,
        HuC6270_TRANSFER_WORDS,
        HuC6270_TRANSFER_END,
        HuC6270_TRANSFER_RELEASE
    };

    struct HuC6270_State
    {
        u16* AR;
        u16* SR;
        u16* R;
        u16* READ_BUFFER;
        s32* HPOS;
        s32* VPOS;
        s32* V_STATE;
        s32* H_STATE;
    };

    struct HuC6270_Line_Scroll
    {
        u32 frame;
        u16 x;
        u16 y;
        u16 start;
        u16 width;
    };

public:
    HuC6270(HuC6280* huC6280);
    ~HuC6270();
    void Init(HuC6260* huC6260, HuC6202* huC6202, GG_Input_Pump_Fn input_pump_fn, int chip_id);
    void Reset();
    u16 GetPixel(s32 dot);
    s32 GetNextClock();
    void RunEvents(s32 clock);
    void EndLine();
    void SetVSyncLow();
    void ChangeDotClock(s32 clock, s32 old_dot_clock, s32 old_divider);
    s32 GetDisplayShift();
    s32 GetDisplayShift(s32 dot, s32 dot_clock);
    bool GetDisplayRange(s32* start, s32* end);
    u8 ReadRegister(u16 address);
    void WriteRegister(u16 address, u8 value);
    HuC6270_State* GetState();
    u16* GetVRAM();
    u16* GetSAT();
    HuC6270_Line_Scroll* GetLineScroll(u32* frame);
    void SetNoSpriteLimit(bool no_sprite_limit);
    void SetSafeDefaults(bool safe_defaults);
    void SetTraceLogger(TraceLogger* trace_logger);
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version = GG_SAVESTATE_VERSION);
    void EndLoadState();

private:
    struct HuC6270_Line_Tile
    {
        u16 map;
        u16 data[2];
    };

    struct HuC6270_Sprite_Data
    {
        s32 index;
        u16 x;
        u16 flags;
        u8 palette;
        u16 data[4];
    };

    HuC6202* m_huc6202;
    HuC6260* m_huc6260;
    HuC6280* m_huc6280;
    TraceLogger* m_trace_logger;
    HuC6270_State m_state;
    u16 m_vram[HUC6270_VRAM_SIZE] = {};
    u16 m_address_register;
    u16 m_status_register;
    u16 m_register[20];
    u16 m_sat[HUC6270_SAT_SIZE] = {};
    u16 m_read_buffer;
    u16 m_vram_openbus;
    s32 m_access;
    s32 m_access_request;
    s32 m_access_clock;
    u64 m_access_finish;
    s32 m_fetch_start;
    s32 m_fetch_end;
    bool m_trigger_sat_transfer;
    bool m_vram_transfer_requested;
    s32 m_transfer;
    bool m_transfer_sat;
    s32 m_transfer_clock;
    s32 m_transfer_irq_clock;
    s32 m_transfer_irq_end;
    u8 m_transfer_irq;
    s32 m_sat_transfer_pending;
    s32 m_sat_transfer_index;
    u16 m_sat_transfer_src;
    s32 m_sat_start_clock;
    s32 m_vram_transfer_pending;
    s32 m_vram_transfer_admitted;
    u16 m_transfer_word;
    bool m_blank;
    s32 m_hpos;
    s32 m_vpos;
    s32 m_bg_offset_y;
    s32 m_bg_counter_y;
    bool m_bg_scroll_y_update_pending;
    bool m_bg_scroll_y_reload;
    bool m_bg_scroll_y_first;
    bool m_increment_bg_counter_y;
    bool m_raster_match;
    bool m_raster_reset;
    bool m_blank_pending;
    s32 m_vblank_clock;
    s32 m_raster_line;
    u16 m_latched_bxr;
    u16 m_latched_hds;
    u16 m_latched_hdw;
    u16 m_latched_hde;
    u16 m_latched_hsw;
    u16 m_next_hds;
    u16 m_latched_mwr;
    u16 m_latched_cr;
    s32 m_v_state;
    s32 m_h_state;
    s32 m_lines_to_next_v_state;
    s32 m_event;
    s32 m_event_clocks[HuC6270_EVENT_COUNT];
    s32 m_next_clock;
    bool m_vblank_triggered;
    bool m_sync_pending;
    bool m_display;
    bool m_active_line;
    bool m_burst_mode;
    u16 m_line_buffer[HUC6270_MAX_BACKGROUND_WIDTH] = {};
    u16 m_line_buffer_sprites[HUC6270_MAX_BACKGROUND_WIDTH] = {};
    s32 m_line_sprites_start;
    s32 m_line_sprites_end;
    HuC6270_Line_Tile m_line_tiles[(HUC6270_MAX_BACKGROUND_WIDTH >> 3) + 1] = {};
    s32 m_line_dot;
    s32 m_cut_dot;
    s32 m_blank_dot;
    s32 m_partial_dots;
    s32 m_display_dot;
    u32 m_display_width;
    s32 m_collision_clock;
    s32 m_collision_origin;
    s32 m_collision_end;
    u32 m_collision_pixels[HUC6270_MAX_BACKGROUND_WIDTH / 32] = {};
    HuC6270_Line_Scroll m_line_scroll[HUC6270_LINES_ACTIVE] = {};
    u32 m_line_scroll_frame;
    bool m_no_sprite_limit;
    bool m_safe_defaults;
    s32 m_sprite_count;
    s32 m_sprite_limit;
    bool m_sprite_overflow;
    HuC6270_Sprite_Data m_sprites[HUC6270_SPRITES * 2] = {};
    GG_Input_Pump_Fn m_input_pump_fn;
    int m_chip_id;

private:
    void TraceVdcEvent(u8 event, u8 raw = 0, bool msb = false);
    void LogVdcEvent(u8 event, u8 raw, bool msb);
    void TraceSpriteBudget();
    void LogSpriteBudget();
    void TraceMissedVBlank();
    void LogMissedVBlank();
    void LoadOldState(std::istream& stream, int version);
    void StartLine(s32 clock);
    void ComputeLineEvents(s32 clock);
    void SynchronizeLine();
    s32 ChangeClock(s32 clock, s32 offset, s32 old_dot_clock, s32 old_dot);
    s32 GetDisplayDot();
    s32 GetFetchStart();
    void SkipLineEvents();
    void EnableRaster();
    void LineEvent();
    void UpdateNextClock();
    void TakeScrollY();
    bool IsBlankShort();
    bool IsRasterLost();
    void IncrementRasterLine();
    s32 GetWordDots() const;
    s32 GetSlotOffset();
    s32 GetWordOffset();
    s32 GetStopClock(s32 lead);
    s32 PipelineToLine(s32 clock, s32 lead);
    s32 LineToPipeline(s32 clock, s32 lead);
    s32 AddClocks(s32 clock, s32 clocks, s32 lead);
    s32 SynchronizeClock(s32 clock, s32 lead);
    s32 GetNextDot(s32 clock, s32 spacing, s32 phase, s32 offset);
    s32 GetNextWord(s32 clock);
    void RequestVramTransfer();
    void BeginVramTransfer();
    void CancelVramTransfer(s32 stop, s32 clock);
    void StartBlank(s32 clock);
    void StartVBlank(s32 clock);
    void StopVramTransfer(s32 clock);
    bool AdmitWords(s32 clock);
    s32 GetSatAddressClock();
    void StartTransfer(s32 clock);
    void TransferEvent();
    void TransferIRQ();
    void RepeatTransferIRQ(s32 clock, s32 end);
    u32 GetSatIRQDelay();
    void ReadTransferWord();
    void WriteTransferWord();
    void RequestAccess(s32 access, s32 clock);
    void ScheduleAccess(s32 clock);
    void ReschedulePendingAccess(s32 clock);
    void AccessEvent();
    void WaitForVramAccess(u32 clocks_to_end);
    void ProcessVramRead();
    void ProcessVramWrite();
    bool IsAccessBusy();
    bool IsTransferLatch();
    bool TakesTransferRegister();
    s32 GetLatchOffset();
    s32 GetTransferLead();
    s32 GetClock();
    s32 GetHorizontalState();
    void ClockVerticalCounter();
    bool IsBurstModeLine();
    void LoadLineRegisters();
    u16 ReadVRAM(u16 address);
    void VBlankIRQ();
    void RaiseIRQ(u8 status, u32 delay = 0);
    void RCRIRQ();
    void OverflowIRQ();
    void SpriteCollisionIRQ();
    void NextCollision(s32 clock);
    void RenderLine();
    void RenderBackground(int width);
    void DrawTile(int column, int width);
    void DrawSprites(int start, int end);
    void UpdateBackground(s32 clock, u16 address);
    void RenderSprites(int width);
    u16 GetPlanesMask(int word);
    void FetchSprites();
    void UpdateSprites();
};

static const u16 k_register_mask[20] = {
    0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000,
    0x1FFF, 0x03FF, 0x03FF, 0x01FF, 0x00FF,
    0x7F1F, 0x7F7F, 0xFF1F, 0x01FF, 0x00FF,
    0x001F, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };

static const int k_huc6270_screen_size_x[8] = { 32, 64, 128, 128, 32, 64, 128, 128 };
static const int k_huc6270_screen_size_y[8] = { 32, 32, 32, 32, 64, 64, 64, 64 };
static const int k_huc6270_screen_size_x_pixels[8] = { 32 * 8, 64 * 8, 128 * 8, 128 * 8, 32 * 8, 64 * 8, 128 * 8, 128 * 8 };
static const int k_huc6270_screen_size_y_pixels[8] = { 32 * 8, 32 * 8, 32 * 8, 32 * 8, 64 * 8, 64 * 8, 64 * 8, 64 * 8 };

static const int k_huc6270_screen_size_x_pixels_mask[8] = {
    k_huc6270_screen_size_x_pixels[0] - 1, k_huc6270_screen_size_x_pixels[1] - 1,
    k_huc6270_screen_size_x_pixels[2] - 1, k_huc6270_screen_size_x_pixels[3] - 1,
    k_huc6270_screen_size_x_pixels[4] - 1, k_huc6270_screen_size_x_pixels[5] - 1,
    k_huc6270_screen_size_x_pixels[6] - 1, k_huc6270_screen_size_x_pixels[7] - 1 };
static const int k_huc6270_screen_size_y_pixels_mask[8] = {
    k_huc6270_screen_size_y_pixels[0] - 1, k_huc6270_screen_size_y_pixels[1] - 1,
    k_huc6270_screen_size_y_pixels[2] - 1, k_huc6270_screen_size_y_pixels[3] - 1,
    k_huc6270_screen_size_y_pixels[4] - 1, k_huc6270_screen_size_y_pixels[5] - 1,
    k_huc6270_screen_size_y_pixels[6] - 1, k_huc6270_screen_size_y_pixels[7] - 1 };

static const int k_huc6270_read_write_increment[4] = { 0x01, 0x20, 0x40, 0x80 };

static const int k_huc6270_never = 0x40000000;
static const int k_huc6270_no_cut = -8;

// Dots from the one that takes the horizontal sync
static const int k_huc6270_sync_dots = 23;
static const int k_huc6270_stop_dots = 2;
static const int k_huc6270_prefetch_dots = 16;
static const int k_huc6270_load_dots = 13;
static const int k_huc6270_short_blank_dots = 24;

// Dots of the output of the line, from the start of HDS or of HDW
static const int k_huc6270_raster_dots = 4;
static const int k_huc6270_pixel_dots = 18;
static const int k_huc6270_look_dots = 32;
static const int k_huc6270_blank_dots = 31;
static const int k_huc6270_vblank_dots = 25;
static const int k_huc6270_overflow_dots = 22;

// Master clocks between the bus of the CPU and the chip
static const int k_huc6270_write_clocks = 2;
static const int k_huc6270_read_clocks = 1;
static const int k_huc6270_bus_clocks = 3;
static const int k_huc6270_latch_clocks = 1;
static const int k_huc6270_latch_edge_clocks = 2;

static const int k_huc6270_word_end_dots = 2;
static const int k_huc6270_sat_address_dots = 8;
static const int k_huc6270_sat_end_dots = 4;
static const int k_huc6270_status_clear = 5;

// Dots by VRAM access width
static const int k_huc6270_slot_dots[4] = { 2, 8, 8, 4 };
static const int k_huc6270_write_dots[4] = { 3, 3, 3, 7 };
static const int k_huc6270_read_dots[4] = { 4, 5, 5, 9 };
static const int k_huc6270_slot_delay_dots[4] = { 0, 0, 0, 4 };
static const int k_huc6270_sprite_fetch_dots[4] = { 4, 4, 8, 16 };

static const u16 k_huc6270_sprite_front = 0x0200;
static const int k_huc6270_map_read_dots = 27;
static const int k_huc6270_tile_read_dots[2] = { 15, 13 };

static const int k_huc6270_sprite_width[2] = { 16, 32 };
static const int k_huc6270_sprite_height[4] = { 16, 32, 64, 64 };
static const int k_huc6270_sprite_mask_width[2] = { 0xFFFF, 0xFFFE };
static const int k_huc6270_sprite_mask_height[4] = { 0xFFFF, 0xFFFD, 0xFFF9, 0xFFF9 };

static const char* const k_register_names_aligned[32] = {
    "MAWR ", "MARR ", "VWR  ", "???  ", "???  ", "CR   ", "RCR  ", "BXR  ",
    "BYR  ", "MWR  ", "HSR  ", "HDR  ", "VSR  ", "VDR  ", "VCR  ", "DCR  ",
    "SOUR ", "DESR ", "LENR ", "DVSSR", "???  ", "???  ", "???  ", "???  ",
    "???  ", "???  ", "???  ", "???  ", "???  ", "???  ", "???  ", "???  " };

static const char* const k_register_names[32] = {
    "MAWR", "MARR", "VWR",  "???",   "???",  "CR",   "RCR", "BXR",
    "BYR",  "MWR",  "HSR",  "HDR",   "VSR",  "VDR",  "VCR", "DCR",
    "SOUR", "DESR", "LENR", "DVSSR", "???" , "???" , "???", "???",
    "???",  "???",  "???",  "???",   "???",  "???",  "???", "???" };

#include "huc6270_inline.h"

#endif /* HUC6270_H */
