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

#ifndef HUC6260_INLINE_H
#define HUC6260_INLINE_H

#include "huc6260.h"
#include "huc6202.h"
#include "huc6280.h"
#include "trace_logger.h"
#include "laseractive.h"

INLINE void HuC6260::TraceVceEvent(u8 event)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_VCE, event))
        LogVceEvent(event);
}

template <bool is_sgx, bool is_laseractive>
INLINE bool HuC6260::Clock(u32 cycles)
{
    s32 clock = m_hpos + (s32)cycles;

    if (unlikely(clock >= m_next_clock))
        return ClockEvents<is_sgx, is_laseractive>(cycles);

    ClockDots<is_sgx, is_laseractive>(clock);
    return false;
}

template <bool is_sgx, bool is_laseractive>
NO_INLINE bool HuC6260::ClockEvents(u32 cycles)
{
    bool frame_ready = false;

    while (m_hpos + (s32)cycles >= m_next_clock)
    {
        s32 clock = m_next_clock;

        if (clock > m_hpos)
        {
            cycles -= clock - m_hpos;
            ClockDots<is_sgx, is_laseractive>(clock);
        }

        m_huc6280->SetEventDelay(cycles);

        if (m_speed_clock <= m_hpos)
            ChangeSpeed(is_laseractive);

        if (m_hpos == HUC6260_LINE_LENGTH)
            frame_ready = EndLine<is_laseractive>() || frame_ready;
        else if (m_hpos == m_line_end)
            LookAtFrameLength();

        m_huc6202->RunEvents(m_hpos);
        UpdateNextClock();
    }

    m_huc6280->SetEventDelay(0);
    ClockDots<is_sgx, is_laseractive>(m_hpos + (s32)cycles);

    return frame_ready;
}

template <bool is_sgx, bool is_laseractive>
INLINE void HuC6260::ClockDots(s32 clock)
{
    s32 dot = m_pixel_x;
    s32 end;

    m_hpos = clock;

    if (m_clock_divider == 4)
        end = (clock + 3) >> 2;
    else if (m_clock_divider == 3)
        end = (u32)(clock + 2) / 3;
    else
        end = (clock + 1) >> 1;

    m_pixel_x = end;

    if (is_laseractive)
    {
        for (; dot < end; dot++)
        {
            if ((dot > HUC6260_OUTPUT_DOTS) && !m_laseractive_captured)
            {
                m_laseractive_captured = true;
                if (m_vpos == HUC6260_LINES - 3)
                    m_laseractive->BeginVideoFrame();
                m_laseractive->CaptureVideoLineState(m_laseractive_line_state + (m_vpos * 8));
                m_line_speed[m_vpos] = m_speed;
            }

            u16 pixel = m_huc6202->GetPixel(dot);
            int index = (m_vpos * 683) + dot;
            bool black = (pixel & HUC6270_PIXEL_BLACK) != 0;
            m_vce_buffer[index] = black ? HUC6270_PIXEL_BLACK : (m_color_table[pixel & 0x1FF] | m_bw);

            if (black || pixel == 0x100)
                m_laseractive_classification[index] = 3;
            else if (pixel & 0x100)
                m_laseractive_classification[index] = 0;
            else if ((pixel & 0x0F) == 0)
                m_laseractive_classification[index] = 2;
            else
                m_laseractive_classification[index] = 1;
        }

        return;
    }

    if (!m_active_line)
        return;

    dot = MAX(dot, m_screen_start_x);
    end = MIN(end, m_screen_end_x);

    if (is_sgx)
    {
        for (; dot < end; dot++)
        {
            u16 pixel_1, pixel_2;
            m_huc6202->GetPixelsSGX(dot, &pixel_1, &pixel_2);
            u16 win_1_width = m_huc6202->GetWindow1Width();
            u16 win_2_width = m_huc6202->GetWindow2Width();
            int win_x = dot - HUC6260_OUTPUT_DOTS;
            int in_win_1 = (win_1_width >= 0x40) && (win_x < win_1_width);
            int in_win_2 = ((win_2_width >= 0x40) && (win_x < win_2_width)) << 1;
            int win_mode = (in_win_1 | in_win_2) << 4;
            bool pixel_1_black = (pixel_1 & HUC6270_PIXEL_BLACK) != 0;
            bool pixel_2_black = (pixel_2 & HUC6270_PIXEL_BLACK) != 0;
            int is_pixel_1_transparent = (!pixel_1_black && ((pixel_1 & 0x0F) == 0)) ? 0x02 : 0;
            int is_pixel_2_transparent = (!pixel_2_black && ((pixel_2 & 0x0F) == 0)) ? 0x08 : 0;
            int is_vdc_1_sprite = (pixel_1 >> 8) & 0x01;
            int is_vdc_2_sprite = (pixel_2 >> 6) & 0x04;
            int classification = is_vdc_1_sprite | is_pixel_1_transparent | is_vdc_2_sprite | is_pixel_2_transparent;
            u8 source = m_huc6202->GetSourceSelection()[win_mode | classification];
            u16 pixel = 0;

            if (source == HuC6202::HuC6202_SOURCE_VDC_1)
                pixel = pixel_1;
            else if (source == HuC6202::HuC6202_SOURCE_VDC_2)
                pixel = pixel_2;

            if (pixel & HUC6270_PIXEL_BLACK)
                m_vce_buffer[m_pixel_index] = HUC6270_PIXEL_BLACK;
            else
                m_vce_buffer[m_pixel_index] = m_color_table[pixel] | m_bw;

            m_pixel_index++;
        }
    }
    else
    {
        for (; dot < end; dot++)
        {
            u16 pixel = m_huc6202->GetPixel(dot);
            m_vce_buffer[m_pixel_index++] = (pixel & HUC6270_PIXEL_BLACK) ? HUC6270_PIXEL_BLACK : (m_color_table[pixel] | m_bw);
        }
    }
}

