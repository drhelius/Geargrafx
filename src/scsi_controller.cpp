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

#include <assert.h>
#include <stdlib.h>
#include "scsi_controller.h"
#include "cdrom.h"
#include "cdrom_media.h"
#include "cdrom_audio.h"
#include "cdrom_pickup.h"
#include "huc6280.h"
#include "random.h"
#include "trace_logger.h"
#include "laseractive.h"

static const u32 k_scsi_command_buffer_capacity = 16;
static const u32 k_scsi_data_buffer_capacity = 2048;
static const u32 k_scsi_response_byte_cycles = 900;
static const u32 k_scsi_message_cycles = 1300;
static const u32 k_scsi_bus_free_cycles = 1750;
static const u32 k_scsi_ready_status_cycles = 4400;
static const u32 k_scsi_audio_status_cycles = 14000;
static const u32 k_scsi_read_status_cycles = 18500;
static const u32 k_scsi_sector_margin_cycles = 29200;
static const u32 k_scsi_sector_bytes = 2352;
static const u32 k_scsi_initial_read_phase_max_cycles = GG_MASTER_CLOCK_RATE / 60;
static const u32 k_scsi_laseractive_phase_cycles = 1500;
static const u32 k_scsi_laseractive_ready_cycles = 450000;
static const u8 k_scsi_command_buffer_padding[k_scsi_command_buffer_capacity] = {};
static const u8 k_scsi_data_buffer_padding[k_scsi_data_buffer_capacity] = {};

ScsiController::ScsiController(CdRomMedia* cdrom_media, CdRomAudio* cdrom_audio, CdRomPickup* cdrom_pickup, Random* random, LaserActive* laseractive)
{
    m_cdrom_media = cdrom_media;
    m_cdrom_audio = cdrom_audio;
    m_cdrom_pickup = cdrom_pickup;
    m_random = random;
    m_laseractive = laseractive;
    InitPointer(m_trace_logger);
    m_bus.db = 0;
    m_bus.signals = 0;
    m_phase = SCSI_PHASE_BUS_FREE;
    m_next_event = SCSI_EVENT_NONE;
    m_next_event_cycles = 0;
    m_next_load_cycles = 0;
    m_load_sector = 0;
    m_load_sector_count = 0;
    m_auto_ack_cycles = 0;
    m_audio_wait = SCSI_AUDIO_WAIT_NONE;
    m_sector_start_clock = 0;
    m_sector_late = false;
    m_reset_value = -1;
    m_initial_read_phase_cycles = 0;
    m_sense = SCSI_SENSE_NONE;
    m_read_speed = 1;
    m_access_count = 0;
    m_command_buffer.clear();
    m_command_buffer.reserve(k_scsi_command_buffer_capacity);
    m_data_buffer.clear();
    m_data_buffer.reserve(k_scsi_data_buffer_capacity);
    m_data_buffer_offset = 0;
    m_bus_changed = false;
    m_previous_signals = 0;
    m_data_bus_latch = 0;

    m_state.DB = &m_bus.db;
    m_state.SIGNALS = &m_bus.signals;
    m_state.PHASE = &m_phase;
    m_state.NEXT_EVENT = &m_next_event;
    m_state.NEXT_EVENT_CYCLES = &m_next_event_cycles;
    m_state.NEXT_LOAD_CYCLES = &m_next_load_cycles;
    m_state.LOAD_SECTOR = &m_load_sector;
    m_state.LOAD_SECTOR_COUNT = &m_load_sector_count;
}

ScsiController::~ScsiController()
{
}

void ScsiController::Init(CdRom* cdrom)
{
    m_cdrom = cdrom;
    Reset();
}

void ScsiController::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void ScsiController::SetResetValue(int value)
{
    m_reset_value = value;
}

void ScsiController::SetReadSpeed(int speed)
{
    m_read_speed = (u32)CLAMP(speed, 1, 6);
}

void ScsiController::LogScsiEvent(u8 event, u8 command, u8 phase, u8 status,
    u32 param, const u8* data, u8 size)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_SCSI;
    e.scsi.event = event;
    e.scsi.command = command;
    e.scsi.phase = phase;
    e.scsi.status = status;
    e.scsi.param = param;
    if (event == TRACE_SCSI_RESPONSE_BYTE)
    {
        if (e.scsi.param > 0)
            e.scsi.param--;
    }
    else if (event == TRACE_SCSI_COMMAND)
    {
        if (command == SCSI_CMD_READ && m_command_buffer.size() >= 5)
            e.scsi.param = ((m_command_buffer[1] & 0x1F) << 16) |
                (m_command_buffer[2] << 8) | m_command_buffer[3];
        e.scsi.size = (u8)MIN(m_command_buffer.size(), sizeof(e.scsi.data));
        if (e.scsi.size > 0)
            memcpy(e.scsi.data, m_command_buffer.data(), e.scsi.size);
    }
    else if (event == TRACE_SCSI_RESPONSE)
    {
        if (m_command_buffer.size() > 1)
            e.scsi.param = m_command_buffer[1] << 8;
        if (m_command_buffer.size() > 2)
            e.scsi.param |= m_command_buffer[2];
        e.scsi.size = MIN(size, (u8)sizeof(e.scsi.data));
        if (e.scsi.size > 0 && IsValidPointer(data))
            memcpy(e.scsi.data, data, e.scsi.size);
    }
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(command);
    UNUSED(phase);
    UNUSED(status);
    UNUSED(param);
    UNUSED(data);
    UNUSED(size);
#endif
}

void ScsiController::LogScsiProblemEvent(u8 event, u8 problem, u8 command, u32 param, u32 extra)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_SCSI;
    e.scsi.event = event;
    e.scsi.command = command;
    e.scsi.phase = (u8)m_phase;
    e.scsi.status = problem;
    e.scsi.param = param;
    switch (problem)
    {
        case TRACE_SCSI_PROBLEM_COMMAND_OVERFLOW:
            e.scsi.command = m_command_buffer.empty() ? 0xFF : m_command_buffer[0];
            e.scsi.param = ((u32)m_command_buffer.size() << 8) | m_data_bus_latch;
            break;
        case TRACE_SCSI_PROBLEM_INVALID_READ_REQUEST:
            e.scsi.param = (extra << 24) | param;
            break;
        case TRACE_SCSI_PROBLEM_UNKNOWN_AUDIO_LBA_MODE:
            e.scsi.command = m_command_buffer.empty() ? 0 : m_command_buffer[0];
            break;
        case TRACE_SCSI_PROBLEM_CLAMPED_DATA_OFFSET:
            e.scsi.param = ((u32)m_data_buffer_offset << 16) |
                MIN((u32)m_data_buffer.size(), 0xFFFF);
            break;
        default:
            break;
    }
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(problem);
    UNUSED(command);
    UNUSED(param);
    UNUSED(extra);
