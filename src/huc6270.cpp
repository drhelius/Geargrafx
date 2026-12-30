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

#include <stdlib.h>
#include <assert.h>
#include "huc6270.h"
#include "trace_logger.h"

HuC6270::HuC6270(HuC6280* huC6280)
{
    m_huc6280 = huC6280;
    InitPointer(m_huc6260);
    InitPointer(m_input_pump_fn);
    m_chip_id = 0;
    InitPointer(m_trace_logger);
    m_state.AR = &m_address_register;
    m_state.SR = &m_status_register;
    m_state.R = m_register;
    m_state.READ_BUFFER = &m_read_buffer;
    m_state.HPOS = &m_hpos;
    m_state.VPOS = &m_vpos;
    m_state.V_STATE = &m_v_state;
    m_state.H_STATE = &m_h_state;
    m_no_sprite_limit = false;
    m_safe_defaults = false;
}

HuC6270::~HuC6270()
{
}

void HuC6270::Init(HuC6260* huC6260, HuC6202* huC6202, GG_Input_Pump_Fn input_pump_fn, int chip_id)
{
    m_huc6260 = huC6260;
    m_huc6202 = huC6202;
    m_input_pump_fn = input_pump_fn;
    m_chip_id = chip_id;
    Reset();
}

void HuC6270::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void HuC6270::LogVdcEvent(u8 event, u8 raw, bool msb)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_VDC;
    e.vdc.event = event;
    e.vdc.chip = m_chip_id;

    switch (event)
    {
        case TRACE_VDC_REG_WRITE:
            e.vdc.reg = (u8)(m_address_register);
            e.vdc.value = m_register[m_address_register];
            e.vdc.raw = raw;
            e.vdc.msb = msb ? 1 : 0;
            break;
        case TRACE_VDC_SCANLINE_IRQ:
            e.vdc.value = (u16)((m_raster_line + 64) & 0x03FF);
            break;
        case TRACE_VDC_VRAM_DMA_START:
            e.vdc.value = m_register[HUC6270_REG_SOUR];
            e.vdc.value2 = m_register[HUC6270_REG_DESR];
            e.vdc.value3 = m_register[HUC6270_REG_DCR];
            e.vdc.param = (u32)m_register[HUC6270_REG_LENR] + 1;
            break;
        case TRACE_VDC_SATB_DMA_START:
            e.vdc.value = m_register[HUC6270_REG_DVSSR];
            break;
        default:
            break;
    }

    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(raw);
    UNUSED(msb);
#endif
}

void HuC6270::LogSpriteBudget()
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    bool trace_budget = m_trace_logger->IsEventEnabled(TRACE_VDC, TRACE_VDC_SPRITE_BUDGET);
    bool trace_limit = m_trace_logger->IsEventEnabled(TRACE_VDC, TRACE_VDC_SPRITE_LIMIT);

    if (!trace_budget && !trace_limit)
        return;

    int requested = 0;

    for (int i = 0; i < HUC6270_SPRITES; i++)
    {
        int sprite_offset = i << 2;
        int sprite_y = (m_sat[sprite_offset + 0] & 0x3FF) - 64;
        u16 flags = m_sat[sprite_offset + 3];
        int height = k_huc6270_sprite_height[(flags >> 12) & 0x03];

        if ((sprite_y <= m_raster_line) && ((sprite_y + height) > m_raster_line))
            requested += ((flags >> 8) & 0x01) + 1;
    }

    bool limit = requested > m_sprite_limit;

    if (!trace_budget && !limit)
        return;

    GG_Trace_Entry e = {};
    e.type = TRACE_VDC;
    e.vdc.chip = m_chip_id;
    e.vdc.value = (u16)m_raster_line;
    e.vdc.value2 = (u16)m_sprite_count;
    e.vdc.value3 = (u16)requested;

    if (trace_budget)
    {
        e.vdc.event = TRACE_VDC_SPRITE_BUDGET;
        m_trace_logger->TraceLog(e);
    }

    if (trace_limit && limit)
    {
        e.vdc.event = TRACE_VDC_SPRITE_LIMIT;
        m_trace_logger->TraceLog(e);
    }
#endif
}

void HuC6270::LogMissedVBlank()
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    if (m_chip_id != 0)
        return;

    u32 misses = m_huc6280->UpdateVBlankWatch();

    if (misses == 0)
        return;

    GG_Trace_Entry e = {};
    e.type = TRACE_VDC;
    e.vdc.event = TRACE_VDC_MISSED_VBLANK;
    e.vdc.chip = m_chip_id;
    e.vdc.value = m_huc6280->GetVBlankWatchAddress();
    e.vdc.raw = (m_huc6280->GetVBlankWatchAccess(true) ? 0x01 : 0x00) |
        (m_huc6280->GetVBlankWatchAccess(false) ? 0x02 : 0x00);
    e.vdc.param = misses;
    m_trace_logger->TraceLog(e);
#endif
}

void HuC6270::Reset()
{
    memset(m_register, 0, sizeof(m_register));
    if (m_safe_defaults)
    {
        m_register[HUC6270_REG_HSR] = 0x0202;
        m_register[HUC6270_REG_HDR] = 0x041F;
        m_register[HUC6270_REG_VSR] = 0x0F02;
        m_register[HUC6270_REG_VDR] = 0x00EF;
        m_register[HUC6270_REG_VCR] = 0x0004;
    }
    else
    {
        m_register[HUC6270_REG_HDR] = 0x1F;
        m_register[HUC6270_REG_VDR] = 239;
    }

    m_address_register = 0;
    m_status_register = 0;
    m_read_buffer = 0xFFFF;
    m_vram_openbus = 0;
    m_access = HuC6270_ACCESS_NONE;
    m_access_request = 0;
    m_access_clock = k_huc6270_never;
    m_access_finish = 0;
    m_fetch_start = 0;
    m_fetch_end = -HUC6260_LINE_LENGTH;
    m_trigger_sat_transfer = false;
    m_vram_transfer_requested = false;
    m_transfer = HuC6270_TRANSFER_NONE;
    m_transfer_sat = false;
    m_transfer_clock = k_huc6270_never;
    m_transfer_irq_clock = k_huc6270_never;
    m_transfer_irq_end = 0;
    m_transfer_irq = 0;
    m_sat_transfer_pending = 0;
    m_sat_transfer_index = 0;
    m_sat_transfer_src = 0;
    m_sat_start_clock = -HUC6260_LINE_LENGTH;
    m_vram_transfer_pending = 0;
    m_vram_transfer_admitted = 0;
    m_transfer_word = 0;
    m_blank = true;
    m_hpos = 0;
    m_vpos = m_huc6260->GetLine();
    m_bg_offset_y = 0;
    m_bg_counter_y = 0;
    m_bg_scroll_y_update_pending = false;
    m_bg_scroll_y_reload = false;
    m_bg_scroll_y_first = false;
    m_increment_bg_counter_y = false;
    m_raster_match = false;
    m_raster_line = 0;
    m_raster_reset = false;
    m_blank_pending = false;
    m_vblank_clock = k_huc6270_never;
    m_latched_bxr = 0;
    m_latched_hds = HUC6270_VAR_HDS;
    m_latched_hdw = HUC6270_VAR_HDW;
    m_latched_hde = HUC6270_VAR_HDE;
    m_latched_hsw = HUC6270_VAR_HSW;
    m_next_hds = HUC6270_VAR_HDS;
    m_latched_mwr = 0;
    m_latched_cr = HUC6270_VAR_CR;
    m_v_state = HuC6270_VERTICAL_STATE_VDS;
    m_h_state = HuC6270_HORIZONTAL_STATE_HDS;
    m_lines_to_next_v_state = HUC6270_VAR_VDS + 2;
    m_vblank_triggered = false;
    m_sync_pending = false;
    m_display = false;
    m_active_line = false;
    m_burst_mode = false;
    m_line_dot = k_huc6270_sync_dots;
    m_cut_dot = k_huc6270_no_cut;
    m_blank_dot = k_huc6270_no_cut;
    m_partial_dots = 0;
    m_display_dot = 0;
    m_display_width = 0;
    m_collision_clock = k_huc6270_never;
    m_collision_origin = 0;
    m_collision_end = 0;
    m_sprite_count = 0;
    m_sprite_limit = 16;
    m_sprite_overflow = false;
    m_line_sprites_start = 0;
    m_line_sprites_end = 0;
    m_line_scroll_frame = 0;

    memset(m_vram, 0, sizeof(m_vram));
    memset(m_sat, 0, sizeof(m_sat));
    memset(m_line_buffer, 0, sizeof(m_line_buffer));
    memset(m_line_buffer_sprites, 0, sizeof(m_line_buffer_sprites));
    memset(m_line_tiles, 0, sizeof(m_line_tiles));
    memset(m_line_scroll, 0, sizeof(m_line_scroll));
    memset(m_sprites, 0, sizeof(m_sprites));

    StartLine(0);
    UpdateNextClock();
}

void HuC6270::SetVSyncLow()
{
    // High to low
    HUC6270_DEBUG("+++ VerticalSyncStart");

    m_sync_pending = true;
    m_raster_reset = false;

    if (m_cut_dot == k_huc6270_no_cut)
        m_event = HuC6270_EVENT_LOOK;

    SkipLineEvents();
    UpdateNextClock();
}

u8 HuC6270::ReadRegister(u16 address)
{
    switch (address & 0x03)
    {
        // Status register
        case 0:
        {
            s32 lead = m_huc6260->GetClockDivider() & 1;
            RunEvents(GetClock() + k_huc6270_read_clocks);

            if ((m_transfer_irq == HUC6270_STATUS_SAT_END) &&
                (m_transfer_irq_clock <= (GetClock() + k_huc6270_read_clocks + lead)))
            {
                TransferIRQ();
                UpdateNextClock();
                m_huc6260->UpdateNextClock();
            }

            u8 ret = m_status_register & 0x3F;
            if ((ret & HUC6270_STATUS_COLLISION) && (m_collision_end > 0))
                NextCollision(GetClock() + k_huc6270_status_clear);
            if (ret & HUC6270_STATUS_SAT_END)
                RepeatTransferIRQ(GetClock() + k_huc6270_read_clocks + k_huc6270_status_clear, m_transfer_irq_end - lead);
            if (IsAccessBusy())
                ret |= HUC6270_STATUS_BUSY;
            m_huc6202->AssertIRQ1(this, false);
            m_status_register = 0;
            return ret;
        }
        // Unused register
        case 1:
            return 0x00;
        // Data register (LSB)
        case 2:
        {
            if (m_address_register == HUC6270_REG_VRR)
                WaitForVramAccess(MIN(m_huc6280->GetCycleClocks(), 9));

            return m_read_buffer & 0xFF;
        }
        // Data register (MSB)
        case 3:
        {
            if (m_address_register == HUC6270_REG_VRR)
                WaitForVramAccess(MIN(m_huc6280->GetCycleClocks(), 9));

#if !defined(GG_DISABLE_DISASSEMBLER)
            m_huc6280->CheckMemoryBreakpoints(HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER, m_address_register, true);
#endif
            u8 ret = m_read_buffer >> 8;

            if (m_address_register == HUC6270_REG_VRR)
                RequestAccess(HuC6270_ACCESS_READ, GetClock() + 2);

            return ret;
        }
        default:
        {
            Debug("[PC=%04X] HuC6270 invalid register read at %06X, reg=%d", m_huc6280->GetState()->PC->GetValue(), address, address & 0x03);
            return 0x00;
        }
    }
}

