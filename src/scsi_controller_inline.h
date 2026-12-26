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

#ifndef SCSI_CONTROLLER_INLINE_H
#define SCSI_CONTROLLER_INLINE_H

#include "scsi_controller.h"
#include "cdrom.h"
#include "cdrom_common.h"
#include "huc6280.h"
#include "trace_logger.h"
#include "laseractive.h"

INLINE void ScsiController::TraceScsiEvent(u8 event, u8 command, u8 phase, u8 status,
    u32 param, const u8* data, u8 size)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SCSI, event))
        LogScsiEvent(event, command, phase, status, param, data, size);
}

INLINE void ScsiController::TraceScsiProblemEvent(u8 event, u8 problem, u8 command, u32 param,
    u32 extra)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SCSI, event))
        LogScsiProblemEvent(event, problem, command, param, extra);
}

INLINE void ScsiController::Clock(u32 cycles)
{
    if (m_next_event == SCSI_EVENT_NONE && m_next_load_cycles <= 0 && !m_bus_changed && m_auto_ack_cycles <= 0)
        return;

    UpdateEvents(cycles);
    UpdateSectorLoading(cycles);
    UpdateScsi();
    UpdateAutoAck(cycles);
}

INLINE void ScsiController::UpdateEvents(u32 cycles)
{
    if (m_next_event != SCSI_EVENT_NONE)
    {
        m_next_event_cycles -= cycles;
        if (m_next_event_cycles <= 0)
        {
            RunEvent();
        }
    }
}

INLINE void ScsiController::UpdateSectorLoading(u32 cycles)
{
    if (m_next_load_cycles > 0)
    {
        m_next_load_cycles -= cycles;
        if (m_next_load_cycles <= 0)
            LoadSector();
    }
}

INLINE void ScsiController::UpdateAutoAck(u32 cycles)
{
    if (m_auto_ack_cycles > 0)
    {
        m_auto_ack_cycles -= cycles;
        if (m_auto_ack_cycles <= 0)
        {
            m_auto_ack_cycles = 0;
            ClearSignal(SCSI_SIGNAL_ACK);
        }
    }
}

INLINE void ScsiController::UpdateIRQs()
{
    if(IsSignalSet(SCSI_SIGNAL_BSY) && IsSignalSet(SCSI_SIGNAL_IO) && IsSignalSet(SCSI_SIGNAL_REQ))
    {
        bool cd = IsSignalSet(SCSI_SIGNAL_CD);
        m_cdrom->SetIRQ(cd ? CDROM_IRQ_STATUS_AND_MSG_IN : CDROM_IRQ_DATA_IN);
        m_cdrom->ClearIRQ(cd ? CDROM_IRQ_DATA_IN : CDROM_IRQ_STATUS_AND_MSG_IN);
    }
    else
        m_cdrom->ClearIRQ(CDROM_IRQ_STATUS_AND_MSG_IN | CDROM_IRQ_DATA_IN);
}

INLINE u8 ScsiController::ReadData()
{
    if (m_phase == SCSI_PHASE_DATA_IN || m_phase == SCSI_PHASE_STATUS || m_phase == SCSI_PHASE_MESSAGE_IN)
        return m_bus.db;
    else
        return m_data_bus_latch;
}

INLINE void ScsiController::WriteData(u8 value)
{
    //Debug("SCSI Write data: %02X", value);
    m_data_bus_latch = value;
}

INLINE u8 ScsiController::GetStatus()
{
    return (m_bus.signals & 0xF8);
}

INLINE void ScsiController::SetSignal(u16 signals)
{
    m_previous_signals = m_bus.signals;
    m_bus.signals |= signals;

    if (m_previous_signals != m_bus.signals)
    {
        m_bus_changed = true;
        m_previous_signals =  m_bus.signals;
    }
}

INLINE void ScsiController::ClearSignal(u16 signals)
{
    m_previous_signals = m_bus.signals;
    m_bus.signals &= ~signals;

    if (m_previous_signals != m_bus.signals)
    {
        m_bus_changed = true;
        m_previous_signals =  m_bus.signals;
    }
}

