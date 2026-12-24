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

#ifndef HUC6202_INLINE_H
#define HUC6202_INLINE_H

#include "huc6202.h"
#include "huc6270.h"
#include "huc6280.h"
#include "trace_logger.h"

INLINE void HuC6202::TraceVpcEvent(u8 event, u16 address, u8 raw)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_VDC, event))
        LogVpcEvent(event, address, raw);
}

INLINE bool HuC6202::IsSGX()
{
    return m_is_sgx;
}

INLINE s32 HuC6202::GetReadyDelay()
{
    return m_is_sgx ? HUC6202_READY_CLOCKS : 0;
}

INLINE u16 HuC6202::GetPixel(s32 dot)
{
    return m_huc6270_1->GetPixel(dot);
}

INLINE u16 HuC6202::GetPixelSGX(s32 dot)
{
    u16 pixel_1 = m_huc6270_1->GetPixel(dot);
    u16 pixel_2 = m_huc6270_2->GetPixel(dot);
    int in_window_1 = (dot < m_line_window_1) ? 0x10 : 0;
    int in_window_2 = (dot < m_line_window_2) ? 0x20 : 0;
    int is_vdc_1_sprite = (pixel_1 >> 8) & 0x01;
    int is_vdc_2_sprite = (pixel_2 >> 6) & 0x04;
    int is_pixel_1_transparent = (pixel_1 & 0x0F) ? 0 : 0x02;
    int is_pixel_2_transparent = (pixel_2 & 0x0F) ? 0 : 0x08;
    int classification = is_vdc_1_sprite | is_pixel_1_transparent | is_vdc_2_sprite | is_pixel_2_transparent;
    u8 source = m_source_selection[in_window_1 | in_window_2 | classification];

    if (source == HuC6202_SOURCE_VDC_1)
        return pixel_1;

    return (source == HuC6202_SOURCE_VDC_2) ? pixel_2 : 0;
}

INLINE u16 HuC6202::GetOutputPixel(s32 dot)
{
    return m_is_sgx ? GetPixelSGX(dot) : GetPixel(dot);
}

INLINE s32 HuC6202::GetNextClock()
{
    s32 clock = m_huc6270_1->GetNextClock();
    return m_is_sgx ? MIN(clock, m_huc6270_2->GetNextClock()) : clock;
}

INLINE void HuC6202::RunEvents(s32 clock)
{
    m_huc6270_1->RunEvents(clock);
    if (m_is_sgx)
        m_huc6270_2->RunEvents(clock);
}

INLINE void HuC6202::EndLine()
{
    m_huc6270_1->EndLine();
    if (m_is_sgx)
    {
        m_huc6270_2->EndLine();
        LatchLine();
    }
}

INLINE void HuC6202::ChangeDotClock(s32 clock, s32 old_dot_clock, s32 old_divider)
{
    m_huc6270_1->ChangeDotClock(clock, old_dot_clock, old_divider);
    if (m_is_sgx)
    {
        m_huc6270_2->ChangeDotClock(clock, old_dot_clock, old_divider);

        s32 shift = m_huc6270_1->GetDisplayShift() - m_huc6270_1->GetDisplayShift(old_divider, old_dot_clock);
        m_line_window_1 += shift;
        m_line_window_2 += shift;
    }
}

INLINE void HuC6202::SetVSyncLow()
{
    m_huc6270_1->SetVSyncLow();
    if (m_is_sgx)
        m_huc6270_2->SetVSyncLow();
}

INLINE bool HuC6202::GetDisplayRange(s32* start, s32* end)
{
    bool ret = m_huc6270_1->GetDisplayRange(start, end);

    if (m_is_sgx)
    {
        s32 start_2, end_2;
        if (m_huc6270_2->GetDisplayRange(&start_2, &end_2))
        {
            *start = ret ? MIN(*start, start_2) : start_2;
            *end = ret ? MAX(*end, end_2) : end_2;
            ret = true;
        }
    }

    return ret;
}

INLINE u8 HuC6202::ReadRegister(u16 address)
{
    if (m_is_sgx)
    {
        switch(address & 0x1F)
        {
            case 0: case 1: case 2: case 3:
            case 4: case 5: case 6: case 7:
                return m_huc6270_1->ReadRegister(address);
            case 0x08:
                return m_priority_1;
            case 0x09:
                return m_priority_2;
            case 0x0A:
                return (m_window_1 & 0xFF);
            case 0x0B:
                return (m_window_1 >> 8);
            case 0x0C:
                return (m_window_2 & 0xFF);
            case 0x0D:
                return (m_window_2 >> 8);
            case 0x0E:
                return m_vdc2_selected ? 1 : 0;
            case 0x0F:
                return 0;
            case 0x10: case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17:
                return m_huc6270_2->ReadRegister(address);
            default:
                Debug("Invalid HuC6202 register read at %04X", address);
                return 0xFF;
        }
    }
    else
    {
        return m_huc6270_1->ReadRegister(address);
    }
}

INLINE void HuC6202::WriteRegister(u16 address, u8 value)
{
    if (m_is_sgx)
    {
        switch(address & 0x1F) {
            case 0: case 1: case 2: case 3:
            case 4: case 5: case 6: case 7:
                m_huc6270_1->WriteRegister(address, value);
                break;
            case 0x08:
                m_priority_1 = value;
                CalculatePriorityMode(HuC6270_WINDOW_BOTH, value & 0x0F);
                CalculatePriorityMode(HuC6270_WINDOW_2, (value & 0xF0) >> 4);
                break;
            case 0x09:
                m_priority_2 = value;
                CalculatePriorityMode(HuC6270_WINDOW_1, value & 0x0F);
                CalculatePriorityMode(HuC6270_WINDOW_NONE, (value & 0xF0) >> 4);
                break;
            case 0x0A:
                m_window_1 = (m_window_1 & 0x300) | value;
                break;
            case 0x0B:
                m_window_1 = (m_window_1 & 0xFF) | ((value & 0x03) << 8);
                break;
            case 0x0C:
                m_window_2 = (m_window_2 & 0x300) | value;
                break;
            case 0x0D:
                m_window_2 = (m_window_2 & 0xFF) | ((value & 0x03) << 8);
                break;
            case 0x0E:
                m_vdc2_selected = (value & 0x01);
                break;
            case 0x10: case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17:
                m_huc6270_2->WriteRegister(address, value);
                break;
            default:
                Debug("HuC6202: Invalid write at %04X, value=%02X", address, value);
                break;
        }

        TraceVpcEvent(TRACE_VDC_VPC_REG_WRITE, address, value);
    }
    else
    {
        m_huc6270_1->WriteRegister(address, value);
    }
}

INLINE void HuC6202::WriteFromCPU(u16 address, u8 value)
{
    if(m_vdc2_selected)
        m_huc6270_2->WriteRegister(address, value);
    else
        m_huc6270_1->WriteRegister(address, value);
}

INLINE void HuC6202::AssertIRQ1(HuC6270* vdc, bool assert, u32 delay)
{
    if (vdc == m_huc6270_1)
        m_irq1_1 = assert;
    else
        m_irq1_2 = assert;

    m_huc6280->AssertIRQ1(m_irq1_1 || m_irq1_2, delay);
}

INLINE HuC6202::HuC6202_State* HuC6202::GetState()
{
    return &m_state;
}

#endif /* HUC6202_INLINE_H */