#endif
}

void ScsiController::Reset(bool keep_rst_signal)
{
    m_bus.db = 0;
    if (keep_rst_signal)
        m_bus.signals &= SCSI_SIGNAL_RST;
    else    
        m_bus.signals = 0;
    m_phase = SCSI_PHASE_BUS_FREE;
    m_next_event = SCSI_EVENT_NONE;
    m_next_event_cycles = 0;
    m_next_load_cycles = 0;
    m_load_sector = 0;
    m_load_sector_count = 0;
    m_auto_ack_cycles = 0;
    m_sense = SCSI_SENSE_NONE;
    m_audio_wait = SCSI_AUDIO_WAIT_NONE;
    m_sector_start_clock = 0;
    m_sector_late = false;
    if (!keep_rst_signal)
    {
        if (m_reset_value < 0)
            m_initial_read_phase_cycles = m_random->Next(k_scsi_initial_read_phase_max_cycles + 1);
        else
            m_initial_read_phase_cycles = MIN((u32)m_reset_value, k_scsi_initial_read_phase_max_cycles);
    }
    m_command_buffer.clear();
    m_data_buffer.clear();
    m_data_buffer_offset = 0;
    m_bus_changed = false;
    m_previous_signals = m_bus.signals;
    m_data_bus_latch = 0;
    UpdateIRQs();
    m_cdrom_audio->StopAudio();
    m_cdrom_media->SetCurrentSector(0);

    if (keep_rst_signal)
    {
        u32 seek_cycles = 0;
        if (!m_laseractive->IsActive())
            m_cdrom_pickup->SeekAudio(0, &seek_cycles);
    }
    else
        m_cdrom_pickup->Reset((double)m_initial_read_phase_cycles / (double)(k_scsi_initial_read_phase_max_cycles + 1));

    Debug("SCSI Reset");
}

ScsiController::Scsi_State* ScsiController::GetState()
{
    return &m_state;
}

void ScsiController::StartSelection()
{
    SCSI_DEBUG("SCSI Start selection");

    if (m_laseractive->IsActive() ? (m_phase != SCSI_PHASE_DATA_IN) : !IsReading())
    {
        if (m_audio_wait == SCSI_AUDIO_WAIT_SEEK)
            m_audio_wait = SCSI_AUDIO_WAIT_NONE;
        NextEvent(SCSI_EVENT_SET_COMMAND_PHASE, 75000);
    }
    else
    {
        Debug("SCSI Start selection when already in data in phase");
        TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_SELECTION_DURING_DATA_IN, SCSI_CMD_READ, (u32)m_phase);

        if (m_laseractive->IsActive())
        {
            StartStatus(SCSI_STATUS_GOOD, 8);
            NextEvent(SCSI_EVENT_SET_COMMAND_PHASE, 900000);
            return;
        }

        m_load_sector_count = 0;
        m_next_load_cycles = 0;
        m_cdrom_pickup->Hold(m_load_sector);
        NextEvent(SCSI_EVENT_NONE, 0);
        StartStatus(SCSI_STATUS_GOOD);
    }
}

bool ScsiController::IsReading()
{
    if (m_load_sector_count > 0)
        return true;

    bool last_byte = (m_data_buffer_offset == k_scsi_data_buffer_capacity) && IsSignalSet(SCSI_SIGNAL_REQ);
    return (m_phase == SCSI_PHASE_DATA_IN) && ((m_data_buffer.size() == k_scsi_data_buffer_capacity) || last_byte);
}

void ScsiController::CheckSectorByte()
{
    if ((m_load_sector_count == 0) || (m_data_buffer_offset == 0) || m_sector_late)
        return;

    if ((m_read_speed > 1) || m_laseractive->IsActive())
        return;

    u32 byte_cycles = ((m_data_buffer_offset - 1) * m_cdrom_media->SectorTransferCycles()) / k_scsi_sector_bytes;
    u64 deadline = m_sector_start_clock + k_scsi_sector_margin_cycles + byte_cycles;

    if (m_cdrom->GetMasterClockCycles() > deadline)
        m_sector_late = true;
}

void ScsiController::StartStatus(ScsiStatus status, u8 length)
{
    StartStatus(status, length, (u8)status);
}

void ScsiController::StartStatus(ScsiStatus status, u8 length, u8 data)
{
    SCSI_DEBUG("SCSI Start status %02X", status);
    TraceScsiEvent(TRACE_SCSI_STATUS, 0, (u8)m_phase, (u8)status, length);
    m_data_buffer.assign(length, (u8)status);
    m_data_buffer_offset = 0;
    m_bus.db = data;
    SetPhase(SCSI_PHASE_STATUS);
}

void ScsiController::StartCheckCondition(ScsiSense sense)
{
    m_sense = sense;
    StartStatus(SCSI_STATUS_CHECK_CONDITION);
}

void ScsiController::AudioSeekCompleted()
{
    if (m_laseractive->IsActive() ? (m_phase != SCSI_PHASE_BUSY) : (m_audio_wait != SCSI_AUDIO_WAIT_SEEK))
        return;

    m_audio_wait = SCSI_AUDIO_WAIT_NONE;
    StartStatus(SCSI_STATUS_GOOD);
}

void ScsiController::NotifyAudioEnd()
{
    if ((m_next_event == SCSI_EVENT_SET_COMMAND_PHASE) || (m_phase == SCSI_PHASE_STATUS) || (m_phase == SCSI_PHASE_MESSAGE_IN))
        return;

    bool pending = (m_phase == SCSI_PHASE_DATA_IN) && IsSignalSet(SCSI_SIGNAL_REQ);

    NextEvent(SCSI_EVENT_NONE, 0);
    m_command_buffer.clear();
    StartStatus(SCSI_STATUS_GOOD, pending ? 2 : 1, pending ? m_bus.db : 0x00);
}

void ScsiController::NotifyAudioLoop()
{
    if ((m_audio_wait != SCSI_AUDIO_WAIT_LOOP) || (m_next_event == SCSI_EVENT_SET_COMMAND_PHASE))
        return;

    m_bus.db = 0;
    SetPhase(SCSI_PHASE_DATA_IN);
    ClearSignal(SCSI_SIGNAL_REQ);
    NextEvent(SCSI_EVENT_SET_RESPONSE_REQ_SIGNAL, k_scsi_message_cycles);
}

