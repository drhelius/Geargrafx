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

#include <math.h>
#include <assert.h>
#include <algorithm>
#include "adpcm.h"
#include "geargrafx_core.h"
#include "cdrom.h"
#include "trace_logger.h"

Adpcm::Adpcm()
{
    InitPointer(m_core);
    InitPointer(m_scsi_controller);
    InitPointer(m_trace_logger);
    m_clock_speed = GG_ADPCM_DEFAULT_CLOCK_SPEED;
    Reset();

    m_state.CONTROL = &m_control;
    m_state.DMA = &m_dma;
    m_state.END_IRQ = &m_end_irq;
    m_state.HALF_IRQ = &m_half_irq;
    m_state.PLAYING = &m_playing;
    m_state.SAMPLE_RATE = &m_sample_rate;
    m_state.ADDRESS = &m_address;
    m_state.READ_POINTER = &m_read_pointer;
    m_state.WRITE_POINTER = &m_write_pointer;
    m_state.LENGTH = &m_length;
    m_state.FRAME_SAMPLES = &m_frame_samples;
    m_state.BUFFER = m_buffer;
}

Adpcm::~Adpcm()
{

}

void Adpcm::Init(GeargrafxCore* core, CdRom* cdrom, ScsiController* scsi_controller)
{
    m_core = core;
    m_cdrom = cdrom;
    m_scsi_controller = scsi_controller;
    ComputeDeltaLUT();
    Reset();
}

void Adpcm::SetClockSpeed(float clock_speed)
{
    m_clock_speed = clock_speed;
    m_cycles_per_slot = CalculateCyclesPerSlot();
}

float Adpcm::GetClockSpeed() const
{
    return m_clock_speed;
}

void Adpcm::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void Adpcm::LogAdpcmEvent(u8 event, u16 reg, u8 value, u16 address)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_ADPCM;
    e.adpcm.event = event;
    e.adpcm.reg = (u8)(reg & 0xFF);
    e.adpcm.value = value;
    e.adpcm.address = address;
    e.adpcm.length = m_length >> 1;
    e.adpcm.clock_speed = m_clock_speed;
    bool playing = m_playing;
    bool play_pending = IS_SET_BIT(m_control, 5) && !m_playing && !(IS_SET_BIT(m_control, 6) && m_end_irq);
    bool half_irq = m_half_irq;
    bool end_irq = m_end_irq;
    if (event == TRACE_ADPCM_PLAY_START)
    {
        playing = true;
        play_pending = false;
    }
    else if (event == TRACE_ADPCM_PLAY_STOP)
    {
        playing = false;
        play_pending = false;
    }
    else if (event == TRACE_ADPCM_HALF_IRQ)
    {
        if (m_half_irq == (value != 0))
            return;
        half_irq = value != 0;
    }
    else if (event == TRACE_ADPCM_END_IRQ)
    {
        if (m_end_irq == (value != 0))
            return;
        end_irq = value != 0;
    }
    e.adpcm.state = (playing ? 0x01 : 0x00) |
                    (play_pending ? 0x02 : 0x00) |
                    (half_irq ? 0x04 : 0x00) |
                    (end_irq ? 0x08 : 0x00);
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(reg);
    UNUSED(value);
    UNUSED(address);
#endif
}

void Adpcm::Reset()
{
    m_read_value = 0;
    m_write_value = 0;
    m_read_state = ADPCM_READ_IDLE;
    m_write_state = ADPCM_WRITE_IDLE;
    m_read_cycles = 0;
    m_write_cycles = 0;
    m_read_pointer = 0;
    m_write_pointer = 0;
    m_address = 0;
    m_sample_rate = 0;
    m_cycles_per_slot = CalculateCyclesPerSlot();
    m_slot_cycles = 0;
    m_prescaler = 0;
    m_divider = k_adpcm_slots_per_period;
    m_control = 0;
    m_dma = 0;
    m_dma_idle_slots = 0;
    m_end_irq = false;
    m_half_irq = false;
    m_playing = false;
    m_running = false;
    m_stopped_periods = 2;
    m_length = 0;
    m_sample = 2048;
    m_step_index = 0;
    m_buffer_index = 0;
    m_frame_samples = 0;
    m_filter_state = 0.0f;
    m_dc_prev_x = 0.0f;
    m_dc_prev_y = 0.0f;
    m_gain_smooth = 1.0f;
    memset(m_adpcm_ram, 0, sizeof(m_adpcm_ram));
}

