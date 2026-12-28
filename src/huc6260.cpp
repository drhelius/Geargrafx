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

#include <assert.h>
#include <stdlib.h>
#include "huc6260.h"
#include "random.h"
#include "trace_logger.h"
#include "laseractive.h"

HuC6260::HuC6260(HuC6202* huc6202, HuC6280* huc6280, Random* random, LaserActive* laseractive)
{
    m_huc6280 = huc6280;
    m_huc6202 = huc6202;
    m_random = random;
    m_laseractive = laseractive;
    InitPointer(m_trace_logger);
    m_pixel_format = GG_PIXEL_RGBA8888;
    m_state.CR = &m_control_register;
    m_state.CTA = &m_color_table_address;
    m_state.HPOS = &m_hpos;
    m_state.VPOS = &m_vpos;
    m_state.HSYNC = &m_hsync;
    m_state.VSYNC = &m_vsync;
    m_overscan = 0;
    m_auto_crop = false;
    m_scanline_start = 0;
    m_scanline_end = 241;
    m_laseractive_scanline_start = HUC6260_LASERACTIVE_SCANLINE_START;
    m_laseractive_scanline_end = HUC6260_LASERACTIVE_SCANLINE_END;
    m_laseractive_pixel_start = HUC6260_LASERACTIVE_PIXEL_START;
    m_laseractive_width = HUC6260_LASERACTIVE_DEFAULT_WIDTH * HUC6260_LASERACTIVE_WIDTH_SCALE;
    m_reset_value = -1;
    m_dot_phase = -1;
    m_start_line = -1;
    m_palette = 0;
    m_speed = HuC6260_SPEED_5_36_MHZ;
    m_speed_clock = k_huc6260_never;
    m_laseractive_captured = false;
    m_bw = 0;
    m_bw_line = false;
    m_bw_enabled = true;
    InitPointer(m_frame_buffer);
    m_lowpass_enabled = false;
    m_lowpass_intensity = 1.0f;
    m_lowpass_cutoff_mhz = 5.0f;
    m_lowpass_speed[0] = false;
    m_lowpass_speed[1] = true;
    m_lowpass_speed[2] = true;

    CalculateScreenBounds();
    ResetCrop();
}

HuC6260::~HuC6260()
{
}

void HuC6260::Init(GG_Pixel_Format pixel_format)
{
    m_pixel_format = pixel_format;
    InitPalettes();
    Reset();
}

void HuC6260::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void HuC6260::LogVceEvent(u8 event)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_VCE;
    e.vce.event = event;

    switch (event)
    {
        case TRACE_VCE_CONTROL_WRITE:
            e.vce.value = m_control_register;
            break;
        case TRACE_VCE_COLOR_WRITE:
            e.vce.reg = m_color_table_address;
            e.vce.value = m_color_table[m_color_table_address];
            break;
        case TRACE_VCE_VSYNC_START:
        case TRACE_VCE_VSYNC_END:
            e.vce.value = (u16)m_vpos;
            break;
        default:
            break;
    }

    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
#endif
}