void ScsiController::SetPhase(ScsiPhase phase)
{
    SCSI_DEBUG("----------------");
    SCSI_DEBUG("SCSI Set phase %s", k_scsi_phase_names[phase]);
    SCSI_DEBUG("----------------");

    if (m_phase == phase)
        return;

    ClearSignal(SCSI_SIGNAL_BSY | SCSI_SIGNAL_REQ | SCSI_SIGNAL_CD | SCSI_SIGNAL_MSG | SCSI_SIGNAL_IO);
    m_phase = phase;
    TraceScsiEvent(TRACE_SCSI_PHASE_CHANGE, 0, (u8)m_phase, 0, 0);

    switch (m_phase)
    {
        case SCSI_PHASE_BUS_FREE:
            break;
        case SCSI_PHASE_COMMAND:
            m_next_load_cycles = 0;
            m_load_sector_count = 0;
            if (m_audio_wait == SCSI_AUDIO_WAIT_LOOP)
                m_cdrom_audio->CancelLoop();
            m_audio_wait = SCSI_AUDIO_WAIT_NONE;
            m_command_buffer.clear();
            m_data_buffer.clear();
            SetSignal(SCSI_SIGNAL_BSY | SCSI_SIGNAL_CD | SCSI_SIGNAL_REQ);
            break;
        case SCSI_PHASE_DATA_IN:
            SetSignal(SCSI_SIGNAL_BSY | SCSI_SIGNAL_IO);
            break;
        case SCSI_PHASE_MESSAGE_IN:
            SetSignal(SCSI_SIGNAL_BSY | SCSI_SIGNAL_CD | SCSI_SIGNAL_IO | SCSI_SIGNAL_MSG | SCSI_SIGNAL_REQ);
            TraceScsiEvent(TRACE_SCSI_RESPONSE_BYTE, 0, (u8)m_phase, m_bus.db, 0);
            break;
        case SCSI_PHASE_STATUS:
            SetSignal(SCSI_SIGNAL_BSY | SCSI_SIGNAL_CD | SCSI_SIGNAL_IO | SCSI_SIGNAL_REQ);
            TraceScsiEvent(TRACE_SCSI_RESPONSE_BYTE, 0, (u8)m_phase, m_bus.db, 0);
            break;
        case SCSI_PHASE_BUSY:
            SetSignal(SCSI_SIGNAL_BSY);
            break;
        default:
            break;
    }

}

void ScsiController::UpdateScsi()
{
    if (!m_bus_changed)
        return;

    m_bus_changed = false;

    if(IsSignalSet(SCSI_SIGNAL_RST))
    {
        Reset(true);
        return;
    }

    do
    {
        m_bus_changed = false;
        switch (m_phase)
        {
            case SCSI_PHASE_COMMAND:
                UpdateCommandPhase();
                break;
            case SCSI_PHASE_DATA_IN:
                UpdateDataInPhase();
                break;
            case SCSI_PHASE_STATUS:
                UpdateStatusPhase();
                break;
            case SCSI_PHASE_MESSAGE_IN:
                UpdateMessageInPhase();
                break;
            default:
                break;
        }
    }
    while (m_bus_changed);

    UpdateIRQs();
}

void ScsiController::UpdateCommandPhase()
{
    if (IsSignalSet(SCSI_SIGNAL_REQ) && IsSignalSet(SCSI_SIGNAL_ACK))
    {
        ClearSignal(SCSI_SIGNAL_REQ);

        if (m_command_buffer.size() < k_scsi_command_buffer_capacity)
        {
            m_command_buffer.push_back(m_data_bus_latch);
        }
        else
        {
            Debug("SCSI Command buffer overflow %d", (int)m_command_buffer.size());
            TraceScsiProblemEvent(TRACE_SCSI_ERROR, TRACE_SCSI_PROBLEM_COMMAND_OVERFLOW);
            StartStatus(SCSI_STATUS_GOOD);
            m_command_buffer.clear();
        }
    }
    else if (!IsSignalSet(SCSI_SIGNAL_REQ) && !IsSignalSet(SCSI_SIGNAL_ACK) && m_command_buffer.size() > 0)
    {
        u8 opcode = m_command_buffer[0];
        u8 length = CommandLength((ScsiCommand)opcode);

        if (length == 0)
        {
            Debug("SCSI Unknown command %02X", opcode);
            TraceScsiProblemEvent(TRACE_SCSI_ERROR, TRACE_SCSI_PROBLEM_UNKNOWN_COMMAND, opcode, 0);
            StartCheckCondition(SCSI_SENSE_INVALID_COMMAND);
            m_command_buffer.clear();
        }
        else if (m_command_buffer.size() >= length)
        {
            for (size_t i = 0; i < length; i++)
                SCSI_DEBUG("  Command byte %02X", m_command_buffer[i]);
            ExecuteCommand();
            m_command_buffer.clear();
        }
        else
            NextEvent(SCSI_EVENT_SET_REQ_SIGNAL, 3000);
    }
}

void ScsiController::UpdateDataInPhase()
{
    if (IsSignalSet(SCSI_SIGNAL_REQ) && IsSignalSet(SCSI_SIGNAL_ACK))
    {
        ClearSignal(SCSI_SIGNAL_REQ);
        CheckSectorByte();
    }
    else if (!IsSignalSet(SCSI_SIGNAL_REQ) && !IsSignalSet(SCSI_SIGNAL_ACK))
    {
        if (m_data_buffer.size() > 0)
        {
            bool short_response = m_data_buffer.size() < k_scsi_data_buffer_capacity;
            assert(m_data_buffer_offset < m_data_buffer.size());
            m_bus.db = m_data_buffer[m_data_buffer_offset];
            m_data_buffer_offset++;
            if (m_data_buffer_offset == m_data_buffer.size())
            {
                SCSI_DEBUG("SCSI Data in phase completed %02X, %d", m_bus.signals, m_data_buffer_offset);
                m_data_buffer.clear();
            }
            if (short_response)
            {
                if (m_data_buffer_offset > 1)
                    NextEvent(SCSI_EVENT_SET_RESPONSE_REQ_SIGNAL, k_scsi_response_byte_cycles);
                else
                {
                    SetSignal(SCSI_SIGNAL_REQ);
                    TraceScsiEvent(TRACE_SCSI_RESPONSE_BYTE, 0, (u8)m_phase, m_bus.db, m_data_buffer_offset);
                }
            }
            else
                SetSignal(SCSI_SIGNAL_REQ);
        }
        else
        {
            if ((m_load_sector_count == 0) && (m_audio_wait != SCSI_AUDIO_WAIT_LOOP))
            {
                SCSI_DEBUG("SCSI Data in phase completed %02X, %d. No more sectors.", m_bus.signals, m_data_buffer_offset);
                bool short_response = m_data_buffer_offset < k_scsi_data_buffer_capacity;
                NextEvent(SCSI_EVENT_SET_GOOD_STATUS, short_response ? 3000 : BusCycles(k_scsi_read_status_cycles, 3000));
            }
        }
    }
}

