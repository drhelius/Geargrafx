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

#ifndef CDROM_H
#define CDROM_H

#include <iostream>
#include <fstream>
#include "common.h"

#define CDROM_IRQ_ADPCM_HALF        0x04
#define CDROM_IRQ_ADPCM_END         0x08
#define CDROM_IRQ_SUBCODE           0x10
#define CDROM_IRQ_STATUS_AND_MSG_IN 0x20
#define CDROM_IRQ_DATA_IN           0x40

#define CDROM_SLOW_FADE             6.5
#define CDROM_FAST_FADE             2.5

class CdRomAudio;
class CdRomPickup;
class ScsiController;
class HuC6280;
class Memory;
class Adpcm;
class GeargrafxCore;
class TraceLogger;
class LaserActive;

class CdRom
{
public:
    struct CdRom_State
    {
        u8* RESET;
        bool* BRAM_ENABLED;
        u8* ACTIVE_IRQS;
        u8* ENABLED_IRQS;
        u8* FADER;
    };

public:
    CdRom(CdRomAudio* cdrom_audio, CdRomPickup* cdrom_pickup, ScsiController* scsi_controller, GeargrafxCore* core, LaserActive* laseractive);
    ~CdRom();
    void Init(HuC6280* huc6280, Memory* memory, Adpcm* adpcm);
    void Reset();
    void Clock(u32 cycles);
    u8 ReadRegister(u16 address);
    void WriteRegister(u16 address, u8 value);
    void SetIRQ(u8 value, u32 delay = 0);
    void ClearIRQ(u8 value);
    bool IsFaderEnabled(bool adpcm);
    bool IsAdpcmPointerTest();
    double GetFaderValue();
    u64 GetMasterClockCycles();
    CdRom_State* GetState();
    void SetTraceLogger(TraceLogger* trace_logger);
    void NotifyMediaEjected();
    void NotifyMediaInserted();
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version = GG_SAVESTATE_VERSION);

private:
    void TraceCdRomEvent(u8 event, u8 value = 0);
    void LogCdRomEvent(u8 event, u8 value);
    void AssertIRQ2();
    void ArmCdAudioSample();
    void LatchCdAudioSample();
    void SetSubcodeIRQ();
    void RunEvents();
    void UpdateNextEvent();
    u8 ReadSubcode();
    void WriteFader(u8 value);

private:
    GeargrafxCore* m_core;
    TraceLogger* m_trace_logger;
    CdRom_State m_state;
    CdRomAudio* m_cdrom_audio;
    CdRomPickup* m_cdrom_pickup;
    ScsiController* m_scsi_controller;
    Adpcm* m_adpcm;
    HuC6280* m_huc6280;
    Memory* m_memory;
    u8 m_reset;
    bool m_bram_enabled;
    u8 m_active_irqs;
    u8 m_enabled_irqs;
    bool m_cdaudio_sample_toggle;
    s16 m_cdaudio_sample;
    u64 m_cdaudio_sample_clock;
    u64 m_subcode_clock;
    u64 m_next_event_clock;
    u32 m_subcode_sector;
    u32 m_subcode_generation;
    u8 m_subcode_q[12];
    u8 m_fader;
    bool m_fader_enabled;
    bool m_fader_adpcm;
    bool m_fader_fast;
    u64 m_fader_start_cycles;
    u64 m_fader_cycles;
    LaserActive* m_laseractive;
};

static const u64 k_cdaudio_channel_rate = 176400;
static const u64 k_subcode_clock_none = ~0ULL;
static const u32 k_subcode_sector_none = ~0U;
static const u8 k_super_cdrom_signature[4] = { 0x00, 0xAA, 0x55, 0x03 };

#include "cdrom_inline.h"

#endif /* CDROM_H */
