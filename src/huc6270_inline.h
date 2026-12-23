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

#ifndef HUC6270_INLINE_H
#define HUC6270_INLINE_H

#include <assert.h>
#include "huc6270.h"
#include "huc6260.h"
#include "huc6280.h"
#include "trace_logger.h"

INLINE void HuC6270::TraceVdcEvent(u8 event, u8 raw, bool msb)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_VDC, event))
        LogVdcEvent(event, raw, msb);
}

INLINE void HuC6270::TraceSpriteBudget()
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEnabled(TRACE_VDC))
        LogSpriteBudget();
}

INLINE void HuC6270::TraceMissedVBlank()
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_VDC, TRACE_VDC_MISSED_VBLANK))
        LogMissedVBlank();
}

INLINE u16 HuC6270::GetPixel(s32 dot)
{
    u32 x = (u32)(dot - m_display_dot);
    return (x < m_display_width) ? m_line_buffer[x] : m_border;
}

INLINE s32 HuC6270::GetNextClock()
{
    return m_next_clock;
}

INLINE void HuC6270::UpdateNextClock()
{
    m_next_clock = MIN(m_event_clocks[m_event], m_collision_clock);
    m_next_clock = MIN(m_next_clock, m_access_clock);
    m_next_clock = MIN(m_next_clock, m_transfer_clock);
    m_next_clock = MIN(m_next_clock, m_transfer_irq_clock);
}

INLINE bool HuC6270::GetDisplayRange(s32* start, s32* end)
{
    if (!m_active_line || m_burst_mode)
        return false;

    *start = (m_huc6260->GetClockDivider() == 3 ? 32 : 24) + ((m_latched_hds + 1) << 3);
    *end = *start + ((m_latched_hdw + 1) << 3);
    return true;
}

INLINE HuC6270::HuC6270_State* HuC6270::GetState()
{
    m_hpos = GetClock() / m_huc6260->GetClockDivider();
    m_h_state = GetHorizontalState();
    if (IsAccessBusy())
        m_status_register |= HUC6270_STATUS_BUSY;
    else
        m_status_register &= ~HUC6270_STATUS_BUSY;
    return &m_state;
}

INLINE u16* HuC6270::GetVRAM()
{
    return m_vram;
}

INLINE u16* HuC6270::GetSAT()
{
    return m_sat;
}

INLINE HuC6270::HuC6270_Line_Scroll* HuC6270::GetLineScroll(u32* frame)
{
    *frame = m_line_scroll_frame;
    return m_line_scroll;
}

INLINE s32 HuC6270::GetClock()
{
    return m_huc6260->GetClock();
}

INLINE int HuC6270::GetSpeedIndex()
{
    return m_huc6260->GetSpeedIndex();
}

INLINE void HuC6270::TakeScrollY()
{
    if (m_raster_line == 0)
        m_bg_counter_y = m_register[HUC6270_REG_BYR];
    else if (m_bg_scroll_y_reload)
        m_bg_counter_y = m_register[HUC6270_REG_BYR] + 1;
    else if (m_increment_bg_counter_y)
        m_bg_counter_y++;

    m_bg_offset_y = m_bg_counter_y;
    m_increment_bg_counter_y = false;
}

INLINE s32 HuC6270::GetActiveClock(s32 clock)
{
    int speed = GetSpeedIndex();
    s32 active = clock - k_huc6270_origin[speed];

    if (active < k_huc6270_long_dot[speed])
        return active;

    active -= k_huc6270_long_dot_length[speed];

    if (active < k_huc6270_stop[speed])
        return MAX(active, k_huc6270_long_dot[speed]);

    return MAX(active - k_huc6270_stop_length[speed], k_huc6270_stop[speed]);
}

INLINE s32 HuC6270::GetLineClock(s32 active)
{
    int speed = GetSpeedIndex();
    s32 clock = active + k_huc6270_origin[speed];

    if (active >= k_huc6270_long_dot[speed])
        clock += k_huc6270_long_dot_length[speed];

    if (active >= k_huc6270_stop[speed])
        clock += k_huc6270_stop_length[speed];

    return clock;
}

INLINE s32 HuC6270::GetNextSlot(s32 clock, s32 spacing, s32 phase)
{
    s32 active = GetActiveClock(clock) - phase + 1344;
    active = ((active + spacing - 1) / spacing) * spacing;
    return GetLineClock(active + phase - 1344);
}