void ScsiController::UpdateStatusPhase()
{
    if (IsSignalSet(SCSI_SIGNAL_REQ) && IsSignalSet(SCSI_SIGNAL_ACK))
        ClearSignal(SCSI_SIGNAL_REQ);
    else if (!IsSignalSet(SCSI_SIGNAL_REQ) && !IsSignalSet(SCSI_SIGNAL_ACK))
    {
        if (m_data_buffer.size() > 0)
        {
            assert(m_data_buffer_offset < m_data_buffer.size());
            m_bus.db = m_data_buffer[m_data_buffer_offset];
            m_data_buffer_offset++;
            if (m_data_buffer_offset == m_data_buffer.size())
            {
                SCSI_DEBUG("SCSI Status phase completed");
                m_data_buffer.clear();
                NextEvent(SCSI_EVENT_SET_MESSAGE_IN_PHASE, BusCycles(k_scsi_message_cycles, k_scsi_laseractive_phase_cycles));
            }
            else
                NextEvent(SCSI_EVENT_SET_RESPONSE_REQ_SIGNAL, BusCycles(k_scsi_message_cycles, k_scsi_laseractive_phase_cycles));
        }
    }
}

void ScsiController::UpdateMessageInPhase()
{
    if (IsSignalSet(SCSI_SIGNAL_REQ) && IsSignalSet(SCSI_SIGNAL_ACK))
        ClearSignal(SCSI_SIGNAL_REQ);
    else if (!IsSignalSet(SCSI_SIGNAL_REQ) && !IsSignalSet(SCSI_SIGNAL_ACK))
    {
        SCSI_DEBUG("SCSI Message in phase completed");
        NextEvent(SCSI_EVENT_SET_BUS_FREE_PHASE, BusCycles(k_scsi_bus_free_cycles, k_scsi_laseractive_phase_cycles));
    }
}

void ScsiController::ExecuteCommand()
{
    ScsiCommand command = (ScsiCommand)m_command_buffer[0];
    TraceScsiEvent(TRACE_SCSI_COMMAND, m_command_buffer[0], (u8)m_phase);

    if (command != SCSI_CMD_REQUEST_SENSE)
        m_sense = SCSI_SENSE_NONE;

    switch(command)
    {
        case SCSI_CMD_TEST_UNIT_READY:
            CommandTestUnitReady();
            break;
        case SCSI_CMD_REQUEST_SENSE:
            CommandRequestSense();
            break;
        case SCSI_CMD_READ:
            CommandRead();
            break;
        case SCSI_CMD_AUDIO_START_POSITION:
            CommandAudioStartPosition();
            break;
        case SCSI_CMD_AUDIO_STOP_POSITION:
            CommandAudioStopPosition();
            break;
        case SCSI_CMD_AUDIO_PAUSE:
            CommandAudioPause();
            break;
        case SCSI_CMD_READ_SUBCODE_Q:
            CommandReadSubcodeQ();
            break;
        case SCSI_CMD_READ_TOC:
            CommandReadTOC();
            break;
        default:
            Debug("SCSI Trying to execute unknown command %02X", command);
            break;
    }
}

void ScsiController::CommandTestUnitReady()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Test Unit Ready");
    SCSI_DEBUG("******");

    if (!m_cdrom_media->IsReady() && !m_laseractive->IsActive())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    NextEvent(SCSI_EVENT_SET_GOOD_STATUS, BusCycles(k_scsi_ready_status_cycles, k_scsi_laseractive_ready_cycles));
}

void ScsiController::CommandRequestSense()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Request Sense");
    SCSI_DEBUG("******");

    const int buffer_size = 10;
    u8 buffer[buffer_size] = { 0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00 };
    u8 length = m_command_buffer[4];

    if (length == 0)
        length = 4;
    if (length > buffer_size)
        length = buffer_size;

    buffer[2] = (u8)(m_sense >> 8);
    buffer[9] = (u8)(m_sense & 0xFF);
    m_sense = SCSI_SENSE_NONE;

    m_data_buffer.assign(buffer, buffer + length);
    m_data_buffer_offset = 0;
    TraceScsiEvent(TRACE_SCSI_RESPONSE, SCSI_CMD_REQUEST_SENSE, (u8)m_phase, 0, 0, buffer, length);

    NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, 3000);
}

void ScsiController::CommandRead()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Read");
    SCSI_DEBUG("******");

    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    u32 lba = ((m_command_buffer[1] & 0x1F) << 16) | (m_command_buffer[2] << 8) | m_command_buffer[3];
    u16 count = m_command_buffer[4];
    if (count == 0)
        count = 256;

    if (lba >= m_cdrom_media->GetSectorCount())
    {
        Debug("SCSI CMD Read: Invalid sector");
        TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_INVALID_READ_REQUEST, SCSI_CMD_READ, lba, count);
        StartCheckCondition(SCSI_SENSE_INVALID_ADDRESS);
        return;
    }

    if (m_laseractive->IsActive())
    {
        m_next_load_cycles = m_laseractive->NotifyScsiReadStart(lba) + m_initial_read_phase_cycles + m_cdrom_media->SectorTransferCycles();
        SetPhase(SCSI_PHASE_DATA_IN);
    }
    else
    {
        u32 acquired_cycles = 0;
        m_next_load_cycles = ReadCycles(m_cdrom_pickup->SeekData(lba, &acquired_cycles));
        SetPhase(SCSI_PHASE_BUSY);
        NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, ReadCycles(acquired_cycles));
    }

    m_initial_read_phase_cycles = 0;
    m_sector_late = false;
    m_load_sector = lba;
    m_load_sector_count = count;
    m_access_count++;

    SCSI_DEBUG("SCSI CMD Read: target lba %d, count %d, cycles %d", lba, count, m_next_load_cycles);

    m_cdrom_audio->SetIdle();
}