template <bool is_laseractive>
INLINE bool HuC6260::EndLine()
{
    bool frame_ready = false;

    if (is_laseractive && IsValidPointer(m_frame_buffer))
        RenderLaserActiveLine(m_vpos);

    if (m_active_line && (m_hold_end > 0))
        RepeatHeldPixels();

    m_hold_start = MAX(m_hold_start - HUC6260_LINE_LENGTH, -HUC6260_LINE_LENGTH);
    m_hold_end = MAX(m_hold_end - HUC6260_LINE_LENGTH, -HUC6260_LINE_LENGTH);
    m_hpos = 0;
    m_pixel_x = 0;
    m_laseractive_captured = false;

    if (m_speed_clock != k_huc6260_never)
        m_speed_clock -= HUC6260_LINE_LENGTH;

    SynchronizeDots();
    LatchBlackAndWhite();
    m_huc6202->EndLine();

    // Start of vertical sync
    if (m_vpos == (m_total_lines - 4))
    {
        m_vsync = false;
        m_huc6202->SetVSyncLow();

        TraceVceEvent(TRACE_VCE_VSYNC_START);
    }
    // End of vertical sync
    else if (m_vpos == (m_total_lines - 1))
    {
        if (is_laseractive && (m_total_lines < HUC6260_LINES) && IsValidPointer(m_frame_buffer) && m_laseractive_scanline_start <= 2)
        {
            for (int x = 0; x < 683; x++)
            {
                m_vce_buffer[262 * 683 + x] = HUC6270_PIXEL_BLACK;
                m_laseractive_classification[262 * 683 + x] = 3;
            }

            m_line_speed[262] = m_speed;
            m_laseractive->CaptureVideoLineState(m_laseractive_line_state + 262 * 8);

            RenderLaserActiveLine(262);
        }
        m_vsync = true;
        m_pixel_index = 0;
        if (is_laseractive)
            frame_ready = true;

        TraceVceEvent(TRACE_VCE_VSYNC_END);
    }

    m_vpos++;
    if (m_vpos >= m_total_lines)
        m_vpos = 0;

    UpdateLineEnd();

    if (!is_laseractive && m_vpos >= 14 && m_vpos < 256)
        m_line_speed[m_vpos - 14] = m_speed;

    // End of active display
    if (!is_laseractive && (m_vpos == 256))
    {
        RenderFrame();
        m_pixel_index = 0;
        frame_ready = true;
    }

    m_active_line = (m_vpos >= m_screen_start_y) && (m_vpos < m_screen_end_y);

    if (!is_laseractive && m_auto_crop && m_active_line)
        UpdateCropBounds();

    return frame_ready;
}

INLINE void HuC6260::SynchronizeDots()
{
    s32 last = (HUC6260_LINE_LENGTH - 1 - m_dot_clock) % m_clock_divider;
    s32 next = m_clock_divider - 1 - last;

    m_line_dots = (HUC6260_LINE_LENGTH - 1 - m_dot_clock) / m_clock_divider + 1;
    m_line_hold = IsDotHeld(next) ? 1 : 0;
    next += m_line_hold;

    if (next == 0)
    {
        next = m_clock_divider;
        m_line_dots++;
    }

    m_dot_clock = next;
}