int Adpcm::EndFrame(s16* sample_buffer)
{
    int samples = 0;

    if (IsValidPointer(sample_buffer))
    {
        samples = m_buffer_index;
        m_frame_samples = m_buffer_index;
        memcpy(sample_buffer, m_buffer, samples * sizeof(s16));
    }

    m_buffer_index = 0;

    return samples;
}

void Adpcm::ComputeDeltaLUT()
{
    for (int step = 0; step < 49; step++)
    {
        int step_value = (int)floor(16.0f * pow(11.0f / 10.0f, (float)step));
        
        for (int nibble = 0; nibble < 8; nibble++)
        {
            m_step_delta[(step << 3) + nibble] = (step_value / 8) +
                (IS_SET_BIT(nibble, 0) ? (step_value / 4) : 0) +
                (IS_SET_BIT(nibble, 1) ? (step_value / 2) : 0) +
                (IS_SET_BIT(nibble, 2) ? (step_value / 1) : 0);
        }
    }
}

void Adpcm::SaveState(std::ostream& stream)
{
    using namespace std;

    stream.write(reinterpret_cast<const char*> (m_adpcm_ram), sizeof(m_adpcm_ram));
    stream.write(reinterpret_cast<const char*> (&m_read_value), sizeof(m_read_value));
    stream.write(reinterpret_cast<const char*> (&m_write_value), sizeof(m_write_value));
    stream.write(reinterpret_cast<const char*> (&m_read_state), sizeof(m_read_state));
    stream.write(reinterpret_cast<const char*> (&m_write_state), sizeof(m_write_state));
    stream.write(reinterpret_cast<const char*> (&m_read_cycles), sizeof(m_read_cycles));
    stream.write(reinterpret_cast<const char*> (&m_write_cycles), sizeof(m_write_cycles));
    stream.write(reinterpret_cast<const char*> (&m_read_pointer), sizeof(m_read_pointer));
    stream.write(reinterpret_cast<const char*> (&m_write_pointer), sizeof(m_write_pointer));
    stream.write(reinterpret_cast<const char*> (&m_address), sizeof(m_address));
    stream.write(reinterpret_cast<const char*> (&m_sample_rate), sizeof(m_sample_rate));
    stream.write(reinterpret_cast<const char*> (&m_slot_cycles), sizeof(m_slot_cycles));
    stream.write(reinterpret_cast<const char*> (&m_prescaler), sizeof(m_prescaler));
    stream.write(reinterpret_cast<const char*> (&m_divider), sizeof(m_divider));
    stream.write(reinterpret_cast<const char*> (&m_control), sizeof(m_control));
    stream.write(reinterpret_cast<const char*> (&m_dma), sizeof(m_dma));
    stream.write(reinterpret_cast<const char*> (&m_dma_idle_slots), sizeof(m_dma_idle_slots));
    stream.write(reinterpret_cast<const char*> (&m_end_irq), sizeof(m_end_irq));
    stream.write(reinterpret_cast<const char*> (&m_half_irq), sizeof(m_half_irq));
    stream.write(reinterpret_cast<const char*> (&m_playing), sizeof(m_playing));
    stream.write(reinterpret_cast<const char*> (&m_running), sizeof(m_running));
    stream.write(reinterpret_cast<const char*> (&m_stopped_periods), sizeof(m_stopped_periods));
    stream.write(reinterpret_cast<const char*> (&m_length), sizeof(m_length));
    stream.write(reinterpret_cast<const char*> (&m_sample), sizeof(m_sample));
    stream.write(reinterpret_cast<const char*> (&m_step_index), sizeof(m_step_index));
    stream.write(reinterpret_cast<const char*> (&m_frame_samples), sizeof(m_frame_samples));
    stream.write(reinterpret_cast<const char*> (&m_filter_state), sizeof(m_filter_state));
    stream.write(reinterpret_cast<const char*> (&m_dc_prev_x), sizeof(m_dc_prev_x));
    stream.write(reinterpret_cast<const char*> (&m_dc_prev_y), sizeof(m_dc_prev_y));
    stream.write(reinterpret_cast<const char*> (&m_gain_smooth), sizeof(m_gain_smooth));
}