void ScsiController::CommandAudioStartPosition()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Audio Start Position");
    SCSI_DEBUG("******");

    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    u32 start_lba = 0;
    if (!AudioLBA(&start_lba) || (start_lba >= m_cdrom_media->GetSectorCount()))
    {
        Debug("SCSI CMD Audio Start Position: Invalid start LBA %d", start_lba);
        TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_INVALID_AUDIO_START_LBA,
                     SCSI_CMD_AUDIO_START_POSITION, start_lba);
        StartCheckCondition(SCSI_SENSE_INVALID_ADDRESS);
        return;
    }

    u8 mode = m_command_buffer[1];

    SCSI_DEBUG("SCSI CMD Audio Start Position: start LBA %d, mode %02X", start_lba, mode);

    m_cdrom_audio->StartAudio(start_lba, mode == 0);

    if ((mode == 0) && !m_cdrom_audio->IsSeeking())
        StartStatus(SCSI_STATUS_GOOD);
    else
    {
        SetPhase(SCSI_PHASE_BUSY);
        m_audio_wait = SCSI_AUDIO_WAIT_SEEK;
    }
}

void ScsiController::CommandAudioStopPosition()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Audio Stop Position");
    SCSI_DEBUG("******");

    u32 stop_lba = 0;
    AudioLBA(&stop_lba);
    u8 mode = m_command_buffer[1];

    SCSI_DEBUG("SCSI CMD Audio Stop Position: stop LBA %d, mode %02X", stop_lba, mode);

    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    CdRomAudio::CdAudioState audio_state = m_cdrom_audio->GetCurrentState();

    if (!m_laseractive->IsActive() && (audio_state != CdRomAudio::CD_AUDIO_STATE_PLAYING) &&
        (audio_state != CdRomAudio::CD_AUDIO_STATE_PAUSED))
    {
        StartCheckCondition(SCSI_SENSE_COMMAND_SEQUENCE);
        return;
    }

    switch (mode)
    {
        case 0:
            m_cdrom_audio->StopAudio();
            if (!m_laseractive->IsActive())
                m_cdrom_pickup->Hold(m_cdrom_media->GetCurrentSector());
            break;
        case 1:
            m_cdrom_audio->SetStopLBA(stop_lba, CdRomAudio::CD_AUDIO_STOP_EVENT_LOOP);
            break;
        case 2:
            m_cdrom_audio->SetStopLBA(stop_lba, CdRomAudio::CD_AUDIO_STOP_EVENT_IRQ);
            break;
        case 3:
            m_cdrom_audio->SetStopLBA(stop_lba, CdRomAudio::CD_AUDIO_STOP_EVENT_STOP);
            break;
        default:
            Debug("SCSI CMD Audio Stop Position: Unknown mode %02X", m_command_buffer[1]);
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_UNKNOWN_AUDIO_STOP_MODE,
                         SCSI_CMD_AUDIO_STOP_POSITION, m_command_buffer[1]);
            break;
    }

    if (m_laseractive->IsActive() && (mode != 1) && (mode != 2))
    {
        StartStatus(SCSI_STATUS_GOOD);
        return;
    }

    SetPhase(SCSI_PHASE_BUSY);

    if (mode == 1)
        m_audio_wait = SCSI_AUDIO_WAIT_LOOP;
    else if (mode != 2)
        NextEvent(SCSI_EVENT_SET_GOOD_STATUS, k_scsi_audio_status_cycles);
}

void ScsiController::CommandAudioPause()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Audio Pause");
    SCSI_DEBUG("******");

    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    if (!m_laseractive->IsActive() && (m_cdrom_audio->GetCurrentState() != CdRomAudio::CD_AUDIO_STATE_PLAYING))
    {
        StartCheckCondition(SCSI_SENSE_COMMAND_SEQUENCE);
        return;
    }

    m_cdrom_audio->PauseAudio();

    if (m_laseractive->IsActive())
    {
        StartStatus(SCSI_STATUS_GOOD);
        return;
    }

    SetPhase(SCSI_PHASE_BUSY);
    NextEvent(SCSI_EVENT_SET_GOOD_STATUS, k_scsi_audio_status_cycles);
}

void ScsiController::CommandReadSubcodeQ()
{
    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Read Subcode Q");
    SCSI_DEBUG("******");

    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    CdRomAudio::CdAudioState audio_state = m_cdrom_audio->GetSubcodeState();
    u32 current_lba = 0;
    u32 answer_cycles = m_cdrom_audio->ReadSubcodePosition(&current_lba);
    current_lba = MIN(current_lba, m_cdrom_media->GetSectorCount() - 1);
    s32 current_track = m_cdrom_media->FindTrackFromLBA(current_lba, true);
    bool is_data_track = current_track >= 0 ? m_cdrom_media->GetTrackType(current_track) != GG_CDROM_AUDIO_TRACK : false;
    u8 adr_control = is_data_track ? 0x41 : 0x01;
    u8 index = 1;
    u32 lba_offset = 0;

    if (current_track >= 0)
    {
        u32 track_lba = m_cdrom_media->GetFirstSectorOfTrack(current_track);
        lba_offset = (current_lba >= track_lba) ? (current_lba - track_lba) : (track_lba - current_lba);
        index = m_cdrom_media->GetTrackIndexFromLBA(current_track, current_lba);

        if (m_cdrom_media->IsPreEmphasisTrack(current_track))
            adr_control |= 0x10;
    }

    GG_CdRomMSF relative;
    GG_CdRomMSF absolute;

    LbaToMsf(lba_offset, &relative);
    LbaToMsf(current_lba + 150, &absolute);

    const int buffer_size = 10;
    u8 buffer[buffer_size] = { };

    buffer[0] = (u8)audio_state;
    buffer[1] = adr_control;
    buffer[2] = DecToBcd(current_track + 1);
    buffer[3] = DecToBcd(index);
    buffer[4] = DecToBcd(relative.minutes);
    buffer[5] = DecToBcd(relative.seconds);
    buffer[6] = DecToBcd(relative.frames);
    buffer[7] = DecToBcd(absolute.minutes);
    buffer[8] = DecToBcd(absolute.seconds);
    buffer[9] = DecToBcd(absolute.frames);

    if (m_cdrom_media->IsMmi())
    {
        s32 lba = m_laseractive->IsActive() ? m_laseractive->GetHeadLba() : (s32)current_lba;
        u8 captured_q[12];

        if (m_cdrom_media->ReadSubchannelQ(lba, captured_q))
        {
            memcpy(buffer + 1, captured_q, 6);
            memcpy(buffer + 7, captured_q + 7, 3);
        }
        else if (lba < 0)
        {
            LbaToMsf((u32)-(s64)lba, &relative);
            LbaToMsf((u32)MAX((s64)lba + 150, 0LL), &absolute);
            buffer[3] = 0;
            buffer[4] = DecToBcd(relative.minutes);
            buffer[5] = DecToBcd(relative.seconds);
            buffer[6] = DecToBcd(relative.frames);
            buffer[7] = DecToBcd(absolute.minutes);
            buffer[8] = DecToBcd(absolute.seconds);
            buffer[9] = DecToBcd(absolute.frames);
        }
    }

    m_data_buffer.assign(buffer, buffer + buffer_size);
    m_data_buffer_offset = 0;
    TraceScsiEvent(TRACE_SCSI_RESPONSE, SCSI_CMD_READ_SUBCODE_Q, (u8)m_phase, 0, 0, buffer, buffer_size);

    SCSI_DEBUG("SCSI CMD Read Subcode Q: audio state %d, track %d, relative %02X:%02X:%02X, absolute %02X:%02X:%02X",
               audio_state, current_track + 1, relative.minutes, relative.seconds, relative.frames,
               absolute.minutes, absolute.seconds, absolute.frames);

    NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, answer_cycles);
}

