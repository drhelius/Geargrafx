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

#ifndef SCSI_CONTROLLER_H
#define SCSI_CONTROLLER_H

#include <vector>
#include "common.h"

//#define SCSI_DEBUG(...) { }
#define SCSI_DEBUG(x, ...) Debug(x, ## __VA_ARGS__)

class CdRom;
class CdRomMedia;
class CdRomAudio;
class CdRomPickup;
class Random;
class TraceLogger;
class LaserActive;

class ScsiController
{
public:

    enum ScsiSignal
    {
        SCSI_SIGNAL_BSY = 0x80,
        SCSI_SIGNAL_SEL = 0x01,
        SCSI_SIGNAL_CD = 0x10,
        SCSI_SIGNAL_IO = 0x08,
        SCSI_SIGNAL_MSG = 0x20,
        SCSI_SIGNAL_REQ = 0x40,
        SCSI_SIGNAL_ACK = 0x02,
        SCSI_SIGNAL_ATN = 0x04,
        SCSI_SIGNAL_RST = 0x100
    };

    struct ScsiBus
    {
        u8 db;
        u16 signals;
    };

    enum ScsiPhase
    {
        SCSI_PHASE_BUS_FREE,
        SCSI_PHASE_SELECTION,
        SCSI_PHASE_MESSAGE_OUT,
        SCSI_PHASE_COMMAND,
        SCSI_PHASE_DATA_IN,
        SCSI_PHASE_DATA_OUT,
        SCSI_PHASE_MESSAGE_IN,
        SCSI_PHASE_STATUS,
        SCSI_PHASE_BUSY
    };

    enum ScsiCommand
    {
        SCSI_CMD_TEST_UNIT_READY = 0x00,
        SCSI_CMD_REQUEST_SENSE = 0x03,
        SCSI_CMD_READ = 0x08,
        SCSI_CMD_AUDIO_START_POSITION = 0xD8,
        SCSI_CMD_AUDIO_STOP_POSITION = 0xD9,
        SCSI_CMD_AUDIO_PAUSE = 0xDA,
        SCSI_CMD_READ_SUBCODE_Q = 0xDD,
        SCSI_CMD_READ_TOC = 0xDE
    };

    enum ScsiEvent
    {
        SCSI_EVENT_NONE,
        SCSI_EVENT_SET_COMMAND_PHASE,
        SCSI_EVENT_SET_REQ_SIGNAL,
        SCSI_EVENT_SET_GOOD_STATUS,
        SCSI_EVENT_SET_DATA_IN_PHASE,
        SCSI_EVENT_SET_MESSAGE_IN_PHASE,
        SCSI_EVENT_SET_BUS_FREE_PHASE,
        SCSI_EVENT_SET_RESPONSE_REQ_SIGNAL
    };

    enum ScsiStatus
    {
        SCSI_STATUS_GOOD = 0x00,
        SCSI_STATUS_CHECK_CONDITION = 0x02,
        SCSI_STATUS_CONDITION_MET = 0x04,
        SCSI_STATUS_BUSY = 0x08,
        SCSI_STATUS_INTERMEDIATE = 0x10,
        SCSI_STATUS_INTERMEDIATE_CONDITION_MET = 0x14,
        SCSI_STATUS_RESERVATION_CONFLICT = 0x18,
        SCSI_STATUS_COMMAND_TERMINATED = 0x22,
        SCSI_STATUS_QUEUE_FULL = 0x28
    };

    enum ScsiAudioWait
    {
        SCSI_AUDIO_WAIT_NONE,
        SCSI_AUDIO_WAIT_SEEK,
        SCSI_AUDIO_WAIT_LOOP
    };

    enum ScsiSense
    {
        SCSI_SENSE_NONE = 0x0000,
        SCSI_SENSE_NO_DISC = 0x020B,
        SCSI_SENSE_READ_ERROR = 0x0311,
        SCSI_SENSE_INVALID_COMMAND = 0x0520,
        SCSI_SENSE_INVALID_ADDRESS = 0x0521,
        SCSI_SENSE_COMMAND_SEQUENCE = 0x052C
    };

