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

#ifndef CDROM_AUDIO_INLINE_H
#define CDROM_AUDIO_INLINE_H

#include "cdrom_audio.h"
#include "cdrom.h"
#include "cdrom_media.h"
#include "cdrom_pickup.h"
#include "scsi_controller.h"
#include "trace_logger.h"
#include "laseractive.h"

INLINE void CdRomAudio::Clock(u32 cycles)
{
    u32 remaining_cycles = cycles;

    if (m_seek_cycles > 0)
    {
        if (remaining_cycles >= (u32)m_seek_cycles)
        {
            remaining_cycles -= (u32)m_seek_cycles;
            m_seek_cycles = 0;
            TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_SEEK_END, m_current_lba);

            m_scsi_controller->AudioSeekCompleted();

            if (m_current_state == CD_AUDIO_STATE_PLAYING)
            {
                if (m_laseractive->IsActive())
                    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_PLAYBACK_START, m_current_lba);
                else
                {
                    m_playback_delay_cycles = (s32)m_cdrom_pickup->PlayAudio();
                    remaining_cycles = 0;
                }
            }
        }
        else
        {
            m_seek_cycles -= (s32)remaining_cycles;
            remaining_cycles = 0;
        }
    }

    if ((m_playback_delay_cycles > 0) && (remaining_cycles > 0))
    {
        if (remaining_cycles >= (u32)m_playback_delay_cycles)
        {
            m_playback_delay_cycles = 0;
            TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_PLAYBACK_START, m_current_lba);
        }
        else
            m_playback_delay_cycles -= (s32)remaining_cycles;
    }
}

INLINE void CdRomAudio::Sample()
{
    m_left_sample = 0;
    m_right_sample = 0;

    if (m_laseractive->IsActive())
        m_laseractive->Sample(m_left_sample, m_right_sample);
    else if ((m_current_state == CD_AUDIO_STATE_PLAYING) && (m_seek_cycles == 0) && (m_playback_delay_cycles == 0))
        GenerateSamples();

    m_buffer[m_buffer_index + 0] = m_left_sample;
    m_buffer[m_buffer_index + 1] = m_right_sample;

    m_buffer_index += 2;

    if (m_buffer_index >= GG_AUDIO_BUFFER_SIZE)
    {
        Error("CD AUDIO buffer overflow");
        m_buffer_index = 0;
    }
}

INLINE CdRomAudio::CdAudioState CdRomAudio::GetCurrentState()
{
    if (!m_laseractive->IsActive())
        return m_current_state;

    switch (m_laseractive->GetDriveMode())
    {
        case LaserActive::DRIVE_PLAYING:
            return CD_AUDIO_STATE_PLAYING;
        case LaserActive::DRIVE_PAUSED:
        case LaserActive::DRIVE_SEEKING:
            return CD_AUDIO_STATE_PAUSED;
        case LaserActive::DRIVE_READING:
            return CD_AUDIO_STATE_IDLE;
        default:
            return CD_AUDIO_STATE_STOPPED;
    }
}

INLINE CdRomAudio::CdAudioState CdRomAudio::GetSubcodeState()
{
    if (!m_laseractive->IsActive())
    {
        if (m_cdrom_pickup->IsMoving())
            return CD_AUDIO_STATE_STOPPED;
        if ((m_current_state == CD_AUDIO_STATE_IDLE) && (m_cdrom->GetMasterClockCycles() < m_idle_clock))
            return CD_AUDIO_STATE_STOPPED;
        return m_current_state;
    }
    return GetCurrentState();
}

INLINE bool CdRomAudio::CanSetStopLBA()
{
    if (m_laseractive->IsActive() || (m_current_state == CD_AUDIO_STATE_PLAYING) ||
        (m_current_state == CD_AUDIO_STATE_PAUSED))
        return true;

    return (m_current_state == CD_AUDIO_STATE_IDLE) &&
        (m_cdrom->GetMasterClockCycles() >= (m_idle_clock + k_cdrom_audio_sector_cycles));
}