void ScsiController::CommandReadTOC()
{
    if (!m_cdrom_media->IsReady())
    {
        StartCheckCondition(SCSI_SENSE_NO_DISC);
        return;
    }

    SCSI_DEBUG("******");
    SCSI_DEBUG("SCSI CMD Read TOC");
    SCSI_DEBUG("******");

    const int buffer_size = 4;
    u8 mode = m_command_buffer[1];

    switch (mode)
    {
        case 0x00:
        {
            u8 buffer[buffer_size] = { 0x01, 0x00, 0x00, 0x00 };
            u8 track_count = m_cdrom_media->GetTrackCount();
            buffer[1] = DecToBcd(track_count);
            SCSI_DEBUG("Number of tracks: %d", track_count);
            m_data_buffer.assign(buffer, buffer + buffer_size);
            m_data_buffer_offset = 0;
            TraceScsiEvent(TRACE_SCSI_RESPONSE, SCSI_CMD_READ_TOC, (u8)m_phase, 0, 0, buffer, buffer_size);
            NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, 9000);
            break;
        }
        case 0x01:
        {
            u8 buffer[buffer_size] = { 0x00, 0x00, 0x00, 0x00 };
            GG_CdRomMSF length = m_cdrom_media->GetCdRomLength();
            buffer[0] = DecToBcd(length.minutes);
            buffer[1] = DecToBcd(length.seconds);
            buffer[2] = DecToBcd(length.frames);
            m_data_buffer.assign(buffer, buffer + buffer_size);
            m_data_buffer_offset = 0;
            TraceScsiEvent(TRACE_SCSI_RESPONSE, SCSI_CMD_READ_TOC, (u8)m_phase,
                0, 0, buffer, buffer_size);
            SCSI_DEBUG("Disc length: %d %02X:%02X:%02X", MsfToLba(&length), buffer[0], buffer[1], buffer[2]);
            NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, 9000);
            break;
        }
        case 0x02:
        {
            u8 track = BcdToDec(m_command_buffer[2]);

            if (!IsBcd(m_command_buffer[2]) || (track == 0) || (track > m_cdrom_media->GetTrackCount()))
            {
                StartCheckCondition(SCSI_SENSE_INVALID_ADDRESS);
                return;
            }

            u8 type = (m_cdrom_media->GetTrackType(track - 1) == GG_CDROM_AUDIO_TRACK) ? 0x00 : 0x04;
            GG_CdRomMSF start_msf = { 0, 0, 0 };
            LbaToMsf(m_cdrom_media->GetFirstSectorOfTrack(track - 1) + 150, &start_msf);

            u8 buffer[buffer_size] = { 0x00, 0x00, 0x00, 0x00 };
            buffer[0] = DecToBcd(start_msf.minutes);
            buffer[1] = DecToBcd(start_msf.seconds);
            buffer[2] = DecToBcd(start_msf.frames);
            buffer[3] = type;
            SCSI_DEBUG("Track %d start: %d %02X:%02X:%02X, type: %d", track, MsfToLba(&start_msf), buffer[0], buffer[1], buffer[2], type);
            m_data_buffer.assign(buffer, buffer + buffer_size);
            m_data_buffer_offset = 0;
            TraceScsiEvent(TRACE_SCSI_RESPONSE, SCSI_CMD_READ_TOC, (u8)m_phase, 0, 0, buffer, buffer_size);

            NextEvent(SCSI_EVENT_SET_DATA_IN_PHASE, 9000);
            break;
        }
        default:
            Debug("SCSI CMD Read TOC: Unknown mode %02X", mode);
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_UNKNOWN_TOC_MODE,
                         SCSI_CMD_READ_TOC, mode);
            StartCheckCondition(SCSI_SENSE_INVALID_ADDRESS);
            break;
    }
}

u32 ScsiController::BusCycles(u32 cycles, u32 laseractive_cycles)
{
    return m_laseractive->IsActive() ? laseractive_cycles : cycles;
}

u32 ScsiController::ReadCycles(u32 cycles)
{
    return m_laseractive->IsActive() ? cycles : cycles / m_read_speed;
}