INLINE bool HuC6260::IsDotHeld(s32 phase)
{
    return (m_speed != 3) && ((phase == 1) || ((phase == 0) && (m_clock_divider == 3)));
}

INLINE void HuC6260::UpdateLineEnd()
{
    bool look = (m_vpos == k_huc6260_length_line) ||
        ((m_vpos == k_huc6260_length_line + 1) && (m_total_lines >= HUC6260_LINES));
    m_line_end = (look && (m_hpos < k_huc6260_length_clock)) ? k_huc6260_length_clock : HUC6260_LINE_LENGTH;
}

INLINE void HuC6260::LookAtFrameLength()
{
    bool odd = IS_SET_BIT(m_control_register, 2);
    m_line_end = HUC6260_LINE_LENGTH;

    if (m_vpos == k_huc6260_length_line)
        m_total_lines = odd ? HUC6260_LINES : HUC6260_LINES - 1;
    else if (!odd)
        m_total_lines = HUC6260_LINES + 1;
}

INLINE void HuC6260::RenderFrame()
{
    bool multiple_speeds = m_multiple_speeds;
    m_scaled_width = multiple_speeds;
    m_frame_speed = m_speed;

    if (IsValidPointer(m_frame_buffer))
    {
        if (m_pixel_format == GG_PIXEL_RGB565)
            RenderFrameTemplate<2>();
        else
            RenderFrameTemplate<4>();

        if (multiple_speeds)
            AdjustForMultipleDividers();

        if (m_auto_crop)
            CropFrame(multiple_speeds);

        if (m_lowpass_enabled)
        {
            if (m_pixel_format == GG_PIXEL_RGB565)
                ApplyLowPassFilter<2>();
            else
                ApplyLowPassFilter<4>();
        }
    }

    m_multiple_speeds = false;
}

INLINE void HuC6260::UpdateCropBounds()
{
    s32 start, end;

    if (!m_huc6202->GetDisplayRange(&start, &end))
        return;

    m_crop_min = MIN(m_crop_min, (start - m_screen_start_x) * m_clock_divider);
    m_crop_max = MAX(m_crop_max, (end - m_screen_start_x) * m_clock_divider);
}

INLINE void HuC6260::RenderLaserActiveLine(int source_y)
{
    if (source_y >= HUC6260_LINES)
        return;

    int y = (source_y + 3) % HUC6260_LINES;

    if (y < m_laseractive_scanline_start || y > m_laseractive_scanline_end)
        return;

    int speed = CLAMP(m_line_speed[source_y], 0, 3);
    int divider = (speed == 0) ? 4 : ((speed == 1) ? 3 : 2);
    int full_master_width = k_huc6260_full_line_width[speed] * divider;
    int master_crop = MAX((full_master_width - HUC6260_LASERACTIVE_WIDTH) / 2, 0);
    u8* palette888 = &m_rgba888_palette[m_palette][0][0];

    for (int x = 0; x < HUC6260_LASERACTIVE_WIDTH; x++)
    {
        int source_x = (x + master_crop) / divider + HUC6260_OUTPUT_DOTS;
        source_x = CLAMP(source_x, 0, k_huc6260_full_line_width[speed] - 1);
        int source_index = source_y * 683 + source_x;
        u16 color = m_vce_buffer[source_index];
        m_laseractive_output_classification[x] = m_laseractive_classification[source_index];

        u8* destination = m_scale_buffer + x * 4;

        if (color & HUC6270_PIXEL_BLACK)
        {
            destination[0] = 0;
            destination[1] = 0;
            destination[2] = 0;
            destination[3] = 0xFF;
        }
        else
            memcpy(destination, palette888 + ((color & 0x3FF) * 4), 4);
    }

    if (m_lowpass_enabled)
        ApplyLowPassFilter<4>(m_scale_buffer, HUC6260_LASERACTIVE_WIDTH, 1, speed);

    const u8* line_state = m_laseractive_line_state + (source_y * 8);
    int bytes_per_pixel = (m_pixel_format == GG_PIXEL_RGB565) ? 2 : 4;
    u8* output = m_frame_buffer + ((y - m_laseractive_scanline_start) * m_laseractive_width * bytes_per_pixel);
    u8* composite = m_laseractive_width == HUC6260_LASERACTIVE_WIDTH ? output : m_scale_buffer + HUC6260_LASERACTIVE_WIDTH * 4;
    m_laseractive->ComposeLine((u32)y, m_scale_buffer, m_laseractive_output_classification, line_state, composite, m_pixel_format);

    if (composite != output)
    {
        int crop = m_laseractive_pixel_start * HUC6260_LASERACTIVE_WIDTH_SCALE;
        memcpy(output, composite + crop * bytes_per_pixel, m_laseractive_width * bytes_per_pixel);
    }
}