void Adpcm::LoadState(std::istream& stream, int version)
{
    using namespace std;

    stream.read(reinterpret_cast<char*> (m_adpcm_ram), sizeof(m_adpcm_ram));
    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_read_value), sizeof(m_read_value));
        stream.read(reinterpret_cast<char*> (&m_write_value), sizeof(m_write_value));
        stream.read(reinterpret_cast<char*> (&m_read_state), sizeof(m_read_state));
        stream.read(reinterpret_cast<char*> (&m_write_state), sizeof(m_write_state));
        stream.read(reinterpret_cast<char*> (&m_read_cycles), sizeof(m_read_cycles));
        stream.read(reinterpret_cast<char*> (&m_write_cycles), sizeof(m_write_cycles));
        stream.read(reinterpret_cast<char*> (&m_read_pointer), sizeof(m_read_pointer));
        stream.read(reinterpret_cast<char*> (&m_write_pointer), sizeof(m_write_pointer));
        stream.read(reinterpret_cast<char*> (&m_address), sizeof(m_address));
        stream.read(reinterpret_cast<char*> (&m_sample_rate), sizeof(m_sample_rate));
        stream.read(reinterpret_cast<char*> (&m_slot_cycles), sizeof(m_slot_cycles));
        stream.read(reinterpret_cast<char*> (&m_prescaler), sizeof(m_prescaler));
        stream.read(reinterpret_cast<char*> (&m_divider), sizeof(m_divider));
        stream.read(reinterpret_cast<char*> (&m_control), sizeof(m_control));
        stream.read(reinterpret_cast<char*> (&m_dma), sizeof(m_dma));
        stream.read(reinterpret_cast<char*> (&m_dma_idle_slots), sizeof(m_dma_idle_slots));
        stream.read(reinterpret_cast<char*> (&m_end_irq), sizeof(m_end_irq));
        stream.read(reinterpret_cast<char*> (&m_half_irq), sizeof(m_half_irq));
        stream.read(reinterpret_cast<char*> (&m_playing), sizeof(m_playing));
        stream.read(reinterpret_cast<char*> (&m_running), sizeof(m_running));
        stream.read(reinterpret_cast<char*> (&m_stopped_periods), sizeof(m_stopped_periods));
        stream.read(reinterpret_cast<char*> (&m_length), sizeof(m_length));
        stream.read(reinterpret_cast<char*> (&m_sample), sizeof(m_sample));
        stream.read(reinterpret_cast<char*> (&m_step_index), sizeof(m_step_index));
    }
    else
        LoadOldState(stream, version);

    m_read_state = MIN(m_read_state, (u8)ADPCM_READ_END);
    m_write_state = MIN(m_write_state, (u8)ADPCM_WRITE_DMA);
    m_read_pointer &= k_adpcm_pointer_mask;
    m_write_pointer &= k_adpcm_pointer_mask;
    m_length &= k_adpcm_length_mask;
    m_slot_cycles = CLAMP(m_slot_cycles, 0, m_cycles_per_slot);
    m_prescaler &= 0x0F;
    m_divider = CLAMP(m_divider, 1, k_adpcm_slots_per_period);
    m_step_index = MIN(m_step_index, 48);

    if (version < 32)
    {
        s32 audio_cycle_counter = 0;
        stream.read(reinterpret_cast<char*> (&audio_cycle_counter), sizeof(audio_cycle_counter));
    }

    if (version >= 40)
    {
        stream.read(reinterpret_cast<char*> (&m_frame_samples), sizeof(m_frame_samples));

        m_buffer_index = 0;
        m_frame_samples = CLAMP(m_frame_samples, 0, GG_AUDIO_BUFFER_SIZE);
    }
    else if (version >= 27)
    {
        stream.read(reinterpret_cast<char*> (&m_buffer_index), sizeof(m_buffer_index));
        stream.read(reinterpret_cast<char*> (&m_frame_samples), sizeof(m_frame_samples));
        stream.read(reinterpret_cast<char*> (m_buffer), sizeof(m_buffer));

        m_buffer_index = CLAMP(m_buffer_index, 0, GG_AUDIO_BUFFER_SIZE - 2);
        m_buffer_index &= ~1;
        m_frame_samples = CLAMP(m_frame_samples, 0, GG_AUDIO_BUFFER_SIZE);
    }
    else
    {
        m_buffer_index = 0;
        m_frame_samples = 0;
        memset(m_buffer, 0, sizeof(m_buffer));
    }

    stream.read(reinterpret_cast<char*> (&m_filter_state), sizeof(m_filter_state));

    stream.read(reinterpret_cast<char*> (&m_dc_prev_x), sizeof(m_dc_prev_x));
    stream.read(reinterpret_cast<char*> (&m_dc_prev_y), sizeof(m_dc_prev_y));
    stream.read(reinterpret_cast<char*> (&m_gain_smooth), sizeof(m_gain_smooth));
}

