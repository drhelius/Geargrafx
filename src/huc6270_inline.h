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
    return (x < m_display_width) ? m_line_buffer[x] : HUC6270_PIXEL_BORDER;
}

INLINE s32 HuC6270::GetNextClock()
{
    return m_next_clock;
}

INLINE void HuC6270::UpdateNextClock()
{
    m_next_clock = MIN(m_event_clocks[m_event], m_collision_clock);
    m_next_clock = MIN(m_next_clock, m_vblank_clock);
    m_next_clock = MIN(m_next_clock, m_access_clock);
    m_next_clock = MIN(m_next_clock, m_transfer_clock);
    m_next_clock = MIN(m_next_clock, m_transfer_irq_clock);
}

INLINE bool HuC6270::GetDisplayRange(s32* start, s32* end)
{
    if (!m_active_line || m_burst_mode)
        return false;

    bool cut = (m_cut_dot != k_huc6270_no_cut);
    s32 hds = cut ? m_next_hds : m_latched_hds;
    s32 hdw = cut ? HUC6270_VAR_HDW : m_latched_hdw;

    *start = m_line_dot + ((hds + 1) << 3) + k_huc6270_pixel_dots + 1;
    *end = *start + ((hdw + 1) << 3);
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

INLINE bool HuC6270::IsBlankShort()
{
    s32 hds = (m_cut_dot == k_huc6270_no_cut) ? m_latched_hds : m_next_hds;
    return (m_line_dot + ((hds + 1) << 3) - m_blank_dot) < k_huc6270_short_blank_dots;
}

INLINE bool HuC6270::IsRasterLost()
{
    return (m_blank_dot != k_huc6270_no_cut) && (m_cut_dot != k_huc6270_no_cut) &&
        (m_line_dot + ((m_next_hds + 1) << 3) - k_huc6270_load_dots + 1 < m_cut_dot);
}

INLINE void HuC6270::TakeScrollY()
{
    if (m_bg_scroll_y_first)
        m_bg_counter_y = m_register[HUC6270_REG_BYR];
    else if (m_bg_scroll_y_reload)
        m_bg_counter_y = m_register[HUC6270_REG_BYR] + 1;
    else if (m_increment_bg_counter_y)
        m_bg_counter_y++;

    m_bg_scroll_y_first = false;
    m_bg_offset_y = m_bg_counter_y;
    m_increment_bg_counter_y = false;
}

INLINE s32 HuC6270::GetSlotOffset()
{
    return ((m_huc6260->GetClockDivider() + 1) >> 1) - k_huc6270_bus_clocks;
}

INLINE s32 HuC6270::GetWordOffset()
{
    return (m_huc6260->GetClockDivider() & 1) - k_huc6270_bus_clocks;
}

INLINE s32 HuC6270::GetDisplayShift()
{
    return GetDisplayShift(m_huc6260->GetClockDivider(), m_huc6260->GetDotClock());
}

INLINE s32 HuC6270::GetDisplayShift(s32 dot, s32 dot_clock)
{
    return (dot_clock - 1 + (HUC6260_LINE_LENGTH * dot)) / dot - HUC6260_LINE_LENGTH;
}

INLINE s32 HuC6270::GetStopClock(s32 lead)
{
    s32 dot = m_huc6260->GetClockDivider();
    return m_huc6260->GetDotClock() - m_huc6260->GetLineHold() + (k_huc6270_stop_dots * dot) + ((dot + 1) >> 1) - lead;
}

INLINE s32 HuC6270::PipelineToLine(s32 clock, s32 lead)
{
    s32 hold = m_huc6260->GetLineHold();

    if (clock >= GetStopClock(lead))
        return clock + hold + (m_partial_dots * m_huc6260->GetClockDivider());

    return (clock >= k_huc6260_hold_clock - lead) ? clock + hold : clock;
}

INLINE s32 HuC6270::LineToPipeline(s32 clock, s32 lead)
{
    s32 hold = k_huc6260_hold_clock - lead;
    s32 stop = GetStopClock(lead);

    if (clock >= hold)
        clock = MAX(clock - m_huc6260->GetLineHold(), hold);
    if (clock >= stop)
        clock = MAX(clock - (m_partial_dots * m_huc6260->GetClockDivider()), stop);

    return clock;
}

INLINE s32 HuC6270::AddClocks(s32 clock, s32 clocks, s32 lead)
{
    return PipelineToLine(LineToPipeline(clock, lead) + clocks, lead);
}

INLINE s32 HuC6270::SynchronizeClock(s32 clock, s32 lead)
{
    clock -= HUC6260_LINE_LENGTH;
    return (clock < 0) ? clock : PipelineToLine(clock, lead);
}

INLINE s32 HuC6270::GetNextDot(s32 clock, s32 spacing, s32 phase, s32 offset)
{
    s32 divider = m_huc6260->GetClockDivider();
    s32 origin = m_huc6260->GetDotClock() - m_huc6260->GetLineHold() + offset - (m_partial_dots * divider);
    s32 dot = (LineToPipeline(clock, k_huc6270_bus_clocks) - origin + (8 * divider) + divider - 1) / divider - 8;

    dot = ((dot - phase + spacing - 1) & -spacing) + phase;
    return PipelineToLine(origin + (dot * divider), k_huc6270_bus_clocks);
}

INLINE s32 HuC6270::GetWordDots() const
{
    return ((m_latched_mwr & 0x03) == 3) ? 8 : 4;
}

INLINE bool HuC6270::IsTransferLatch()
{
    return !m_transfer_sat && ((m_transfer == HuC6270_TRANSFER_READ) || (m_transfer == HuC6270_TRANSFER_WORDS));
}

INLINE s32 HuC6270::GetLatchOffset()
{
    return (m_huc6260->GetClockDivider() >> 1) + k_huc6270_latch_clocks;
}

INLINE s32 HuC6270::GetNextWord(s32 clock)
{
    s32 dots = GetWordDots();
    return GetNextDot(clock, dots, (dots >> 1) - 1, GetWordOffset());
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

INLINE void HuC6270::RaiseIRQ(u8 status, u32 delay)
{
    m_status_register |= status;
    m_huc6202->AssertIRQ1(this, true, delay);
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
