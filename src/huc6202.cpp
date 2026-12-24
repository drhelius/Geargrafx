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

#include "huc6202.h"
#include "huc6270.h"
#include "trace_logger.h"

HuC6202::HuC6202(HuC6270* huc6270_1, HuC6270* huc6270_2, HuC6280* huc6280)
{
    m_huc6280 = huc6280;
    m_huc6270_1 = huc6270_1;
    m_huc6270_2 = huc6270_2;
    InitPointer(m_trace_logger);
    m_is_sgx = false;
    m_priority_1 = 0;
    m_priority_2 = 0;
    m_window_1 = 0;
    m_window_2 = 0;
    m_vdc2_selected = false;
    m_irq1_1 = false;
    m_irq1_2 = false;
    m_line_priority_1 = 0;
    m_line_priority_2 = 0;
    m_line_window_1 = 0;
    m_line_window_2 = 0;

    m_state.PRIORITY_1 = &m_priority_1;
    m_state.PRIORITY_2 = &m_priority_2;
    m_state.WINDOW_1 = &m_window_1;
    m_state.WINDOW_2 = &m_window_2;
    m_state.VDC2_SELECTED = &m_vdc2_selected;
    m_state.IRQ1_1 = &m_irq1_1;
    m_state.IRQ1_2 = &m_irq1_2;
    m_state.WINDOW_PRIORITY = m_window_priority;
}

void HuC6202::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void HuC6202::LogVpcEvent(u8 event, u16 address, u8 raw)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    u8 reg = (u8)(address & 0x1F);
    if (reg < 0x08 || reg > 0x0E)
        return;
    GG_Trace_Entry e = {};
    e.type = TRACE_VDC;
    e.vdc.event = event;
    e.vdc.chip = 2;
    e.vdc.reg = reg;
    e.vdc.raw = raw;
    if (reg == 0x08) e.vdc.value = m_priority_1;
    else if (reg == 0x09) e.vdc.value = m_priority_2;
    else if (reg == 0x0A || reg == 0x0B) e.vdc.value = m_window_1;
    else if (reg == 0x0C || reg == 0x0D) e.vdc.value = m_window_2;
    else e.vdc.value = m_vdc2_selected ? 1 : 0;
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(address);
    UNUSED(raw);
#endif
}

HuC6202::~HuC6202()
{

}

void HuC6202::Init()
{
    Reset(false);
}

void HuC6202::Reset(bool is_sgx)
{
    m_is_sgx = is_sgx;
    m_window_1 = 0;
    m_window_2 = 0;
    m_vdc2_selected = false;
    m_irq1_1 = false;
    m_irq1_2 = false;
    m_priority_1 = 0x11;
    m_priority_2 = 0x11;
    CalculatePriorityModes();
    LatchLine();
}

void HuC6202::LatchLine()
{
    m_line_window_1 = m_window_1 + HUC6202_WINDOW_DOTS;
    m_line_window_2 = m_window_2 + HUC6202_WINDOW_DOTS;

    if ((m_line_priority_1 == m_priority_1) && (m_line_priority_2 == m_priority_2))
        return;

    m_line_priority_1 = m_priority_1;
    m_line_priority_2 = m_priority_2;

    CalculateSourceSelection();
}

void HuC6202::CalculatePriorityModes()
{
    CalculatePriorityMode(HuC6270_WINDOW_BOTH, m_priority_1 & 0x0F);
    CalculatePriorityMode(HuC6270_WINDOW_2, m_priority_1 >> 4);
    CalculatePriorityMode(HuC6270_WINDOW_1, m_priority_2 & 0x0F);
    CalculatePriorityMode(HuC6270_WINDOW_NONE, m_priority_2 >> 4);
}

void HuC6202::CalculatePriorityMode(HuC6202_Window_Mode window_mode, u8 value)
{
    m_window_priority[window_mode].vdc_1_enabled = (value & 0x01) != 0;
    m_window_priority[window_mode].vdc_2_enabled = (value & 0x02) != 0;
    u8 priority_mode = (value >> 2) & 0x03;

    switch (priority_mode)
    {
        case 1:
            m_window_priority[window_mode].priority_mode = HuC6270_PRIORITY_SPRITES_2_ABOVE_BG_1;
            break;
        case 2:
            m_window_priority[window_mode].priority_mode = HuC6270_PRIORITY_SPRITES_1_BELOW_BG_2;
            break;
        default:
            m_window_priority[window_mode].priority_mode = HuC6270_PRIORITY_DEFAULT;
            break;
    }
}

void HuC6202::CalculateSourceSelection()
{
    CalculateSourceSelection(HuC6270_WINDOW_BOTH, m_line_priority_1 & 0x0F);
    CalculateSourceSelection(HuC6270_WINDOW_2, m_line_priority_1 >> 4);
    CalculateSourceSelection(HuC6270_WINDOW_1, m_line_priority_2 & 0x0F);
    CalculateSourceSelection(HuC6270_WINDOW_NONE, m_line_priority_2 >> 4);
}

