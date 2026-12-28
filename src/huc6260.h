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

#ifndef HUC6260_H
#define HUC6260_H

#include <iostream>
#include <fstream>
#include "common.h"

#define HUC6260_LINE_LENGTH 1365
#define HUC6260_LINES 263
#define HUC6260_HSYNC_LENGTH 237
#define HUC6260_OUTPUT_DOTS 18
#define HUC6260_LASERACTIVE_WIDTH 1176
#define HUC6260_LASERACTIVE_WIDTH_SCALE 3
#define HUC6260_LASERACTIVE_PIXEL_WIDTH (HUC6260_LASERACTIVE_WIDTH / HUC6260_LASERACTIVE_WIDTH_SCALE)
#define HUC6260_LASERACTIVE_DEFAULT_WIDTH 348
#define HUC6260_LASERACTIVE_PIXEL_START ((HUC6260_LASERACTIVE_PIXEL_WIDTH - HUC6260_LASERACTIVE_DEFAULT_WIDTH) / 2)
#define HUC6260_LASERACTIVE_PIXEL_END (HUC6260_LASERACTIVE_PIXEL_START + HUC6260_LASERACTIVE_DEFAULT_WIDTH - 1)
#define HUC6260_LASERACTIVE_SCANLINE_START 22
#define HUC6260_LASERACTIVE_SCANLINE_END 261
#define HUC6260_SQUARE_PIXEL_CLOCKS 3.5f
#define HUC6260_PIXEL_BW 0x0200
#define HUC6260_PALETTE_SIZE 1024

class HuC6202;
class HuC6280;
class Random;
class TraceLogger;
class LaserActive;

class HuC6260
{
public:
    struct HuC6260_State
    {
        u8* CR;
        u16* CTA;
        s32* HPOS;
        s32* VPOS;
        bool* HSYNC;
        bool* VSYNC;
    };

    enum HuC6260_Speed
    {
        HuC6260_SPEED_5_36_MHZ,
        HuC6260_SPEED_7_16_MHZ,
        HuC6260_SPEED_10_8_MHZ,
    };

    enum HuC6260_Palette
    {
        HuC6260_PALETTE_STANDARD_RGB = 0,
        HuC6260_PALETTE_TURBOXRAY,
        HuC6260_PALETTE_KITRINX,
        HuC6260_PALETTE_CUSTOM,
        HuC6260_PALETTE_COUNT
    };

public:
    HuC6260(HuC6202* huc6202, HuC6280* huc6280, Random* random, LaserActive* laseractive);
    ~HuC6260();
    void Init(GG_Pixel_Format pixel_format = GG_PIXEL_RGBA8888);
    void Reset();
    void ResetFrame();
    template <bool is_sgx, bool is_laseractive = false>
    bool Clock(u32 cycles);
    u8 ReadRegister(u16 address);
    void WriteRegister(u16 address, u8 value);
    HuC6260_State* GetState();
    HuC6260_Speed GetSpeed();
    s32 GetClock();
    void HoldPixels(s32 end, s32 cycles, s32 cycle_clocks);
    void UpdateNextClock();
    int GetClockDivider();
    s32 GetDotClock();
    s32 GetLineDots();
    s32 GetLine();
    s32 GetLineHold();
    int GetTotalLines();
    void UpdateLineEnd();
    void LookAtFrameLength();
    void SynchronizeDots();
    void ChangeSpeed(bool is_laseractive);
    void ChangeDots(s32 clock, s32 old_divider);
    bool IsDotHeld(s32 phase);
    u16* GetColorTable();
    void SetBuffer(u8* frame_buffer);
    u8* GetBuffer();
    int GetCurrentWidth();
    int GetCurrentHeight();
    void GetScreenBounds(int* start_x, int* end_x, int* start_y, int* end_y);
    int GetWidthScale();
    float GetPixelAspectRatio();
    bool IsScaledWidth();
    int GetTexelClocks();
    int GetLineClockDivider(int row);
    float GetChromaOrigin();
    void GetActiveRegion(int* x, int* y, int* width, int* height);
    void GetBorderColor(u8* rgb);
    bool IsLowPassActive();
    bool IsBlackAndWhite();
    void SetBlackAndWhiteEnabled(bool enabled);
    void SetScanlineStart(int scanline_start);
    void SetScanlineEnd(int scanline_end);
    void SetLaserActiveScanlines(int start, int end);
    void SetLaserActivePixels(int start, int end);
    void SetOverscan(int overscan);
    GG_Pixel_Format GetPixelFormat();
    void SetResetValue(int value);
    void SetDotPhase(int phase);
    void SetStartLine(int line);
    void SetTraceLogger(TraceLogger* trace_logger);
    void SetPalette(int palette);
    void SetCustomPalette(const u8* data, int count = 512);
    void SetLowPassFilter(bool enabled, float intensity, float cutoff_mhz, bool speed_5_36, bool speed_7_16, bool speed_10_8);
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version = GG_SAVESTATE_VERSION);
    void SaveLaserActiveState(std::ostream& stream);
    void LoadLaserActiveState(std::istream& stream);

private:
    void TraceVceEvent(u8 event);
    void LogVceEvent(u8 event);
    void InitPalettes();
    void InitGrayscalePalette(int palette);
    void AdjustForMultipleDividers();
    template <bool is_sgx, bool is_laseractive>
    NO_INLINE bool ClockEvents(u32 cycles);
    template <bool is_sgx, bool is_laseractive>
    void ClockDots(s32 clock);
    template <bool is_laseractive>
    bool EndLine();
    void RenderFrame();
    template <int BPP>
    void RenderFrameTemplate();
    void CalculateScreenBounds();
    void ResetCrop();
    void UpdateCropBounds();
    void CropFrame(bool multiple_speeds);
    void SanitizeState();
    void LatchBlackAndWhite();
    void SplitLine(s32 old_speed, s32 old_dots);
    s32 GetOutputDelay(s32 divider);
    void RepeatHeldPixels();
    template <int BPP>
    void ApplyLowPassFilter(u8* buffer = NULL, int width = 0, int height = 0, int speed = -1);
    float GetLowPassAlpha(int speed);
    void RenderLaserActiveLine(int source_y);
    u8 RGB565Component(u8 value, u16 max);
    u16 PackRGB565(u8 red, u8 green, u8 blue);
    u8 RoundToByte(float value);

