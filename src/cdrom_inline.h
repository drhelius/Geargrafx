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

#ifndef CDROM_INLINE_H
#define CDROM_INLINE_H

#include "cdrom.h"
#include "scsi_controller.h"
#include "huc6280.h"
#include "cdrom_audio.h"
#include "trace_logger.h"
#include "laseractive.h"

INLINE void CdRom::TraceCdRomEvent(u8 event, u8 value)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_CDROM, event))
        LogCdRomEvent(event, value);
}

INLINE void CdRom::Clock(u32 cycles)
{
    m_scsi_controller->Clock(cycles);

    if (unlikely(m_core->GetMasterClockCycles() >= m_next_event_clock))
        RunEvents();
}

inline void CdRom::RunEvents()
{
    u64 now = m_core->GetMasterClockCycles();

    if ((m_cdaudio_sample_clock != 0) && (now >= m_cdaudio_sample_clock))
        LatchCdAudioSample();

    if (now >= m_subcode_clock)
        SetSubcodeIRQ();

    UpdateNextEvent();
}

inline void CdRom::UpdateNextEvent()
{
    m_next_event_clock = m_subcode_clock;

    if (m_cdaudio_sample_clock != 0)
        m_next_event_clock = MIN(m_next_event_clock, m_cdaudio_sample_clock);
}

INLINE void CdRom::SetIRQ(u8 value, u32 delay)
{
    if (m_active_irqs & value)
        return;

    m_active_irqs |= value;

    TraceCdRomEvent(TRACE_CDROM_IRQ_SET, value);

    m_huc6280->SetEventDelay(delay);
    AssertIRQ2();
    m_huc6280->SetEventDelay(0);
}

INLINE void CdRom::ClearIRQ(u8 value)
{
    if ((m_active_irqs & value) == 0)
        return;

    m_active_irqs &= ~value;

    TraceCdRomEvent(TRACE_CDROM_IRQ_CLEAR, value);

    AssertIRQ2();
}

INLINE void CdRom::AssertIRQ2()
{
    bool asserted = (m_enabled_irqs & m_active_irqs);
    m_huc6280->AssertIRQ2(asserted);
}

inline void CdRom::ArmCdAudioSample()
{
    if (m_cdaudio_sample_clock != 0)
        return;

    u64 edge = ((m_core->GetMasterClockCycles() * k_cdaudio_channel_rate) / GG_MASTER_CLOCK_RATE) + 1;
    m_cdaudio_sample_clock = ((edge * GG_MASTER_CLOCK_RATE) + k_cdaudio_channel_rate - 1) / k_cdaudio_channel_rate;
    UpdateNextEvent();
}

inline void CdRom::LatchCdAudioSample()
{
    u64 edge = (m_cdaudio_sample_clock * k_cdaudio_channel_rate) / GG_MASTER_CLOCK_RATE;

    m_cdaudio_sample_clock = 0;
    m_cdaudio_sample_toggle = IS_SET_BIT(edge, 0);
    m_cdaudio_sample = m_cdaudio_sample_toggle ? m_cdrom_audio->GetRightSample() : m_cdrom_audio->GetLeftSample();
}

inline void CdRom::SetSubcodeIRQ()
{
    u32 delay = (m_subcode_clock == 0) ? 0 : (u32)(m_core->GetMasterClockCycles() - m_subcode_clock);
    m_subcode_clock = k_subcode_clock_none;

    if (!m_laseractive->IsActive())
        SetIRQ(CDROM_IRQ_SUBCODE, delay);
}

INLINE CdRom::CdRom_State* CdRom::GetState()
{
    return &m_state;
}

INLINE bool CdRom::IsFaderEnabled(bool adpcm)
{
    return (m_fader_enabled && (m_fader_adpcm == adpcm));
}

INLINE bool CdRom::IsAdpcmPointerTest()
{
    return IS_SET_BIT(m_fader, 7);
}

INLINE u64 CdRom::GetMasterClockCycles()
{
    return m_core->GetMasterClockCycles();
}

INLINE double CdRom::GetFaderValue()
{
    u64 elapsed_cycles = m_core->GetMasterClockCycles() - m_fader_start_cycles;

    if (elapsed_cycles >= m_fader_cycles)
        return 0.0;

    double completed = double(elapsed_cycles) / double(m_fader_cycles);
    return (1.0 - completed);
}

inline void CdRom::WriteFader(u8 value)
{
    m_fader = value;
    m_fader_enabled = IS_SET_BIT(value, 3);
    m_fader_adpcm = IS_SET_BIT(value, 1);
    m_fader_fast = IS_SET_BIT(value, 2);
    m_fader_start_cycles = m_core->GetMasterClockCycles();

    double fader_seconds = m_fader_fast ? CDROM_FAST_FADE : CDROM_SLOW_FADE;
    m_fader_cycles = (u64)(fader_seconds * GG_MASTER_CLOCK_RATE);

    TraceCdRomEvent(TRACE_CDROM_FADER, value);

    Debug("CDROM Fader: %02X, enabled: %d, adpcm: %d, fast: %d, cycles: %llu",
          value, m_fader_enabled, m_fader_adpcm, m_fader_fast, m_fader_cycles);
}

#endif /* CDROM_INLINE_H */