INLINE s32 HuC6270::GetWordDots() const
{
    return ((m_latched_mwr & 0x03) == 3) ? 8 : 4;
}

INLINE s32 HuC6270::GetWordCopyClocks() const
{
    return (k_huc6270_word_copy * m_huc6260->GetClockDivider()) >> 2;
}

INLINE bool HuC6270::IsWordUpdating()
{
    return (m_transfer == HuC6270_TRANSFER_WORDS) && !m_transfer_sat &&
        (m_transfer_clock - GetClock() <= k_huc6270_word_update);
}

INLINE s32 HuC6270::GetNextWord(s32 clock)
{
    s32 divider = m_huc6260->GetClockDivider();
    s32 dots = GetWordDots();
    return GetNextSlot(clock, dots * divider, (k_huc6270_word_phase + (4 - (dots >> 1)) * divider) % (dots * divider));
}

INLINE bool HuC6270::IsAccessBusy()
{
    if (m_access == HuC6270_ACCESS_NONE)
        return false;

    if (m_access == HuC6270_ACCESS_DONE)
        return m_huc6280->GetClock() + 4 < m_access_finish;

    return true;
}

INLINE void HuC6270::ProcessVramRead()
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    m_huc6280->CheckMemoryBreakpoints(HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM, m_register[HUC6270_REG_MARR], true);
#endif
    m_read_buffer = ReadVRAM(m_register[HUC6270_REG_MARR]);
    m_register[HUC6270_REG_MARR] += k_huc6270_read_write_increment[(m_register[HUC6270_REG_CR] >> 11) & 0x03];
}

INLINE void HuC6270::ProcessVramWrite()
{
    if (m_register[HUC6270_REG_MAWR] >= 0x8000)
    {
        Debug("[PC=%04X] HuC6270 ignoring write VWR out of bounds %04X: %04X", m_huc6280->GetState()->PC->GetValue(), m_register[HUC6270_REG_MAWR], m_register[HUC6270_REG_VWR]);
    }
    else
    {
#if !defined(GG_DISABLE_DISASSEMBLER)
        m_huc6280->CheckMemoryBreakpoints(HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM, m_register[HUC6270_REG_MAWR], false);
#endif
        m_vram[m_register[HUC6270_REG_MAWR] & 0x7FFF] = m_register[HUC6270_REG_VWR];
    }

    m_register[HUC6270_REG_MAWR] += k_huc6270_read_write_increment[(m_register[HUC6270_REG_CR] >> 11) & 0x03];
}

INLINE void HuC6270::SetNoSpriteLimit(bool no_sprite_limit)
{
    m_no_sprite_limit = no_sprite_limit;
}

INLINE void HuC6270::SetSafeDefaults(bool safe_defaults)
{
    m_safe_defaults = safe_defaults;
}

INLINE u16 HuC6270::ReadVRAM(u16 address)
{
    if (address < HUC6270_VRAM_SIZE)
    {
        m_vram_openbus = m_vram[address];
        return m_vram_openbus;
    }
    else
    {
        Debug("HuC6270 VRAM read out of bounds %04X", address);
        return m_vram_openbus;
    }
}

INLINE void HuC6270::RaiseIRQ(u8 status)
{
    m_status_register |= status;
    m_huc6202->AssertIRQ1(this, true);

    if (m_huc6280->GetClock() <= m_status_read_clock)
        m_huc6202->AssertIRQ1(this, false);
}

INLINE void HuC6270::RCRIRQ()
{
    RaiseIRQ(HUC6270_STATUS_SCANLINE);

    TraceVdcEvent(TRACE_VDC_SCANLINE_IRQ);
}

INLINE void HuC6270::OverflowIRQ()
{
    if (m_register[HUC6270_REG_CR] & HUC6270_CONTROL_OVERFLOW)
    {
        RaiseIRQ(HUC6270_STATUS_OVERFLOW);

        TraceVdcEvent(TRACE_VDC_OVERFLOW_IRQ);
    }
}

INLINE void HuC6270::SpriteCollisionIRQ()
{
    if (m_register[HUC6270_REG_CR] & HUC6270_CONTROL_COLLISION)
    {
        RaiseIRQ(HUC6270_STATUS_COLLISION);

        TraceVdcEvent(TRACE_VDC_SPRITE_COLLISION_IRQ);
    }
}

#endif /* HUC6270_INLINE_H */