void ScsiController::LoadSector()
{
    bool late = !m_data_buffer.empty();

    if (!m_laseractive->IsActive())
    {
        late |= (m_phase == SCSI_PHASE_DATA_IN) && IsSignalSet(SCSI_SIGNAL_REQ);
        late |= m_sector_late;
        m_sector_late = false;
    }

    if (!late)
    {
        if (m_load_sector >= m_cdrom_media->GetSectorCount())
        {
            Debug("SCSI Load sector: sector %d past end of disc", m_load_sector);
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_READ_PAST_END, SCSI_CMD_READ, m_load_sector);
            m_load_sector_count = 0;
            m_next_load_cycles = 0;
            if (!m_laseractive->IsActive())
                m_cdrom_pickup->Hold(m_load_sector);
            StartCheckCondition(SCSI_SENSE_INVALID_ADDRESS);
            return;
        }

        m_sector_start_clock = m_cdrom->GetMasterClockCycles();
        m_data_buffer.resize(k_scsi_data_buffer_capacity);
        m_data_buffer_offset = 0;
        if (!m_cdrom_media->ReadSector(m_load_sector, m_data_buffer.data()))
        {
            Debug("SCSI Load sector: failed to read sector %d", m_load_sector);
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_READ_SECTOR_FAILED, SCSI_CMD_READ, m_load_sector);
            m_data_buffer.clear();
            m_data_buffer_offset = 0;
            m_load_sector_count = 0;
            m_next_load_cycles = 0;
            if (!m_laseractive->IsActive())
                m_cdrom_pickup->Hold(m_load_sector);
            StartCheckCondition(SCSI_SENSE_READ_ERROR);
            return;
        }

    SCSI_DEBUG("SCSI Load sector %d", m_load_sector);

        m_load_sector++;
        m_load_sector &= 0x1FFFFF;
        m_load_sector_count--;
        m_access_count++;

        s32 transfer_cycles = (s32)ReadCycles(m_cdrom_media->SectorTransferCycles());

        if (m_laseractive->IsActive())
        {
            m_laseractive->NotifyScsiSectorRead(m_load_sector - 1, m_load_sector_count == 0);
            m_next_load_cycles = (m_load_sector_count == 0) ? 0 : transfer_cycles;
        }
        else
        {
            if (m_read_speed > 1)
                m_cdrom_pickup->FollowData(m_load_sector, 1.0);

            if (m_load_sector_count == 0)
            {
                m_next_load_cycles = 0;
                m_cdrom_pickup->Hold(m_load_sector);
            }
            else
                m_next_load_cycles += transfer_cycles;
        }

        SCSI_DEBUG("SCSI Sectors left: %d, next:%d, cycles: %d", m_load_sector_count, m_load_sector, m_next_load_cycles);

        m_bus_changed = true;
    }
    else if (m_read_speed > 1 && !m_laseractive->IsActive())
        m_next_load_cycles = 1;
    else
    {
        Debug("**** SCSI Load sector: buffer not empty *******************");
        Debug("**** Data buffer size: %d, offset: %d", m_data_buffer.size(), m_data_buffer_offset);
        TraceScsiEvent(TRACE_SCSI_SECTOR_RETRY, SCSI_CMD_READ, (u8)m_phase,
            (u8)m_load_sector_count, (m_load_sector << 11) | m_data_buffer_offset);

        if (m_laseractive->IsActive())
            m_next_load_cycles = TimeToCycles(290000);
        else
        {
            u32 acquired_cycles = 0;
            m_next_load_cycles = m_cdrom_pickup->SeekData(m_load_sector, &acquired_cycles);
            m_sector_start_clock = m_cdrom->GetMasterClockCycles() + m_next_load_cycles - m_cdrom_media->SectorTransferCycles();
        }
    }
}

void ScsiController::LoadOldAudioState(bool seeking, bool loop)
{
    if (m_laseractive->IsActive())
        return;

    if (m_load_sector_count > 0)
    {
        double sectors = (double)MAX(m_next_load_cycles, 0) / (double)m_cdrom_media->SectorTransferCycles();
        m_cdrom_pickup->FollowData(m_load_sector, sectors);
    }
    else if (m_phase == SCSI_PHASE_BUSY)
        m_audio_wait = seeking ? SCSI_AUDIO_WAIT_SEEK : (loop ? SCSI_AUDIO_WAIT_LOOP : SCSI_AUDIO_WAIT_NONE);
}

bool ScsiController::AudioLBA(u32* lba)
{
    u8 mode = m_command_buffer[9] & 0xC0;

    switch (mode)
    {
        case 0x00:
            *lba = m_command_buffer[3] << 16 | m_command_buffer[4] << 8 | m_command_buffer[5];
            return true;
        case 0x40:
        {
            GG_CdRomMSF position;
            position.minutes = BcdToDec(m_command_buffer[2]);
            position.seconds = BcdToDec(m_command_buffer[3]);
            position.frames = BcdToDec(m_command_buffer[4]);
            *lba = MsfToLba(&position) - 150;
            return true;
        }
        case 0x80:
        {
            u8 track = BcdToDec(m_command_buffer[2]);
            if (!IsBcd(m_command_buffer[2]) || (track == 0) || (track > (m_cdrom_media->GetTrackCount() + 1)))
                return false;
            *lba = m_cdrom_media->GetFirstSectorOfTrack(track - 1);
            return true;
        }
        default:
        {
            Debug("SCSI CMD Audio LBA: Unknown mode %02X", mode);
            TraceScsiProblemEvent(TRACE_SCSI_ERROR, TRACE_SCSI_PROBLEM_UNKNOWN_AUDIO_LBA_MODE,
                         0, mode);
            return false;
        }
    }
}

void ScsiController::SaveState(std::ostream& stream)
{
    using namespace std;

    stream.write(reinterpret_cast<const char*> (&m_bus.db), sizeof(m_bus.db));
    stream.write(reinterpret_cast<const char*> (&m_bus.signals), sizeof(m_bus.signals));
    stream.write(reinterpret_cast<const char*> (&m_phase), sizeof(m_phase));
    stream.write(reinterpret_cast<const char*> (&m_next_event), sizeof(m_next_event));
    stream.write(reinterpret_cast<const char*> (&m_next_event_cycles), sizeof(m_next_event_cycles));
    stream.write(reinterpret_cast<const char*> (&m_next_load_cycles), sizeof(m_next_load_cycles));
    stream.write(reinterpret_cast<const char*> (&m_load_sector), sizeof(m_load_sector));
    stream.write(reinterpret_cast<const char*> (&m_load_sector_count), sizeof(m_load_sector_count));
    stream.write(reinterpret_cast<const char*> (&m_auto_ack_cycles), sizeof(m_auto_ack_cycles));
    u32 command_buffer_size = MIN((u32)m_command_buffer.size(), k_scsi_command_buffer_capacity);
    stream.write(reinterpret_cast<const char*> (&command_buffer_size), sizeof(command_buffer_size));
    if (command_buffer_size > 0)
        stream.write(reinterpret_cast<const char*> (m_command_buffer.data()), command_buffer_size * sizeof(u8));
    if (command_buffer_size < k_scsi_command_buffer_capacity)
    {
        stream.write(reinterpret_cast<const char*> (k_scsi_command_buffer_padding),
                     (k_scsi_command_buffer_capacity - command_buffer_size) * sizeof(u8));
    }

    u32 data_buffer_size = MIN((u32)m_data_buffer.size(), k_scsi_data_buffer_capacity);
    stream.write(reinterpret_cast<const char*> (&data_buffer_size), sizeof(data_buffer_size));
    if (data_buffer_size > 0)
        stream.write(reinterpret_cast<const char*> (m_data_buffer.data()), data_buffer_size * sizeof(u8));
    if (data_buffer_size < k_scsi_data_buffer_capacity)
    {
        stream.write(reinterpret_cast<const char*> (k_scsi_data_buffer_padding),
                     (k_scsi_data_buffer_capacity - data_buffer_size) * sizeof(u8));
    }

    stream.write(reinterpret_cast<const char*> (&m_data_buffer_offset), sizeof(m_data_buffer_offset));
    stream.write(reinterpret_cast<const char*> (&m_bus_changed), sizeof(m_bus_changed));
    stream.write(reinterpret_cast<const char*> (&m_previous_signals), sizeof(m_previous_signals));
    stream.write(reinterpret_cast<const char*> (&m_data_bus_latch), sizeof(m_data_bus_latch));
    u32 current_sector = m_cdrom_media->GetCurrentSector();
    stream.write(reinterpret_cast<const char*> (&current_sector), sizeof(current_sector));
    stream.write(reinterpret_cast<const char*> (&m_initial_read_phase_cycles), sizeof(m_initial_read_phase_cycles));
    stream.write(reinterpret_cast<const char*> (&m_sense), sizeof(m_sense));
    stream.write(reinterpret_cast<const char*> (&m_audio_wait), sizeof(m_audio_wait));
    stream.write(reinterpret_cast<const char*> (&m_sector_start_clock), sizeof(m_sector_start_clock));
    stream.write(reinterpret_cast<const char*> (&m_sector_late), sizeof(m_sector_late));
}