void HuC6260::InitPalettes()
{
    for (int i = 0; i < 512; i++)
    {
        u8 green = ((i >> 6) & 0x07) * 255 / 7;
        u8 red = ((i >> 3) & 0x07) * 255 / 7;
        u8 blue = (i & 0x07) * 255 / 7;
        m_rgba888_palette[HuC6260_PALETTE_STANDARD_RGB][i][0] = red;
        m_rgba888_palette[HuC6260_PALETTE_STANDARD_RGB][i][1] = green;
        m_rgba888_palette[HuC6260_PALETTE_STANDARD_RGB][i][2] = blue;
        m_rgba888_palette[HuC6260_PALETTE_STANDARD_RGB][i][3] = 255;

        // Custom palette defaults to standard RGB
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][0] = red;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][1] = green;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][2] = blue;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][3] = 255;

        green = ((i >> 6) & 0x07) * 63 / 7;
        red = ((i >> 3) & 0x07) * 31 / 7;
        blue = (i & 0x07) * 31 / 7;
        u16 rgb565 = (red << 11) | (green << 5) | blue;
        m_rgb565_palette[HuC6260_PALETTE_STANDARD_RGB][i] = rgb565;
        m_rgb565_palette[HuC6260_PALETTE_CUSTOM][i] = rgb565;

        const u8* turboxray = &k_rgb888_palette_turboxray[i * 3];
        m_rgba888_palette[HuC6260_PALETTE_TURBOXRAY][i][0] = turboxray[0];
        m_rgba888_palette[HuC6260_PALETTE_TURBOXRAY][i][1] = turboxray[1];
        m_rgba888_palette[HuC6260_PALETTE_TURBOXRAY][i][2] = turboxray[2];
        m_rgba888_palette[HuC6260_PALETTE_TURBOXRAY][i][3] = 255;

        rgb565 = PackRGB565(turboxray[0], turboxray[1], turboxray[2]);
        m_rgb565_palette[HuC6260_PALETTE_TURBOXRAY][i] = rgb565;

        m_rgba888_palette[HuC6260_PALETTE_KITRINX][i][0] = k_rgb888_palette_composite[i][0];
        m_rgba888_palette[HuC6260_PALETTE_KITRINX][i][1] = k_rgb888_palette_composite[i][1];
        m_rgba888_palette[HuC6260_PALETTE_KITRINX][i][2] = k_rgb888_palette_composite[i][2];
        m_rgba888_palette[HuC6260_PALETTE_KITRINX][i][3] = 255;

        rgb565 = PackRGB565(k_rgb888_palette_composite[i][0],
                            k_rgb888_palette_composite[i][1],
                            k_rgb888_palette_composite[i][2]);
        m_rgb565_palette[HuC6260_PALETTE_KITRINX][i] = rgb565;
    }

    for (int palette = 0; palette < HuC6260_PALETTE_COUNT; palette++)
        InitGrayscalePalette(palette);
}

void HuC6260::InitGrayscalePalette(int palette)
{
    for (int i = 0; i < 512; i++)
    {
        u8 luma = (u8)(((k_huc6260_composite_luma[i] * 255) + 15) / 31);
        u8* gray = m_rgba888_palette[palette][512 + i];

        gray[0] = luma;
        gray[1] = luma;
        gray[2] = luma;
        gray[3] = 255;

        m_rgb565_palette[palette][512 + i] = PackRGB565(luma, luma, luma);
    }
}

void HuC6260::Reset()
{
    m_control_register = 0;
    m_color_table_address = 0;
    m_speed = HuC6260_SPEED_5_36_MHZ;
    m_clock_divider = 4;
    m_multiple_speeds = false;
    m_frame_speed = 0;
    m_speed_clock = k_huc6260_never;
    m_laseractive_captured = false;
    m_hpos = -((m_dot_phase < 0) ? (s32)m_random->Next(k_huc6260_dot_phases) : m_dot_phase);
    m_next_clock = 0;
#if defined(GG_HARDWARE_TEST)
    if (IsValidPointer(getenv("PCE_TEST_DOTS")))
        m_hpos = -atoi(getenv("PCE_TEST_DOTS"));
#endif
    m_pixel_x = 0;
    m_hsync = true;
    m_total_lines = HUC6260_LINES - 1;

    if (m_laseractive->IsActive())
        m_vpos = 0;
    else
        m_vpos = (m_start_line < 0) ? (s32)m_random->Next(m_total_lines) : MIN(m_start_line, m_total_lines - 1);
#if defined(GG_HARDWARE_TEST)
    m_vpos = IsValidPointer(getenv("PCE_TEST_LINE")) ? CLAMP(atoi(getenv("PCE_TEST_LINE")), 0, m_total_lines - 1) : 0;
#endif

    m_vsync = (m_vpos < (m_total_lines - 3));
    UpdateLineEnd();
    m_dot_clock = 2;
    m_line_dots = HUC6260_LINE_LENGTH / m_clock_divider;
    m_line_hold = 0;
    m_hold_start = 0;
    m_hold_pixel = 0;
    m_hold_end = -HUC6260_LINE_LENGTH;
    m_bw = 0;
    m_bw_line = false;

    memset(m_laseractive_line_state, 0, sizeof(m_laseractive_line_state));
    for (int line = 0; line < HUC6260_LINES; line++)
    {
        m_laseractive_line_state[line * 8 + 3] = 0xFF;
        m_laseractive_line_state[line * 8 + 4] = 0xFF;
        m_laseractive_line_state[line * 8 + 5] = 0xFF;
        m_laseractive_line_state[line * 8 + 6] = 0xFF;
    }

    for (int i = 0; i < 256; i++)
    {
        if (m_reset_value < 0)
        {
            bool random = (m_random->Next8Bit() & 0x1);
            u16 and_value = random ? 0x1D0 : 0x1F1;
            u16 or_value = random ? 0x1C0 : 0x1FC;
            m_color_table[i] = ((m_random->Next16Bit() & and_value) | or_value);
            m_color_table[i] = MIN(m_color_table[i] + ((i & 0xFF) >> 2), 0x1FF);
        }
        else
            m_color_table[i] = m_reset_value & 0x1FF;
    }

    memcpy(m_color_table + 256, m_color_table, 256 * sizeof(u16));

    CalculateScreenBounds();
    ResetFrame();
}