void HuC6270::WriteRegister(u16 address, u8 value)
{
    switch (address & 0x03)
    {
        // Address register
        case 0:
            m_address_register = value & 0x1F;
            break;
        // Data register (LSB)
        case 2:
        // Data register (MSB)
        case 3:
        {
#if !defined(GG_DISABLE_DISASSEMBLER)
            m_huc6280->CheckMemoryBreakpoints(HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER, m_address_register, false);
#endif

            bool msb = address & 0x01;

            if (m_address_register > 0x13)
            {
                Debug("[PC=%04X] HuC6270 INVALID write to data register (%s) %02X: %04X", m_huc6280->GetState()->PC->GetValue(), msb ? "MSB" : "LSB", value, m_address_register);
                return;
            }

            if ((m_address_register == HUC6270_REG_MAWR) || (m_address_register == HUC6270_REG_MARR) || (m_address_register == HUC6270_REG_VWR))
                WaitForVramAccess(1);

            if (TakesTransferRegister())
                return;

            if ((m_address_register == HUC6270_REG_DCR) && (m_transfer_irq == HUC6270_STATUS_SAT_END) &&
                (m_transfer_irq_clock - GetClock() <= k_huc6270_write_clocks))
            {
                TransferIRQ();
                UpdateNextClock();
                m_huc6260->UpdateNextClock();
            }

            bool collision = (m_register[HUC6270_REG_CR] & HUC6270_CONTROL_COLLISION) != 0;

            if (msb)
                m_register[m_address_register] = (m_register[m_address_register] & 0x00FF) | (value << 8);
            else
                m_register[m_address_register] = (m_register[m_address_register] & 0xFF00) | value;

            m_register[m_address_register] &= k_register_mask[m_address_register];

            TraceVdcEvent(TRACE_VDC_REG_WRITE, value, msb);

            switch (m_address_register)
            {
                // 0x01
                case HUC6270_REG_MARR:
                    if (msb)
                        RequestAccess(HuC6270_ACCESS_READ, GetClock() + 1);
                    break;
                // 0x02
                case HUC6270_REG_VWR:
                    if (msb)
                        RequestAccess(HuC6270_ACCESS_WRITE, GetClock() + 1);
                    break;
                // 0x05
                case HUC6270_REG_CR:
                    if (!msb && (value & HUC6270_CONTROL_SCANLINE))
                        EnableRaster();
                    if (!msb && (m_collision_end > 0) && !collision && (value & HUC6270_CONTROL_COLLISION))
                        NextCollision(GetClock() + k_huc6270_write_clocks - ((m_huc6260->GetClockDivider() + 1) >> 1));
                    break;
                // 0x08
                case HUC6270_REG_BYR:
                    m_bg_scroll_y_update_pending = true;
                    break;
                // 0x0A
                case HUC6270_REG_HSR:
                // 0x0B
                case HUC6270_REG_HDR:
                    LoadLineRegisters();
                    break;
                // 0x0F
                case HUC6270_REG_DCR:
                    if (!msb && (value & 0x01) && (m_transfer_irq_clock == k_huc6270_never))
                        RepeatTransferIRQ(GetClock() + k_huc6270_write_clocks, m_transfer_irq_end);
                    break;
                // 0x12
                case HUC6270_REG_LENR:
                    if (m_vram_transfer_pending > 0)
                        m_vram_transfer_pending = m_register[HUC6270_REG_LENR] + 1;
                    else if (msb)
                        RequestVramTransfer();
                    break;
                // 0x13
                case HUC6270_REG_DVSSR:
                    if (m_sat_transfer_pending == 0)
                        m_trigger_sat_transfer = m_trigger_sat_transfer || msb;
                    else if (GetClock() < GetSatAddressClock())
                    {
                        m_sat_transfer_src = m_register[HUC6270_REG_DVSSR];
                        for (int i = 0; i < m_sat_transfer_index; i++)
                            m_sat[i] = ReadVRAM(m_sat_transfer_src + i);
                    }
                    break;
            }
            break;
        }
        default:
            Debug("[PC=%04X] HuC6270 invalid write at %06X, value=%02X", m_huc6280->GetState()->PC->GetValue(), address, value);
            break;
    }
}

void HuC6270::EndLine()
{
    SynchronizeLine();

    m_display_width = 0;
    m_vpos++;

    if (m_vpos >= m_huc6260->GetTotalLines())
    {
        m_vpos = 0;
        m_line_scroll_frame++;
    }

    m_active_line = (m_v_state == HuC6270_VERTICAL_STATE_VDW) && (m_vpos >= 14) && (m_vpos < 256);

    if (m_cut_dot == k_huc6270_no_cut)
        StartLine(0);

    ReschedulePendingAccess(0);

    UpdateNextClock();
}

void HuC6270::SynchronizeLine()
{
    s32 dot = m_huc6260->GetClockDivider();
    s32 dots = m_huc6260->GetLineDots();

    m_partial_dots = dots & 7;
    m_access_request = MAX(m_access_request - HUC6260_LINE_LENGTH, 0);
    m_fetch_start = MAX(SynchronizeClock(m_fetch_start, k_huc6270_bus_clocks), -HUC6260_LINE_LENGTH);
    m_fetch_end = MAX(SynchronizeClock(m_fetch_end, k_huc6270_bus_clocks), -HUC6260_LINE_LENGTH);
    m_sat_start_clock = MAX(SynchronizeClock(m_sat_start_clock, k_huc6270_bus_clocks), -HUC6260_LINE_LENGTH);

    if (m_transfer_clock != k_huc6270_never)
        m_transfer_clock = SynchronizeClock(m_transfer_clock, IsTransferLatch() ? k_huc6270_latch_edge_clocks : k_huc6270_bus_clocks);
    if (m_transfer_irq_clock != k_huc6270_never)
        m_transfer_irq_clock = SynchronizeClock(m_transfer_irq_clock, 0);

    m_transfer_irq_end = MAX(SynchronizeClock(m_transfer_irq_end, 0), 0);

    if (m_access == HuC6270_ACCESS_DONE)
    {
        if (m_access_finish >= m_huc6280->GetClock() + 6)
        {
            s32 finish = (s32)(m_access_finish - m_huc6280->GetClock()) - 6;
            s32 edge = finish + dot - GetSlotOffset();
            s32 hold = (edge >= k_huc6260_hold_clock) ? m_huc6260->GetLineHold() : 0;
            s32 end = PipelineToLine(finish, k_huc6270_bus_clocks);
            m_access_finish += MAX(end, finish + dot + hold - (dot >> 1) - 2) - finish;
        }
    }

    bool conflict = (m_partial_dots == 7);
    s32 restart = k_huc6270_sync_dots + (conflict ? 8 : 0);

    if (m_collision_clock != k_huc6270_never)
    {
        s32 clock = SynchronizeClock(m_collision_clock, 0);
        m_collision_origin += clock - m_collision_clock;
        m_collision_clock = (clock < m_huc6260->GetDotClock() + (restart * dot)) ? clock : k_huc6270_never;
    }

    m_blank_dot = k_huc6270_no_cut;

    if (m_cut_dot != k_huc6270_no_cut)
        m_cut_dot = k_huc6270_no_cut;
    else if (m_event <= HuC6270_EVENT_RASTER)
    {
        bool blank = !m_display && !m_vblank_triggered;
        s32 display = m_line_dot + ((m_latched_hds + 1) << 3) - dots;
        s32 end = display + ((m_latched_hdw + 1) << 3);
        end += (end >= 0) ? m_partial_dots : 0;

        if (end < k_huc6270_prefetch_dots)
            m_cut_dot = end + k_huc6270_raster_dots;
        else if (display <= k_huc6270_prefetch_dots)
            m_cut_dot = restart + k_huc6270_raster_dots;

        if (blank && (display <= k_huc6270_prefetch_dots))
        {
            m_blank_pending = !m_blank;
            m_vblank_clock = m_event_clocks[m_blank_pending ? HuC6270_EVENT_BLANK : HuC6270_EVENT_VBLANK];
            m_vblank_clock = MAX(SynchronizeClock(m_vblank_clock, 0), 0);
        }

        if ((m_cut_dot != k_huc6270_no_cut) && (m_event <= HuC6270_EVENT_CLEAR))
            ClockVerticalCounter();

        if (m_cut_dot != k_huc6270_no_cut)
        {
            m_next_hds = HUC6270_VAR_HDS;
            m_blank_dot = m_cut_dot - k_huc6270_raster_dots;
            m_latched_bxr += (dots & ~7) + restart - m_line_dot - (m_latched_hds << 3);
        }
    }

    m_line_dot = restart;

    if (m_cut_dot != k_huc6270_no_cut)
    {
        m_event = MAX(m_event, HuC6270_EVENT_COMPARE);
        ComputeLineEvents(0);
    }
}

void HuC6270::StartLine(s32 clock)
{
    m_latched_hds = m_next_hds;
    m_latched_hdw = HUC6270_VAR_HDW;
    m_latched_hde = HUC6270_VAR_HDE;
    m_latched_hsw = HUC6270_VAR_HSW;
    m_next_hds = HUC6270_VAR_HDS;
    m_collision_end = 0;
    m_line_sprites_start = 0;
    m_line_sprites_end = 0;
    m_cut_dot = k_huc6270_no_cut;

    bool display = (m_v_state == HuC6270_VERTICAL_STATE_VDW);

    if (display && !m_display)
    {
        m_vblank_triggered = false;
        m_bg_scroll_y_first = true;
    }

    m_display = display;

    ComputeLineEvents(clock);
    m_event = HuC6270_EVENT_LOOK;
    SkipLineEvents();
}