INLINE u32 CdRomAudio::ReadSubcodePosition(u32* lba)
{
    if (m_laseractive->IsActive())
    {
        *lba = (u32)MAX(m_laseractive->GetHeadLba(), 0);
        return 3000;
    }

    return m_cdrom_pickup->ReadPosition(lba);
}

INLINE CdRomAudio::CdRomAudio_State* CdRomAudio::GetState()
{
    return &m_state;
}

INLINE bool CdRomAudio::IsSeeking()
{
    return m_seek_cycles > 0;
}

INLINE void CdRomAudio::StartAudio(u32 lba, bool pause)
{
    s32 track = m_cdrom_media->FindTrackFromLBA(lba, true);

    if (track < 0)
        return;

    u32 seek_cycles = 0;

    if (!m_laseractive->IsActive())
        seek_cycles = m_cdrom_pickup->SeekAudio(lba, !pause);

    m_seek_cycles = (s32)seek_cycles;
    m_playback_delay_cycles = 0;

    m_start_lba = lba;
    m_current_lba = lba;

    m_current_sample = 0;
    m_stop_lba = m_cdrom_media->GetSectorCount() - 1;
    m_stop_event = CD_AUDIO_STOP_EVENT_STOP;
    m_current_state = pause ? CD_AUDIO_STATE_PAUSED : CD_AUDIO_STATE_PLAYING;

    m_cdrom_media->SetCurrentSector(m_current_lba);
    InvalidateSectorCache();
    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_START, m_start_lba, seek_cycles);

    Debug("CD AUDIO: Start audio at LBA %d, track %d, seek cycles %d", lba, track, m_seek_cycles);

    if (lba >= m_cdrom_media->GetFirstSectorOfTrack(track))
        m_cdrom_media->PreloadTrack((u32)track, lba);

    if (m_laseractive->IsActive())
    {
        m_laseractive->NotifyAudioStart(lba, pause);
        m_seek_cycles = pause ? 0 : (s32)((u64)m_laseractive->GetSeekLatency() * GG_MASTER_CLOCK_RATE / 75);
    }
}

INLINE void CdRomAudio::StopAudio()
{
    m_playback_delay_cycles = 0;
    m_current_state = CD_AUDIO_STATE_STOPPED;
    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_STATE, m_current_lba);
    if (m_laseractive->IsActive())
        m_laseractive->NotifyAudioStop(false);
    else
        m_seek_cycles = 0;
}

INLINE void CdRomAudio::PauseAudio()
{
    m_playback_delay_cycles = 0;
    m_current_state = CD_AUDIO_STATE_IDLE;
    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_STATE, m_current_lba);
    if (m_laseractive->IsActive())
        m_laseractive->NotifyAudioStop(true);
    else
    {
        m_cdrom_pickup->Hold(m_current_lba);
        m_idle_clock = m_cdrom_pickup->GetPauseClock();
    }
}

INLINE void CdRomAudio::SetIdle()
{
    m_seek_cycles = 0;
    m_playback_delay_cycles = 0;
    m_current_state = CD_AUDIO_STATE_STOPPED;
    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_STATE, m_current_lba);
}

INLINE void CdRomAudio::CancelLoop()
{
    if (!m_laseractive->IsActive())
        m_stop_event = CD_AUDIO_STOP_EVENT_STOP;
}

INLINE void CdRomAudio::SetStopLBA(u32 lba, CdAudioStopEvent event)
{
    u32 sector_count = m_cdrom_media->GetSectorCount();

    if (sector_count == 0)
    {
        Error("Invalid stop LBA %d - no sectors", lba);
        return;
    }

    if (lba > sector_count)
    {
        Error("Invalid stop LBA %d", lba);
        lba = sector_count - 1;
    }
    else if (lba == sector_count)
    {
        lba = sector_count - 1;
    }

    m_stop_lba = lba;
    m_stop_event = event;

    if (m_laseractive->IsActive())
        m_laseractive->SetAudioEnd(lba);
    else if ((m_current_state == CD_AUDIO_STATE_PAUSED) || (m_current_state == CD_AUDIO_STATE_IDLE))
    {
        m_seek_cycles = 0;
        m_current_sample = 0;
        m_playback_delay_cycles = (s32)m_cdrom_pickup->PlayAudio();
    }

    m_current_state = CD_AUDIO_STATE_PLAYING;

    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_STOP_LBA, m_stop_lba, m_start_lba);
}