void HuC6260::ResetFrame()
{
    s32 rows = (m_vpos < 256) ? CLAMP(m_vpos, m_screen_start_y, m_screen_end_y) - m_screen_start_y : 0;
    m_pixel_index = rows * (m_screen_end_x - m_screen_start_x);
    m_active_line = (m_vpos >= m_screen_start_y) && (m_vpos < m_screen_end_y);

    for (int i = 0; i < m_pixel_index; i++)
        m_vce_buffer[i] = HUC6270_PIXEL_BLACK;

    memset(m_line_speed, 0, sizeof(m_line_speed));
    m_scaled_width = false;
    ResetCrop();
}

u8 HuC6260::ReadRegister(u16 address)
{
    GG_CHECK_MEMORY_BREAKPOINT(m_huc6280,
        HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER,
        address & 0x07,
        true);

    u8 ret = 0xFF;

    switch (address & 0x07)
    {
        case 4:
            // Color table data LSB
            ret = m_color_table[m_color_table_address] & 0xFF;
            break;
        case 5:
            // Color table data MSB
            GG_CHECK_MEMORY_BREAKPOINT(m_huc6280,
                HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM,
                m_color_table_address,
                true);
            ret = 0xFE | ((m_color_table[m_color_table_address] >> 8) & 0x01);
            m_color_table_address = (m_color_table_address + 1) & 0x01FF;
            break;
    }

    return ret;
}

void HuC6260::WriteRegister(u16 address, u8 value)
{
    GG_CHECK_MEMORY_BREAKPOINT(m_huc6280,
        HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER,
        address & 0x07,
        false);

    switch (address & 0x07)
    {
        case 0:
        {
            // Control register
            m_control_register = value;

            if (((value & 0x03) != m_speed) || m_huc6202->IsSGX())
            {
                m_speed_clock = m_hpos + k_huc6260_write_clocks;
                UpdateNextClock();
            }

            TraceVceEvent(TRACE_VCE_CONTROL_WRITE);
            break;
        }
        case 2:
            // Color table address LSB
            m_color_table_address = (m_color_table_address & 0x0100) | value;
            break;
        case 3:
            // Color table address MSB
            m_color_table_address = (m_color_table_address & 0x00FF) | ((value & 0x01) << 8);
            break;
        case 4:
            // Color table data LSB
            m_color_table[m_color_table_address] = (m_color_table[m_color_table_address] & 0x0100) | value;
            break;
        case 5:
            // Color table data MSB
            GG_CHECK_MEMORY_BREAKPOINT(m_huc6280,
                HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM,
                m_color_table_address,
                false);
            m_color_table[m_color_table_address] = (m_color_table[m_color_table_address] & 0x00FF) | ((value & 0x01) << 8);

            TraceVceEvent(TRACE_VCE_COLOR_WRITE);
            m_color_table_address = (m_color_table_address + 1) & 0x01FF;
            break;
        default:
            // Not used
            Debug("HuC6260 Write unused register");
            break;
    }
}