void HuC6270::LoadLineRegisters()
{
    s32 clock = GetClock();
    s32 dot = m_huc6260->GetClockDivider();
    s32 load = m_huc6260->GetDotClock() + (dot & 1) + ((m_line_dot - k_huc6270_load_dots) * dot) - k_huc6270_write_clocks;

    if (m_cut_dot != k_huc6270_no_cut)
    {
        if (clock >= load)
            return;

        m_next_hds = HUC6270_VAR_HDS;
        ComputeLineEvents(clock);
        UpdateNextClock();
        m_huc6260->UpdateNextClock();
        return;
    }

    if (clock < load)
        m_latched_hds = HUC6270_VAR_HDS;

    load += ((m_latched_hds + 1) << 3) * dot;

    if (clock < load)
        m_latched_hdw = HUC6270_VAR_HDW;

    load += ((m_latched_hdw + 1) << 3) * dot;

    if (clock < load)
        m_latched_hde = HUC6270_VAR_HDE;

    load += ((m_latched_hde + 1) << 3) * dot;

    if (clock < load)
        m_latched_hsw = HUC6270_VAR_HSW;

    load += ((m_latched_hsw + 1) << 3) * dot;

    if (clock < load)
        m_next_hds = HUC6270_VAR_HDS;

    ComputeLineEvents(clock);
    ReschedulePendingAccess(clock);
    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::ComputeLineEvents(s32 clock)
{
    s32 dot = m_huc6260->GetClockDivider();
    s32 origin = m_huc6260->GetDotClock();
    s32 pixel = origin + ((dot + 1) >> 1);
    s32 control = pixel - (dot >> 1);
    s32 display = m_line_dot + ((m_latched_hds + 1) << 3);
    s32 end = display + ((m_latched_hdw + 1) << 3);
    s32 start = display + k_huc6270_pixel_dots;
    s32 look = control + ((start - k_huc6270_look_dots) * dot) - k_huc6270_write_clocks;
    s32 take = pixel + ((start - k_huc6270_look_dots + 1) * dot) - k_huc6270_write_clocks;
    s32 raster = control + (((m_cut_dot == k_huc6270_no_cut) ? (end + k_huc6270_raster_dots) : m_cut_dot) * dot);
    s32 restart = (m_cut_dot == k_huc6270_no_cut) ? (origin + ((end + ((m_latched_hde + 1) << 3)) * dot)) : raster;
    s32 compare = IsRasterLost() ? (control + ((m_line_dot - k_huc6270_load_dots) * dot)) : (raster - dot);

    m_event_clocks[HuC6270_EVENT_LOOK] = MAX(look, clock);
    m_event_clocks[HuC6270_EVENT_CLEAR] = MAX(look + dot, clock);
    m_event_clocks[HuC6270_EVENT_TAKE] = MAX(take, clock);
    m_event_clocks[HuC6270_EVENT_BLANK] = MAX(pixel + ((start - k_huc6270_blank_dots) * dot), clock);
    m_event_clocks[HuC6270_EVENT_VBLANK] = MAX(pixel + ((start - k_huc6270_vblank_dots) * dot), clock);
    m_event_clocks[HuC6270_EVENT_OVERFLOW] = MAX(control + ((start - k_huc6270_overflow_dots) * dot), clock);
    m_event_clocks[HuC6270_EVENT_DISPLAY] = MAX((GetDisplayDot() - k_huc6270_map_read_dots) * dot, clock);
    m_event_clocks[HuC6270_EVENT_COMPARE] = MAX(compare - k_huc6270_write_clocks, clock);
    m_event_clocks[HuC6270_EVENT_ENABLE] = MAX(raster - k_huc6270_write_clocks, clock);
    m_event_clocks[HuC6270_EVENT_RASTER] = MAX(raster, clock);
    m_event_clocks[HuC6270_EVENT_RESTART] = MAX(restart, clock);
    m_event_clocks[HuC6270_EVENT_NONE] = k_huc6270_never;
}

void HuC6270::SkipLineEvents()
{
    static const u32 k_display_events = (1 << HuC6270_EVENT_LOOK) | (1 << HuC6270_EVENT_TAKE) |
        (1 << HuC6270_EVENT_OVERFLOW);
    static const u32 k_blank_events = (1 << HuC6270_EVENT_BLANK) | (1 << HuC6270_EVENT_VBLANK);

    u32 skip = m_display ? 0 : k_display_events;
    bool blank = !m_display && !m_vblank_triggered;

    if (m_sync_pending || IsBurstModeLine())
        skip &= ~(1u << HuC6270_EVENT_LOOK);

    if (!blank)
        skip |= k_blank_events;
    else if (m_blank)
        skip |= (1 << HuC6270_EVENT_BLANK);

    while (skip & (1 << m_event))
        m_event++;
}

void HuC6270::RunEvents(s32 clock)
{
    while (m_next_clock <= clock)
    {
        if (m_event_clocks[m_event] <= m_next_clock)
            LineEvent();
        else if (m_collision_clock <= m_next_clock)
        {
            m_collision_clock = k_huc6270_never;
            SpriteCollisionIRQ();
        }
        else if (m_vblank_clock <= m_next_clock)
        {
            if (m_blank_pending)
            {
                m_blank_pending = false;
                m_vblank_clock = AddClocks(m_next_clock, (k_huc6270_blank_dots - k_huc6270_vblank_dots) *
                    m_huc6260->GetClockDivider(), 0);
                StartBlank(m_next_clock);
            }
            else
            {
                m_vblank_clock = k_huc6270_never;
                StartVBlank(m_next_clock);
            }
        }
        else if (m_transfer_irq_clock <= m_next_clock)
            TransferIRQ();
        else if (m_access_clock <= m_next_clock)
            AccessEvent();
        else
            TransferEvent();

        UpdateNextClock();
    }
}

void HuC6270::LineEvent()
{
    s32 event = m_event;
    s32 clock = m_event_clocks[event];
    m_event++;

    switch (event)
    {
        case HuC6270_EVENT_LOOK:
            if (IsBurstModeLine())
            {
                m_latched_cr = HUC6270_VAR_CR;
                m_burst_mode = ((m_latched_cr & 0x00C0) == 0);
                ReschedulePendingAccess(clock);
            }

            if (!m_display)
                break;

            if (!m_burst_mode)
                m_latched_cr = HUC6270_VAR_CR;
            m_latched_mwr = (m_latched_mwr & ~0x0080) | (m_register[HUC6270_REG_MWR] & 0x0080);
            m_bg_scroll_y_reload = m_bg_scroll_y_update_pending;

            if (m_blank)
            {
                s32 dots = m_line_dot + ((m_latched_hds + 1) << 3) + k_huc6270_pixel_dots - k_huc6270_look_dots;
                s32 stop = m_huc6260->GetDotClock() + (dots * m_huc6260->GetClockDivider()) + GetWordOffset();
                m_blank = false;
                if (!m_burst_mode)
                    CancelVramTransfer(stop, clock);
            }
            break;
        case HuC6270_EVENT_CLEAR:
            if (m_display && m_bg_scroll_y_reload)
                m_bg_scroll_y_update_pending = false;

            ClockVerticalCounter();
            break;
        case HuC6270_EVENT_TAKE:
            if (IsBlankShort())
            {
                m_increment_bg_counter_y = false;
                m_latched_bxr = ((m_latched_bxr + (m_latched_hds << 3)) & ~7) | (m_register[HUC6270_REG_BXR] & 7);
            }
            else
            {
                TakeScrollY();
                m_latched_bxr = m_register[HUC6270_REG_BXR];
            }
            break;
        case HuC6270_EVENT_BLANK:
            StartBlank(clock);
            break;
        case HuC6270_EVENT_VBLANK:
            StartVBlank(clock);
            break;
        case HuC6270_EVENT_OVERFLOW:
            if (m_sprite_overflow && !m_burst_mode && (m_latched_cr & 0x40))
                OverflowIRQ();
            m_sprite_overflow = false;
            break;
        case HuC6270_EVENT_DISPLAY:
            if (m_display)
                RenderLine();
            break;
        case HuC6270_EVENT_COMPARE:
            if (IsRasterLost())
            {
                StartLine(clock);
                ReschedulePendingAccess(clock);
                return;
            }

            IncrementRasterLine();
            m_raster_match = (((m_register[HUC6270_REG_RCR] - 64) & 0x03FF) == m_raster_line);

            if (m_blank && m_display && ((m_cut_dot == k_huc6270_no_cut) || !IsBlankShort()))
            {
                m_blank = false;
                if (!m_burst_mode)
                    CancelVramTransfer(clock, clock);
            }
            break;
        case HuC6270_EVENT_ENABLE:
            m_raster_match = m_raster_match && (m_register[HUC6270_REG_CR] & HUC6270_CONTROL_SCANLINE);
            break;
        case HuC6270_EVENT_RASTER:
        {
            if (m_raster_match)
                RCRIRQ();

            m_fetch_start = GetFetchStart();
            m_fetch_end = -HUC6260_LINE_LENGTH;

            if (m_display && !m_burst_mode)
            {
                FetchSprites();

                s32 cell_dots = k_huc6270_sprite_fetch_dots[(m_latched_mwr >> 2) & 0x03];
                s32 free_dots = MAX(((HUC6260_LINE_LENGTH / m_huc6260->GetClockDivider()) & ~7) - ((m_latched_hdw + 3) << 3), 0);
                s32 dots = MIN(MIN(m_sprite_count, 16) * cell_dots, free_dots);
                m_sprite_limit = MIN(free_dots / cell_dots, 16);
                m_sprite_overflow = m_sprite_overflow || (m_sprite_count > m_sprite_limit);

                if (!m_no_sprite_limit)
                    m_sprite_count = MIN(m_sprite_count, m_sprite_limit);

                TraceSpriteBudget();

                if (dots > 0)
                    m_fetch_end = AddClocks(m_fetch_start, dots * m_huc6260->GetClockDivider(), k_huc6270_bus_clocks);
            }

            ReschedulePendingAccess(clock);
            break;
        }
        case HuC6270_EVENT_RESTART:
            if (m_cut_dot == k_huc6270_no_cut)
                m_line_dot += (m_latched_hds + m_latched_hdw + m_latched_hde + m_latched_hsw + 4) << 3;
            StartLine(clock);
            ReschedulePendingAccess(clock);
            return;
        default:
            break;
    }

    SkipLineEvents();
}

void HuC6270::StartBlank(s32 clock)
{
    m_blank = true;
    bool start_sat = (m_sat_transfer_pending == 0) &&
        (m_trigger_sat_transfer || (m_register[HUC6270_REG_DCR] & 0x10));

    if (start_sat)
    {
        m_trigger_sat_transfer = false;
        m_sat_transfer_pending = HUC6270_SAT_SIZE;
        m_sat_transfer_index = 0;
        m_sat_transfer_src = m_register[HUC6270_REG_DVSSR];
        m_sat_start_clock = clock - k_huc6270_bus_clocks;

        TraceVdcEvent(TRACE_VDC_SATB_DMA_START);
    }

    if (m_vram_transfer_requested)
        BeginVramTransfer();

    bool admitted = start_sat && AdmitWords(m_sat_start_clock);

    if ((start_sat && (m_transfer != HuC6270_TRANSFER_END) && !admitted) || (m_transfer == HuC6270_TRANSFER_NONE))
        StartTransfer(clock - k_huc6270_bus_clocks);
}

void HuC6270::StartVBlank(s32 clock)
{
    m_vblank_triggered = true;
    m_latched_mwr = m_register[HUC6270_REG_MWR];
    ReschedulePendingAccess(clock);
    TraceMissedVBlank();
    VBlankIRQ();
}

void HuC6270::EnableRaster()
{
    if ((m_event < HuC6270_EVENT_RASTER) || (((m_register[HUC6270_REG_RCR] - 64) & 0x03FF) != m_raster_line) ||
        (GetClock() >= m_event_clocks[HuC6270_EVENT_ENABLE] + m_huc6260->GetClockDivider()))
        return;

    if ((m_event > HuC6270_EVENT_RASTER) && !m_raster_match)
        RCRIRQ();

    m_raster_match = true;
}

s32 HuC6270::GetHorizontalState()
{
    s32 clock = GetClock() - m_huc6260->GetDotClock();
    s32 dot = m_huc6260->GetClockDivider();
    s32 hds = m_line_dot * dot;
    s32 hdw = hds + (((m_latched_hds + 1) << 3) * dot);

    if (clock < hds)
        return HuC6270_HORIZONTAL_STATE_HSW;
    if (clock < hdw)
        return HuC6270_HORIZONTAL_STATE_HDS;
    if (clock < hdw + (((m_latched_hdw + 1) << 3) * dot))
        return HuC6270_HORIZONTAL_STATE_HDW;
    return HuC6270_HORIZONTAL_STATE_HDE;
}

s32 HuC6270::ChangeClock(s32 clock, s32 offset, s32 old_dot_clock, s32 old_dot)
{
    s32 clocks = clock - offset - old_dot_clock;
    s32 dots = ((clocks < 0) ? (clocks - old_dot + 1) : clocks) / old_dot;
    return m_huc6260->GetDotClock() + (dots * m_huc6260->GetClockDivider());
}

void HuC6270::ChangeDotClock(s32 clock, s32 old_dot_clock, s32 old_dot)
{
    s32 dot = m_huc6260->GetClockDivider();

    if ((dot != old_dot) || (m_huc6260->GetDotClock() != old_dot_clock))
    {
        s32 old_pixel = (old_dot + 1) >> 1;
        s32 pixel = (dot + 1) >> 1;

        ComputeLineEvents(clock);

        if (m_collision_end > 0)
        {
            s32 x = (m_collision_clock - m_collision_origin) / old_dot;
            m_collision_origin = ChangeClock(m_collision_origin, old_pixel, old_dot_clock, old_dot) + pixel;

            if (m_collision_clock != k_huc6270_never)
                m_collision_clock = m_collision_origin + (x * dot);
        }

        if (m_vblank_clock != k_huc6270_never)
        {
            m_vblank_clock = ChangeClock(m_vblank_clock, old_pixel, old_dot_clock, old_dot) + pixel;
            m_vblank_clock = MAX(m_vblank_clock, clock);
        }

        if (m_transfer_clock != k_huc6270_never)
        {
            s32 latch = IsTransferLatch() ? GetLatchOffset() : 0;
            s32 old_latch = IsTransferLatch() ? ((old_dot >> 1) + k_huc6270_latch_clocks) : 0;
            s32 offset = (old_dot & 1) - k_huc6270_bus_clocks + old_latch;
            m_transfer_clock = ChangeClock(m_transfer_clock, offset, old_dot_clock, old_dot) + GetWordOffset() + latch;
            m_transfer_clock = MAX(m_transfer_clock, clock);
        }

        m_fetch_start = ChangeClock(m_fetch_start, old_pixel - k_huc6270_bus_clocks, old_dot_clock, old_dot) + GetSlotOffset();
        m_fetch_end = ChangeClock(m_fetch_end, old_pixel - k_huc6270_bus_clocks, old_dot_clock, old_dot) + GetSlotOffset();
        m_sat_start_clock = ChangeClock(m_sat_start_clock, old_pixel - k_huc6270_bus_clocks, old_dot_clock, old_dot) + pixel - k_huc6270_bus_clocks;
        m_display_dot += GetDisplayShift() - GetDisplayShift(old_dot, old_dot_clock);

        if ((m_access == HuC6270_ACCESS_DONE) && (m_access_finish >= m_huc6280->GetClock() + 6))
        {
            s32 finish = (s32)(m_access_finish - m_huc6280->GetClock()) - 6 + clock;
            m_access_finish -= finish;
            m_access_finish += ChangeClock(finish, old_pixel - k_huc6270_bus_clocks, old_dot_clock, old_dot) + GetSlotOffset();
        }
    }

    ReschedulePendingAccess(clock);

    UpdateNextClock();
}

s32 HuC6270::GetDisplayDot()
{
    return m_line_dot + ((m_latched_hds + 1) << 3) + k_huc6270_pixel_dots + 1 + GetDisplayShift();
}

s32 HuC6270::GetFetchStart()
{
    s32 dot = m_huc6260->GetClockDivider();
    s32 end = m_line_dot + ((m_latched_hds + m_latched_hdw + 2) << 3);

    return m_huc6260->GetDotClock() + GetSlotOffset() +
        ((((m_cut_dot == k_huc6270_no_cut) ? (end + k_huc6270_raster_dots) : m_cut_dot) + 1) * dot);
}

void HuC6270::IncrementRasterLine()
{
    m_raster_line = m_raster_reset ? 0 : ((m_raster_line + 1) & 0x03FF);
    m_raster_reset = (m_v_state == HuC6270_VERTICAL_STATE_VDS) && (m_lines_to_next_v_state == 1);
    m_increment_bg_counter_y = true;

    bool display = (m_v_state == HuC6270_VERTICAL_STATE_VDW);

    if (display && !m_display)
    {
        m_vblank_triggered = false;
        m_bg_scroll_y_first = true;
    }

    m_display = display;
}

void HuC6270::RequestAccess(s32 access, s32 clock)
{
    m_access = access;
    m_access_request = clock;
    ScheduleAccess(clock);
    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::ReschedulePendingAccess(s32 clock)
{
    if ((m_access == HuC6270_ACCESS_READ) || (m_access == HuC6270_ACCESS_WRITE))
        ScheduleAccess(MAX(m_access_request, clock));
}

void HuC6270::ScheduleAccess(s32 clock)
{
    m_access_clock = k_huc6270_never;

    if ((m_transfer > HuC6270_TRANSFER_START) && (m_transfer != HuC6270_TRANSFER_RELEASE))
        return;

    s32 dot = m_huc6260->GetClockDivider();
    int width = m_latched_mwr & 0x03;
    bool slow = (width == 1) || (width == 2);
    bool line_read = (m_event <= HuC6270_EVENT_RASTER);
    s32 background = k_huc6270_never;
    s32 background_end = line_read ? GetFetchStart() : m_fetch_start;

    if (!m_burst_mode && m_display && (slow || ((width == 3) && line_read)))
        background = background_end - ((m_latched_hdw + 3) << 3) * dot;

    s32 spacing = k_huc6270_slot_dots[slow ? 0 : width];
    s32 offset = GetSlotOffset();
    s32 delay = k_huc6270_slot_delay_dots[width] * dot;
    s32 slot = GetNextDot(clock, spacing, 0, offset);
    s32 limit = HUC6260_LINE_LENGTH;

    if (m_event <= HuC6270_EVENT_RASTER)
        limit = MIN(limit, m_event_clocks[HuC6270_EVENT_RASTER]);

    if (slow && (slot > background) && (slot <= background_end))
    {
        s32 end = GetNextDot(background_end + 1, spacing, 0, offset);
        slot = MIN(GetNextDot(slot, k_huc6270_slot_dots[width], 0, offset), end);
    }

    if (!m_burst_mode)
    {
        if ((slot + delay > m_fetch_start) && (AddClocks(slot, delay, k_huc6270_bus_clocks) <= m_fetch_end))
        {
            slot = GetNextDot(m_fetch_end - delay - (m_partial_dots * dot), spacing, 0, offset);

            while (AddClocks(slot, delay, k_huc6270_bus_clocks) <= m_fetch_end)
                slot = GetNextDot(slot + 1, spacing, 0, offset);
        }

        if ((width == 3) && (slot + delay > background))
            return;
    }

    if (slot < limit)
        m_access_clock = slot;
}

void HuC6270::AccessEvent()
{
    s32 slot = m_access_clock;
    s32 dots;
    int width = m_latched_mwr & 0x03;

    if (m_access == HuC6270_ACCESS_READ)
    {
        ProcessVramRead();
        dots = k_huc6270_read_dots[width];
    }
    else
    {
        u16 address = m_register[HUC6270_REG_MAWR];
        ProcessVramWrite();

        if ((m_event > HuC6270_EVENT_DISPLAY) && (m_event <= HuC6270_EVENT_RESTART) && (m_display_width > 0) &&
            (m_latched_cr & 0x80) && (address < 0x8000))
            UpdateBackground(slot, address);

        if ((m_event == HuC6270_EVENT_RESTART) && (address < 0x8000) && (m_sprite_count > 0) && (slot <= m_fetch_start))
            UpdateSprites();

        dots = k_huc6270_write_dots[width];
    }

    m_access = HuC6270_ACCESS_DONE;
    m_access_clock = k_huc6270_never;
    m_access_finish = m_huc6280->GetClock() + 6 - GetClock() + AddClocks(slot, dots * m_huc6260->GetClockDivider(), k_huc6270_bus_clocks);
}

void HuC6270::WaitForVramAccess(u32 clocks_to_end)
{
    while (m_access != HuC6270_ACCESS_NONE)
    {
        s32 clocks;

        if (m_access == HuC6270_ACCESS_DONE)
        {
            u64 end = m_huc6280->GetClock() + clocks_to_end;
            u64 ready = m_access_finish + m_huc6202->GetReadyDelay();

            if (end >= ready)
                break;

            clocks = (s32)(ready - end);
        }
        else
            clocks = MIN(m_next_clock, HUC6260_LINE_LENGTH) - GetClock();

        m_huc6280->WaitForVdc((u32)MAX(clocks, 1));
    }
}

void HuC6270::RequestVramTransfer()
{
    if (m_transfer == HuC6270_TRANSFER_RELEASE)
        return;

    TraceVdcEvent(TRACE_VDC_VRAM_DMA_START);

    if (!m_burst_mode && !m_blank)
    {
        m_vram_transfer_requested = (m_raster_line != 0) || (m_event <= HuC6270_EVENT_COMPARE);
        return;
    }

    BeginVramTransfer();

    if (m_transfer == HuC6270_TRANSFER_NONE)
        StartTransfer(GetClock() + 1);

    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::BeginVramTransfer()
{
    m_vram_transfer_requested = false;
    m_vram_transfer_admitted = 0;
    m_vram_transfer_pending = m_register[HUC6270_REG_LENR] + 1;
}

void HuC6270::CancelVramTransfer(s32 stop, s32 clock)
{
    if (AdmitWords(stop) || (m_vram_transfer_pending == 0))
        return;

    if (m_transfer_sat || (m_transfer == HuC6270_TRANSFER_END))
        m_vram_transfer_pending = 0;
    else
        StopVramTransfer(clock);
}

void HuC6270::StopVramTransfer(s32 clock)
{
    m_transfer = HuC6270_TRANSFER_NONE;
    m_transfer_clock = k_huc6270_never;

    if (m_sat_transfer_pending > 0)
        StartTransfer(m_sat_start_clock);
    else
        m_vram_transfer_pending = 0;

    ReschedulePendingAccess(clock);
}

bool HuC6270::TakesTransferRegister()
{
    bool read = (m_transfer == HuC6270_TRANSFER_READ);
    bool length = (m_address_register == HUC6270_REG_LENR);

    if (!IsTransferLatch() || (!length && (m_address_register != (read ? HUC6270_REG_SOUR : HUC6270_REG_DESR))))
        return false;

    if ((m_transfer_clock - GetClock() <= k_huc6270_latch_clocks) && !(length && read))
    {
        TransferEvent();
        UpdateNextClock();
        m_huc6260->UpdateNextClock();
        return false;
    }

    s32 half = GetWordDots() >> 1;
    s32 dots = (length && !read) ? (half << 1) - 1 : half - 1;

    return GetClock() >= AddClocks(m_transfer_clock, -dots * m_huc6260->GetClockDivider(), k_huc6270_latch_edge_clocks);
}

s32 HuC6270::GetTransferLead()
{
    s32 dots = GetWordDots();

    if (m_transfer == HuC6270_TRANSFER_WORDS)
        dots += dots >> 1;

    return (dots * m_huc6260->GetClockDivider()) + GetLatchOffset();
}

bool HuC6270::AdmitWords(s32 clock)
{
    if (!IsTransferLatch())
        return false;

    s32 period = GetWordDots() * m_huc6260->GetClockDivider();
    s32 start = LineToPipeline(m_transfer_clock, k_huc6270_latch_edge_clocks) - GetTransferLead();
    s32 stop = LineToPipeline(clock, k_huc6270_bus_clocks);

    if (start >= stop)
        return false;

    s32 words = (stop - start + period - 1) / period;

    m_vram_transfer_admitted = words;

    return true;
}

s32 HuC6270::GetSatAddressClock()
{
    s32 clock = AddClocks(m_sat_start_clock, k_huc6270_sat_address_dots * m_huc6260->GetClockDivider(), k_huc6270_bus_clocks);
    return clock + k_huc6270_bus_clocks - k_huc6270_write_clocks;
}

void HuC6270::StartTransfer(s32 clock)
{
    m_transfer_sat = (m_sat_transfer_pending > 0);

    if (!m_transfer_sat && (m_vram_transfer_pending == 0))
    {
        m_transfer = HuC6270_TRANSFER_NONE;
        m_transfer_clock = k_huc6270_never;
        return;
    }

    if (!m_transfer_sat || (m_transfer != HuC6270_TRANSFER_WORDS))
        m_transfer = HuC6270_TRANSFER_START;

    m_transfer_clock = GetNextWord(clock);
}

void HuC6270::TransferEvent()
{
    s32 clock = m_transfer_clock;

    if (m_transfer == HuC6270_TRANSFER_RELEASE)
    {
        StartTransfer(clock);
        return;
    }

    if (m_transfer == HuC6270_TRANSFER_END)
    {
        m_transfer = HuC6270_TRANSFER_NONE;
        m_transfer_irq = m_transfer_sat ? HUC6270_STATUS_SAT_END : HUC6270_STATUS_VRAM_END;
        m_transfer_irq_clock = clock + k_huc6270_bus_clocks;

        s32 dots = m_transfer_sat ? k_huc6270_sat_end_dots : 0;
        m_transfer_irq_end = m_transfer_irq_clock + (dots * m_huc6260->GetClockDivider());

        bool release = !m_transfer_sat;
        StartTransfer((m_sat_transfer_pending > 0) ? m_sat_start_clock : clock);

        if (release && (m_transfer == HuC6270_TRANSFER_NONE))
        {
            dots = GetWordDots() - k_huc6270_word_end_dots;
            m_transfer = HuC6270_TRANSFER_RELEASE;
            m_transfer_clock = AddClocks(clock, dots * m_huc6260->GetClockDivider(), k_huc6270_bus_clocks);
        }

        ReschedulePendingAccess(clock + 1);
        return;
    }

    s32 dot = m_huc6260->GetClockDivider();
    s32 dots = GetWordDots();
    bool last;

    m_access_clock = k_huc6270_never;

    if (m_transfer_sat)
    {
        m_transfer = HuC6270_TRANSFER_WORDS;
        m_sat[m_sat_transfer_index] = ReadVRAM(m_sat_transfer_src + m_sat_transfer_index);
        m_sat_transfer_index++;
        m_sat_transfer_pending--;
        last = (m_sat_transfer_pending == 0);
    }
    else if (m_transfer == HuC6270_TRANSFER_START)
    {
        m_transfer = HuC6270_TRANSFER_READ;
        clock = LineToPipeline(clock, k_huc6270_bus_clocks) + GetTransferLead();
        m_transfer_clock = PipelineToLine(clock, k_huc6270_latch_edge_clocks);
        return;
    }
    else if (m_transfer == HuC6270_TRANSFER_READ)
    {
        ReadTransferWord();
        m_transfer = HuC6270_TRANSFER_WORDS;
        dots >>= 1;
        last = false;
    }
    else
    {
        WriteTransferWord();
        last = (m_vram_transfer_pending == 0);

        if ((m_vram_transfer_admitted > 0) && (--m_vram_transfer_admitted == 0) && !last)
        {
            StopVramTransfer(clock + 1);
            return;
        }

        m_transfer = HuC6270_TRANSFER_READ;
        dots >>= 1;
    }

    if (last)
    {
        m_transfer = HuC6270_TRANSFER_END;
        m_vram_transfer_admitted = m_transfer_sat ? m_vram_transfer_admitted : 0;
        clock = LineToPipeline(clock, m_transfer_sat ? k_huc6270_bus_clocks : k_huc6270_latch_edge_clocks);
        dots = m_transfer_sat ? (dots + (dots >> 1)) : 0;
        clock += ((dots + k_huc6270_word_end_dots) * dot) - (m_transfer_sat ? 0 : GetLatchOffset());
        m_transfer_clock = PipelineToLine(clock, k_huc6270_bus_clocks);
    }
    else
        m_transfer_clock = AddClocks(clock, dots * dot, m_transfer_sat ? k_huc6270_bus_clocks : k_huc6270_latch_edge_clocks);
}

void HuC6270::TransferIRQ()
{
    bool sat = (m_transfer_irq == HUC6270_STATUS_SAT_END);
    u32 delay = MAX(m_transfer_irq_clock - GetClock(), 0);
    m_transfer_irq_clock = k_huc6270_never;

    if ((m_register[HUC6270_REG_DCR] & (sat ? 0x01 : 0x02)) == 0)
        return;

    if (sat)
        delay += GetSatIRQDelay();

    RaiseIRQ(m_transfer_irq, delay);

    TraceVdcEvent(sat ? TRACE_VDC_SATB_DMA_END_IRQ : TRACE_VDC_VRAM_DMA_END_IRQ);
}

u32 HuC6270::GetSatIRQDelay()
{
    bool late = (GetWordDots() == 8) || m_huc6202->IsSGX();
    return (late && (m_huc6260->GetClockDivider() == 4)) ? 1 : 0;
}

void HuC6270::RepeatTransferIRQ(s32 clock, s32 end)
{
    if ((clock >= end) || (m_transfer_irq != HUC6270_STATUS_SAT_END))
        return;

    m_transfer_irq_clock = clock;
    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::ReadTransferWord()
{
    m_transfer_word = ReadVRAM(m_register[HUC6270_REG_SOUR]);
    m_register[HUC6270_REG_SOUR] += IS_SET_BIT(m_register[HUC6270_REG_DCR], 2) ? -1 : 1;
}

void HuC6270::WriteTransferWord()
{
    u16 dest = m_register[HUC6270_REG_DESR];

    if (dest < 0x8000)
        m_vram[dest] = m_transfer_word;
    else
    {
        Debug("[PC=%04X] HuC6270 ignoring write VRAM-DMA out of bounds: %04X", m_huc6280->GetState()->PC->GetValue(), dest);
    }

    m_register[HUC6270_REG_DESR] += IS_SET_BIT(m_register[HUC6270_REG_DCR], 3) ? -1 : 1;
    m_vram_transfer_pending--;

    if (!m_vram_transfer_requested)
        m_register[HUC6270_REG_LENR] = static_cast<u16>(m_vram_transfer_pending - 1);
}

void HuC6270::ClockVerticalCounter()
{
    if (m_sync_pending)
    {
        m_sync_pending = false;
        m_v_state = HuC6270_VERTICAL_STATE_VSW;
    }
    else if (--m_lines_to_next_v_state > 0)
        return;
    else
        m_v_state = (m_v_state + 1) % HuC6270_VERTICAL_STATE_COUNT;

    switch (m_v_state)
    {
        case HuC6270_VERTICAL_STATE_VDS:
            HUC6270_DEBUG(" >> VDS start\t");
            m_lines_to_next_v_state = HUC6270_VAR_VDS + 1;
            break;
        case HuC6270_VERTICAL_STATE_VDW:
            HUC6270_DEBUG(" >> VDW start\t");
            m_lines_to_next_v_state = HUC6270_VAR_VDW + 1;
            break;
        case HuC6270_VERTICAL_STATE_VCR:
            HUC6270_DEBUG(" >> VCR start\t");
            m_lines_to_next_v_state = HUC6270_VAR_VCR + 1;
            break;
        case HuC6270_VERTICAL_STATE_VSW:
            HUC6270_DEBUG(" >> VSW start\t");
            m_lines_to_next_v_state = HUC6270_VAR_VSW + 1;
            break;
    }
}

bool HuC6270::IsBurstModeLine()
{
    if (m_sync_pending || ((m_v_state == HuC6270_VERTICAL_STATE_VCR) && (m_lines_to_next_v_state <= 1)))
        return HUC6270_VAR_VSW == 0;

    return (m_v_state == HuC6270_VERTICAL_STATE_VSW) && (m_lines_to_next_v_state == 2);
}

void HuC6270::VBlankIRQ()
{
    HUC6270_DEBUG("  [!] VBLANK IRQ");
    if (m_register[HUC6270_REG_CR] & HUC6270_CONTROL_VBLANK)
    {
        RaiseIRQ(HUC6270_STATUS_VBLANK);
        if(IsValidPointer(m_input_pump_fn))
            m_input_pump_fn();

        TraceVdcEvent(TRACE_VDC_VBLANK_IRQ);
    }
}

void HuC6270::RenderLine()
{
    if (m_burst_mode)
        return;

    int width = MIN(HUC6270_MAX_BACKGROUND_WIDTH, (m_latched_hdw + 1) << 3);

    m_display_dot = GetDisplayDot();
    m_display_width = width;

    if (m_latched_cr & 0x80)
        RenderBackground(width);
    else
        memset(m_line_buffer, 0, width * sizeof(u16));

    if (m_latched_cr & 0x40)
        RenderSprites(width);
}

void HuC6270::RenderBackground(int width)
{
    int screen_reg = (m_latched_mwr >> 4) & 0x07;
    int screen_size_x = k_huc6270_screen_size_x[screen_reg];
    int screen_size_x_mask = k_huc6270_screen_size_x_pixels_mask[screen_reg];
    int bg_y = m_bg_offset_y;
    bg_y &= k_huc6270_screen_size_y_pixels_mask[screen_reg];
    int tile_y = (bg_y & 7);
    int bat_offset = (bg_y >> 3) * screen_size_x;
    int bg_x = m_latched_bxr & screen_size_x_mask;
    int offset = bg_x & 7;

    if (m_active_line)
    {
        HuC6270_Line_Scroll* line_scroll = &m_line_scroll[m_vpos - HUC6270_ACTIVE_DISPLAY_START];
        line_scroll->frame = m_line_scroll_frame;
        line_scroll->x = (u16)bg_x;
        line_scroll->y = (u16)bg_y;
        line_scroll->start = (u16)m_display_dot;
        line_scroll->width = (u16)width;
    }

    int columns = (offset + width + 7) >> 3;
    u16 mask_a = GetPlanesMask(0);
    u16 mask_b = GetPlanesMask(1);

    for (int i = 0; i < columns; i++)
    {
        int bat_address = bat_offset + ((bg_x >> 3) & (screen_size_x - 1));
        assert(bat_address < HUC6270_VRAM_SIZE);

        u16 bat_entry = m_vram[bat_address];
        int line_start = ((bat_entry & 0x07FF) << 4) + tile_y;
        assert(line_start + 8 < HUC6270_VRAM_SIZE);

        m_line_tiles[i].map = bat_entry;
        m_line_tiles[i].data[0] = m_vram[line_start] & mask_a;
        m_line_tiles[i].data[1] = m_vram[line_start + 8] & mask_b;
        DrawTile(i, width);

        bg_x += 8;
    }

    m_vram_openbus = m_line_tiles[columns - 1].data[mask_b ? 1 : 0];
}

u16 HuC6270::GetPlanesMask(int word)
{
    bool read = ((m_latched_mwr & 0x03) != 3) || (((m_latched_mwr >> 7) & 0x01) == word);
    return read ? 0xFFFF : 0;
}

void HuC6270::DrawTile(int column, int width)
{
    u16 word_a = m_line_tiles[column].data[0];
    u16 word_b = m_line_tiles[column].data[1];
    u8 byte1 = word_a & 0xFF;
    u8 byte2 = word_a >> 8;
    u8 byte3 = word_b & 0xFF;
    u8 byte4 = word_b >> 8;

    u16 color_table = (m_line_tiles[column].map >> 12) << 4;
    u16 pixels[8];

    for (int x = 0; x < 8; x++)
    {
        u16 color = ((byte1 >> (7 - x)) & 0x01) |
                (((byte2 >> (7 - x)) & 0x01) << 1) |
                (((byte3 >> (7 - x)) & 0x01) << 2) |
                (((byte4 >> (7 - x)) & 0x01) << 3);
        pixels[x] = color ? (color_table | color) : 0;
    }

    int left = (column << 3) - (m_latched_bxr & 7);
    int start = MAX(-left, 0);
    int count = MIN(width - left, 8) - start;

    if (count == 8)
        memcpy(m_line_buffer + left, pixels, sizeof(pixels));
    else
        memcpy(m_line_buffer + (left + start), pixels + start, count * sizeof(u16));
}

void HuC6270::UpdateBackground(s32 clock, u16 address)
{
    int screen_reg = (m_latched_mwr >> 4) & 0x07;
    int screen_size_x = k_huc6270_screen_size_x[screen_reg];
    int bg_y = m_bg_offset_y & k_huc6270_screen_size_y_pixels_mask[screen_reg];
    int map_column = (int)address - ((bg_y >> 3) * screen_size_x);
    bool map = (map_column >= 0) && (map_column < screen_size_x);
    bool tile = ((address & 7) == (bg_y & 7));

    if (!map && !tile)
        return;

    s32 dot = m_huc6260->GetClockDivider();
    int width = (int)m_display_width;
    int columns = ((m_latched_bxr & 7) + width + 7) >> 3;
    int x = ((clock + dot - 1) / dot) - m_display_dot;
    int plane = (address >> 3) & 1;
    int map_start = MAX((x + k_huc6270_map_read_dots + 7) >> 3, 0);
    int tile_start = MAX((x + k_huc6270_tile_read_dots[plane] + 7) >> 3, 0);

    for (int i = MIN(map_start, tile_start); i < columns; i++)
    {
        HuC6270_Line_Tile* line_tile = &m_line_tiles[i];
        bool changed = false;

        if (map && (i >= map_start) && ((((m_latched_bxr >> 3) + i) & (screen_size_x - 1)) == map_column))
        {
            int line_start = ((m_vram[address] & 0x07FF) << 4) + (bg_y & 7);
            line_tile->map = m_vram[address];
            line_tile->data[0] = m_vram[line_start] & GetPlanesMask(0);
            line_tile->data[1] = m_vram[line_start + 8] & GetPlanesMask(1);
            changed = true;
        }

        if (tile && (i >= tile_start) && ((line_tile->map & 0x07FF) == (address >> 4)))
        {
            line_tile->data[plane] = m_vram[address] & GetPlanesMask(plane);
            changed = true;
        }

        if (changed)
        {
            int left = (i << 3) - (m_latched_bxr & 7);
            DrawTile(i, width);
            DrawSprites(MAX(left, 0), MIN(left + 8, width));
        }
    }
}

void HuC6270::RenderSprites(int width)
{
    static const u16 sprite_limit_flag = 0x0400;

    if (m_sprite_count == 0)
        return;

    int min_x = width;
    int max_x = -1;

    for (int i = 0; i < m_sprite_count; i++)
    {
        int left = m_sprites[i].x - 0x20;
        int right = left + 15;

        if (right < 0 || left >= width)
            continue;

        min_x = MIN(min_x, MAX(left, 0));
        max_x = MAX(max_x, MIN(right, width - 1));
    }

    if (max_x < min_x)
        return;

    int collision_start = width;

    for (int i = min_x; i <= max_x; i++)
    {
        m_line_buffer_sprites[i] = 0;
    }

    for(int i = (m_sprite_count - 1) ; i >= 0; i--)
    {
        bool in_sprite_limit = (i < m_sprite_limit);
        int pos = m_sprites[i].x - 0x20;

        if ((pos + 15) < 0 || pos >= width)
            continue;

        bool priority = (m_sprites[i].flags & 0x0080);
        u16 plane1 = m_sprites[i].data[0];
        u16 plane2 = m_sprites[i].data[1];
        u16 plane3 = m_sprites[i].data[2];
        u16 plane4 = m_sprites[i].data[3];
        u16 opaque = plane1 | plane2 | plane3 | plane4;

        if (opaque == 0)
            continue;

        int start_x = (pos < 0) ? -pos : 0;
        int end_x = (pos + 15 >= width) ? (width - pos - 1) : 15;

        for(int x = start_x; x <= end_x; x++)
        {
            int pixel_x;
            if (m_sprites[i].flags & 0x0800)
                pixel_x = x & 0xF;
            else
                pixel_x = 15 - (x & 0xF);

            if ((opaque >> pixel_x) & 0x01)
            {
                u16 pixel = ((plane1 >> pixel_x) & 0x01) | (((plane2 >> pixel_x) & 0x01) << 1) |
                    (((plane3 >> pixel_x) & 0x01) << 2) | (((plane4 >> pixel_x) & 0x01) << 3);
                int x_in_screen = pos + x;

                if ((m_sprites[i].index == 0) && (m_line_buffer_sprites[x_in_screen] & 0x0F) &&
                    (!m_no_sprite_limit || (m_line_buffer_sprites[x_in_screen] & sprite_limit_flag)))
                {
                    if (m_collision_end == 0)
                        memset(m_collision_pixels, 0, sizeof(m_collision_pixels));

                    m_collision_pixels[x_in_screen >> 5] |= (1u << (x_in_screen & 31));
                    m_collision_end = MAX(m_collision_end, x_in_screen + 1);
                    collision_start = MIN(collision_start, x_in_screen);
                }

                pixel |= m_sprites[i].palette | 0x100;

                if (priority)
                    pixel |= k_huc6270_sprite_front;

                if (m_no_sprite_limit && in_sprite_limit)
                    pixel |= sprite_limit_flag;

                m_line_buffer_sprites[x_in_screen] = pixel;
            }
        }
    }

    m_line_sprites_start = min_x;
    m_line_sprites_end = max_x + 1;
    DrawSprites(min_x, max_x + 1);

    if (collision_start < width)
    {
        s32 dot = m_huc6260->GetClockDivider();
        s32 start = m_line_dot + ((m_latched_hds + 1) << 3) + k_huc6270_pixel_dots;
        m_collision_origin = m_huc6260->GetDotClock() + (start * dot) + ((dot + 1) >> 1);
        m_collision_clock = m_collision_origin + collision_start * dot;
    }
}

void HuC6270::DrawSprites(int start, int end)
{
    start = MAX(start, m_line_sprites_start);
    end = MIN(end, m_line_sprites_end);

    for (int i = start; i < end; i++)
    {
        u16 pixel = m_line_buffer_sprites[i];

        if ((pixel & 0x0F) && ((pixel & k_huc6270_sprite_front) || !(m_line_buffer[i] & 0x0F)))
            m_line_buffer[i] = pixel & 0x01FF;
    }
}

void HuC6270::NextCollision(s32 clock)
{
    s32 dot = m_huc6260->GetClockDivider();
    s32 x = MAX((clock - m_collision_origin + dot) / dot, 0);

    while ((x < m_collision_end) && !((m_collision_pixels[x >> 5] >> (x & 31)) & 0x01))
        x++;

    m_collision_clock = (x < m_collision_end) ? m_collision_origin + x * dot : k_huc6270_never;
    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::FetchSprites()
{
    m_sprite_count = 0;
    m_sprite_overflow = false;
    bool mode1 = ((m_latched_mwr >> 2) & 0x03) == 1;

    for (int i = 0; i < HUC6270_SPRITES; i++)
    {
        int sprite_offset = i << 2;
        u16 sat0 = m_sat[sprite_offset + 0];
        u16 sat3 = m_sat[sprite_offset + 3];
        int sprite_y = (sat0 & 0x3FF) - 64;
        u16 flags = sat3;
        int cgy = (flags >> 12) & 0x03;
        u16 height = k_huc6270_sprite_height[cgy];

        if ((sprite_y <= m_raster_line) && ((sprite_y + height) > m_raster_line))
        {
            int y = m_raster_line - sprite_y;
            if (y >= height)
                continue;

            if (m_sprite_count >= 16)
            {
                m_sprite_overflow = true;
                if (!m_no_sprite_limit)
                    break;
            }

            u16 sat1 = m_sat[sprite_offset + 1];
            u16 sat2 = m_sat[sprite_offset + 2];
            int mode1_offset = mode1 ? (sat2 & 1) << 5 : 0;
            int cgx = (flags >> 8) & 0x01;
            u16 width = k_huc6270_sprite_width[cgx];
            u16 sprite_x = sat1 & 0x3FF;
            u16 pattern = (sat2 >> 1) & 0x3FF;
            pattern &= k_huc6270_sprite_mask_width[cgx];
            pattern &= k_huc6270_sprite_mask_height[cgy];
            u16 sprite_address = pattern << 6;
            u8 palette = (flags & 0x0F) << 4;
            bool x_flip = (flags & 0x0800);

            if(flags & 0x8000)
                y = height - 1 - y;

            int tile_y = y >> 4;
            int tile_line_offset = tile_y * 128;
            int offset_y = y & 0xF;

            if (width == 16)
            {
                u16 line_start = sprite_address + tile_line_offset + offset_y + mode1_offset;
                m_sprites[m_sprite_count].index = i;
                m_sprites[m_sprite_count].x = sprite_x;
                m_sprites[m_sprite_count].flags = flags;
                m_sprites[m_sprite_count].palette = palette;
                m_sprites[m_sprite_count].data[0] = ReadVRAM(line_start + 0);
                m_sprites[m_sprite_count].data[1] = ReadVRAM(line_start + 16);
                m_sprites[m_sprite_count].data[2] = mode1 ? 0 : ReadVRAM(line_start + 32);
                m_sprites[m_sprite_count].data[3] = mode1 ? 0 : ReadVRAM(line_start + 48);
            }
            else
            {
                u16 line_start = sprite_address + tile_line_offset + offset_y + mode1_offset;
                u16 line = line_start + (x_flip ? 64 : 0);
                m_sprites[m_sprite_count].index = i;
                m_sprites[m_sprite_count].x = sprite_x;
                m_sprites[m_sprite_count].flags = flags;
                m_sprites[m_sprite_count].palette = palette;
                m_sprites[m_sprite_count].data[0] = ReadVRAM(line + 0);
                m_sprites[m_sprite_count].data[1] = ReadVRAM(line + 16);
                m_sprites[m_sprite_count].data[2] = mode1 ? 0 : ReadVRAM(line + 32);
                m_sprites[m_sprite_count].data[3] = mode1 ? 0 : ReadVRAM(line + 48);

                m_sprite_count++;

                if (m_sprite_count >= 16)
                {
                    m_sprite_overflow = true;
                    if (!m_no_sprite_limit)
                        break;
                }

                line = line_start + (x_flip ? 0 : 64);
                m_sprites[m_sprite_count].index = i;
                m_sprites[m_sprite_count].x = sprite_x + 16;
                m_sprites[m_sprite_count].flags = flags;
                m_sprites[m_sprite_count].palette = palette;
                m_sprites[m_sprite_count].data[0] = ReadVRAM(line + 0);
                m_sprites[m_sprite_count].data[1] = ReadVRAM(line + 16);
                m_sprites[m_sprite_count].data[2] = mode1 ? 0 : ReadVRAM(line + 32);
                m_sprites[m_sprite_count].data[3] = mode1 ? 0 : ReadVRAM(line + 48);
            }

            m_sprite_count++;
        }
    }
}

void HuC6270::UpdateSprites()
{
    int count = m_sprite_count;
    bool overflow = m_sprite_overflow;

    FetchSprites();

    m_sprite_count = count;
    m_sprite_overflow = overflow;
}

void HuC6270::SaveState(std::ostream& stream)
{
    using namespace std;
    GetState();
    stream.write(reinterpret_cast<const char*> (m_vram), sizeof(u16) * HUC6270_VRAM_SIZE);
    stream.write(reinterpret_cast<const char*> (&m_address_register), sizeof(m_address_register));
    stream.write(reinterpret_cast<const char*> (&m_status_register), sizeof(m_status_register));
    stream.write(reinterpret_cast<const char*> (m_register), sizeof(m_register));
    stream.write(reinterpret_cast<const char*> (m_sat), sizeof(u16) * HUC6270_SAT_SIZE);
    stream.write(reinterpret_cast<const char*> (&m_read_buffer), sizeof(m_read_buffer));
    stream.write(reinterpret_cast<const char*> (&m_vram_openbus), sizeof(m_vram_openbus));
    stream.write(reinterpret_cast<const char*> (&m_access), sizeof(m_access));
    stream.write(reinterpret_cast<const char*> (&m_access_request), sizeof(m_access_request));
    stream.write(reinterpret_cast<const char*> (&m_access_clock), sizeof(m_access_clock));
    stream.write(reinterpret_cast<const char*> (&m_access_finish), sizeof(m_access_finish));
    stream.write(reinterpret_cast<const char*> (&m_fetch_start), sizeof(m_fetch_start));
    stream.write(reinterpret_cast<const char*> (&m_fetch_end), sizeof(m_fetch_end));
    stream.write(reinterpret_cast<const char*> (&m_trigger_sat_transfer), sizeof(m_trigger_sat_transfer));
    stream.write(reinterpret_cast<const char*> (&m_vram_transfer_requested), sizeof(m_vram_transfer_requested));
    stream.write(reinterpret_cast<const char*> (&m_transfer), sizeof(m_transfer));
    stream.write(reinterpret_cast<const char*> (&m_transfer_sat), sizeof(m_transfer_sat));
    stream.write(reinterpret_cast<const char*> (&m_transfer_clock), sizeof(m_transfer_clock));
    stream.write(reinterpret_cast<const char*> (&m_transfer_irq_clock), sizeof(m_transfer_irq_clock));
    stream.write(reinterpret_cast<const char*> (&m_transfer_irq_end), sizeof(m_transfer_irq_end));
    stream.write(reinterpret_cast<const char*> (&m_transfer_irq), sizeof(m_transfer_irq));
    stream.write(reinterpret_cast<const char*> (&m_sat_transfer_pending), sizeof(m_sat_transfer_pending));
    stream.write(reinterpret_cast<const char*> (&m_sat_transfer_index), sizeof(m_sat_transfer_index));
    stream.write(reinterpret_cast<const char*> (&m_sat_transfer_src), sizeof(m_sat_transfer_src));
    stream.write(reinterpret_cast<const char*> (&m_sat_start_clock), sizeof(m_sat_start_clock));
    stream.write(reinterpret_cast<const char*> (&m_vram_transfer_pending), sizeof(m_vram_transfer_pending));
    stream.write(reinterpret_cast<const char*> (&m_vram_transfer_admitted), sizeof(m_vram_transfer_admitted));
    stream.write(reinterpret_cast<const char*> (&m_transfer_word), sizeof(m_transfer_word));
    stream.write(reinterpret_cast<const char*> (&m_blank), sizeof(m_blank));
    stream.write(reinterpret_cast<const char*> (&m_hpos), sizeof(m_hpos));
    stream.write(reinterpret_cast<const char*> (&m_vpos), sizeof(m_vpos));
    stream.write(reinterpret_cast<const char*> (&m_bg_offset_y), sizeof(m_bg_offset_y));
    stream.write(reinterpret_cast<const char*> (&m_bg_counter_y), sizeof(m_bg_counter_y));
    stream.write(reinterpret_cast<const char*> (&m_bg_scroll_y_update_pending), sizeof(m_bg_scroll_y_update_pending));
    stream.write(reinterpret_cast<const char*> (&m_bg_scroll_y_reload), sizeof(m_bg_scroll_y_reload));
    stream.write(reinterpret_cast<const char*> (&m_increment_bg_counter_y), sizeof(m_increment_bg_counter_y));
    stream.write(reinterpret_cast<const char*> (&m_raster_match), sizeof(m_raster_match));
    stream.write(reinterpret_cast<const char*> (&m_raster_line), sizeof(m_raster_line));
    stream.write(reinterpret_cast<const char*> (&m_latched_bxr), sizeof(m_latched_bxr));
    stream.write(reinterpret_cast<const char*> (&m_latched_hds), sizeof(m_latched_hds));
    stream.write(reinterpret_cast<const char*> (&m_latched_hdw), sizeof(m_latched_hdw));
    stream.write(reinterpret_cast<const char*> (&m_latched_hde), sizeof(m_latched_hde));
    stream.write(reinterpret_cast<const char*> (&m_latched_hsw), sizeof(m_latched_hsw));
    stream.write(reinterpret_cast<const char*> (&m_next_hds), sizeof(m_next_hds));
    stream.write(reinterpret_cast<const char*> (&m_latched_mwr), sizeof(m_latched_mwr));
    stream.write(reinterpret_cast<const char*> (&m_latched_cr), sizeof(m_latched_cr));
    stream.write(reinterpret_cast<const char*> (&m_v_state), sizeof(m_v_state));
    stream.write(reinterpret_cast<const char*> (&m_h_state), sizeof(m_h_state));
    stream.write(reinterpret_cast<const char*> (&m_lines_to_next_v_state), sizeof(m_lines_to_next_v_state));
    stream.write(reinterpret_cast<const char*> (&m_event), sizeof(m_event));
    stream.write(reinterpret_cast<const char*> (m_event_clocks), sizeof(m_event_clocks));
    stream.write(reinterpret_cast<const char*> (&m_collision_clock), sizeof(m_collision_clock));
    stream.write(reinterpret_cast<const char*> (&m_collision_origin), sizeof(m_collision_origin));
    stream.write(reinterpret_cast<const char*> (&m_collision_end), sizeof(m_collision_end));
    stream.write(reinterpret_cast<const char*> (m_collision_pixels), sizeof(m_collision_pixels));
    stream.write(reinterpret_cast<const char*> (&m_line_dot), sizeof(m_line_dot));
    stream.write(reinterpret_cast<const char*> (&m_cut_dot), sizeof(m_cut_dot));
    stream.write(reinterpret_cast<const char*> (&m_partial_dots), sizeof(m_partial_dots));
    stream.write(reinterpret_cast<const char*> (&m_display_dot), sizeof(m_display_dot));
    stream.write(reinterpret_cast<const char*> (&m_display_width), sizeof(m_display_width));
    stream.write(reinterpret_cast<const char*> (&m_vblank_triggered), sizeof(m_vblank_triggered));
    stream.write(reinterpret_cast<const char*> (&m_sync_pending), sizeof(m_sync_pending));
    stream.write(reinterpret_cast<const char*> (&m_display), sizeof(m_display));
    stream.write(reinterpret_cast<const char*> (&m_active_line), sizeof(m_active_line));
    stream.write(reinterpret_cast<const char*> (&m_burst_mode), sizeof(m_burst_mode));
    stream.write(reinterpret_cast<const char*> (&m_no_sprite_limit), sizeof(m_no_sprite_limit));
    stream.write(reinterpret_cast<const char*> (&m_sprite_count), sizeof(m_sprite_count));
    stream.write(reinterpret_cast<const char*> (&m_sprite_limit), sizeof(m_sprite_limit));
    stream.write(reinterpret_cast<const char*> (&m_sprite_overflow), sizeof(m_sprite_overflow));

    for (int i = 0; i < (HUC6270_MAX_SPRITE_HEIGHT * 2); i++)
    {
        stream.write(reinterpret_cast<const char*> (&m_sprites[i].index), sizeof(m_sprites[i].index));
        stream.write(reinterpret_cast<const char*> (&m_sprites[i].x), sizeof(m_sprites[i].x));
        stream.write(reinterpret_cast<const char*> (&m_sprites[i].flags), sizeof(m_sprites[i].flags));
        stream.write(reinterpret_cast<const char*> (&m_sprites[i].palette), sizeof(m_sprites[i].palette));
        stream.write(reinterpret_cast<const char*> (m_sprites[i].data), sizeof(m_sprites[i].data));
    }

    stream.write(reinterpret_cast<const char*> (m_line_buffer), sizeof(m_line_buffer));
    stream.write(reinterpret_cast<const char*> (&m_line_sprites_start), sizeof(m_line_sprites_start));
    stream.write(reinterpret_cast<const char*> (&m_line_sprites_end), sizeof(m_line_sprites_end));
    stream.write(reinterpret_cast<const char*> (m_line_buffer_sprites), sizeof(m_line_buffer_sprites));
    stream.write(reinterpret_cast<const char*> (m_line_tiles), sizeof(m_line_tiles));
    stream.write(reinterpret_cast<const char*> (&m_raster_reset), sizeof(m_raster_reset));
    stream.write(reinterpret_cast<const char*> (&m_blank_pending), sizeof(m_blank_pending));
    stream.write(reinterpret_cast<const char*> (&m_vblank_clock), sizeof(m_vblank_clock));
    stream.write(reinterpret_cast<const char*> (&m_bg_scroll_y_first), sizeof(m_bg_scroll_y_first));
    stream.write(reinterpret_cast<const char*> (&m_blank_dot), sizeof(m_blank_dot));
}

void HuC6270::LoadState(std::istream& stream, int version)
{
    using namespace std;
    stream.read(reinterpret_cast<char*> (m_vram), sizeof(u16) * HUC6270_VRAM_SIZE);
    stream.read(reinterpret_cast<char*> (&m_address_register), sizeof(m_address_register));
    stream.read(reinterpret_cast<char*> (&m_status_register), sizeof(m_status_register));
    stream.read(reinterpret_cast<char*> (m_register), sizeof(m_register));
    stream.read(reinterpret_cast<char*> (m_sat), sizeof(u16) * HUC6270_SAT_SIZE);
    stream.read(reinterpret_cast<char*> (&m_read_buffer), sizeof(m_read_buffer));
    stream.read(reinterpret_cast<char*> (&m_vram_openbus), sizeof(m_vram_openbus));

    if (version < 46)
        LoadOldState(stream, version);
    else
    {
        stream.read(reinterpret_cast<char*> (&m_access), sizeof(m_access));
        stream.read(reinterpret_cast<char*> (&m_access_request), sizeof(m_access_request));
        stream.read(reinterpret_cast<char*> (&m_access_clock), sizeof(m_access_clock));
        stream.read(reinterpret_cast<char*> (&m_access_finish), sizeof(m_access_finish));
        stream.read(reinterpret_cast<char*> (&m_fetch_start), sizeof(m_fetch_start));
        stream.read(reinterpret_cast<char*> (&m_fetch_end), sizeof(m_fetch_end));
        stream.read(reinterpret_cast<char*> (&m_trigger_sat_transfer), sizeof(m_trigger_sat_transfer));
        stream.read(reinterpret_cast<char*> (&m_vram_transfer_requested), sizeof(m_vram_transfer_requested));
        stream.read(reinterpret_cast<char*> (&m_transfer), sizeof(m_transfer));
        stream.read(reinterpret_cast<char*> (&m_transfer_sat), sizeof(m_transfer_sat));
        stream.read(reinterpret_cast<char*> (&m_transfer_clock), sizeof(m_transfer_clock));
        stream.read(reinterpret_cast<char*> (&m_transfer_irq_clock), sizeof(m_transfer_irq_clock));
        stream.read(reinterpret_cast<char*> (&m_transfer_irq_end), sizeof(m_transfer_irq_end));
        stream.read(reinterpret_cast<char*> (&m_transfer_irq), sizeof(m_transfer_irq));
        stream.read(reinterpret_cast<char*> (&m_sat_transfer_pending), sizeof(m_sat_transfer_pending));
        stream.read(reinterpret_cast<char*> (&m_sat_transfer_index), sizeof(m_sat_transfer_index));
        stream.read(reinterpret_cast<char*> (&m_sat_transfer_src), sizeof(m_sat_transfer_src));
        stream.read(reinterpret_cast<char*> (&m_sat_start_clock), sizeof(m_sat_start_clock));
        stream.read(reinterpret_cast<char*> (&m_vram_transfer_pending), sizeof(m_vram_transfer_pending));
        stream.read(reinterpret_cast<char*> (&m_vram_transfer_admitted), sizeof(m_vram_transfer_admitted));
        stream.read(reinterpret_cast<char*> (&m_transfer_word), sizeof(m_transfer_word));
        stream.read(reinterpret_cast<char*> (&m_blank), sizeof(m_blank));
        stream.read(reinterpret_cast<char*> (&m_hpos), sizeof(m_hpos));
        stream.read(reinterpret_cast<char*> (&m_vpos), sizeof(m_vpos));
        stream.read(reinterpret_cast<char*> (&m_bg_offset_y), sizeof(m_bg_offset_y));
        stream.read(reinterpret_cast<char*> (&m_bg_counter_y), sizeof(m_bg_counter_y));
        stream.read(reinterpret_cast<char*> (&m_bg_scroll_y_update_pending), sizeof(m_bg_scroll_y_update_pending));
        stream.read(reinterpret_cast<char*> (&m_bg_scroll_y_reload), sizeof(m_bg_scroll_y_reload));
        stream.read(reinterpret_cast<char*> (&m_increment_bg_counter_y), sizeof(m_increment_bg_counter_y));
        stream.read(reinterpret_cast<char*> (&m_raster_match), sizeof(m_raster_match));
        stream.read(reinterpret_cast<char*> (&m_raster_line), sizeof(m_raster_line));
        stream.read(reinterpret_cast<char*> (&m_latched_bxr), sizeof(m_latched_bxr));
        stream.read(reinterpret_cast<char*> (&m_latched_hds), sizeof(m_latched_hds));
        stream.read(reinterpret_cast<char*> (&m_latched_hdw), sizeof(m_latched_hdw));
        stream.read(reinterpret_cast<char*> (&m_latched_hde), sizeof(m_latched_hde));
        stream.read(reinterpret_cast<char*> (&m_latched_hsw), sizeof(m_latched_hsw));
        stream.read(reinterpret_cast<char*> (&m_next_hds), sizeof(m_next_hds));
        stream.read(reinterpret_cast<char*> (&m_latched_mwr), sizeof(m_latched_mwr));
        stream.read(reinterpret_cast<char*> (&m_latched_cr), sizeof(m_latched_cr));
        stream.read(reinterpret_cast<char*> (&m_v_state), sizeof(m_v_state));
        stream.read(reinterpret_cast<char*> (&m_h_state), sizeof(m_h_state));
        stream.read(reinterpret_cast<char*> (&m_lines_to_next_v_state), sizeof(m_lines_to_next_v_state));
        stream.read(reinterpret_cast<char*> (&m_event), sizeof(m_event));
        stream.read(reinterpret_cast<char*> (m_event_clocks), sizeof(m_event_clocks));
        stream.read(reinterpret_cast<char*> (&m_collision_clock), sizeof(m_collision_clock));
        stream.read(reinterpret_cast<char*> (&m_collision_origin), sizeof(m_collision_origin));
        stream.read(reinterpret_cast<char*> (&m_collision_end), sizeof(m_collision_end));
        stream.read(reinterpret_cast<char*> (m_collision_pixels), sizeof(m_collision_pixels));
        stream.read(reinterpret_cast<char*> (&m_line_dot), sizeof(m_line_dot));
        stream.read(reinterpret_cast<char*> (&m_cut_dot), sizeof(m_cut_dot));
        stream.read(reinterpret_cast<char*> (&m_partial_dots), sizeof(m_partial_dots));
        stream.read(reinterpret_cast<char*> (&m_display_dot), sizeof(m_display_dot));
        stream.read(reinterpret_cast<char*> (&m_display_width), sizeof(m_display_width));
        stream.read(reinterpret_cast<char*> (&m_vblank_triggered), sizeof(m_vblank_triggered));
        stream.read(reinterpret_cast<char*> (&m_sync_pending), sizeof(m_sync_pending));
        stream.read(reinterpret_cast<char*> (&m_display), sizeof(m_display));
        stream.read(reinterpret_cast<char*> (&m_active_line), sizeof(m_active_line));
        stream.read(reinterpret_cast<char*> (&m_burst_mode), sizeof(m_burst_mode));
        stream.read(reinterpret_cast<char*> (&m_no_sprite_limit), sizeof(m_no_sprite_limit));
        stream.read(reinterpret_cast<char*> (&m_sprite_count), sizeof(m_sprite_count));
        stream.read(reinterpret_cast<char*> (&m_sprite_limit), sizeof(m_sprite_limit));
        stream.read(reinterpret_cast<char*> (&m_sprite_overflow), sizeof(m_sprite_overflow));

        for (int i = 0; i < (HUC6270_MAX_SPRITE_HEIGHT * 2); i++)
        {
            stream.read(reinterpret_cast<char*> (&m_sprites[i].index), sizeof(m_sprites[i].index));
            stream.read(reinterpret_cast<char*> (&m_sprites[i].x), sizeof(m_sprites[i].x));
            stream.read(reinterpret_cast<char*> (&m_sprites[i].flags), sizeof(m_sprites[i].flags));
            stream.read(reinterpret_cast<char*> (&m_sprites[i].palette), sizeof(m_sprites[i].palette));
            stream.read(reinterpret_cast<char*> (m_sprites[i].data), sizeof(m_sprites[i].data));
        }

        stream.read(reinterpret_cast<char*> (m_line_buffer), sizeof(m_line_buffer));
        stream.read(reinterpret_cast<char*> (&m_line_sprites_start), sizeof(m_line_sprites_start));
        stream.read(reinterpret_cast<char*> (&m_line_sprites_end), sizeof(m_line_sprites_end));
        stream.read(reinterpret_cast<char*> (m_line_buffer_sprites), sizeof(m_line_buffer_sprites));
        stream.read(reinterpret_cast<char*> (m_line_tiles), sizeof(m_line_tiles));
    }

    if (version >= 47)
    {
        stream.read(reinterpret_cast<char*> (&m_raster_reset), sizeof(m_raster_reset));
        stream.read(reinterpret_cast<char*> (&m_blank_pending), sizeof(m_blank_pending));
        stream.read(reinterpret_cast<char*> (&m_vblank_clock), sizeof(m_vblank_clock));
    }
    else
    {
        bool last_vds = (m_v_state == HuC6270_VERTICAL_STATE_VDS) && (m_lines_to_next_v_state == 1);
        bool first_vdw = (m_v_state == HuC6270_VERTICAL_STATE_VDW) && !m_display;

        m_raster_reset = !m_sync_pending &&
            ((last_vds && ((m_event <= HuC6270_EVENT_CLEAR) || (m_event > HuC6270_EVENT_COMPARE))) ||
            (first_vdw && (m_event <= HuC6270_EVENT_COMPARE)));
        m_blank_pending = false;
        m_vblank_clock = k_huc6270_never;
    }

    if (version >= 48)
    {
        stream.read(reinterpret_cast<char*> (&m_bg_scroll_y_first), sizeof(m_bg_scroll_y_first));
        stream.read(reinterpret_cast<char*> (&m_blank_dot), sizeof(m_blank_dot));
    }
    else
    {
        m_bg_scroll_y_first = m_display && (m_raster_line == 0) &&
            ((m_event <= HuC6270_EVENT_TAKE) || (m_event > HuC6270_EVENT_COMPARE));
        m_blank_dot = k_huc6270_no_cut;
    }

    m_raster_line &= 0x03FF;
    if (m_vblank_clock != k_huc6270_never)
        m_vblank_clock = CLAMP(m_vblank_clock, 0, HUC6260_LINE_LENGTH);

    m_address_register &= 0x1F;
    m_vpos = CLAMP(m_vpos, 0, HUC6260_LINES);
    m_v_state = CLAMP(m_v_state, 0, HuC6270_VERTICAL_STATE_COUNT - 1);
    m_event = CLAMP(m_event, 0, HuC6270_EVENT_NONE);
    m_event_clocks[HuC6270_EVENT_NONE] = k_huc6270_never;
    m_access = CLAMP(m_access, 0, HuC6270_ACCESS_DONE);
    m_transfer = CLAMP(m_transfer, 0, HuC6270_TRANSFER_RELEASE);
    m_sat_transfer_pending = CLAMP(m_sat_transfer_pending, 0, HUC6270_SAT_SIZE);
    m_sat_transfer_index = CLAMP(m_sat_transfer_index, 0, HUC6270_SAT_SIZE - m_sat_transfer_pending);
    m_vram_transfer_pending = CLAMP(m_vram_transfer_pending, 0, 0x10000);
    m_vram_transfer_admitted = CLAMP(m_vram_transfer_admitted, 0, 0x10000);
    m_sat_start_clock = CLAMP(m_sat_start_clock, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH);

    if ((m_transfer == HuC6270_TRANSFER_NONE) || (m_transfer_clock == k_huc6270_never) ||
        ((m_transfer < HuC6270_TRANSFER_END) && ((m_transfer_sat ? m_sat_transfer_pending : m_vram_transfer_pending) == 0)))
    {
        m_transfer = HuC6270_TRANSFER_NONE;
        m_transfer_clock = k_huc6270_never;
        m_sat_transfer_pending = 0;
        m_vram_transfer_pending = 0;
        m_vram_transfer_admitted = 0;
    }
    else
        m_transfer_clock = CLAMP(m_transfer_clock, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH * 2);

    m_access_request = CLAMP(m_access_request, 0, HUC6260_LINE_LENGTH * 2);
    m_fetch_start = CLAMP(m_fetch_start, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH * 2);
    m_fetch_end = CLAMP(m_fetch_end, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH * 2);
    m_transfer_irq_end = CLAMP(m_transfer_irq_end, 0, HUC6260_LINE_LENGTH * 2);
    m_line_dot = CLAMP(m_line_dot, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH);
    m_cut_dot = CLAMP(m_cut_dot, k_huc6270_no_cut, HUC6260_LINE_LENGTH);
    m_blank_dot = CLAMP(m_blank_dot, -HUC6260_LINE_LENGTH, HUC6260_LINE_LENGTH);

    for (int i = 0; i < HUC6270_MAX_BACKGROUND_WIDTH; i++)
        m_line_buffer[i] &= 0x01FF;

    m_display_width = MIN(m_display_width, HUC6270_MAX_BACKGROUND_WIDTH);
    m_sprite_count = CLAMP(m_sprite_count, 0, HUC6270_SPRITES * 2);
    m_sprite_limit = CLAMP(m_sprite_limit, 0, 16);
    m_line_sprites_start = CLAMP(m_line_sprites_start, 0, HUC6270_MAX_BACKGROUND_WIDTH);
    m_line_sprites_end = CLAMP(m_line_sprites_end, 0, HUC6270_MAX_BACKGROUND_WIDTH);
    m_partial_dots &= 7;
    m_collision_origin = CLAMP(m_collision_origin, -HUC6260_LINE_LENGTH * 2, HUC6260_LINE_LENGTH * 2);
    m_collision_end = CLAMP(m_collision_end, 0, HUC6270_MAX_BACKGROUND_WIDTH);
    if (m_active_line && ((m_vpos < HUC6270_ACTIVE_DISPLAY_START) || (m_vpos >= HUC6270_BOTTOM_BLANKING_START)))
        m_active_line = false;

    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::EndLoadState()
{
    m_access_finish = MIN(m_access_finish, m_huc6280->GetClock() + (HUC6260_LINE_LENGTH * 2));

    if ((m_access != HuC6270_ACCESS_READ) && (m_access != HuC6270_ACCESS_WRITE))
        m_access_clock = k_huc6270_never;
    else if (m_access_clock != k_huc6270_never)
        m_access_clock = CLAMP(m_access_clock, GetClock(), HUC6260_LINE_LENGTH);

    UpdateNextClock();
    m_huc6260->UpdateNextClock();
}

void HuC6270::LoadOldState(std::istream& stream, int version)
{
    using namespace std;
    bool pending_read = false;
    bool pending_write = false;
    bool old_flag = false;
    bool raster_pending = false;
    u16 sat_dots = 0;
    u32 vram_dots = 0;
    u16 vram_source = 0;
    u16 vram_dest = 0;
    u16 latched[4] = {};
    s32 old_value = 0;

    if (version >= 29)
    {
        stream.read(reinterpret_cast<char*> (&pending_read), sizeof(pending_read));
        stream.read(reinterpret_cast<char*> (&pending_write), sizeof(pending_write));
        stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    }

    stream.read(reinterpret_cast<char*> (&m_trigger_sat_transfer), sizeof(m_trigger_sat_transfer));
    stream.read(reinterpret_cast<char*> (&sat_dots), sizeof(sat_dots));
    stream.read(reinterpret_cast<char*> (&vram_dots), sizeof(vram_dots));
    stream.read(reinterpret_cast<char*> (&vram_source), sizeof(vram_source));
    stream.read(reinterpret_cast<char*> (&vram_dest), sizeof(vram_dest));
    stream.read(reinterpret_cast<char*> (&m_hpos), sizeof(m_hpos));
    stream.read(reinterpret_cast<char*> (&m_vpos), sizeof(m_vpos));
    stream.read(reinterpret_cast<char*> (&m_bg_offset_y), sizeof(m_bg_offset_y));
    stream.read(reinterpret_cast<char*> (&m_bg_counter_y), sizeof(m_bg_counter_y));
    stream.read(reinterpret_cast<char*> (&m_increment_bg_counter_y), sizeof(m_increment_bg_counter_y));
    stream.read(reinterpret_cast<char*> (&raster_pending), sizeof(raster_pending));
    stream.read(reinterpret_cast<char*> (&m_raster_line), sizeof(m_raster_line));
    stream.read(reinterpret_cast<char*> (&m_latched_bxr), sizeof(m_latched_bxr));
    stream.read(reinterpret_cast<char*> (&m_latched_hds), sizeof(m_latched_hds));
    stream.read(reinterpret_cast<char*> (&m_latched_hdw), sizeof(m_latched_hdw));
    stream.read(reinterpret_cast<char*> (&m_latched_hde), sizeof(m_latched_hde));
    stream.read(reinterpret_cast<char*> (&m_latched_hsw), sizeof(m_latched_hsw));
    stream.read(reinterpret_cast<char*> (latched), sizeof(latched));
    stream.read(reinterpret_cast<char*> (&m_latched_mwr), sizeof(m_latched_mwr));
    stream.read(reinterpret_cast<char*> (&m_latched_cr), sizeof(m_latched_cr));
    stream.read(reinterpret_cast<char*> (&m_v_state), sizeof(m_v_state));
    stream.read(reinterpret_cast<char*> (&m_h_state), sizeof(m_h_state));
    stream.read(reinterpret_cast<char*> (&m_lines_to_next_v_state), sizeof(m_lines_to_next_v_state));
    stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    stream.read(reinterpret_cast<char*> (&m_vblank_triggered), sizeof(m_vblank_triggered));
    stream.read(reinterpret_cast<char*> (&m_active_line), sizeof(m_active_line));
    stream.read(reinterpret_cast<char*> (&m_burst_mode), sizeof(m_burst_mode));
    stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    stream.read(reinterpret_cast<char*> (&m_no_sprite_limit), sizeof(m_no_sprite_limit));
    stream.read(reinterpret_cast<char*> (&m_sprite_count), sizeof(m_sprite_count));
    stream.read(reinterpret_cast<char*> (&m_sprite_overflow), sizeof(m_sprite_overflow));
    stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));

    for (int i = 0; i < (HUC6270_MAX_SPRITE_HEIGHT * 2); i++)
    {
        stream.read(reinterpret_cast<char*> (&m_sprites[i].index), sizeof(m_sprites[i].index));
        stream.read(reinterpret_cast<char*> (&m_sprites[i].x), sizeof(m_sprites[i].x));
        stream.read(reinterpret_cast<char*> (&m_sprites[i].flags), sizeof(m_sprites[i].flags));
        stream.read(reinterpret_cast<char*> (&m_sprites[i].palette), sizeof(m_sprites[i].palette));
        stream.read(reinterpret_cast<char*> (m_sprites[i].data), sizeof(m_sprites[i].data));
    }

    if (version >= 29)
    {
        for (int i = 0; i < 3; i++)
            stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
        stream.read(reinterpret_cast<char*> (&old_flag), sizeof(old_flag));
    }

    m_bg_scroll_y_update_pending = false;

    if (version >= 30)
    {
        stream.read(reinterpret_cast<char*> (&m_bg_scroll_y_update_pending), sizeof(m_bg_scroll_y_update_pending));
        stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
        stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    }

    if (version >= 31)
    {
        stream.read(reinterpret_cast<char*> (&old_flag), sizeof(old_flag));
        stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));
    }

    if (version >= 44)
        stream.read(reinterpret_cast<char*> (&old_value), sizeof(old_value));

    s32 clock = GetClock();
    m_access = HuC6270_ACCESS_NONE;
    m_access_clock = k_huc6270_never;
    m_access_request = 0;
    m_access_finish = 0;
    m_sync_pending = false;
    m_next_hds = HUC6270_VAR_HDS;
    m_display = (m_v_state == HuC6270_VERTICAL_STATE_VDW);
    m_fetch_start = 0;
    m_fetch_end = -HUC6260_LINE_LENGTH;
    m_vram_transfer_requested = false;
    m_blank = !m_display && m_vblank_triggered;

    if (m_blank && (m_v_state == HuC6270_VERTICAL_STATE_VCR))
        m_latched_mwr = m_register[HUC6270_REG_MWR];

    m_transfer = HuC6270_TRANSFER_NONE;
    m_transfer_clock = k_huc6270_never;
    m_transfer_irq_clock = k_huc6270_never;
    m_transfer_irq_end = 0;
    m_collision_clock = k_huc6270_never;
    m_collision_end = 0;
    m_sprite_limit = 16;
    m_display_width = 0;
    m_bg_scroll_y_reload = false;
    m_raster_match = false;
    m_sat_transfer_pending = MIN((sat_dots + 3) >> 2, HUC6270_SAT_SIZE);
    m_sat_transfer_index = HUC6270_SAT_SIZE - m_sat_transfer_pending;
    m_sat_transfer_src = m_register[HUC6270_REG_DVSSR];
    m_sat_start_clock = -HUC6260_LINE_LENGTH;
    m_vram_transfer_pending = (s32)MIN((vram_dots + 3) >> 2, 0x10000u);
    m_vram_transfer_admitted = 0;

    if (m_vram_transfer_pending > 0)
    {
        m_register[HUC6270_REG_SOUR] = vram_source;
        m_register[HUC6270_REG_DESR] = vram_dest;
    }

    if ((m_sat_transfer_pending > 0) || (m_vram_transfer_pending > 0))
    {
        if (pending_read || pending_write)
            m_access = pending_read ? HuC6270_ACCESS_READ : HuC6270_ACCESS_WRITE;

        m_access_request = clock;
    }
    else if (pending_read)
        ProcessVramRead();
    else if (pending_write)
        ProcessVramWrite();

    m_partial_dots = m_huc6260->GetLineDots() & 7;
    m_line_dot = k_huc6270_sync_dots + ((m_partial_dots == 7) ? 8 : 0);
    m_cut_dot = k_huc6270_no_cut;
    ComputeLineEvents(0);
    m_event = HuC6270_EVENT_LOOK;
    while (m_event_clocks[m_event] <= clock)
        m_event++;
    if (raster_pending)
        m_event = MIN(m_event, HuC6270_EVENT_COMPARE);
    else if (m_h_state == HuC6270_HORIZONTAL_STATE_HDS)
        m_event = MIN(m_event, HuC6270_EVENT_CLEAR);
    else if (m_event > HuC6270_EVENT_DISPLAY)
        m_event = MAX(m_event, HuC6270_EVENT_RESTART);
    else if (!m_display && !m_vblank_triggered)
        m_event = MIN(m_event, HuC6270_EVENT_BLANK);

    if ((m_v_state == HuC6270_VERTICAL_STATE_VSW) || (m_v_state == HuC6270_VERTICAL_STATE_VCR))
        m_lines_to_next_v_state++;
    if ((m_event > HuC6270_EVENT_CLEAR) && (m_event <= HuC6270_EVENT_COMPARE))
        ClockVerticalCounter();

    SkipLineEvents();
    StartTransfer(clock);
}