    struct Scsi_State
    {
        u8* DB;
        u16* SIGNALS;
        ScsiPhase* PHASE;
        ScsiEvent* NEXT_EVENT;
        s32* NEXT_EVENT_CYCLES;
        s32* NEXT_LOAD_CYCLES;
        u32* LOAD_SECTOR;
        u32* LOAD_SECTOR_COUNT;
    };

public:
    ScsiController(CdRomMedia* cdrom_media, CdRomAudio* cdrom_audio, CdRomPickup* cdrom_pickup, Random* random, LaserActive* laseractive);
    ~ScsiController();
    void Init(CdRom* cdrom);
    void Reset(bool keep_rst_signal = false);
    void Clock(u32 cycles);
    u8 ReadData();
    void WriteData(u8 value);
    u8 GetStatus();
    void SetSignal(u16 signals);
    void ClearSignal(u16 signals);
    bool IsSignalSet(ScsiSignal signal);
    void AutoAck();
    u8 TransferData();
    void StartSelection();
    void StartStatus(ScsiStatus status, u8 length = 1);
    void StartStatus(ScsiStatus status, u8 length, u8 data);
    void StartCheckCondition(ScsiSense sense);
    void AudioSeekCompleted();
    void NotifyAudioEnd();
    void NotifyAudioLoop();
    void LoadOldAudioState(bool seeking, bool loop);
    bool IsDataReady();
    bool IsBusy();
    u32 GetAccessCount();
    Scsi_State* GetState();
    void SetTraceLogger(TraceLogger* trace_logger);
    void SetResetValue(int value);
    void SetReadSpeed(int speed);
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version = GG_SAVESTATE_VERSION);

private:
    void SetPhase(ScsiPhase phase);
    void NextEvent(ScsiEvent event, u32 cycles);
    void RunEvent();
    void UpdateScsi();
    void UpdateEvents(u32 cycles);
    void UpdateSectorLoading(u32 cycles);
    void UpdateAutoAck(u32 cycles);
    void UpdateIRQs();
    void UpdateCommandPhase();
    void UpdateDataInPhase();
    void UpdateStatusPhase();
    void UpdateMessageInPhase();
    void ExecuteCommand();
    void CommandTestUnitReady();
    void CommandRequestSense();
    void CommandRead();
    void CommandAudioStartPosition();
    void CommandAudioStopPosition();
    void CommandAudioPause();
    void CommandReadSubcodeQ();
    void CommandReadTOC();
    u8 CommandLength(ScsiCommand command);
    u32 ReadCycles(u32 cycles);
    u32 BusCycles(u32 cycles, u32 laseractive_cycles);
    bool IsReading();
    void CheckSectorByte();
    void LoadSector();
    bool AudioLBA(u32* lba);
    void TraceScsiEvent(u8 event, u8 command = 0, u8 phase = 0, u8 status = 0,
        u32 param = 0, const u8* data = NULL, u8 size = 0);
    void LogScsiEvent(u8 event, u8 command, u8 phase, u8 status,
        u32 param, const u8* data, u8 size);
    void TraceScsiProblemEvent(u8 event, u8 problem, u8 command = 0, u32 param = 0,
        u32 extra = 0);
    void LogScsiProblemEvent(u8 event, u8 problem, u8 command, u32 param, u32 extra);

private:
    Scsi_State m_state;
    CdRom* m_cdrom;
    CdRomMedia* m_cdrom_media;
    CdRomAudio* m_cdrom_audio;
    CdRomPickup* m_cdrom_pickup;
    Random* m_random;
    TraceLogger* m_trace_logger;
    ScsiBus m_bus;
    ScsiPhase m_phase;
    ScsiEvent m_next_event;
    s32 m_next_event_cycles;
    s32 m_next_load_cycles;
    u32 m_load_sector;
    u32 m_load_sector_count;
    s32 m_auto_ack_cycles;
    u8 m_audio_wait;
    u64 m_sector_start_clock;
    bool m_sector_late;
    int m_reset_value;
    u32 m_initial_read_phase_cycles;
    u16 m_sense;
    u32 m_read_speed;
    u32 m_access_count;
    std::vector<u8> m_command_buffer;
    std::vector<u8> m_data_buffer;
    u32 m_data_buffer_offset;
    bool m_bus_changed;
    u16 m_previous_signals;
    u8 m_data_bus_latch;
    LaserActive* m_laseractive;
};

static const char* const k_scsi_phase_names[] = {
    "BUS FREE",
    "SELECTION",
    "MESSAGE OUT",
    "COMMAND",
    "DATA IN",
    "DATA OUT",
    "MESSAGE IN",
    "STATUS",
    "BUSY"
};

static const char* const k_scsi_event_names[] = {
    "NONE",
    "SET COMMAND PHASE",
    "SET REQ SIGNAL",
    "SET GOOD STATUS",
    "SET DATA IN PHASE",
    "SET MESSAGE IN PHASE",
    "SET BUS FREE PHASE"
};

#include "scsi_controller_inline.h"

#endif /* SCSI_CONTROLLER_H */