INLINE void CdRomAudio::GenerateSamples()
{
    s16 buffer[2] = { };
    u32 media_generation = m_cdrom_media->GetMediaGeneration();

    if (m_sector_cache_generation != media_generation)
    {
        InvalidateSectorCache();
        m_sector_cache_generation = media_generation;
    }

    if (!m_sector_cache_attempted || (m_sector_cache_lba != m_current_lba))
    {
        m_sector_cache_lba = m_current_lba;

        if (m_cdrom_media->IsPlayableAudioSector(m_current_lba))
        {
            m_sector_cache_valid = m_cdrom_media->ReadSamples(m_current_lba, 0,
                m_sector_cache, 2352 / sizeof(s16));
        }
        else
        {
            memset(m_sector_cache, 0, sizeof(m_sector_cache));
            m_sector_cache_valid = true;
            m_cdrom_media->SetCurrentSector(m_current_lba);
        }

        m_sector_cache_attempted = true;
    }

    if (m_sector_cache_valid)
    {
        u32 sample_offset = m_current_sample * 2;
        m_left_sample = m_sector_cache[sample_offset + 0];
        m_right_sample = m_sector_cache[sample_offset + 1];
    }
    else
    {
        m_cdrom_media->ReadSamples(m_current_lba, m_current_sample * 4, buffer, 2);
        m_left_sample = buffer[0];
        m_right_sample = buffer[1];
    }

    if (m_cdrom->IsFaderEnabled(false))
    {
        double fader_value = m_cdrom->GetFaderValue();
        m_left_sample = (s16)(m_left_sample * fader_value);
        m_right_sample = (s16)(m_right_sample * fader_value);
    }

    m_current_sample++;

    if (m_current_sample == (2352 / 4))
    {
        m_current_sample = 0;
        m_current_lba++;

        if (m_current_lba > m_stop_lba)
        {
            if (m_current_lba >= m_cdrom_media->GetSectorCount())
                m_current_lba = m_cdrom_media->GetSectorCount() - 1;

            switch (m_stop_event)
            {
                case CD_AUDIO_STOP_EVENT_STOP:
                    m_current_state = CD_AUDIO_STATE_STOPPED;
                    m_cdrom_pickup->Hold(m_current_lba);
                    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_BOUNDARY, m_stop_lba, m_current_lba);
                    break;
                case CD_AUDIO_STOP_EVENT_LOOP:
                    m_current_lba = m_start_lba;
                    m_seek_cycles = (s32)m_cdrom_pickup->SeekAudio(m_start_lba, false);
                    m_scsi_controller->NotifyAudioLoop();
                    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_BOUNDARY, m_stop_lba, m_current_lba);
                    break;
                case CD_AUDIO_STOP_EVENT_IRQ:
                    m_current_state = CD_AUDIO_STATE_STOPPED;
                    m_cdrom_pickup->Hold(m_current_lba);
                    TraceCdRomAudioEvent(TRACE_CDROM_AUDIO_BOUNDARY, m_stop_lba, m_current_lba);
                    m_scsi_controller->NotifyAudioEnd();
                    break;
                default:
                    Error("Unknown CD audio stop event");
                    break;
            }
        }

        m_cdrom_media->SetCurrentSector(m_current_lba);
    }
}

INLINE void CdRomAudio::TraceCdRomAudioEvent(u8 event, u32 lba, u32 param)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_CDROM, event))
        LogCdRomAudioEvent(event, lba, param);
}

INLINE s16 CdRomAudio::GetLeftSample()
{
    return m_left_sample;
}

INLINE s16 CdRomAudio::GetRightSample()
{
    return m_right_sample;
}

#endif /* CDROM_AUDIO_INLINE_H */