template <int bytes_per_pixel>
void HuC6260::RenderFrameTemplate()
{
    u8* palette888 = &m_rgba888_palette[m_palette][0][0];
    u16* palette565 = &m_rgb565_palette[m_palette][0];
    int frame_buffer_index = 0;

    for (int i = 0; i < m_pixel_index; i++)
    {
        u16 final_pixel = m_vce_buffer[i];
        if (final_pixel & HUC6270_PIXEL_BLACK)
        {
            if (bytes_per_pixel == 2)
            {
                u16* dst = reinterpret_cast<u16*>(m_frame_buffer + frame_buffer_index);
                *dst = 0;
            }
            else
            {
                u8* dst = m_frame_buffer + frame_buffer_index;
                dst[0] = 0;
                dst[1] = 0;
                dst[2] = 0;
                dst[3] = 255;
            }
        }
        else if (bytes_per_pixel == 2)
        {
            u16* dst = reinterpret_cast<u16*>(m_frame_buffer + frame_buffer_index);
            *dst = palette565[final_pixel];
        }
        else
        {
            memcpy(m_frame_buffer + frame_buffer_index, palette888 + (final_pixel * 4), 4);
        }
        frame_buffer_index += bytes_per_pixel;
    }
}

INLINE void HuC6260::SanitizeState()
{
    m_color_table_address &= 0x01FF;
    m_speed &= 0x03;
    m_total_lines = CLAMP(m_total_lines, HUC6260_LINES - 1, HUC6260_LINES + 1);
    LatchBlackAndWhite();

    m_clock_divider = k_huc6260_divider[m_speed];
    m_hpos = CLAMP(m_hpos, 0, HUC6260_LINE_LENGTH - 1);
    m_vpos = CLAMP(m_vpos, 0, m_total_lines - 1);
    m_pixel_x = (m_hpos + m_clock_divider - 1) / m_clock_divider;
    m_pixel_index = CLAMP(m_pixel_index, 0, k_huc6260_line_width[1][HuC6260_SPEED_10_8_MHZ] * HUC6270_LINES_ACTIVE);
    m_hsync = m_hsync ? true : false;
    m_vsync = m_vsync ? true : false;
    m_multiple_speeds = m_multiple_speeds ? true : false;
    m_speed_clock = k_huc6260_never;
    m_laseractive_captured = (m_pixel_x > HUC6260_OUTPUT_DOTS + 1);
    m_hold_end = -HUC6260_LINE_LENGTH;
    UpdateLineEnd();

    for (int i = 0; i < 512; i++)
        m_color_table[i] &= 0x01FF;

    m_frame_speed = m_speed;
    CalculateScreenBounds();
    m_active_line = (m_vpos >= m_screen_start_y) && (m_vpos < m_screen_end_y);
}

INLINE s32 HuC6260::GetClock()
{
    return m_hpos;
}

INLINE void HuC6260::HoldPixels(s32 end, s32 cycles, s32 cycle_clocks)
{
    if (!m_active_line || m_laseractive->IsActive())
    {
        m_hold_end = -HUC6260_LINE_LENGTH;
        return;
    }

    RepeatHeldPixels();

    s32 half_dot = (m_clock_divider + 1) >> 1;
    s32 start = m_hpos + end - (cycles * cycle_clocks) - (2 * (m_clock_divider + half_dot)) + 1;
    s32 dot = ((start - 1 + (HUC6260_LINE_LENGTH * m_clock_divider)) / m_clock_divider) - HUC6260_LINE_LENGTH;

    if ((dot * m_clock_divider) >= m_hold_end)
    {
        s32 last = MIN(m_pixel_x, m_screen_end_x);
        dot = MAX(dot, 0);

        if ((dot >= MAX(m_screen_start_x, last - m_pixel_index)) && (dot < last))
            m_hold_pixel = m_vce_buffer[m_pixel_index - last + dot];
        else
        {
            u16 pixel = m_huc6202->GetPixel(dot);
            m_hold_pixel = (pixel & HUC6270_PIXEL_BLACK) ? HUC6270_PIXEL_BLACK : (m_color_table[pixel] | m_bw);
        }
    }

    m_hold_start = start;
    m_hold_end = m_hpos + end - half_dot + ((cycle_clocks == 3) ? 0 : 1);
}