private:
    HuC6202* m_huc6202;
    HuC6280* m_huc6280;
    Random* m_random;
    TraceLogger* m_trace_logger;
    LaserActive* m_laseractive;
    HuC6260_State m_state;
    u8 m_control_register;
    u16 m_color_table_address;
    s32 m_speed;
    s32 m_clock_divider;
    u16 m_color_table[512] = {};
    u8* m_frame_buffer;
    alignas(u16) u8 m_scale_buffer[2048 * 512 * 4] = {};
    u16 m_vce_buffer[1024 * 512] = {};
    s32 m_line_speed[HUC6260_LINES + 1] = {};
    u8 m_laseractive_classification[683 * (HUC6260_LINES + 1)] = {};
    u8 m_laseractive_output_classification[HUC6260_LASERACTIVE_WIDTH] = {};
    u8 m_laseractive_line_state[(HUC6260_LINES + 1) * 8] = {};
    bool m_multiple_speeds;
    bool m_scaled_width;
    s32 m_frame_speed;
    bool m_active_line;
    s32 m_speed_clock;
    bool m_laseractive_captured;
    s32 m_hpos;
    s32 m_next_clock;
    s32 m_vpos;
    s32 m_pixel_index;
    s32 m_pixel_x;
    bool m_hsync;
    bool m_vsync;
    s32 m_total_lines;
    s32 m_line_end;
    s32 m_dot_clock;
    s32 m_line_dots;
    s32 m_line_hold;
    s32 m_hold_start;
    s32 m_hold_end;
    u16 m_hold_pixel;
    u16 m_bw;
    bool m_bw_line;
    bool m_bw_enabled;
    int m_overscan;
    bool m_auto_crop;
    s32 m_crop_min;
    s32 m_crop_max;
    s32 m_crop_start;
    s32 m_crop_end;
    int m_crop_width;
    int m_crop_offset_clocks;
    int m_scanline_start;
    int m_scanline_end;
    int m_laseractive_scanline_start;
    int m_laseractive_scanline_end;
    int m_laseractive_pixel_start;
    int m_laseractive_width;
    GG_Pixel_Format m_pixel_format;
    u8 m_rgba888_palette[HuC6260_PALETTE_COUNT][HUC6260_PALETTE_SIZE][4] = {};
    u16 m_rgb565_palette[HuC6260_PALETTE_COUNT][HUC6260_PALETTE_SIZE] = {};
    int m_reset_value;
    int m_dot_phase;
    int m_start_line;
    int m_palette;
    int m_screen_start_x;
    int m_screen_end_x;
    int m_screen_start_y;
    int m_screen_end_y;
    bool m_lowpass_enabled;
    float m_lowpass_intensity;
    float m_lowpass_cutoff_mhz;
    bool m_lowpass_speed[3];
};

INLINE double huc6260_get_frame_rate(int total_lines)
{
    return (double)GG_MASTER_CLOCK_RATE / ((double)HUC6260_LINE_LENGTH * total_lines);
}

static const HuC6260::HuC6260_Speed k_huc6260_speed[4] = {
    HuC6260::HuC6260_SPEED_5_36_MHZ, HuC6260::HuC6260_SPEED_7_16_MHZ,
    HuC6260::HuC6260_SPEED_10_8_MHZ, HuC6260::HuC6260_SPEED_10_8_MHZ };

static const int k_huc6260_length_line = 255;
static const int k_huc6260_length_clock = 28;
static const int k_huc6260_never = 0x40000000;
static const int k_huc6260_write_clocks = 4;
static const int k_huc6260_hold_clock = 5;
static const int k_huc6260_dot_phases = 3;
static const int k_huc6260_divider[4] = { 4, 3, 2, 2 };
static const int k_huc6260_full_line_width[4] = { 342, 455, 683, 683 };
static const int k_huc6260_line_width[2][4] = {
    { 256, 341, 512, 512 },
    { 256 + 24, 341 + 32, 512 + 48, 512 + 48 } };
static const int k_huc6260_line_start[2][4] = {
    { 42 + 24, 42 + 48, 42 + 96, 42 + 96 },
    { 42 + 24 - 12, 42 + 48 - 16, 42 + 96 - 24, 42 + 96 - 24 } };
static const int k_huc6260_line_end[2][4] = {
    { 256 + 42 + 24, 341 + 42 + 48, 512 + 42 + 96, 512 + 42 + 96 },
    { 256 + 24 + 42 + 24 - 12, 341 + 32 + 42 + 48 - 16, 512 + 48 + 42 + 96 - 24, 512 + 48 + 42 + 96 - 24 } };
static const int k_huc6260_scaling_width[2] = { 1024, 1120 };
static const int k_huc6260_crop_min_clocks[4] = { 256 * 4, 320 * 3, 512 * 2, 512 * 2 };

