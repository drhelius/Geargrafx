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

#ifndef ADPCM_INLINE_H
#define ADPCM_INLINE_H

#include "adpcm.h"
#include "geargrafx_core.h"
#include "cdrom.h"
#include "scsi_controller.h"
#include "trace_logger.h"

INLINE void Adpcm::Clock(u32 cycles)
{
    if (m_read_cycles > -256)
        m_read_cycles -= cycles;
    if (m_write_cycles > -256)
        m_write_cycles -= cycles;

    m_slot_cycles += cycles << 16;

    while (m_slot_cycles >= m_cycles_per_slot)
    {
        m_slot_cycles -= m_cycles_per_slot;
        RunSlot();
    }
}

inline void Adpcm::SoftReset()
{
    m_address = 0;
    m_sample = 2048;
    m_step_index = 0;
    m_filter_state = 0.0f;
    m_dc_prev_x = 0.0f;
    m_dc_prev_y = 0.0f;
    m_gain_smooth = 1.0f;
    ResetCounters();
}

inline void Adpcm::ResetCounters()
{
    m_read_pointer = 0;
    m_write_pointer = 0;
    m_length = 0;
    SetEndIRQ(false);
    SetHalfIRQ(false);
}

INLINE u8 Adpcm::Read(u16 address)
{
    switch (address)
    {
        case 0x0A:
            if ((m_read_state == ADPCM_READ_IDLE) || ((m_read_state == ADPCM_READ_END) && (m_read_cycles <= 0)))
            {
                m_read_state = ADPCM_READ_HIGH;
                m_read_cycles = k_adpcm_read_cycles;
            }
            return m_read_value;
        case 0x0B:
            return m_dma;
        case 0x0C:
            return GetStatusRegisterSnapshot();
        case 0x0D:
            return m_control;
        case 0x0E:
            return m_sample_rate;
        default:
            Debug("ADPCM Read Invalid address: %04X", address);
            return 0;
    }
}

INLINE u8 Adpcm::GetStatusRegisterSnapshot()
{
    bool reading = (m_read_state == ADPCM_READ_HIGH) || (m_read_state == ADPCM_READ_LOW) ||
        ((m_read_state == ADPCM_READ_END) && (m_read_cycles > k_adpcm_read_busy_cycles));
    u8 status = 0;
    status |= (m_playing ? 0x08 : 0x00);
    status |= (m_end_irq ? 0x01 : 0x00);
    status |= (reading ? 0x80 : 0x00);
    status |= ((m_write_state != ADPCM_WRITE_IDLE) ? 0x04 : 0x00);
    return status;
}

INLINE void Adpcm::Write(u16 address, u8 value)
{
    switch (address)
    {
        case 0x08:
            m_address = (m_address & 0xFF00) | value;
            break;
        case 0x09:
            m_address = (m_address & 0x00FF) | (value << 8);
            break;
        case 0x0A:
            m_write_state = ADPCM_WRITE_CPU;
            m_write_cycles = k_adpcm_write_cycles;
            m_write_value = value;
            break;
        case 0x0B:
            m_dma = value;
            m_dma_idle_slots = 0;
            TraceAdpcmEvent(TRACE_ADPCM_DMA_STATE, 0x0B, m_dma);
            break;
        case 0x0D:
            WriteControl(value);
            break;
        case 0x0E:
            m_sample_rate = value;
            break;
        default:
            Debug("ADPCM Write Invalid address: %04X, value: %02X", address, value);
            break;
    }

    TraceAdpcmEvent(TRACE_ADPCM_REG_WRITE, address, value);
}

INLINE s32 Adpcm::CalculateCyclesPerSlot()
{
    double frequency = (double)m_clock_speed * (double)k_adpcm_slots_per_period;
    return (s32)(((double)GG_MASTER_CLOCK_RATE * 65536.0 / frequency) + 0.5);
}

inline void Adpcm::RunSlot()
{
    if (m_read_state != ADPCM_READ_IDLE)
        UpdateRead();

    if (m_write_state != ADPCM_WRITE_IDLE)
        UpdateWrite();
    else if ((m_dma & 0x03) != 0)
        UpdateDMA();

    m_prescaler++;

    if (m_prescaler < (16 - (m_sample_rate & 0x0F)))
        return;

    m_prescaler = 0;
    m_divider--;

    if ((m_divider == (k_adpcm_slots_per_period / 2)) && (m_stopped_periods >= 2) && m_playing)
    {
        TraceAdpcmEvent(TRACE_ADPCM_PLAY_STOP, 0x0D, m_control, (u16)(m_read_pointer >> 1));
        m_playing = false;
    }

    if (m_divider == 0)
    {
        m_divider = k_adpcm_slots_per_period;
        RunPeriod();
    }
}