void Adpcm::LoadOldState(std::istream& stream, int version)
{
    using namespace std;

    s32 read_cycles = 0;
    s32 write_cycles = 0;
    u16 read_address = 0;
    u16 write_address = 0;
    s32 cycles_per_sample = 0;
    s32 dma_cycles = 0;
    bool play_pending = false;
    bool nibble_toggle = false;
    s32 cycle_counter = 0;

    stream.read(reinterpret_cast<char*> (&m_read_value), sizeof(m_read_value));
    stream.read(reinterpret_cast<char*> (&m_write_value), sizeof(m_write_value));
    stream.read(reinterpret_cast<char*> (&read_cycles), sizeof(read_cycles));
    stream.read(reinterpret_cast<char*> (&write_cycles), sizeof(write_cycles));
    stream.read(reinterpret_cast<char*> (&read_address), sizeof(read_address));
    stream.read(reinterpret_cast<char*> (&write_address), sizeof(write_address));
    stream.read(reinterpret_cast<char*> (&m_address), sizeof(m_address));

    if (version < 42)
    {
        u32 samples_left = 0;
        stream.read(reinterpret_cast<char*> (&samples_left), sizeof(samples_left));
    }

    stream.read(reinterpret_cast<char*> (&m_sample_rate), sizeof(m_sample_rate));
    stream.read(reinterpret_cast<char*> (&cycles_per_sample), sizeof(cycles_per_sample));
    stream.read(reinterpret_cast<char*> (&m_control), sizeof(m_control));
    stream.read(reinterpret_cast<char*> (&m_dma), sizeof(m_dma));
    stream.read(reinterpret_cast<char*> (&dma_cycles), sizeof(dma_cycles));
    stream.read(reinterpret_cast<char*> (&m_end_irq), sizeof(m_end_irq));
    stream.read(reinterpret_cast<char*> (&m_half_irq), sizeof(m_half_irq));
    stream.read(reinterpret_cast<char*> (&m_playing), sizeof(m_playing));
    stream.read(reinterpret_cast<char*> (&play_pending), sizeof(play_pending));
    stream.read(reinterpret_cast<char*> (&nibble_toggle), sizeof(nibble_toggle));
    stream.read(reinterpret_cast<char*> (&m_length), sizeof(m_length));
    stream.read(reinterpret_cast<char*> (&m_sample), sizeof(m_sample));
    stream.read(reinterpret_cast<char*> (&m_step_index), sizeof(m_step_index));
    stream.read(reinterpret_cast<char*> (&cycle_counter), sizeof(cycle_counter));

    m_read_pointer = (read_address << 1) | (nibble_toggle ? 1 : 0);
    m_write_pointer = write_address << 1;
    m_length = (m_length << 1) - ((nibble_toggle && (m_length > 0)) ? 1 : 0);
    m_read_state = (read_cycles > 0) ? ADPCM_READ_HIGH : ADPCM_READ_IDLE;
    m_write_state = (write_cycles > 0) ? ADPCM_WRITE_CPU : ADPCM_WRITE_IDLE;
    m_read_cycles = 0;
    m_write_cycles = 0;
    m_slot_cycles = 0;
    m_prescaler = 0;
    m_divider = k_adpcm_slots_per_period;
    m_dma_idle_slots = 0;
    m_running = m_playing || play_pending;
    m_stopped_periods = m_playing ? 0 : 2;
}
