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

#ifndef ADPCM_H
#define ADPCM_H

#include <iostream>
#include <fstream>
#include "common.h"

class GeargrafxCore;
class CdRom;
class ScsiController;
class TraceLogger;

class Adpcm
{
public:
    enum Adpcm_Read_State
    {
        ADPCM_READ_IDLE,
        ADPCM_READ_HIGH,
        ADPCM_READ_LOW,
        ADPCM_READ_END
    };

    enum Adpcm_Write_State
    {
        ADPCM_WRITE_IDLE,
        ADPCM_WRITE_CPU,
        ADPCM_WRITE_DMA
    };

    struct Adpcm_State
    {
        u8* CONTROL;
        u8* DMA;
        bool* END_IRQ;
        bool* HALF_IRQ;
        bool* PLAYING;
        u8* SAMPLE_RATE;
        u16* ADDRESS;
        u32* READ_POINTER;
        u32* WRITE_POINTER;
        u32* LENGTH;
        s32* FRAME_SAMPLES;
        s16* BUFFER;
    };

public:
    Adpcm();
    ~Adpcm();
    void Init(GeargrafxCore* core, CdRom* cdrom, ScsiController* scsi_controller);
    void Reset();
    void SoftReset();
    void Clock(u32 cycles);
    void Sample();
    u8 Read(u16 address);
    u8 GetStatusRegisterSnapshot();
    void Write(u16 address, u8 value);
    int EndFrame(s16* sample_buffer);
    u8* GetRAM();
    Adpcm_State* GetState();
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version = GG_SAVESTATE_VERSION);
    void SetTraceLogger(TraceLogger* trace_logger);
    void SetClockSpeed(float clock_speed);
    float GetClockSpeed() const;

private:
    void LoadOldState(std::istream& stream, int version);
    void ComputeDeltaLUT();
    s32 CalculateCyclesPerSlot();
    void ResetCounters();
    void RunSlot();
    void RunPeriod();
    void UpdateRead();
    void UpdateWrite();
    void UpdateDMA();
    void UpdateLength(bool write);
    u8 ReadNibble();
    void WriteNibble(u8 value);
    u32 NextPointer(u32 pointer);
    void DecodeNibble(u8 nibble);
    void WriteControl(u8 value);
    void SetEndIRQ(bool asserted);
    void SetHalfIRQ(bool asserted);
    void TraceAdpcmEvent(u8 event, u16 reg = 0, u8 value = 0, u16 address = 0);
    void LogAdpcmEvent(u8 event, u16 reg, u8 value, u16 address);

private:
    GeargrafxCore* m_core;
    TraceLogger* m_trace_logger;
    CdRom* m_cdrom;
    ScsiController* m_scsi_controller;
    Adpcm_State m_state;
    s16 m_step_delta[49 * 8] = {};
    u8 m_adpcm_ram[0x10000] = {};
    u8 m_read_value;
    u8 m_write_value;
    u8 m_read_state;
    u8 m_write_state;
    s32 m_read_cycles;
    s32 m_write_cycles;
    u32 m_read_pointer;
    u32 m_write_pointer;
    u16 m_address;
    float m_clock_speed;
    u8 m_sample_rate;
    s32 m_cycles_per_slot;
    s32 m_slot_cycles;
    u8 m_prescaler;
    u8 m_divider;
    u8 m_control;
    u8 m_dma;
    u8 m_dma_idle_slots;
    bool m_end_irq;
    bool m_half_irq;
    bool m_playing;
    bool m_running;
    u8 m_stopped_periods;
    u32 m_length;
    s16 m_sample;
    u8 m_step_index;
    s32 m_buffer_index;
    s32 m_frame_samples;
    s16 m_buffer[GG_AUDIO_BUFFER_SIZE] = {};
    float m_filter_state;
    float m_dc_prev_x;
    float m_dc_prev_y;
    float m_gain_smooth;
};

static const u32 k_adpcm_pointer_mask = 0x1FFFF;
static const u32 k_adpcm_length_mask = 0x3FFFF;
static const s32 k_adpcm_slots_per_period = 18;
static const u8 k_adpcm_dma_idle_slots = 14;
static const s32 k_adpcm_read_cycles = 9;
static const s32 k_adpcm_read_end_cycles = 7;
static const s32 k_adpcm_read_busy_cycles = 2;
static const s32 k_adpcm_write_cycles = 26;
static const s16 k_adpcm_index_shift[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

#include "adpcm_inline.h"

#endif /* ADPCM_H */