void HuC6260::ChangeSpeed(bool is_laseractive)
{
    s32 old_speed = m_speed;
    s32 old_divider = m_clock_divider;
    s32 old_clock = m_dot_clock;

    m_speed_clock = k_huc6260_never;

    if ((m_control_register & 0x03) != old_speed)
    {
        if (m_active_line)
            RepeatHeldPixels();

        m_speed = m_control_register & 0x03;
        m_clock_divider = k_huc6260_divider[m_speed];

        m_screen_start_x = k_huc6260_line_start[m_overscan][m_speed];
        m_screen_end_x = k_huc6260_line_end[m_overscan][m_speed];
        m_multiple_speeds = true;

        s32 old_dots = m_pixel_x;
        m_pixel_x = (m_hpos + m_clock_divider - 1) / m_clock_divider;
        m_hold_start = MAX(m_hold_start, m_hpos);

        if (m_hold_end > m_hpos)
        {
            s32 held_dots = ((m_hold_end + old_divider - 1) / old_divider) - old_dots;
            m_hold_end = (m_pixel_x + held_dots) * m_clock_divider;
        }

        if (!is_laseractive && m_active_line)
            SplitLine(old_speed, old_dots);
    }
    else if (!m_huc6202->IsSGX())
        return;

    bool hold_line = (m_hpos <= k_huc6260_hold_clock);
    s32 clock = m_hpos - 1;

    if (hold_line)
    {
        if (m_hpos == k_huc6260_hold_clock)
            clock += m_line_hold;

        m_dot_clock -= m_line_hold;
        m_line_hold = 0;
    }

    ChangeDots(clock, old_divider);

    if (hold_line && IsDotHeld((m_dot_clock + m_clock_divider) % m_clock_divider))
    {
        m_line_hold = 1;
        m_dot_clock++;
    }

    m_huc6202->ChangeDotClock(m_hpos, old_clock, old_divider);
}

void HuC6260::ChangeDots(s32 clock, s32 old_divider)
{
    s32 last = clock - m_dot_clock;
    s32 dot = (last >= 0) ? (last / old_divider) : -1;
    s32 count = last - (dot * old_divider);
    s32 next = (count < m_clock_divider) ? (m_clock_divider - count) : (4 - count);

    if (m_huc6202->IsSGX() && (count > 0))
        next = 1;

    m_dot_clock += last + next - ((dot + 1) * m_clock_divider);
}

void HuC6260::RepeatHeldPixels()
{
    s32 last = MIN(m_pixel_x, m_screen_end_x);
    s32 first = MAX((m_hold_start + m_clock_divider - 1) / m_clock_divider, MAX(m_screen_start_x, last - m_pixel_index));
    s32 end = MIN((m_hold_end + m_clock_divider - 1) / m_clock_divider, last);
    s32 row = m_pixel_index - last;

    for (s32 i = first; i < end; i++)
        m_vce_buffer[row + i] = m_hold_pixel;
}

void HuC6260::SplitLine(s32 old_speed, s32 old_dots)
{
    s32 old_divider = k_huc6260_divider[old_speed];
    s32 old_start = k_huc6260_line_start[m_overscan][old_speed];
    s32 old_width = k_huc6260_line_width[m_overscan][old_speed];
    s32 old_count = MIN(CLAMP(old_dots - old_start, 0, old_width), m_pixel_index);
    s32 row_start = m_pixel_index - old_count;

    if (old_count == old_width)
    {
        m_active_line = false;
        return;
    }

    u16 line[683];
    memcpy(line, m_vce_buffer + row_start, old_count * sizeof(u16));

    s32 count = CLAMP(m_pixel_x - m_screen_start_x, 0, m_screen_end_x - m_screen_start_x);
    s32 delay = GetOutputDelay(m_clock_divider);
    s32 old_delay = GetOutputDelay(old_divider);

    for (s32 i = 0; i < count; i++)
    {
        u16 pixel = HUC6270_PIXEL_BLACK;

        if (old_count > 0)
        {
            s32 dot = m_screen_start_x + i;
            s32 clock = (dot * m_clock_divider) + delay;
            s32 old_dot = old_dots - m_pixel_x + dot;

            if (clock < m_hpos)
                old_dot = (clock + (m_clock_divider >> 1) - old_delay) / old_divider;

            pixel = line[CLAMP(old_dot - old_start, 0, old_count - 1)];
        }

        m_vce_buffer[row_start + i] = pixel;
    }

    m_pixel_index = row_start + count;
    m_line_speed[m_vpos - HUC6270_LINES_TOP_BLANKING] = m_speed;
}