INLINE bool ScsiController::IsSignalSet(ScsiSignal signal)
{
    return (m_bus.signals & signal) != 0;
}

INLINE void ScsiController::NextEvent(ScsiEvent event, u32 cycles)
{
    bool selection = (m_next_event == SCSI_EVENT_SET_COMMAND_PHASE) && !m_laseractive->IsActive();

    if (selection && (event != SCSI_EVENT_NONE) && (event != SCSI_EVENT_SET_COMMAND_PHASE))
        return;

    m_next_event = event;
    m_next_event_cycles = cycles;
}

INLINE void ScsiController::RunEvent()
{
    switch (m_next_event)
    {
        case SCSI_EVENT_SET_COMMAND_PHASE:
            if ((m_phase == SCSI_PHASE_COMMAND) && !m_laseractive->IsActive())
                m_phase = SCSI_PHASE_BUS_FREE;
            SetPhase(SCSI_PHASE_COMMAND);
            break;
        case SCSI_EVENT_SET_REQ_SIGNAL:
            SetSignal(SCSI_SIGNAL_REQ);
            break;
        case SCSI_EVENT_SET_GOOD_STATUS:
            StartStatus(SCSI_STATUS_GOOD);
            break;
        case SCSI_EVENT_SET_DATA_IN_PHASE:
            SetPhase(SCSI_PHASE_DATA_IN);
            break;
        case SCSI_EVENT_SET_MESSAGE_IN_PHASE:
            m_bus.db = 0;
            SetPhase(SCSI_PHASE_MESSAGE_IN);
            break;
        case SCSI_EVENT_SET_BUS_FREE_PHASE:
            SetPhase(SCSI_PHASE_BUS_FREE);
            break;
        case SCSI_EVENT_SET_RESPONSE_REQ_SIGNAL:
            SetSignal(SCSI_SIGNAL_REQ);
            TraceScsiEvent(TRACE_SCSI_RESPONSE_BYTE, 0, (u8)m_phase, m_bus.db, m_data_buffer_offset);
            break;
        default:
            break;
    }

    NextEvent(SCSI_EVENT_NONE, 0);
}

INLINE void ScsiController::AutoAck()
{
    if (IsSignalSet(SCSI_SIGNAL_REQ) && IsSignalSet(SCSI_SIGNAL_IO) && !IsSignalSet(SCSI_SIGNAL_CD))
    {
        m_auto_ack_cycles = TimeToCycles(1);
        SetSignal(SCSI_SIGNAL_ACK);
    }
}

INLINE u8 ScsiController::TransferData()
{
    u8 value = ReadData();
    SetSignal(SCSI_SIGNAL_ACK);
    UpdateScsi();
    ClearSignal(SCSI_SIGNAL_ACK);
    UpdateScsi();
    return value;
}

INLINE bool ScsiController::IsDataReady()
{
    return ((m_data_buffer.size() > 0) && (m_data_buffer_offset < m_data_buffer.size()));
}

INLINE bool ScsiController::IsBusy()
{
    return m_load_sector_count > 0;
}

INLINE u32 ScsiController::GetAccessCount()
{
    return m_access_count;
}

INLINE u8 ScsiController::CommandLength(ScsiCommand command)
{
    switch (command)
    {
        case SCSI_CMD_TEST_UNIT_READY:
        case SCSI_CMD_READ:
        case SCSI_CMD_REQUEST_SENSE:
            return 6;
        case SCSI_CMD_AUDIO_START_POSITION:
        case SCSI_CMD_AUDIO_STOP_POSITION:
        case SCSI_CMD_AUDIO_PAUSE:
        case SCSI_CMD_READ_SUBCODE_Q:
        case SCSI_CMD_READ_TOC:
            return 10;
        default:
            return 0;
    }
}

#endif /* SCSI_CONTROLLER_INLINE_H */