void HuC6202::CalculateSourceSelection(HuC6202_Window_Mode window_mode, u8 value)
{
    int vdcs_enabled = value & 0x03;
    u8* selection = &m_source_selection[window_mode * 16];

    for (int classification = 0; classification < 16; classification++)
    {
        u8 source = HuC6202_SOURCE_BLACK;

        if (vdcs_enabled == 1)
            source = HuC6202_SOURCE_VDC_1;
        else if (vdcs_enabled == 2)
            source = HuC6202_SOURCE_VDC_2;
        else if (vdcs_enabled == 3)
        {
            bool is_vdc_1_sprite = (classification & 0x01);
            bool is_pixel_1_transparent = (classification & 0x02);
            bool is_vdc_2_sprite = (classification & 0x04);
            bool is_pixel_2_transparent = (classification & 0x08);

            switch (value >> 2)
            {
                case 1:
                    source = (is_pixel_1_transparent || (is_vdc_2_sprite && !is_vdc_1_sprite && !is_pixel_2_transparent)) ? HuC6202_SOURCE_VDC_2 : HuC6202_SOURCE_VDC_1;
                    break;
                case 2:
                    source = (is_pixel_1_transparent || (is_vdc_1_sprite && !is_vdc_2_sprite && !is_pixel_2_transparent)) ? HuC6202_SOURCE_VDC_2 : HuC6202_SOURCE_VDC_1;
                    break;
                default:
                    source = is_pixel_1_transparent ? HuC6202_SOURCE_VDC_2 : HuC6202_SOURCE_VDC_1;
                    break;
            }
        }

        selection[classification] = source;
    }
}

void HuC6202::SaveState(std::ostream& stream)
{
    using namespace std;
    stream.write(reinterpret_cast<const char*> (&m_priority_1), sizeof(m_priority_1));
    stream.write(reinterpret_cast<const char*> (&m_priority_2), sizeof(m_priority_2));
    stream.write(reinterpret_cast<const char*> (&m_window_1), sizeof(m_window_1));
    stream.write(reinterpret_cast<const char*> (&m_window_2), sizeof(m_window_2));
    stream.write(reinterpret_cast<const char*> (&m_vdc2_selected), sizeof(m_vdc2_selected));
    stream.write(reinterpret_cast<const char*> (&m_irq1_1), sizeof(m_irq1_1));
    stream.write(reinterpret_cast<const char*> (&m_irq1_2), sizeof(m_irq1_2));
    for (int i = 0; i < 4; i++)
    {
        stream.write(reinterpret_cast<const char*> (&m_window_priority[i].vdc_1_enabled), sizeof(m_window_priority[i].vdc_1_enabled));
        stream.write(reinterpret_cast<const char*> (&m_window_priority[i].vdc_2_enabled), sizeof(m_window_priority[i].vdc_2_enabled));
        stream.write(reinterpret_cast<const char*> (&m_window_priority[i].priority_mode), sizeof(m_window_priority[i].priority_mode));
    }
    stream.write(reinterpret_cast<const char*> (&m_line_priority_1), sizeof(m_line_priority_1));
    stream.write(reinterpret_cast<const char*> (&m_line_priority_2), sizeof(m_line_priority_2));
    stream.write(reinterpret_cast<const char*> (&m_line_window_1), sizeof(m_line_window_1));
    stream.write(reinterpret_cast<const char*> (&m_line_window_2), sizeof(m_line_window_2));
}

void HuC6202::LoadState(std::istream& stream, int version)
{
    using namespace std;
    stream.read(reinterpret_cast<char*> (&m_priority_1), sizeof(m_priority_1));
    stream.read(reinterpret_cast<char*> (&m_priority_2), sizeof(m_priority_2));
    stream.read(reinterpret_cast<char*> (&m_window_1), sizeof(m_window_1));
    stream.read(reinterpret_cast<char*> (&m_window_2), sizeof(m_window_2));
    stream.read(reinterpret_cast<char*> (&m_vdc2_selected), sizeof(m_vdc2_selected));
    stream.read(reinterpret_cast<char*> (&m_irq1_1), sizeof(m_irq1_1));
    stream.read(reinterpret_cast<char*> (&m_irq1_2), sizeof(m_irq1_2));
    for (int i = 0; i < 4; i++)
    {
        stream.read(reinterpret_cast<char*> (&m_window_priority[i].vdc_1_enabled), sizeof(m_window_priority[i].vdc_1_enabled));
        stream.read(reinterpret_cast<char*> (&m_window_priority[i].vdc_2_enabled), sizeof(m_window_priority[i].vdc_2_enabled));
        stream.read(reinterpret_cast<char*> (&m_window_priority[i].priority_mode), sizeof(m_window_priority[i].priority_mode));
    }

    CalculatePriorityModes();

    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_line_priority_1), sizeof(m_line_priority_1));
        stream.read(reinterpret_cast<char*> (&m_line_priority_2), sizeof(m_line_priority_2));
        stream.read(reinterpret_cast<char*> (&m_line_window_1), sizeof(m_line_window_1));
        stream.read(reinterpret_cast<char*> (&m_line_window_2), sizeof(m_line_window_2));
        CalculateSourceSelection();
    }
    else
        LatchLine();

    if (!m_is_sgx)
    {
        m_vdc2_selected = false;
        m_irq1_2 = false;
    }
}