void HuC6260::CalculateScreenBounds()
{
    m_screen_start_x = k_huc6260_line_start[m_overscan][m_speed];
    m_screen_end_x = k_huc6260_line_end[m_overscan][m_speed];
    m_screen_start_y = m_scanline_start + HUC6270_LINES_TOP_BLANKING;
    m_screen_end_y = m_scanline_end + HUC6270_LINES_TOP_BLANKING + 1;
}

void HuC6260::ResetCrop()
{
    m_crop_min = 0x7FFFFFFF;
    m_crop_max = -0x7FFFFFFF;
    m_crop_start = 0;
    m_crop_end = HUC6260_LINE_LENGTH;
    m_crop_width = k_huc6260_line_width[1][m_speed];
    m_crop_offset_clocks = 0;
}

void HuC6260::CropFrame(bool multiple_speeds)
{
    int scale = multiple_speeds ? 1 : m_clock_divider;
    int width = multiple_speeds ? k_huc6260_scaling_width[1] : k_huc6260_line_width[1][m_speed];
    int clocks = width * scale;
    int min_clocks = MIN(k_huc6260_crop_min_clocks[m_speed], clocks);

    if (m_crop_max > m_crop_min)
    {
        m_crop_start = m_crop_min;
        m_crop_end = m_crop_max;
    }

    m_crop_min = 0x7FFFFFFF;
    m_crop_max = -0x7FFFFFFF;

    int start = CLAMP(m_crop_start, 0, clocks);
    int end = CLAMP(m_crop_end, start, clocks);

    if ((end - start) < min_clocks)
    {
        start = CLAMP(((start + end) - min_clocks) / 2, 0, clocks - min_clocks);
        end = start + min_clocks;
    }

    int x = start / scale;
    m_crop_width = (end - start) / scale;
    m_crop_offset_clocks = x * scale;

    if (m_crop_width == width)
        return;

    int bytes_per_pixel = (m_pixel_format == GG_PIXEL_RGBA8888) ? 4 : 2;
    int src_pitch = width * bytes_per_pixel;
    int dst_pitch = m_crop_width * bytes_per_pixel;
    u8* src = m_frame_buffer + (x * bytes_per_pixel);
    u8* dst = m_frame_buffer;
    int height = GetCurrentHeight();

    for (int line = 0; line < height; line++)
    {
        memmove(dst, src, dst_pitch);
        src += src_pitch;
        dst += dst_pitch;
    }
}

void HuC6260::AdjustForMultipleDividers()
{
    int bytes_per_pixel = 2;
    if (m_pixel_format == GG_PIXEL_RGBA8888)
        bytes_per_pixel = 4;

    int dominant_width = k_huc6260_scaling_width[m_overscan];
    u8* src_ptr = m_frame_buffer;
    int end_line = GetCurrentHeight();

    for (int line = 0; line < end_line; line++)
    {
        s32 original_line_speed = m_line_speed[line + m_scanline_start];
        int original_line_width = k_huc6260_line_width[m_overscan][original_line_speed];

        u8* dest_line = m_scale_buffer + ((line * dominant_width) * bytes_per_pixel);

        switch (original_line_speed)
        {
        case 0:
            for (int pixel = 0; pixel < original_line_width; pixel++)
            {
                for (int s = 0; s < 4; s++)
                {
                    memcpy(dest_line + (((pixel * 4) + s) * bytes_per_pixel),
                           src_ptr + (pixel * bytes_per_pixel),
                           bytes_per_pixel);
                }
            }
            break;
        case 1:
            for (int pixel = 0; pixel < original_line_width; pixel++)
            {
                for (int s = 0; s < 3; s++)
                {
                    memcpy(dest_line + (((pixel * 3) + s) * bytes_per_pixel),
                           src_ptr + (pixel * bytes_per_pixel),
                           bytes_per_pixel);
                }
            }
            memcpy(dest_line + ((original_line_width * 3) * bytes_per_pixel),
                   src_ptr + ((original_line_width - 1) * bytes_per_pixel),
                   bytes_per_pixel);
            break;
        default:
            for (int pixel = 0; pixel < original_line_width; pixel++)
            {
                for (int s = 0; s < 2; s++)
                {
                    memcpy(dest_line + (((pixel * 2) + s) * bytes_per_pixel),
                           src_ptr + (pixel * bytes_per_pixel),
                           bytes_per_pixel);
                }
            }
            break;
        }

        src_ptr += (original_line_width * bytes_per_pixel);
    }

    memcpy(m_frame_buffer, m_scale_buffer, dominant_width * 242 * bytes_per_pixel);
}