inline void Adpcm::RunPeriod()
{
    bool run = IS_SET_BIT(m_control, 5) && !(IS_SET_BIT(m_control, 6) && m_end_irq);

    if (!run)
    {
        if (m_stopped_periods < 2)
            m_stopped_periods++;
    }
    else
    {
        m_stopped_periods = 0;

        if (m_running)
        {
            u8 nibble = ReadNibble();
            if (!IS_SET_BIT(m_control, 7))
                DecodeNibble(nibble);
        }
        else if (!m_playing)
        {
            TraceAdpcmEvent(TRACE_ADPCM_PLAY_START, 0x0D, m_control, (u16)(m_read_pointer >> 1));
            m_playing = true;
            m_sample = 2048;
            m_step_index = 0;
        }
    }

    m_running = run;
}

inline void Adpcm::UpdateRead()
{
    if ((m_read_state == ADPCM_READ_HIGH) && ((m_read_cycles + (m_slot_cycles >> 16)) <= 0))
    {
        m_read_value = (m_read_value & 0x0F) | (ReadNibble() << 4);
        m_read_state = ADPCM_READ_LOW;
    }
    else if (m_read_state == ADPCM_READ_LOW)
    {
        u16 address = (u16)(m_read_pointer >> 1);
        m_read_value = (m_read_value & 0xF0) | ReadNibble();
        m_read_state = ADPCM_READ_END;
        m_read_cycles = k_adpcm_read_end_cycles - (m_slot_cycles >> 16);
        TraceAdpcmEvent(TRACE_ADPCM_READ_COMPLETE, 0, m_read_value, address);
    }
    else if ((m_read_state == ADPCM_READ_END) && (m_read_cycles <= 0))
        m_read_state = ADPCM_READ_IDLE;
}

inline void Adpcm::UpdateWrite()
{
    if ((m_write_state == ADPCM_WRITE_CPU) && ((m_write_cycles + (m_slot_cycles >> 16)) > 0))
        return;

    if (m_write_state == ADPCM_WRITE_CPU)
        WriteNibble(m_write_value >> 4);

    u16 address = (u16)(m_write_pointer >> 1);
    WriteNibble(m_write_value & 0x0F);
    m_write_state = ADPCM_WRITE_IDLE;
    TraceAdpcmEvent(TRACE_ADPCM_WRITE_COMPLETE, 0, m_write_value, address);
}

inline void Adpcm::UpdateDMA()
{
    if (!m_scsi_controller->IsSignalSet(ScsiController::SCSI_SIGNAL_ACK) &&
        !m_scsi_controller->IsSignalSet(ScsiController::SCSI_SIGNAL_CD) &&
        m_scsi_controller->IsSignalSet(ScsiController::SCSI_SIGNAL_IO) &&
        m_scsi_controller->IsSignalSet(ScsiController::SCSI_SIGNAL_REQ))
    {
        m_dma_idle_slots = 0;
        m_write_value = m_scsi_controller->TransferData();
        WriteNibble(m_write_value >> 4);
        m_write_state = ADPCM_WRITE_DMA;
    }
    else if (IS_SET_BIT(m_dma, 0))
    {
        m_dma_idle_slots++;

        if (m_dma_idle_slots >= k_adpcm_dma_idle_slots)
        {
            m_dma &= ~0x01;
            TraceAdpcmEvent(TRACE_ADPCM_DMA_STATE, 0x0B, m_dma);
        }
    }
}

inline void Adpcm::UpdateLength(bool write)
{
    if (IS_SET_BIT(m_control, 7))
    {
        ResetCounters();
        return;
    }

    if (IS_SET_BIT(m_control, 4))
        m_length = m_address << 1;

    bool half = m_length < 0x10000;
    if (half != m_half_irq)
        SetHalfIRQ(half);

    if (IS_SET_BIT(m_control, 4))
        return;

    bool end = m_end_irq;
    if ((m_length == 0) && !end)
        SetEndIRQ(true);

    if (write)
        m_length = (m_length + 1) & k_adpcm_length_mask;
    else if (!end)
        m_length = (m_length - 1) & k_adpcm_length_mask;
}

inline u8 Adpcm::ReadNibble()
{
    u8 value = m_adpcm_ram[m_read_pointer >> 1];
    value = (m_read_pointer & 1) ? (value & 0x0F) : (value >> 4);

    if (!IS_SET_BIT(m_control, 2))
        m_read_pointer = IS_SET_BIT(m_control, 3) ? (m_address << 1) : NextPointer(m_read_pointer);

    UpdateLength(false);
    return value;
}

inline void Adpcm::WriteNibble(u8 value)
{
    u8& data = m_adpcm_ram[m_write_pointer >> 1];
    data = (m_write_pointer & 1) ? ((data & 0xF0) | value) : ((data & 0x0F) | (value << 4));

    if (!IS_SET_BIT(m_control, 0))
        m_write_pointer = IS_SET_BIT(m_control, 1) ? (m_address << 1) : NextPointer(m_write_pointer);

    UpdateLength(true);
}