INLINE void HuC6260::UpdateNextClock()
{
    m_next_clock = MIN(MIN(m_line_end, m_speed_clock), m_huc6202->GetNextClock());
}

INLINE HuC6260::HuC6260_State* HuC6260::GetState()
{
    m_hsync = (m_hpos >= HUC6260_HSYNC_LENGTH);
    return &m_state;
}

INLINE HuC6260::HuC6260_Speed HuC6260::GetSpeed()
{
    return k_huc6260_speed[m_speed];
}

INLINE int HuC6260::GetClockDivider()
{
    return m_clock_divider;
}

INLINE s32 HuC6260::GetDotClock()
{
    return m_dot_clock;
}

INLINE s32 HuC6260::GetLineHold()
{
    return m_line_hold;
}

INLINE s32 HuC6260::GetLineDots()
{
    return m_line_dots;
}

INLINE int HuC6260::GetTotalLines()
{
    return m_total_lines;
}

INLINE u16* HuC6260::GetColorTable()
{
    return m_color_table;
}

INLINE void HuC6260::SetBuffer(u8* frame_buffer)
{
    m_frame_buffer = frame_buffer;
}

INLINE u8* HuC6260::GetBuffer()
{
    return m_frame_buffer;
}

INLINE int HuC6260::GetCurrentWidth()
{
    if (!m_laseractive->IsActive())
    {
        if (m_auto_crop)
            return m_crop_width;
        return m_scaled_width ? k_huc6260_scaling_width[m_overscan] : k_huc6260_line_width[m_overscan][m_frame_speed];
    }
    return m_laseractive_width;
}

INLINE int HuC6260::GetCurrentHeight()
{
    if (!m_laseractive->IsActive())
        return CLAMP(HUC6270_LINES_ACTIVE - m_scanline_start - ((HUC6270_LINES_ACTIVE - 1) - m_scanline_end), 1, HUC6270_LINES_ACTIVE);
    return m_laseractive_scanline_end - m_laseractive_scanline_start + 1;
}

INLINE void HuC6260::GetScreenBounds(int* start_x, int* end_x, int* start_y, int* end_y)
{
    *start_x = m_screen_start_x;
    *end_x = m_screen_end_x;
    *start_y = m_screen_start_y;
    *end_y = m_screen_end_y;
}

INLINE int HuC6260::GetWidthScale()
{
    if (!m_laseractive->IsActive())
        return m_scaled_width ? 3 : 1;
    return 1;
}

INLINE float HuC6260::GetPixelAspectRatio()
{
    s32 divider = m_laseractive->IsActive() ? m_clock_divider : k_huc6260_divider[m_frame_speed];
    return (float)(m_scaled_width ? 3 : divider) / HUC6260_SQUARE_PIXEL_CLOCKS;
}

INLINE bool HuC6260::IsScaledWidth()
{
    return m_scaled_width;
}

INLINE int HuC6260::GetTexelClocks()
{
    if (m_laseractive->IsActive() || m_scaled_width)
        return 1;
    return k_huc6260_divider[m_frame_speed];
}

INLINE int HuC6260::GetLineClockDivider(int row)
{
    int line;

    if (!m_laseractive->IsActive())
        line = CLAMP(row + m_scanline_start, 0, HUC6260_LINES - 1);
    else
        line = (row + m_laseractive_scanline_start + HUC6260_LINES - 3) % HUC6260_LINES;

    int speed = CLAMP(m_line_speed[line], 0, 3);
    return (speed == 0) ? 4 : ((speed == 1) ? 3 : 2);
}

INLINE float HuC6260::GetChromaOrigin()
{
    int clocks = (m_screen_start_y * HUC6260_LINE_LENGTH) + (k_huc6260_line_start[m_overscan][m_speed] * m_clock_divider);

    if (m_auto_crop)
        clocks += m_crop_offset_clocks;

    return (float)(clocks % 6) / 6.0f;
}