static const uint8_t k_rgb888_palette_turboxray[512 * 3] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x00, 0x02,
    0x38, 0x00, 0x00, 0x51, 0x01, 0x05, 0x71, 0x00,
    0x02, 0x89, 0x02, 0x07, 0xaa, 0x00, 0x04, 0xc2,
    0x1b, 0x00, 0x00, 0x1f, 0x05, 0x21, 0x1b, 0x02,
    0x39, 0x20, 0x08, 0x5a, 0x1c, 0x05, 0x72, 0x21,
    0x0a, 0x92, 0x1d, 0x07, 0xab, 0x22, 0x0d, 0xcb,
    0x3e, 0x08, 0x09, 0x3a, 0x05, 0x22, 0x3f, 0x0a,
    0x42, 0x3b, 0x08, 0x5a, 0x3f, 0x0d, 0x7b, 0x3c,
    0x0a, 0x93, 0x40, 0x10, 0xb4, 0x3d, 0x0d, 0xcc,
    0x59, 0x08, 0x0a, 0x55, 0x05, 0x22, 0x5a, 0x0b,
    0x43, 0x56, 0x08, 0x5b, 0x5a, 0x0d, 0x7c, 0x57,
    0x0a, 0x94, 0x5b, 0x10, 0xb4, 0x58, 0x0d, 0xcd,
    0x74, 0x08, 0x0b, 0x78, 0x0e, 0x2b, 0x75, 0x0b,
    0x44, 0x79, 0x10, 0x64, 0x76, 0x0d, 0x7c, 0x7a,
    0x13, 0x9d, 0x76, 0x10, 0xb5, 0x7b, 0x15, 0xd6,
    0x97, 0x10, 0x14, 0x93, 0x0e, 0x2c, 0x98, 0x13,
    0x4d, 0x94, 0x10, 0x65, 0x99, 0x16, 0x85, 0x95,
    0x13, 0x9e, 0x9a, 0x18, 0xbe, 0x96, 0x15, 0xd7,
    0xb2, 0x11, 0x15, 0xae, 0x0e, 0x2d, 0xb3, 0x13,
    0x4d, 0xaf, 0x10, 0x66, 0xb4, 0x16, 0x86, 0xb0,
    0x13, 0x9f, 0xb5, 0x18, 0xbf, 0xb1, 0x15, 0xd7,
    0xcd, 0x11, 0x15, 0xd2, 0x16, 0x36, 0xce, 0x13,
    0x4e, 0xd2, 0x19, 0x6f, 0xcf, 0x16, 0x87, 0xd3,
    0x1b, 0xa8, 0xd0, 0x18, 0xc0, 0xd4, 0x1e, 0xe0,
    0x09, 0x23, 0x07, 0x05, 0x20, 0x20, 0x0a, 0x26,
    0x40, 0x06, 0x23, 0x58, 0x0b, 0x28, 0x79, 0x07,
    0x25, 0x91, 0x0c, 0x2b, 0xb2, 0x08, 0x28, 0xca,
    0x24, 0x23, 0x08, 0x20, 0x20, 0x20, 0x25, 0x26,
    0x41, 0x21, 0x23, 0x59, 0x26, 0x28, 0x7a, 0x22,
    0x26, 0x92, 0x27, 0x2b, 0xb2, 0x23, 0x28, 0xcb,
    0x3f, 0x23, 0x09, 0x44, 0x29, 0x29, 0x40, 0x26,
    0x42, 0x45, 0x2b, 0x62, 0x41, 0x28, 0x7a, 0x45,
    0x2e, 0x9b, 0x42, 0x2b, 0xb3, 0x46, 0x30, 0xd4,
    0x62, 0x2c, 0x12, 0x5f, 0x29, 0x2a, 0x63, 0x2e,
    0x4b, 0x60, 0x2b, 0x63, 0x64, 0x31, 0x84, 0x60,
    0x2e, 0x9c, 0x65, 0x33, 0xbc, 0x61, 0x30, 0xd5,
    0x7d, 0x2c, 0x13, 0x7a, 0x29, 0x2b, 0x7e, 0x2e,
    0x4c, 0x7b, 0x2b, 0x64, 0x7f, 0x31, 0x84, 0x7b,
    0x2e, 0x9d, 0x80, 0x33, 0xbd, 0x7c, 0x31, 0xd5,
    0x98, 0x2c, 0x14, 0x9d, 0x31, 0x34, 0x99, 0x2e,
    0x4c, 0x9e, 0x34, 0x6d, 0x9a, 0x31, 0x85, 0x9f,
    0x36, 0xa6, 0x9b, 0x34, 0xbe, 0x9f, 0x39, 0xde,
    0xbc, 0x34, 0x1d, 0xb8, 0x31, 0x35, 0xbc, 0x37,
    0x55, 0xb9, 0x34, 0x6e, 0xbd, 0x39, 0x8e, 0xba,
    0x36, 0xa6, 0xbe, 0x3c, 0xc7, 0xbb, 0x39, 0xdf,
    0xd7, 0x34, 0x1d, 0xd3, 0x31, 0x36, 0xd8, 0x37,
    0x56, 0xd4, 0x34, 0x6e, 0xd8, 0x39, 0x8f, 0xd5,
    0x37, 0xa7, 0xd9, 0x3c, 0xc8, 0xd6, 0x39, 0xe0,
    0x0a, 0x3f, 0x07, 0x0f, 0x44, 0x27, 0x0b, 0x41,
    0x40, 0x10, 0x46, 0x60, 0x0c, 0x44, 0x79, 0x11,
    0x49, 0x99, 0x0d, 0x46, 0xb1, 0x12, 0x4c, 0xd2,
    0x2e, 0x47, 0x10, 0x2a, 0x44, 0x28, 0x2f, 0x49,
    0x49, 0x2b, 0x47, 0x61, 0x2f, 0x4c, 0x82, 0x2c,
    0x49, 0x9a, 0x28, 0x46, 0xb2, 0x2d, 0x4c, 0xd3,
    0x49, 0x47, 0x11, 0x45, 0x44, 0x29, 0x4a, 0x4a,
    0x4a, 0x46, 0x47, 0x62, 0x4a, 0x4c, 0x82, 0x47,
    0x49, 0x9b, 0x4b, 0x4f, 0xbb, 0x48, 0x4c, 0xd3,
    0x64, 0x47, 0x12, 0x68, 0x4c, 0x32, 0x65, 0x4a,
    0x4a, 0x69, 0x4f, 0x6b, 0x65, 0x4c, 0x83, 0x6a,
    0x52, 0xa4, 0x66, 0x4f, 0xbc, 0x6b, 0x54, 0xdc,
    0x87, 0x4f, 0x1b, 0x83, 0x4d, 0x33, 0x88, 0x52,
    0x53, 0x84, 0x4f, 0x6c, 0x89, 0x55, 0x8c, 0x85,
    0x52, 0xa4, 0x81, 0x4f, 0xbd, 0x86, 0x54, 0xdd,
    0xa2, 0x50, 0x1b, 0x9e, 0x4d, 0x34, 0xa3, 0x52,
    0x54, 0x9f, 0x4f, 0x6c, 0xa4, 0x55, 0x8d, 0xa0,
    0x52, 0xa5, 0xa5, 0x57, 0xc6, 0xa1, 0x54, 0xde,
    0xbd, 0x50, 0x1c, 0xc2, 0x55, 0x3d, 0xbe, 0x52,
    0x55, 0xc2, 0x58, 0x75, 0xbf, 0x55, 0x8e, 0xc3,
    0x5a, 0xae, 0xc0, 0x57, 0xc6, 0xc4, 0x5d, 0xe7,
    0xe0, 0x58, 0x25, 0xdd, 0x55, 0x3d, 0xe1, 0x5a,
    0x5e, 0xdd, 0x58, 0x76, 0xda, 0x55, 0x8e, 0xde,
    0x5a, 0xaf, 0xdb, 0x57, 0xc7, 0xdf, 0x5d, 0xe8,
    0x14, 0x62, 0x0f, 0x10, 0x5f, 0x27, 0x15, 0x65,
    0x48, 0x11, 0x62, 0x60, 0x16, 0x67, 0x80, 0x12,
    0x64, 0x99, 0x17, 0x6a, 0xb9, 0x13, 0x67, 0xd1,
    0x2f, 0x62, 0x10, 0x34, 0x68, 0x30, 0x30, 0x65,
    0x48, 0x34, 0x6a, 0x69, 0x31, 0x67, 0x81, 0x35,
    0x6d, 0xa2, 0x32, 0x6a, 0xba, 0x36, 0x6f, 0xda,
    0x4a, 0x62, 0x10, 0x4f, 0x68, 0x31, 0x4b, 0x65,
    0x49, 0x4f, 0x6a, 0x6a, 0x4c, 0x67, 0x82, 0x50,
    0x6d, 0xa2, 0x4d, 0x6a, 0xbb, 0x51, 0x6f, 0xdb,
    0x6d, 0x6b, 0x19, 0x6a, 0x68, 0x32, 0x6e, 0x6d,
    0x52, 0x6a, 0x6a, 0x6a, 0x6f, 0x70, 0x8b, 0x6b,
    0x6d, 0xa3, 0x70, 0x72, 0xc4, 0x6c, 0x70, 0xdc,
    0x88, 0x6b, 0x1a, 0x8d, 0x70, 0x3b, 0x89, 0x6d,
    0x53, 0x8e, 0x73, 0x73, 0x8a, 0x70, 0x8c, 0x8f,
    0x75, 0xac, 0x8b, 0x72, 0xc5, 0x8f, 0x78, 0xe5,
    0xa3, 0x6b, 0x1b, 0xa8, 0x70, 0x3b, 0xa4, 0x6d,
    0x54, 0xa9, 0x73, 0x74, 0xa5, 0x70, 0x8d, 0xaa,
    0x75, 0xad, 0xa6, 0x73, 0xc5, 0xaa, 0x78, 0xe6,
    0xc7, 0x73, 0x24, 0xc3, 0x70, 0x3c, 0xc7, 0x76,
    0x5d, 0xc4, 0x73, 0x75, 0xc8, 0x78, 0x96, 0xc5,
    0x76, 0xae, 0xc9, 0x7b, 0xce, 0xc5, 0x78, 0xe7,
    0xe2, 0x73, 0x25, 0xe6, 0x79, 0x45, 0xe2, 0x76,
    0x5e, 0xe7, 0x7b, 0x7e, 0xe3, 0x78, 0x96, 0xe8,
    0x7e, 0xb7, 0xe4, 0x7b, 0xcf, 0xe9, 0x80, 0xf0,
    0x15, 0x7e, 0x0e, 0x1a, 0x83, 0x2f, 0x16, 0x80,
    0x47, 0x1b, 0x86, 0x68, 0x17, 0x83, 0x80, 0x1c,
    0x88, 0xa0, 0x18, 0x85, 0xb9, 0x1c, 0x8b, 0xd9,
    0x39, 0x86, 0x17, 0x35, 0x83, 0x30, 0x39, 0x88,
    0x50, 0x36, 0x86, 0x68, 0x3a, 0x8b, 0x89, 0x37,
    0x88, 0xa1, 0x3b, 0x8e, 0xc2, 0x37, 0x8b, 0xda,
    0x54, 0x86, 0x18, 0x58, 0x8b, 0x39, 0x54, 0x89,
    0x51, 0x59, 0x8e, 0x71, 0x55, 0x8b, 0x8a, 0x5a,
    0x91, 0xaa, 0x56, 0x8e, 0xc3, 0x5b, 0x93, 0xe3,
    0x6f, 0x86, 0x19, 0x73, 0x8c, 0x39, 0x6f, 0x89,
    0x52, 0x74, 0x8e, 0x72, 0x70, 0x8b, 0x8b, 0x75,
    0x91, 0xab, 0x71, 0x8e, 0xc3, 0x76, 0x93, 0xe4,
    0x92, 0x8e, 0x22, 0x8e, 0x8c, 0x3a, 0x93, 0x91,
    0x5b, 0x8f, 0x8e, 0x73, 0x94, 0x94, 0x94, 0x90,
    0x91, 0xac, 0x94, 0x96, 0xcc, 0x91, 0x93, 0xe5,
    0xad, 0x8f, 0x23, 0xb1, 0x94, 0x43, 0xae, 0x91,
    0x5c, 0xb2, 0x97, 0x7c, 0xaf, 0x94, 0x94, 0xb3,
    0x99, 0xb5, 0xaf, 0x96, 0xcd, 0xb4, 0x9c, 0xee,
    0xc8, 0x8f, 0x24, 0xcc, 0x94, 0x44, 0xc9, 0x91,
    0x5c, 0xcd, 0x97, 0x7d, 0xca, 0x94, 0x95, 0xce,
    0x99, 0xb6, 0xca, 0x96, 0xce, 0xcf, 0x9c, 0xee,
    0xeb, 0x97, 0x2d, 0xe7, 0x94, 0x45, 0xec, 0x9a,
    0x65, 0xe8, 0x97, 0x7e, 0xed, 0x9c, 0x9e, 0xe9,
    0x99, 0xb6, 0xee, 0x9f, 0xd7, 0xea, 0x9c, 0xef,
    0x1f, 0xa1, 0x16, 0x23, 0xa7, 0x37, 0x20, 0xa4,
    0x4f, 0x24, 0xa9, 0x70, 0x21, 0xa6, 0x88, 0x25,
    0xac, 0xa8, 0x21, 0xa9, 0xc1, 0x1e, 0xa6, 0xd9,
    0x3a, 0xa1, 0x17, 0x3e, 0xa7, 0x38, 0x3b, 0xa4,
    0x50, 0x3f, 0xa9, 0x70, 0x3c, 0xa6, 0x89, 0x40,
    0xac, 0xa9, 0x3c, 0xa9, 0xc1, 0x41, 0xae, 0xe2,
    0x5d, 0xaa, 0x20, 0x59, 0xa7, 0x38, 0x5e, 0xac,
    0x59, 0x5a, 0xa9, 0x71, 0x5f, 0xaf, 0x92, 0x5b,
    0xac, 0xaa, 0x60, 0xb1, 0xca, 0x5c, 0xae, 0xe3,
    0x78, 0xaa, 0x21, 0x7d, 0xaf, 0x41, 0x79, 0xac,
    0x5a, 0x7e, 0xb2, 0x7a, 0x7a, 0xaf, 0x92, 0x76,
    0xac, 0xab, 0x7b, 0xb1, 0xcb, 0x77, 0xaf, 0xe3,
    0x93, 0xaa, 0x22, 0x98, 0xaf, 0x42, 0x94, 0xac,
    0x5a, 0x99, 0xb2, 0x7b, 0x95, 0xaf, 0x93, 0x99,
    0xb4, 0xb4, 0x96, 0xb2, 0xcc, 0x9a, 0xb7, 0xec,
    0xb6, 0xb2, 0x2b, 0xb3, 0xaf, 0x43, 0xb7, 0xb5,
    0x63, 0xb4, 0xb2, 0x7c, 0xb8, 0xb7, 0x9c, 0xb4,
    0xb4, 0xb4, 0xb9, 0xba, 0xd5, 0xb5, 0xb7, 0xed,
    0xd1, 0xb2, 0x2b, 0xd6, 0xb8, 0x4c, 0xd2, 0xb5,
    0x64, 0xd7, 0xba, 0x85, 0xd3, 0xb7, 0x9d, 0xcf,
    0xb5, 0xb5, 0xd4, 0xba, 0xd6, 0xd0, 0xb7, 0xee,
    0xec, 0xb2, 0x2c, 0xf1, 0xb8, 0x4d, 0xed, 0xb5,
    0x65, 0xf2, 0xba, 0x85, 0xee, 0xb8, 0x9e, 0xf3,
    0xbd, 0xbe, 0xef, 0xba, 0xd7, 0xf4, 0xbf, 0xf7,
    0x28, 0xc5, 0x1e, 0x25, 0xc2, 0x36, 0x29, 0xc7,
    0x57, 0x26, 0xc5, 0x6f, 0x2a, 0xca, 0x90, 0x26,
    0xc7, 0xa8, 0x2b, 0xcd, 0xc8, 0x27, 0xca, 0xe1,
    0x43, 0xc5, 0x1f, 0x40, 0xc2, 0x37, 0x44, 0xc8,
    0x58, 0x41, 0xc5, 0x70, 0x45, 0xca, 0x90, 0x42,
    0xc7, 0xa9, 0x46, 0xcd, 0xc9, 0x42, 0xca, 0xe1,
    0x5f, 0xc5, 0x20, 0x63, 0xca, 0x40, 0x5f, 0xc8,
    0x58, 0x64, 0xcd, 0x79, 0x60, 0xca, 0x91, 0x65,
    0xd0, 0xb2, 0x61, 0xcd, 0xca, 0x66, 0xd2, 0xea,
    0x82, 0xcd, 0x29, 0x7e, 0xcb, 0x41, 0x83, 0xd0,
    0x61, 0x7f, 0xcd, 0x7a, 0x83, 0xd3, 0x9a, 0x80,
    0xd0, 0xb2, 0x84, 0xd5, 0xd3, 0x81, 0xd2, 0xeb,
    0x9d, 0xce, 0x29, 0x99, 0xcb, 0x42, 0x9e, 0xd0,
    0x62, 0x9a, 0xcd, 0x7a, 0x9e, 0xd3, 0x9b, 0x9b,
    0xd0, 0xb3, 0x9f, 0xd5, 0xd4, 0x9c, 0xd2, 0xec,
    0xb8, 0xce, 0x2a, 0xbc, 0xd3, 0x4b, 0xb9, 0xd0,
    0x63, 0xbd, 0xd6, 0x84, 0xb9, 0xd3, 0x9c, 0xbe,
    0xd8, 0xbc, 0xba, 0xd5, 0xd5, 0xbf, 0xdb, 0xf5,
    0xdb, 0xd6, 0x33, 0xd7, 0xd3, 0x4c, 0xdc, 0xd8,
    0x6c, 0xd8, 0xd6, 0x84, 0xdd, 0xdb, 0xa5, 0xd9,
    0xd8, 0xbd, 0xde, 0xde, 0xde, 0xda, 0xdb, 0xf6,
    0xf6, 0xd6, 0x34, 0xf2, 0xd3, 0x4c, 0xf7, 0xd9,
    0x6d, 0xf3, 0xd6, 0x85, 0xf8, 0xdb, 0xa6, 0xf4,
    0xd8, 0xbe, 0xf9, 0xde, 0xde, 0xf5, 0xdb, 0xf7,
    0x2a, 0xe0, 0x1e, 0x2e, 0xe6, 0x3e, 0x2b, 0xe3,
    0x56, 0x2f, 0xe8, 0x77, 0x2c, 0xe5, 0x8f, 0x30,
    0xeb, 0xb0, 0x2c, 0xe8, 0xc8, 0x31, 0xed, 0xe9,
    0x4d, 0xe9, 0x27, 0x49, 0xe6, 0x3f, 0x4e, 0xeb,
    0x5f, 0x4a, 0xe8, 0x78, 0x4f, 0xee, 0x98, 0x4b,
    0xeb, 0xb1, 0x50, 0xf0, 0xd1, 0x4c, 0xed, 0xe9,
    0x68, 0xe9, 0x27, 0x64, 0xe6, 0x40, 0x69, 0xeb,
    0x60, 0x65, 0xe8, 0x79, 0x6a, 0xee, 0x99, 0x66,
    0xeb, 0xb1, 0x6b, 0xf0, 0xd2, 0x67, 0xee, 0xea,
    0x83, 0xe9, 0x28, 0x88, 0xee, 0x49, 0x84, 0xeb,
    0x61, 0x88, 0xf1, 0x82, 0x85, 0xee, 0x9a, 0x89,
    0xf3, 0xba, 0x86, 0xf0, 0xd3, 0x8a, 0xf6, 0xf3,
    0xa6, 0xf1, 0x31, 0xa3, 0xee, 0x4a, 0xa7, 0xf4,
    0x6a, 0xa4, 0xf1, 0x82, 0xa8, 0xf6, 0xa3, 0xa4,
    0xf3, 0xbb, 0xa9, 0xf9, 0xdc, 0xa5, 0xf6, 0xf4,
    0xc1, 0xf1, 0x32, 0xbe, 0xee, 0x4a, 0xc2, 0xf4,
    0x6b, 0xbf, 0xf1, 0x83, 0xc3, 0xf6, 0xa4, 0xbf,
    0xf4, 0xbc, 0xc4, 0xf9, 0xdc, 0xc0, 0xf6, 0xf5,
    0xdc, 0xf1, 0x33, 0xe1, 0xf7, 0x53, 0xdd, 0xf4,
    0x6c, 0xe2, 0xf9, 0x8c, 0xde, 0xf6, 0xa4, 0xe3,
    0xfc, 0xc5, 0xdf, 0xf9, 0xdd, 0xe3, 0xfe, 0xfe,
    0xff, 0xfa, 0x3c, 0xfc, 0xf7, 0x54, 0xff, 0xfc,
    0x75, 0xfd, 0xf9, 0x8d, 0xff, 0xff, 0xad, 0xfe,
    0xfc, 0xc6, 0xff, 0xff, 0xe6, 0xff, 0xff, 0xff
};