void HuC6260::SetCustomPalette(const u8* data, int count)
{
    count = (count >= HUC6260_PALETTE_SIZE) ? HUC6260_PALETTE_SIZE : 512;

    for (int i = 0; i < count; i++)
    {
        u8 red = data[i * 3];
        u8 green = data[i * 3 + 1];
        u8 blue = data[i * 3 + 2];

        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][0] = red;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][1] = green;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][2] = blue;
        m_rgba888_palette[HuC6260_PALETTE_CUSTOM][i][3] = 255;

        u16 rgb565 = PackRGB565(red, green, blue);
        m_rgb565_palette[HuC6260_PALETTE_CUSTOM][i] = rgb565;
    }

    if (count < HUC6260_PALETTE_SIZE)
        InitGrayscalePalette(HuC6260_PALETTE_CUSTOM);
}

void HuC6260::SetLowPassFilter(bool enabled, float intensity, float cutoff_mhz, bool speed_5_36, bool speed_7_16, bool speed_10_8)
{
    m_lowpass_enabled = enabled;
    m_lowpass_intensity = intensity;
    m_lowpass_cutoff_mhz = cutoff_mhz;
    m_lowpass_speed[0] = speed_5_36;
    m_lowpass_speed[1] = speed_7_16;
    m_lowpass_speed[2] = speed_10_8;
}

float HuC6260::GetLowPassAlpha(int speed)
{
    static const float k_speed_mhz[4] = { 5.36f, 7.16f, 10.8f, 10.8f };

    speed = CLAMP(speed, 0, 3);
    int speed_index = MIN(speed, 2);
    if (!m_lowpass_speed[speed_index])
        return 1.0f;

    float dot_clock = k_speed_mhz[speed];
    float base_alpha = m_lowpass_cutoff_mhz / dot_clock;
    base_alpha = CLAMP(base_alpha, 0.3f, 1.0f);
    return base_alpha + (1.0f - base_alpha) * (1.0f - m_lowpass_intensity);
}

template <int bytes_per_pixel>
void HuC6260::ApplyLowPassFilter(u8* buffer, int width, int height, int speed)
{
    if (!buffer)
        buffer = m_frame_buffer;
    if (speed < 0)
        speed = m_speed;

    float alpha = GetLowPassAlpha(speed);

    if (alpha >= 1.0f)
        return;

    if (width == 0)
        width = m_auto_crop ? m_crop_width : (m_scaled_width ? k_huc6260_scaling_width[m_overscan] : k_huc6260_line_width[m_overscan][m_frame_speed]);
    if (height == 0)
        height = GetCurrentHeight();

    for (int y = 0; y < height; y++)
    {
        int line_offset = y * width * bytes_per_pixel;
        float r_prev, g_prev, b_prev;

        if (bytes_per_pixel == 2)
        {
            u16 first_pixel = *reinterpret_cast<u16*>(buffer + line_offset);
            r_prev = ((first_pixel >> 11) & 0x1F) * 255.0f / 31.0f;
            g_prev = ((first_pixel >> 5) & 0x3F) * 255.0f / 63.0f;
            b_prev = (first_pixel & 0x1F) * 255.0f / 31.0f;
        }
        else
        {
            r_prev = buffer[line_offset + 0];
            g_prev = buffer[line_offset + 1];
            b_prev = buffer[line_offset + 2];
        }

        for (int x = 0; x < width; x++)
        {
            int idx = line_offset + x * bytes_per_pixel;
            float r, g, b;

            if (bytes_per_pixel == 2)
            {
                u16 pixel = *reinterpret_cast<u16*>(buffer + idx);
                r = ((pixel >> 11) & 0x1F) * 255.0f / 31.0f;
                g = ((pixel >> 5) & 0x3F) * 255.0f / 63.0f;
                b = (pixel & 0x1F) * 255.0f / 31.0f;
            }
            else
            {
                r = buffer[idx + 0];
                g = buffer[idx + 1];
                b = buffer[idx + 2];
            }

            r = alpha * r + (1.0f - alpha) * r_prev;
            g = alpha * g + (1.0f - alpha) * g_prev;
            b = alpha * b + (1.0f - alpha) * b_prev;

            if (bytes_per_pixel == 2)
            {
                u8 r8 = RoundToByte(r);
                u8 g8 = RoundToByte(g);
                u8 b8 = RoundToByte(b);
                u16 pixel = PackRGB565(r8, g8, b8);
                *reinterpret_cast<u16*>(buffer + idx) = pixel;
            }
            else
            {
                buffer[idx + 0] = (u8)r;
                buffer[idx + 1] = (u8)g;
                buffer[idx + 2] = (u8)b;
            }

            r_prev = r; g_prev = g; b_prev = b;
        }
    }
}