inline u32 Adpcm::NextPointer(u32 pointer)
{
    if (!m_cdrom->IsAdpcmPointerTest())
        return (pointer + 1) & k_adpcm_pointer_mask;

    u32 address = pointer >> 1;
    u32 next = 0;

    for (int i = 0; i < 16; i += 4)
        next |= (((address >> i) + 1) & 0x0F) << i;

    return (next << 1) | ((pointer ^ 1) & 1);
}

inline void Adpcm::DecodeNibble(u8 nibble)
{
    s8 sign = (nibble & 0x08) ? -1 : 1;
    u8 value = nibble & 0x07;
    s16 delta = m_step_delta[(m_step_index << 3) + value] * sign;

    m_sample = (m_sample + delta) & 0x0FFF;

    m_step_index = CLAMP(m_step_index + k_adpcm_index_shift[value], 0, 48);
}

INLINE void Adpcm::WriteControl(u8 value)
{
    u8 old_value = m_control;
    m_control = value;

    if (IS_SET_BIT(value, 5) && !IS_SET_BIT(old_value, 5))
        TraceAdpcmEvent(TRACE_ADPCM_PLAY_REQUEST, 0x0D, value, (u16)(m_read_pointer >> 1));

    if (IS_SET_BIT(value, 7))
    {
        SoftReset();
        return;
    }

    if (IS_SET_BIT(old_value, 0) && !IS_SET_BIT(value, 0))
        m_write_pointer = IS_SET_BIT(value, 1) ? (m_address << 1) : NextPointer(m_write_pointer);

    if (IS_SET_BIT(old_value, 2) && !IS_SET_BIT(value, 2))
    {
        if (IS_SET_BIT(old_value, 3))
            m_read_pointer = m_address << 1;
        if (!IS_SET_BIT(value, 3))
            m_read_pointer = NextPointer(m_read_pointer);
    }

    if (IS_SET_BIT(value, 4) || IS_SET_BIT(old_value, 4))
    {
        m_length = m_address << 1;
        SetEndIRQ(false);
    }
}

INLINE void Adpcm::SetEndIRQ(bool asserted)
{
    if (asserted)
        m_cdrom->SetIRQ(CDROM_IRQ_ADPCM_END, m_slot_cycles >> 16);
    else
        m_cdrom->ClearIRQ(CDROM_IRQ_ADPCM_END);
    TraceAdpcmEvent(TRACE_ADPCM_END_IRQ, 0, asserted, (u16)(m_read_pointer >> 1));
    m_end_irq = asserted;
}

INLINE void Adpcm::SetHalfIRQ(bool asserted)
{
    if (asserted)
        m_cdrom->SetIRQ(CDROM_IRQ_ADPCM_HALF, m_slot_cycles >> 16);
    else
        m_cdrom->ClearIRQ(CDROM_IRQ_ADPCM_HALF);
    TraceAdpcmEvent(TRACE_ADPCM_HALF_IRQ, 0, asserted, (u16)(m_read_pointer >> 1));
    m_half_irq = asserted;
}

INLINE void Adpcm::TraceAdpcmEvent(u8 event, u16 reg, u8 value, u16 address)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_ADPCM, event))
        LogAdpcmEvent(event, reg, value, address);
}

INLINE void Adpcm::Sample()
{
    float x = (float)((int)m_sample - 2048) * 10.0f;

    const float R = 0.997f;
    float y = x - m_dc_prev_x + R * m_dc_prev_y;
    m_dc_prev_x = x;
    m_dc_prev_y = y;

    const float alpha_lpf = 0.4f;
    m_filter_state += alpha_lpf * (y - m_filter_state);

    float target_gain = m_cdrom->IsFaderEnabled(true) ? (float)m_cdrom->GetFaderValue() : 1.0f;
    const float gain_smooth = 0.003f;
    m_gain_smooth += (target_gain - m_gain_smooth) * gain_smooth;

    int out32 = (int)(m_filter_state * m_gain_smooth);
    s16 final_sample = (s16)CLAMP(out32, -32768, 32767);

    m_buffer[m_buffer_index + 0] = final_sample;
    m_buffer[m_buffer_index + 1] = final_sample;

    m_buffer_index += 2;

    if (m_buffer_index >= GG_AUDIO_BUFFER_SIZE)
    {
        Error("ADPCM buffer overflow");
        m_buffer_index = 0;
    }
}

INLINE u8* Adpcm::GetRAM()
{
    return m_adpcm_ram;
}

INLINE Adpcm::Adpcm_State* Adpcm::GetState()
{
    return &m_state;
}

#endif /* ADPCM_INLINE_H */