void ScsiController::LoadState(std::istream& stream, int version)
{
    using namespace std;

    stream.read(reinterpret_cast<char*> (&m_bus.db), sizeof(m_bus.db));
    stream.read(reinterpret_cast<char*> (&m_bus.signals), sizeof(m_bus.signals));
    stream.read(reinterpret_cast<char*> (&m_phase), sizeof(m_phase));
    stream.read(reinterpret_cast<char*> (&m_next_event), sizeof(m_next_event));
    stream.read(reinterpret_cast<char*> (&m_next_event_cycles), sizeof(m_next_event_cycles));
    stream.read(reinterpret_cast<char*> (&m_next_load_cycles), sizeof(m_next_load_cycles));
    stream.read(reinterpret_cast<char*> (&m_load_sector), sizeof(m_load_sector));
    stream.read(reinterpret_cast<char*> (&m_load_sector_count), sizeof(m_load_sector_count));
    stream.read(reinterpret_cast<char*> (&m_auto_ack_cycles), sizeof(m_auto_ack_cycles));
    u32 command_buffer_size = 0;
    stream.read(reinterpret_cast<char*> (&command_buffer_size), sizeof(command_buffer_size));
    if (stream.fail())
        return;

    if (version >= 27)
    {
        u8 command_buffer[k_scsi_command_buffer_capacity] = {};
        stream.read(reinterpret_cast<char*> (command_buffer), sizeof(command_buffer));
        if (stream.fail())
            return;

        if (command_buffer_size > k_scsi_command_buffer_capacity)
        {
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_CLAMPED_COMMAND_SIZE,
                         0, command_buffer_size);
        }

        command_buffer_size = MIN(command_buffer_size, k_scsi_command_buffer_capacity);
        m_command_buffer.assign(command_buffer, command_buffer + command_buffer_size);
    }
    else
    {
        if (command_buffer_size > k_scsi_command_buffer_capacity)
        {
            stream.setstate(ios::failbit);
            return;
        }

        u8 command_buffer[k_scsi_command_buffer_capacity] = {};
        stream.read(reinterpret_cast<char*>(command_buffer), command_buffer_size);
        if (stream.fail())
            return;
        m_command_buffer.assign(command_buffer, command_buffer + command_buffer_size);
    }

    u32 data_buffer_size = 0;
    stream.read(reinterpret_cast<char*> (&data_buffer_size), sizeof(data_buffer_size));
    if (stream.fail())
        return;

    if (version >= 27)
    {
        u8 data_buffer[k_scsi_data_buffer_capacity] = {};
        stream.read(reinterpret_cast<char*> (data_buffer), sizeof(data_buffer));
        if (stream.fail())
            return;

        if (data_buffer_size > k_scsi_data_buffer_capacity)
        {
            TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_CLAMPED_DATA_SIZE,
                         0, data_buffer_size);
        }

        data_buffer_size = MIN(data_buffer_size, k_scsi_data_buffer_capacity);
        m_data_buffer.assign(data_buffer, data_buffer + data_buffer_size);
    }
    else
    {
        if (data_buffer_size > k_scsi_data_buffer_capacity)
        {
            stream.setstate(ios::failbit);
            return;
        }

        u8 data_buffer[k_scsi_data_buffer_capacity] = {};
        stream.read(reinterpret_cast<char*>(data_buffer), data_buffer_size);
        if (stream.fail())
            return;
        m_data_buffer.assign(data_buffer, data_buffer + data_buffer_size);
    }

    stream.read(reinterpret_cast<char*> (&m_data_buffer_offset), sizeof(m_data_buffer_offset));
    stream.read(reinterpret_cast<char*> (&m_bus_changed), sizeof(m_bus_changed));
    stream.read(reinterpret_cast<char*> (&m_previous_signals), sizeof(m_previous_signals));
    stream.read(reinterpret_cast<char*> (&m_data_bus_latch), sizeof(m_data_bus_latch));
    u32 current_sector = 0;
    stream.read(reinterpret_cast<char*> (&current_sector), sizeof(current_sector));

    if (version >= 40)
    {
        stream.read(reinterpret_cast<char*> (&m_initial_read_phase_cycles), sizeof(m_initial_read_phase_cycles));
        m_initial_read_phase_cycles = MIN(m_initial_read_phase_cycles, k_scsi_initial_read_phase_max_cycles);
    }
    else
        m_initial_read_phase_cycles = 0;

    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_sense), sizeof(m_sense));
        stream.read(reinterpret_cast<char*> (&m_audio_wait), sizeof(m_audio_wait));
        stream.read(reinterpret_cast<char*> (&m_sector_start_clock), sizeof(m_sector_start_clock));
        stream.read(reinterpret_cast<char*> (&m_sector_late), sizeof(m_sector_late));
    }
    else
    {
        m_sense = SCSI_SENSE_NONE;
        m_audio_wait = SCSI_AUDIO_WAIT_NONE;
        m_sector_start_clock = m_cdrom->GetMasterClockCycles();
        m_sector_late = false;
    }

    if (stream.fail())
        return;

    u32 max_data_buffer_offset = m_data_buffer.empty() ?
        k_scsi_data_buffer_capacity : (u32)m_data_buffer.size() - 1;

    if (m_data_buffer_offset > max_data_buffer_offset)
    {
        TraceScsiProblemEvent(TRACE_SCSI_WARNING, TRACE_SCSI_PROBLEM_CLAMPED_DATA_OFFSET);
        m_data_buffer_offset = max_data_buffer_offset;
    }

    m_cdrom_media->SetCurrentSector(current_sector);
}