template void HuC6260::ApplyLowPassFilter<2>(u8*, int, int, int);
template void HuC6260::ApplyLowPassFilter<4>(u8*, int, int, int);

void HuC6260::SaveState(std::ostream& stream)
{
    using namespace std;
    stream.write(reinterpret_cast<const char*> (&m_control_register), sizeof(m_control_register));
    stream.write(reinterpret_cast<const char*> (&m_color_table_address), sizeof(m_color_table_address));
    stream.write(reinterpret_cast<const char*> (&m_speed), sizeof(m_speed));
    stream.write(reinterpret_cast<const char*> (&m_clock_divider), sizeof(m_clock_divider));
    stream.write(reinterpret_cast<const char*> (m_color_table), sizeof(u16) * 512);
    stream.write(reinterpret_cast<const char*> (&m_hpos), sizeof(m_hpos));
    stream.write(reinterpret_cast<const char*> (&m_vpos), sizeof(m_vpos));
    stream.write(reinterpret_cast<const char*> (&m_pixel_index), sizeof(m_pixel_index));
    stream.write(reinterpret_cast<const char*> (&m_pixel_x), sizeof(m_pixel_x));
    stream.write(reinterpret_cast<const char*> (&m_hsync), sizeof(m_hsync));
    stream.write(reinterpret_cast<const char*> (&m_vsync), sizeof(m_vsync));
    stream.write(reinterpret_cast<const char*> (&m_total_lines), sizeof(m_total_lines));
    stream.write(reinterpret_cast<const char*> (&m_multiple_speeds), sizeof(m_multiple_speeds));
    stream.write(reinterpret_cast<const char*> (&m_active_line), sizeof(m_active_line));
    stream.write(reinterpret_cast<const char*> (&m_bw_line), sizeof(m_bw_line));
    stream.write(reinterpret_cast<const char*> (&m_dot_clock), sizeof(m_dot_clock));
    stream.write(reinterpret_cast<const char*> (&m_speed_clock), sizeof(m_speed_clock));
    stream.write(reinterpret_cast<const char*> (&m_line_hold), sizeof(m_line_hold));
    stream.write(reinterpret_cast<const char*> (&m_hold_start), sizeof(m_hold_start));
    stream.write(reinterpret_cast<const char*> (&m_hold_end), sizeof(m_hold_end));
    stream.write(reinterpret_cast<const char*> (&m_hold_pixel), sizeof(m_hold_pixel));
}