// Composite palette by Kitrinx: https://github.com/Kitrinx/TG16_Palette
static const uint8_t k_rgb888_palette_composite[512][3] = {
    {   0,   0,   0 }, {   0,   0,  22 }, {   4,   2,  53 }, {   1,   0,  75 },
    {   7,   4, 106 }, {   5,   1, 128 }, {  11,   6, 159 }, {   9,   3, 181 },
    {  26,   0,   3 }, {  32,   5,  33 }, {  30,   2,  55 }, {  36,   7,  86 },
    {  34,   4, 108 }, {  40,   9, 139 }, {  37,   6, 161 }, {  43,  11, 192 },
    {  61,   8,  13 }, {  59,   5,  36 }, {  64,  10,  66 }, {  62,   7,  89 },
    {  68,  12, 119 }, {  66,   9, 141 }, {  72,  14, 172 }, {  69,  11, 194 },
    {  87,   9,  16 }, {  85,   5,  38 }, {  91,  10,  69 }, {  89,   7,  91 },
    {  94,  12, 122 }, {  92,   9, 144 }, {  98,  14, 175 }, {  96,  11, 197 },
    { 114,   9,  19 }, { 119,  14,  49 }, { 117,  11,  72 }, { 123,  16, 102 },
    { 121,  12, 124 }, { 127,  17, 155 }, { 124,  14, 177 }, { 130,  19, 208 },
    { 148,  17,  30 }, { 146,  14,  52 }, { 152,  19,  82 }, { 149,  16, 105 },
    { 155,  21, 135 }, { 153,  18, 158 }, { 159,  23, 188 }, { 157,  19, 210 },
    { 174,  17,  32 }, { 172,  14,  54 }, { 178,  19,  85 }, { 176,  16, 107 },
    { 182,  21, 138 }, { 179,  18, 160 }, { 185,  23, 191 }, { 183,  20, 213 },
    { 201,  17,  35 }, { 207,  22,  65 }, { 204,  19,  88 }, { 210,  24, 118 },
    { 208,  21, 140 }, { 214,  26, 171 }, { 212,  23, 193 }, { 218,  28, 224 },
    {   9,  36,   8 }, {   7,  33,  30 }, {  13,  38,  61 }, {  10,  35,  83 },
    {  16,  40, 114 }, {  14,  37, 136 }, {  20,  42, 167 }, {  17,  39, 189 },
    {  35,  36,  11 }, {  33,  33,  33 }, {  39,  38,  63 }, {  37,  35,  86 },
    {  42,  40, 116 }, {  40,  37, 139 }, {  46,  42, 169 }, {  44,  39, 191 },
    {  62,  36,  13 }, {  67,  41,  44 }, {  65,  38,  66 }, {  71,  43,  97 },
    {  69,  40, 119 }, {  75,  45, 149 }, {  72,  42, 172 }, {  78,  47, 202 },
    {  96,  44,  24 }, {  94,  41,  46 }, { 100,  46,  77 }, {  97,  43,  99 },
    { 103,  48, 130 }, { 101,  45, 152 }, { 107,  50, 183 }, { 105,  47, 205 },
    { 122,  45,  27 }, { 120,  41,  49 }, { 126,  46,  80 }, { 124,  43, 102 },
    { 130,  48, 132 }, { 127,  45, 155 }, { 133,  50, 185 }, { 131,  47, 208 },
    { 149,  45,  29 }, { 155,  50,  60 }, { 152,  47,  82 }, { 158,  52, 113 },
    { 156,  48, 135 }, { 162,  54, 166 }, { 160,  50, 188 }, { 166,  55, 218 },
    { 183,  53,  40 }, { 181,  50,  62 }, { 187,  55,  93 }, { 185,  52, 115 },
    { 191,  57, 146 }, { 188,  54, 168 }, { 194,  59, 199 }, { 192,  56, 221 },
    { 210,  53,  43 }, { 207,  50,  65 }, { 213,  55,  96 }, { 211,  52, 118 },
    { 217,  57, 148 }, { 215,  54, 171 }, { 220,  59, 201 }, { 218,  56, 224 },
    {  10,  64,   8 }, {  15,  69,  38 }, {  13,  66,  61 }, {  19,  71,  91 },
    {  17,  68, 113 }, {  23,  73, 144 }, {  20,  69, 166 }, {  26,  74, 197 },
    {  44,  72,  19 }, {  42,  69,  41 }, {  48,  74,  71 }, {  45,  71,  94 },
    {  51,  76, 124 }, {  49,  73, 147 }, {  47,  70, 169 }, {  53,  75, 199 },
    {  70,  72,  21 }, {  68,  69,  43 }, {  74,  74,  74 }, {  72,  71,  96 },
    {  78,  76, 127 }, {  75,  73, 149 }, {  81,  78, 180 }, {  79,  75, 202 },
    {  97,  72,  24 }, { 103,  77,  54 }, { 100,  74,  77 }, { 106,  79, 107 },
    { 104,  76, 129 }, { 110,  81, 160 }, { 108,  78, 182 }, { 114,  83, 213 },
    { 131,  81,  35 }, { 129,  77,  57 }, { 135,  82,  87 }, { 133,  79, 110 },
    { 139,  84, 140 }, { 136,  81, 163 }, { 134,  78, 185 }, { 140,  83, 215 },
    { 158,  81,  37 }, { 155,  77,  60 }, { 161,  83,  90 }, { 159,  79, 112 },
    { 165,  84, 143 }, { 163,  81, 165 }, { 168,  86, 196 }, { 166,  83, 218 },
    { 184,  81,  40 }, { 190,  86,  70 }, { 188,  83,  93 }, { 193,  88, 123 },
    { 191,  85, 146 }, { 197,  90, 176 }, { 195,  86, 198 }, { 201,  92, 229 },
    { 218,  89,  51 }, { 216,  86,  73 }, { 222,  91, 104 }, { 220,  88, 126 },
    { 217,  85, 148 }, { 223,  90, 179 }, { 221,  87, 201 }, { 227,  92, 232 },
    {  18, 100,  16 }, {  16,  97,  38 }, {  22, 102,  69 }, {  20,  98,  91 },
    {  26, 103, 121 }, {  23, 100, 144 }, {  29, 105, 174 }, {  27, 102, 197 },
    {  45, 100,  18 }, {  51, 105,  49 }, {  48, 102,  71 }, {  54, 107, 102 },
    {  52, 104, 124 }, {  58, 109, 155 }, {  56, 105, 177 }, {  62, 111, 207 },
    {  71, 100,  21 }, {  77, 105,  51 }, {  75, 102,  74 }, {  81, 107, 104 },
    {  78, 104, 127 }, {  84, 109, 157 }, {  82, 106, 179 }, {  88, 111, 210 },
    { 106, 108,  32 }, { 103, 105,  54 }, { 109, 110,  85 }, { 107, 107, 107 },
    { 113, 112, 137 }, { 111, 109, 160 }, { 116, 114, 190 }, { 114, 111, 213 },
    { 132, 108,  34 }, { 138, 113,  65 }, { 136, 110,  87 }, { 141, 115, 118 },
    { 139, 112, 140 }, { 145, 117, 171 }, { 143, 114, 193 }, { 149, 119, 223 },
    { 158, 108,  37 }, { 164, 113,  68 }, { 162, 110,  90 }, { 168, 115, 120 },
    { 166, 112, 143 }, { 171, 117, 173 }, { 169, 114, 196 }, { 175, 119, 226 },
    { 193, 117,  48 }, { 190, 114,  70 }, { 196, 119, 101 }, { 194, 115, 123 },
    { 200, 121, 154 }, { 198, 117, 176 }, { 204, 122, 206 }, { 201, 119, 229 },
    { 219, 117,  50 }, { 225, 122,  81 }, { 223, 119, 103 }, { 229, 124, 134 },
    { 226, 121, 156 }, { 232, 126, 187 }, { 230, 123, 209 }, { 236, 128, 240 },
    {  19, 127,  15 }, {  25, 132,  46 }, {  23, 129,  68 }, {  29, 134,  99 },
    {  26, 131, 121 }, {  32, 136, 152 }, {  30, 133, 174 }, {  36, 138, 205 },
    {  54, 136,  26 }, {  51, 133,  49 }, {  57, 138,  79 }, {  55, 134, 101 },
    {  61, 140, 132 }, {  59, 136, 154 }, {  65, 141, 185 }, {  62, 138, 207 },
    {  80, 136,  29 }, {  86, 141,  59 }, {  84, 138,  82 }, {  89, 143, 112 },
    {  87, 140, 135 }, {  93, 145, 165 }, {  91, 142, 187 }, {  97, 147, 218 },
    { 106, 136,  32 }, { 112, 141,  62 }, { 110, 138,  84 }, { 116, 143, 115 },
    { 114, 140, 137 }, { 119, 145, 168 }, { 117, 142, 190 }, { 123, 147, 221 },
    { 141, 144,  42 }, { 139, 141,  65 }, { 144, 146,  95 }, { 142, 143, 118 },
    { 148, 148, 148 }, { 146, 145, 170 }, { 152, 150, 201 }, { 149, 147, 223 },
    { 167, 144,  45 }, { 173, 149,  76 }, { 171, 146,  98 }, { 177, 151, 128 },
    { 174, 148, 151 }, { 180, 153, 181 }, { 178, 150, 204 }, { 184, 155, 234 },
    { 193, 144,  48 }, { 199, 150,  78 }, { 197, 146, 100 }, { 203, 151, 131 },
    { 201, 148, 153 }, { 207, 153, 184 }, { 204, 150, 206 }, { 210, 155, 237 },
    { 228, 153,  58 }, { 226, 150,  81 }, { 232, 155, 111 }, { 229, 152, 134 },
    { 235, 157, 164 }, { 233, 153, 186 }, { 239, 158, 217 }, { 237, 155, 239 },
    {  28, 163,  23 }, {  34, 168,  54 }, {  32, 165,  76 }, {  38, 170, 107 },
    {  35, 167, 129 }, {  41, 172, 160 }, {  39, 169, 182 }, {  37, 166, 204 },
    {  54, 163,  26 }, {  60, 169,  57 }, {  58, 165,  79 }, {  64, 170, 109 },
    {  62, 167, 132 }, {  67, 172, 162 }, {  65, 169, 185 }, {  71, 174, 215 },
    {  89, 172,  37 }, {  87, 169,  59 }, {  92, 174,  90 }, {  90, 171, 112 },
    {  96, 176, 143 }, {  94, 172, 165 }, { 100, 178, 195 }, {  97, 174, 218 },
    { 115, 172,  40 }, { 121, 177,  70 }, { 119, 174,  92 }, { 125, 179, 123 },
    { 122, 176, 145 }, { 120, 173, 168 }, { 126, 178, 198 }, { 124, 174, 220 },
    { 141, 172,  42 }, { 147, 177,  73 }, { 145, 174,  95 }, { 151, 179, 126 },
    { 149, 176, 148 }, { 155, 181, 178 }, { 152, 178, 201 }, { 158, 183, 231 },
    { 176, 180,  53 }, { 174, 177,  75 }, { 180, 182, 106 }, { 177, 179, 128 },
    { 183, 184, 159 }, { 181, 181, 181 }, { 187, 186, 212 }, { 185, 183, 234 },
    { 202, 180,  56 }, { 208, 185,  86 }, { 206, 182, 108 }, { 212, 187, 139 },
    { 210, 184, 161 }, { 207, 181, 184 }, { 213, 186, 214 }, { 211, 183, 236 },
    { 229, 181,  58 }, { 235, 186,  89 }, { 232, 182, 111 }, { 238, 187, 142 },
    { 236, 184, 164 }, { 242, 189, 194 }, { 240, 186, 217 }, { 245, 191, 247 },
    {  37, 199,  31 }, {  35, 196,  54 }, {  40, 201,  84 }, {  38, 198, 107 },
    {  44, 203, 137 }, {  42, 200, 159 }, {  48, 205, 190 }, {  45, 202, 212 },
    {  63, 199,  34 }, {  61, 196,  56 }, {  67, 201,  87 }, {  64, 198, 109 },
    {  70, 203, 140 }, {  68, 200, 162 }, {  74, 205, 193 }, {  72, 202, 215 },
    {  89, 200,  37 }, {  95, 205,  67 }, {  93, 201,  89 }, {  99, 207, 120 },
    {  97, 203, 142 }, { 103, 208, 173 }, { 100, 205, 195 }, { 106, 210, 226 },
    { 124, 208,  47 }, { 122, 205,  70 }, { 128, 210, 100 }, { 125, 207, 123 },
    { 131, 212, 153 }, { 129, 209, 175 }, { 135, 214, 206 }, { 133, 210, 228 },
    { 150, 208,  50 }, { 148, 205,  72 }, { 154, 210, 103 }, { 152, 207, 125 },
    { 158, 212, 156 }, { 155, 209, 178 }, { 161, 214, 209 }, { 159, 211, 231 },
    { 177, 208,  53 }, { 183, 213,  83 }, { 180, 210, 106 }, { 186, 215, 136 },
    { 184, 212, 158 }, { 190, 217, 189 }, { 188, 214, 211 }, { 193, 219, 242 },
    { 211, 216,  64 }, { 209, 213,  86 }, { 215, 218, 116 }, { 213, 215, 139 },
    { 218, 220, 169 }, { 216, 217, 192 }, { 222, 222, 222 }, { 220, 219, 244 },
    { 238, 216,  66 }, { 235, 213,  88 }, { 241, 218, 119 }, { 239, 215, 141 },
    { 245, 220, 172 }, { 242, 217, 194 }, { 248, 222, 225 }, { 246, 219, 247 },
    {  37, 227,  31 }, {  43, 232,  62 }, {  41, 229,  84 }, {  47, 234, 115 },
    {  45, 231, 137 }, {  51, 236, 167 }, {  48, 233, 190 }, {  54, 238, 220 },
    {  72, 235,  42 }, {  70, 232,  64 }, {  76, 237,  95 }, {  73, 234, 117 },
    {  79, 239, 148 }, {  77, 236, 170 }, {  83, 241, 201 }, {  81, 238, 223 },
    {  98, 236,  45 }, {  96, 232,  67 }, { 102, 237,  97 }, { 100, 234, 120 },
    { 106, 239, 150 }, { 103, 236, 173 }, { 109, 241, 203 }, { 107, 238, 225 },
    { 125, 236,  47 }, { 131, 241,  78 }, { 128, 238, 100 }, { 134, 243, 131 },
    { 132, 239, 153 }, { 138, 244, 183 }, { 136, 241, 206 }, { 141, 246, 236 },
    { 159, 244,  58 }, { 157, 241,  80 }, { 163, 246, 111 }, { 161, 243, 133 },
    { 166, 248, 164 }, { 164, 245, 186 }, { 170, 250, 217 }, { 168, 246, 239 },
    { 186, 244,  61 }, { 183, 241,  83 }, { 189, 246, 114 }, { 187, 243, 136 },
    { 193, 248, 166 }, { 191, 245, 189 }, { 196, 250, 219 }, { 194, 247, 242 },
    { 212, 244,  63 }, { 218, 249,  94 }, { 215, 246, 116 }, { 221, 251, 147 },
    { 219, 248, 169 }, { 225, 253, 200 }, { 223, 250, 222 }, { 229, 255, 252 },
    { 246, 252,  74 }, { 244, 249,  96 }, { 250, 254, 127 }, { 248, 251, 149 },
    { 254, 255, 180 }, { 251, 253, 202 }, { 255, 255, 233 }, { 255, 255, 255 }
};