INLINE void HuC6260::GetActiveRegion(int* x, int* y, int* width, int* height)
{
    *x = 0;
    *y = 0;
    *width = GetCurrentWidth();
    *height = GetCurrentHeight();

    if (m_laseractive->IsActive() || m_auto_crop || !m_overscan)
        return;

    int full_width = m_scaled_width ? k_huc6260_scaling_width[1] : k_huc6260_line_width[1][m_frame_speed];
    int active_width = m_scaled_width ? k_huc6260_scaling_width[0] : k_huc6260_line_width[0][m_frame_speed];
    *x = (full_width - active_width) / 2;
    *width = active_width;
}

INLINE void HuC6260::GetBorderColor(u8* rgb)
{
    const u8* color = m_rgba888_palette[m_palette][(m_color_table[0x100] & 0x1FF) | m_bw];
    rgb[0] = color[0];
    rgb[1] = color[1];
    rgb[2] = color[2];
}

INLINE bool HuC6260::IsLowPassActive()
{
    return m_lowpass_enabled && (GetLowPassAlpha(m_speed) < 1.0f);
}

INLINE bool HuC6260::IsBlackAndWhite()
{
    return m_bw_line;
}

INLINE void HuC6260::SetBlackAndWhiteEnabled(bool enabled)
{
    m_bw_enabled = enabled;
    LatchBlackAndWhite();
}

INLINE void HuC6260::LatchBlackAndWhite()
{
    m_bw_line = (m_control_register & 0x80) != 0;
    m_bw = (m_bw_enabled && m_bw_line) ? HUC6260_PIXEL_BW : 0;
}

INLINE void HuC6260::SetScanlineStart(int scanline_start)
{
    m_scanline_start = CLAMP(scanline_start, 0, HUC6270_LINES_ACTIVE - 1);
    m_screen_start_y = m_scanline_start + HUC6270_LINES_TOP_BLANKING;
}

INLINE void HuC6260::SetScanlineEnd(int scanline_end)
{
    m_scanline_end = CLAMP(scanline_end, 0, HUC6270_LINES_ACTIVE - 1);
    m_screen_end_y = m_scanline_end + HUC6270_LINES_TOP_BLANKING + 1;
}

INLINE void HuC6260::SetLaserActiveScanlines(int start, int end)
{
    m_laseractive_scanline_start = CLAMP(start, 0, HUC6260_LINES - 1);
    m_laseractive_scanline_end = CLAMP(end, m_laseractive_scanline_start, HUC6260_LINES - 1);
}

INLINE void HuC6260::SetLaserActivePixels(int start, int end)
{
    m_laseractive_pixel_start = CLAMP(start, 0, HUC6260_LASERACTIVE_PIXEL_WIDTH - 1);
    end = CLAMP(end, m_laseractive_pixel_start, HUC6260_LASERACTIVE_PIXEL_WIDTH - 1);
    m_laseractive_width = (end - m_laseractive_pixel_start + 1) * HUC6260_LASERACTIVE_WIDTH_SCALE;
}

INLINE void HuC6260::SetOverscan(int overscan)
{
    m_overscan = overscan ? 1 : 0;
    m_auto_crop = (overscan == 2);
    m_screen_start_x = k_huc6260_line_start[m_overscan][m_speed];
    m_screen_end_x = k_huc6260_line_end[m_overscan][m_speed];
    ResetCrop();
}

INLINE GG_Pixel_Format HuC6260::GetPixelFormat()
{
    return m_pixel_format;
}

INLINE void HuC6260::SetResetValue(int value)
{
    m_reset_value = value;
}

INLINE void HuC6260::SetDotPhase(int phase)
{
    m_dot_phase = phase;
}

INLINE void HuC6260::SetPalette(int palette)
{
    if (palette >= 0 && palette < HuC6260_PALETTE_COUNT)
        m_palette = palette;
}

INLINE u8 HuC6260::RGB565Component(u8 value, u16 max)
{
    return (u8)((value * max + 127) / 255);
}

INLINE u16 HuC6260::PackRGB565(u8 red, u8 green, u8 blue)
{
    return (RGB565Component(red, 31) << 11) | (RGB565Component(green, 63) << 5) | RGB565Component(blue, 31);
}

INLINE u8 HuC6260::RoundToByte(float value)
{
    if (value <= 0.0f)
        return 0;

    if (value >= 255.0f)
        return 255;

    return (u8)(value + 0.5f);
}

#endif /* HUC6260_INLINE_H */