void HuC6260::LoadState(std::istream& stream, int version)
{
    using namespace std;
    stream.read(reinterpret_cast<char*> (&m_control_register), sizeof(m_control_register));
    stream.read(reinterpret_cast<char*> (&m_color_table_address), sizeof(m_color_table_address));
    stream.read(reinterpret_cast<char*> (&m_speed), sizeof(m_speed));
    stream.read(reinterpret_cast<char*> (&m_clock_divider), sizeof(m_clock_divider));
    stream.read(reinterpret_cast<char*> (m_color_table), sizeof(u16) * 512);
    stream.read(reinterpret_cast<char*> (&m_hpos), sizeof(m_hpos));
    stream.read(reinterpret_cast<char*> (&m_vpos), sizeof(m_vpos));
    stream.read(reinterpret_cast<char*> (&m_pixel_index), sizeof(m_pixel_index));
    stream.read(reinterpret_cast<char*> (&m_pixel_x), sizeof(m_pixel_x));
    stream.read(reinterpret_cast<char*> (&m_hsync), sizeof(m_hsync));
    stream.read(reinterpret_cast<char*> (&m_vsync), sizeof(m_vsync));
    stream.read(reinterpret_cast<char*> (&m_total_lines), sizeof(m_total_lines));

    if (version < 46)
        m_total_lines += HUC6260_LINES - 1;

    if (version < 42)
    {
        u32 black_and_white = 0;
        stream.read(reinterpret_cast<char*> (&black_and_white), sizeof(black_and_white));
    }

    stream.read(reinterpret_cast<char*> (&m_multiple_speeds), sizeof(m_multiple_speeds));
    stream.read(reinterpret_cast<char*> (&m_active_line), sizeof(m_active_line));

    if (version < 46)
    {
        m_speed = m_control_register;
        m_hpos = CLAMP(m_hpos, 0, HUC6260_LINE_LENGTH - 1);
        m_hpos = MIN(m_hpos + (HUC6260_OUTPUT_DOTS * k_huc6260_divider[m_speed & 0x03]), HUC6260_LINE_LENGTH - 1);
    }

    bool active_line = m_active_line || (version < 46);
    m_dot_clock = 2;
    m_line_hold = 0;
    SanitizeState();
    m_line_dots = HUC6260_LINE_LENGTH / m_clock_divider;
    m_active_line = m_active_line && active_line;

    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_bw_line), sizeof(m_bw_line));
        stream.read(reinterpret_cast<char*> (&m_dot_clock), sizeof(m_dot_clock));
        stream.read(reinterpret_cast<char*> (&m_speed_clock), sizeof(m_speed_clock));
        stream.read(reinterpret_cast<char*> (&m_line_hold), sizeof(m_line_hold));
        stream.read(reinterpret_cast<char*> (&m_hold_start), sizeof(m_hold_start));
        stream.read(reinterpret_cast<char*> (&m_hold_end), sizeof(m_hold_end));
        stream.read(reinterpret_cast<char*> (&m_hold_pixel), sizeof(m_hold_pixel));
        m_hold_start = CLAMP(m_hold_start, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH * 2);
        m_hold_end = CLAMP(m_hold_end, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH * 2);
        m_hold_pixel &= (HUC6260_PIXEL_BW | HUC6270_PIXEL_BLACK | 0x01FF);
        m_speed_clock = (m_speed_clock == k_huc6260_never) ? m_speed_clock : CLAMP(m_speed_clock, m_hpos, m_hpos + k_huc6260_write_clocks);
        m_line_hold = CLAMP(m_line_hold, 0, 1);
        m_dot_clock = CLAMP(m_dot_clock, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH - 1);
        m_bw = (m_bw_enabled && m_bw_line) ? HUC6260_PIXEL_BW : 0;
    }
}

void HuC6260::SaveLaserActiveState(std::ostream& stream)
{
    int line = CLAMP(m_vpos, 0, HUC6260_LINES);
    stream.write(reinterpret_cast<const char*>(m_vce_buffer + line * 683), 683 * sizeof(u16));
    stream.write(reinterpret_cast<const char*>(m_laseractive_classification + line * 683), 683);
    stream.write(reinterpret_cast<const char*>(m_line_speed + line), sizeof(m_line_speed[0]));
    stream.write(reinterpret_cast<const char*>(m_laseractive_line_state + line * 8), 8);
}

void HuC6260::LoadLaserActiveState(std::istream& stream)
{
    int line = CLAMP(m_vpos, 0, HUC6260_LINES);
    stream.read(reinterpret_cast<char*>(m_vce_buffer + line * 683), 683 * sizeof(u16));
    stream.read(reinterpret_cast<char*>(m_laseractive_classification + line * 683), 683);
    stream.read(reinterpret_cast<char*>(m_line_speed + line), sizeof(m_line_speed[0]));
    stream.read(reinterpret_cast<char*>(m_laseractive_line_state + line * 8), 8);
    m_line_speed[line] = CLAMP(m_line_speed[line], 0, 3);
}