// Composite luma from Kitrinx's VCE color ROM dump: https://github.com/Kitrinx/TG16_Palette
static const u8 k_huc6260_composite_luma[512] = {
     0,  0,  1,  1,  2,  2,  3,  3,  1,  2,  2,  3,  3,  4,  4,  5,
     3,  3,  4,  4,  5,  5,  6,  6,  4,  4,  5,  5,  6,  6,  7,  7,
     5,  6,  6,  7,  7,  8,  8,  9,  7,  7,  8,  8,  9,  9, 10, 10,
     8,  8,  9,  9, 10, 10, 11, 11,  9, 10, 10, 11, 11, 12, 12, 13,
     3,  3,  4,  4,  5,  5,  6,  6,  4,  4,  5,  5,  6,  6,  7,  7,
     5,  6,  6,  7,  7,  8,  8,  9,  7,  7,  8,  8,  9,  9, 10, 10,
     8,  8,  9,  9, 10, 10, 11, 11,  9, 10, 10, 11, 11, 12, 12, 13,
    11, 11, 12, 12, 13, 13, 14, 14, 12, 12, 13, 13, 14, 14, 15, 15,
     5,  6,  6,  7,  7,  8,  8,  9,  7,  7,  8,  8,  9,  9,  9, 10,
     8,  8,  9,  9, 10, 10, 11, 11,  9, 10, 10, 11, 11, 12, 12, 13,
    11, 11, 12, 12, 13, 13, 13, 14, 12, 12, 13, 13, 14, 14, 15, 15,
    13, 14, 14, 15, 15, 16, 16, 17, 15, 15, 16, 16, 16, 17, 17, 18,
     8,  8,  9,  9, 10, 10, 11, 11,  9, 10, 10, 11, 11, 12, 12, 13,
    10, 11, 11, 12, 12, 13, 13, 14, 12, 12, 13, 13, 14, 14, 15, 15,
    13, 14, 14, 15, 15, 16, 16, 17, 14, 15, 15, 16, 16, 17, 17, 18,
    16, 16, 17, 17, 18, 18, 19, 19, 17, 18, 18, 19, 19, 20, 20, 21,
    10, 11, 11, 12, 12, 13, 13, 14, 12, 12, 13, 13, 14, 14, 15, 15,
    13, 14, 14, 15, 15, 16, 16, 17, 14, 15, 15, 16, 16, 17, 17, 18,
    16, 16, 17, 17, 18, 18, 19, 19, 17, 18, 18, 19, 19, 20, 20, 21,
    18, 19, 19, 20, 20, 21, 21, 22, 20, 20, 21, 21, 22, 22, 23, 23,
    13, 14, 14, 15, 15, 16, 16, 16, 14, 15, 15, 16, 16, 17, 17, 18,
    16, 16, 17, 17, 18, 18, 19, 19, 17, 18, 18, 19, 19, 19, 20, 20,
    18, 19, 19, 20, 20, 21, 21, 22, 20, 20, 21, 21, 22, 22, 23, 23,
    21, 22, 22, 23, 23, 23, 24, 24, 22, 23, 23, 24, 24, 25, 25, 26,
    16, 16, 17, 17, 18, 18, 19, 19, 17, 17, 18, 18, 19, 19, 20, 20,
    18, 19, 19, 20, 20, 21, 21, 22, 20, 20, 21, 21, 22, 22, 23, 23,
    21, 21, 22, 22, 23, 23, 24, 24, 22, 23, 23, 24, 24, 25, 25, 26,
    24, 24, 25, 25, 26, 26, 27, 27, 25, 25, 26, 26, 27, 27, 28, 28,
    18, 19, 19, 20, 20, 21, 21, 22, 20, 20, 21, 21, 22, 22, 23, 23,
    21, 21, 22, 22, 23, 23, 24, 24, 22, 23, 23, 24, 24, 25, 25, 26,
    24, 24, 25, 25, 26, 26, 27, 27, 25, 25, 26, 26, 27, 27, 28, 28,
    26, 27, 27, 28, 28, 29, 29, 30, 28, 28, 29, 29, 30, 30, 31, 31
};

#include "huc6260_inline.h"

#endif /* HUC6260_H */
