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

#include "cdrom_physical_image.h"

#if defined(GG_ENABLE_PHYSICAL_CDROM)
#include "crc.h"

static bool raw_sector_has_mode1_sync(const u8* raw)
{
    static const u8 sync[12] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };

    for (int i = 0; i < 12; i++)
    {
        if (raw[i] != sync[i])
            return false;
    }

    return raw[15] == 1;
}

static u32 cache_block_size(bool data_block)
{
    return data_block ?
        CDROM_PHYSICAL_DATA_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK :
        CDROM_PHYSICAL_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK;
}

static bool decode_position(const u8* q, bool bcd, u8* track, u8* index, u32* lba, bool* checked)
{
    u8 data[10];
    memcpy(data, q, sizeof(data));

    if ((data[0] & 0x0F) != 1)
        return false;

    for (u32 i = 1; i < 10; i++)
    {
        if (!bcd)
            data[i] = (data[i] < 100) ? DecToBcd(data[i]) : 0xFF;

        if (!IsBcd(data[i]))
            return false;
    }

    u16 crc = (u16)((q[10] << 8) | q[11]);
    if ((crc != 0) && (crc != SubchannelQCrc(data)))
        return false;

    GG_CdRomMSF msf = { BcdToDec(data[7]), BcdToDec(data[8]), BcdToDec(data[9]) };
    u32 absolute = MsfToLba(&msf);
    if ((msf.seconds >= 60) || (msf.frames >= 75) || (absolute < 150))
        return false;

    *track = BcdToDec(data[1]);
    *index = BcdToDec(data[2]);
    *lba = absolute - 150;
    *checked = crc != 0;
    return true;
}

CdRomPhysicalImage::CdRomPhysicalImage()
{
    m_worker_running.store(false);
    m_disc_error.store(false);
    m_foreground_read_pending.store(false);
    m_last_read_lba.store(0);
    m_last_foreground_track.store(-1);
    m_read_diagnostic_count.store(0);
    ResetQueue();
    ResetCache();
}

CdRomPhysicalImage::~CdRomPhysicalImage()
{
    Reset();
}

void CdRomPhysicalImage::Reset()
{
    StopWorker();
    m_drive.Close();
    CdRomImage::Reset();
    m_disc_error.store(false);
    m_foreground_read_pending.store(false);
    m_last_read_lba.store(0);
    m_last_foreground_track.store(-1);
    m_read_diagnostic_count.store(0);
    ResetQueue();
    ResetCache();
}

bool CdRomPhysicalImage::LoadFromFile(const char* path, bool preload)
{
    return LoadFromDevice(path, preload);
}

bool CdRomPhysicalImage::LoadFromDevice(const char* device_id, bool preload)
{
    if (!IsValidPointer(device_id) || (device_id[0] == 0))
    {
        Error("Invalid physical CD-ROM device id");
        return false;
    }

    Reset();

    Log("Loading physical CD-ROM device %s", device_id);

    if (!m_drive.Open(device_id))
    {
        Error("Failed to open physical CD-ROM device %s", device_id);
        return false;
    }

    snprintf(m_file_path, sizeof(m_file_path), "physicalcd://%s", device_id);
    m_file_directory[0] = 0;
    strncpy_fit(m_file_name, device_id, sizeof(m_file_name));
    strncpy_fit(m_file_extension, "physicalcd", sizeof(m_file_extension));

    if (!ReadTOC())
    {
        Error("Failed to read physical CD-ROM TOC from %s", device_id);
        Reset();
        return false;
    }

    m_ready = true;
    CalculateCRC();

    if (HasDiscError())
    {
        Error("Physical CD-ROM read failed while loading %s", device_id);
        Reset();
        return false;
    }

    m_drive.SetSpeed(CDROM_PHYSICAL_DRIVE_MAX_SPEED_KBPS);
    ReadTrackIndexes();

    bool speed_set = m_drive.SetSpeed(CDROM_PHYSICAL_DRIVE_SPEED_KBPS);
    const char* speed_status = speed_set ? "ok" : "failed";
    Log("Physical CD-ROM drive speed request %u KB/s: %s", CDROM_PHYSICAL_DRIVE_SPEED_KBPS, speed_status);

    StartWorker();

    if (preload)
    {
        Debug("Physical CD-ROM preload requested for %s", device_id);
        PreloadDisc();
    }

    Log("Physical CD-ROM loaded from %s", device_id);

    return true;
}

bool CdRomPhysicalImage::ReadSector(u32 lba, u8* buffer)
{
    if (!m_ready || m_disc_error.load() || !IsValidPointer(buffer))
        return false;

    s32 track_index = GetTrackFromLBA(lba);
    if (track_index < 0)
        return false;

    UpdateForegroundTrack(track_index);

    Track& track = m_toc.tracks[(size_t)track_index];
    if (track.type == GG_CDROM_AUDIO_TRACK)
    {
        Error("ReadSector failed - LBA %u belongs to an audio track", lba);
        return false;
    }

    if (!ReadDataSector(lba, buffer))
    {
        Error("Physical CD-ROM data sector read failed after retries at LBA %u", lba);
        SetDiscError();
        return false;
    }

    m_last_read_lba.store(lba);

    SetCurrentSector(lba + 1);

    return true;
}

bool CdRomPhysicalImage::ReadSamples(u32 lba, u32 offset, s16* buffer, u32 count)
{
    if (!m_ready || m_disc_error.load() || !IsValidPointer(buffer))
        return false;

    if ((offset >= CDROM_PHYSICAL_SECTOR_SIZE) || ((count * sizeof(s16)) > CDROM_PHYSICAL_SECTOR_SIZE) || ((offset + (count * sizeof(s16))) > CDROM_PHYSICAL_SECTOR_SIZE))
        return false;

    s32 track_index = FindTrackFromLBA(lba, true);
    if (track_index < 0)
        return false;

    UpdateForegroundTrack(track_index);

    Track& track = m_toc.tracks[(size_t)track_index];
    if ((track.type != GG_CDROM_AUDIO_TRACK) || (lba < FirstReadableLBA(track)))
        return false;

    u32 size = count * sizeof(s16);
    if (!ReadCachedRange(lba, offset, (u8*)buffer, size))
        return false;

#if defined(GG_BIG_ENDIAN)
    u16* samples = (u16*)buffer;
    for (u32 i = 0; i < count; i++)
        samples[i] = (samples[i] >> 8) | (samples[i] << 8);
#endif

    SetCurrentSector(lba);

    return true;
}

bool CdRomPhysicalImage::PreloadDisc()
{
    if (!m_ready || m_disc_error.load())
        return false;

    ResetQueue();
    Debug("Physical CD-ROM ignoring disc preload request");
    return true;
}

bool CdRomPhysicalImage::PreloadTrack(u32 track_number, u32 lba)
{
    if (!m_ready || m_disc_error.load())
        return false;

    if (track_number >= m_toc.tracks.size())
    {
        Error("PreloadTrack failed - Track number %u out of bounds (max: %u)", track_number, (u32)m_toc.tracks.size() - 1);
        return false;
    }

    Track& track = m_toc.tracks[(size_t)track_number];
    u32 preload_blocks = (track.type == GG_CDROM_AUDIO_TRACK) ? CDROM_PHYSICAL_AUDIO_PRELOAD_BLOCKS : CDROM_PHYSICAL_PREFETCH_BLOCKS;

    ResetQueue();
    QueueReadAhead(lba, (s32)track_number, preload_blocks);
    Debug("Physical CD-ROM queueing preload for track %u at LBA %u (%u blocks)", track_number, lba, preload_blocks);
    return true;
}

bool CdRomPhysicalImage::ReadTOC()
{
    std::vector<CdRomDriveTrackInfo> drive_tracks;
    u32 lead_out_lba = 0;

    if (!m_drive.ReadTOC(drive_tracks, &lead_out_lba))
        return false;

    Debug("Physical CD-ROM image TOC conversion: tracks=%d lead_out=%u", (int)drive_tracks.size(), lead_out_lba);

    if (drive_tracks.empty())
    {
        Error("Physical CD-ROM TOC has no tracks");
        return false;
    }

    m_toc.tracks.clear();

    for (size_t i = 0; i < drive_tracks.size(); i++)
    {
        u32 next_lba = ((i + 1) < drive_tracks.size()) ? drive_tracks[i + 1].start_lba : lead_out_lba;

        if (next_lba <= drive_tracks[i].start_lba)
        {
            Error("Invalid physical CD-ROM TOC track %u: start %u, next %u", drive_tracks[i].number, drive_tracks[i].start_lba, next_lba);
            return false;
        }

        Track track;
        InitTrack(track);
        track.type = drive_tracks[i].data ? GG_CDROM_DATA_TRACK_MODE1_2352 : GG_CDROM_AUDIO_TRACK;
        track.pre_emphasis = drive_tracks[i].pre_emphasis;
        track.sector_size = CDROM_PHYSICAL_SECTOR_SIZE;
        track.start_lba = drive_tracks[i].start_lba;
        track.end_lba = next_lba - 1;
        track.sector_count = next_lba - track.start_lba;
        track.file_offset = track.start_lba * CDROM_PHYSICAL_SECTOR_SIZE;
        LbaToMsf(track.start_lba, &track.start_msf);
        LbaToMsf(track.end_lba, &track.end_msf);

        m_toc.tracks.push_back(track);
    }

    m_toc.sector_count = lead_out_lba;

    LbaToMsf(m_toc.sector_count + 150, &m_toc.total_length);

    for (size_t i = 0; i < m_toc.tracks.size(); i++)
    {
        Track& track = m_toc.tracks[i];
        Log("Physical track %2u (%s): Start LBA: %6u, End LBA: %6u, Sectors: %6u",
            (u32)(i + 1), TrackTypeName(track.type), track.start_lba, track.end_lba, track.sector_count);
    }

    Debug("Physical CD-ROM length: %02u:%02u:%02u, Total sectors: %u",
        m_toc.total_length.minutes, m_toc.total_length.seconds, m_toc.total_length.frames,
        m_toc.sector_count);

    return true;
}

void CdRomPhysicalImage::ReadTrackIndexes()
{
    PositionScan scan;
    scan.reads = 0;
    scan.failures = 0;
    scan.consecutive_failures = 0;
    scan.start = std::chrono::steady_clock::now();

    for (u32 i = 0; i < (u32)m_toc.tracks.size(); i++)
    {
        Track& track = m_toc.tracks[i];
        Position last = {};
        bool last_known = false;

        if ((i + 1) < (u32)m_toc.tracks.size())
        {
            Track& next = m_toc.tracks[i + 1];
            PositionRange range;
            last_known = ReadPregap(scan, i + 1, range);
            last = range.low;

            if (last_known && (range.high.lba < next.start_lba))
            {
                next.has_lead_in = true;
                next.lead_in_lba = range.high.lba;
                next.lead_in_stored = (track.type == GG_CDROM_AUDIO_TRACK) && (next.type == GG_CDROM_AUDIO_TRACK);
                track.end_lba = next.lead_in_lba - 1;
                track.sector_count = next.lead_in_lba - track.start_lba;
                LbaToMsf(track.end_lba, &track.end_msf);
            }
        }
        else if (track.sector_count > (CDROM_PHYSICAL_POSITION_WINDOW * 2))
        {
            Position positions[CDROM_PHYSICAL_POSITION_WINDOW];
            u32 count = ReadPositions(scan, track.end_lba - (CDROM_PHYSICAL_POSITION_WINDOW * 2), positions);

            if (count > 0)
            {
                last = positions[count - 1];
                last_known = last.track == (i + 1);
            }
        }

        if (last_known)
            ReadExtraIndexes(scan, i, last);

        if (track.has_lead_in || !track.extra_indexes.empty())
        {
            Log("Physical track %2u: Pregap: %u sectors, Indexes: %u", i + 1,
                track.has_lead_in ? track.start_lba - track.lead_in_lba : 0, (u32)track.extra_indexes.size() + 1);
        }
    }

    u32 elapsed = (u32)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - scan.start).count();
    Log("Physical CD-ROM index scan: %u reads, %u failures, %u ms", scan.reads, scan.failures, elapsed);
}

void CdRomPhysicalImage::ReadExtraIndexes(PositionScan& scan, u32 track_index, const Position& last)
{
    Track& track = m_toc.tracks[track_index];
    PositionRange range;
    range.high.lba = track.start_lba;
    range.high.track = (u8)(track_index + 1);
    range.high.index = 1;
    range.high.checked = true;

    for (u8 index = 2; index <= last.index; index++)
    {
        range.low = range.high;
        range.high = last;

        if (!FindPosition(scan, last.track, index, range) || (range.high.index != index))
            return;

        track.extra_indexes.push_back(range.high.lba);
    }
}

bool CdRomPhysicalImage::ReadPregap(PositionScan& scan, u32 track_index, PositionRange& range)
{
    const Track& previous = m_toc.tracks[track_index - 1];
    const Track& track = m_toc.tracks[track_index];
    u8 number = (u8)(track_index + 1);

    range.low.lba = previous.start_lba;
    range.low.track = (u8)track_index;
    range.low.index = 1;
    range.low.checked = true;
    range.high.lba = track.start_lba;
    range.high.track = number;
    range.high.index = 1;
    range.high.checked = true;

    if (previous.sector_count <= (CDROM_PHYSICAL_POSITION_WINDOW * 2))
        return false;

    if (!NarrowPosition(scan, track.start_lba - CDROM_PHYSICAL_POSITION_WINDOW, number, 0, range))
        return false;

    if ((range.high.lba == track.start_lba) || (range.high.track != number) || (range.high.index != 0))
    {
        range.high.lba = track.start_lba;
        return true;
    }

    static const u32 k_common_pregaps[] = { 150, 225 };
    u32 distance = CDROM_PHYSICAL_POSITION_WINDOW;

    for (u32 i = 0; (i < 2) && (range.low.lba == previous.start_lba); i++)
    {
        distance = k_common_pregaps[i];
        if ((distance + CDROM_PHYSICAL_POSITION_WINDOW) >= previous.sector_count)
            break;

        if (range.high.lba <= (track.start_lba - distance))
            continue;

        if (!NarrowPosition(scan, track.start_lba - distance, number, 0, range) ||
            !NarrowPosition(scan, track.start_lba - distance - CDROM_PHYSICAL_POSITION_WINDOW, number, 0, range))
            return false;
    }

    while ((range.low.lba == previous.start_lba) && ((distance * 2) < previous.sector_count))
    {
        distance *= 2;
        if (!NarrowPosition(scan, track.start_lba - distance, number, 0, range))
            return false;
    }

    return FindPosition(scan, number, 0, range) && (range.high.track == number) && (range.high.index == 0) &&
        (range.low.track == track_index);
}

bool CdRomPhysicalImage::FindPosition(PositionScan& scan, u8 track, u8 index, PositionRange& range)
{
    while ((range.high.lba - range.low.lba) > 1)
    {
        u32 distance = range.high.lba - range.low.lba;
        u32 middle = range.low.lba + (distance / 2);
        u32 lba = (middle > (CDROM_PHYSICAL_POSITION_WINDOW / 2)) ? middle - (CDROM_PHYSICAL_POSITION_WINDOW / 2) : 0;

        if (!NarrowPosition(scan, lba, track, index, range))
            return false;

        if ((range.high.lba - range.low.lba) == distance)
            return distance <= 3;
    }

    return true;
}

bool CdRomPhysicalImage::NarrowPosition(PositionScan& scan, u32 lba, u8 track, u8 index, PositionRange& range)
{
    Position positions[CDROM_PHYSICAL_POSITION_WINDOW];
    u32 count = ReadPositions(scan, lba, positions);

    for (u32 i = 0; i < count; i++)
    {
        const Position& position = positions[i];
        bool reached = (position.track > track) || ((position.track == track) && (position.index >= index));

        if (reached ? (position.lba <= range.low.lba) : (position.lba >= range.high.lba))
            return false;

        if (reached && (position.lba < range.high.lba))
            range.high = position;
        else if (!reached && (position.lba > range.low.lba))
            range.low = position;
    }

    return count > 0;
}

u32 CdRomPhysicalImage::ReadPositions(PositionScan& scan, u32 lba, Position* positions)
{
    std::chrono::steady_clock::duration elapsed = std::chrono::steady_clock::now() - scan.start;

    if ((scan.consecutive_failures >= CDROM_PHYSICAL_MAX_POSITION_FAILURES) || (lba >= m_toc.sector_count) ||
        (std::chrono::duration_cast<std::chrono::seconds>(elapsed).count() >= CDROM_PHYSICAL_MAX_POSITION_SECONDS))
        return 0;

    u8 buffer[CDROM_DRIVE_SUBCHANNEL_Q_SIZE * CDROM_PHYSICAL_POSITION_WINDOW] = {};
    u32 sector_count = MIN((u32)CDROM_PHYSICAL_POSITION_WINDOW, m_toc.sector_count - lba);
    u32 best_count = 0;
    scan.reads++;

    if (m_drive.ReadSubchannelQ(lba, sector_count, buffer))
    {
        for (u32 format = 0; format < 2; format++)
        {
            Position decoded[CDROM_PHYSICAL_POSITION_WINDOW];
            u32 count = DecodePositions(buffer, lba, sector_count, format == 0, decoded);

            if (count > best_count)
            {
                best_count = count;
                memcpy(positions, decoded, count * sizeof(Position));
            }
        }
    }

    if (best_count > 0)
        scan.consecutive_failures = 0;
    else
    {
        scan.failures++;
        scan.consecutive_failures++;
        Debug("Physical CD-ROM has no valid positions at LBA %u", lba);
    }

    return best_count;
}

bool CdRomPhysicalImage::IsSamePosition(const Position& a, const Position& b) const
{
    return (a.track == b.track) && (a.index == b.index);
}

u32 CdRomPhysicalImage::DecodePositions(const u8* buffer, u32 lba, u32 sector_count, bool bcd, Position* positions)
{
    Position decoded[CDROM_PHYSICAL_POSITION_WINDOW];
    u32 decoded_count = 0;

    for (u32 i = 0; i < sector_count; i++)
    {
        Position position;
        const u8* q = buffer + (i * CDROM_DRIVE_SUBCHANNEL_Q_SIZE);

        if (!decode_position(q, bcd, &position.track, &position.index, &position.lba, &position.checked))
            continue;

        if (((position.lba + CDROM_PHYSICAL_POSITION_WINDOW) < lba) || (position.lba > (lba + (CDROM_PHYSICAL_POSITION_WINDOW * 2))))
            continue;

        if ((decoded_count > 0) && (position.lba <= decoded[decoded_count - 1].lba))
            continue;

        decoded[decoded_count++] = position;
    }

    u32 count = 0;

    for (u32 i = 0; i < decoded_count; i++)
    {
        const Position& position = decoded[i];
        bool confirmed = position.checked || ((i > 0) && IsSamePosition(position, decoded[i - 1])) ||
            (((i + 1) < decoded_count) && IsSamePosition(position, decoded[i + 1]));

        if (!confirmed)
            continue;

        if ((count > 0) && ((position.track < positions[count - 1].track) ||
            ((position.track == positions[count - 1].track) && (position.index < positions[count - 1].index))))
            return 0;

        positions[count++] = position;
    }

    return count;
}

void CdRomPhysicalImage::CalculateCRC()
{
    m_crc = 0;
    u32 current_sector = m_current_sector;

    for (size_t track_index = 0; track_index < m_toc.tracks.size(); track_index++)
    {
        Track& track = m_toc.tracks[track_index];
        if (track.type == GG_CDROM_AUDIO_TRACK)
            continue;

        if (track.sector_count <= 1)
        {
            m_current_sector = current_sector;
            return;
        }

        u8 buffer[CDROM_PHYSICAL_DATA_SECTOR_SIZE];
        u32 sectors = MIN((u32)64, track.sector_count - 1);
        Debug("Physical CD-ROM CRC sampling track %u LBAs %u-%u", (u32)(track_index + 1), track.start_lba + 1, track.start_lba + sectors);

        for (u32 i = 1; i <= sectors; i++)
        {
            u32 lba = track.start_lba + i;
            if (!ReadDataSector(lba, buffer))
            {
                Error("Physical CD-ROM CRC read failed at LBA %u", lba);
                m_current_sector = current_sector;
                return;
            }

            m_crc = CalculateCRC32(m_crc, buffer, CDROM_PHYSICAL_DATA_SECTOR_SIZE);
        }

        Log("Physical CD-ROM CRC calculated from track %u: %08X", (u32)(track_index + 1), m_crc);
        m_current_sector = current_sector;
        return;
    }

    m_current_sector = current_sector;
}

bool CdRomPhysicalImage::ReadDataSector(u32 lba, u8* buffer)
{
    if ((lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    s32 track_index = GetTrackFromLBA(lba);
    if (track_index < 0)
        return false;

    Track& track = m_toc.tracks[(size_t)track_index];
    if (track.type == GG_CDROM_AUDIO_TRACK)
        return false;

    u32 block_lba = BlockStartLBAForTrack(lba, track);
    u32 sector_offset = lba - block_lba;
    u32 block_offset = sector_offset * CDROM_PHYSICAL_DATA_SECTOR_SIZE;

    if (IsBlockWithinTrack(block_lba, track))
    {
        if (!FindCacheRange(block_lba, true, block_offset, buffer, CDROM_PHYSICAL_DATA_SECTOR_SIZE))
        {
            u8 block[CDROM_PHYSICAL_DATA_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK];
            if (ReadDataBlock(block_lba, block))
            {
                StoreCacheBlock(block_lba, true, block);
                memcpy(buffer, block + block_offset, CDROM_PHYSICAL_DATA_SECTOR_SIZE);
            }
            else
            {
                if (ShouldLogReadDiagnostic())
                    Debug("Physical CD-ROM data block read fallback at LBA %u", block_lba);

                if (!ReadDataSectorUncached(lba, buffer))
                    return false;
            }
        }

        QueueReadAhead(block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK, track_index, ReadAheadBlocksForTrack(track));
        return true;
    }

    if (!ReadDataSectorUncached(lba, buffer))
        return false;

    QueueReadAhead(block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK, track_index, ReadAheadBlocksForTrack(track));
    return true;
}

bool CdRomPhysicalImage::ReadDataSectorUncached(u32 lba, u8* buffer)
{
    if ((lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    for (u32 attempt = 0; attempt < CDROM_PHYSICAL_READ_RETRIES; attempt++)
    {
        bool read = false;
        bool report_errors = (attempt + 1) >= CDROM_PHYSICAL_READ_RETRIES;
        memset(buffer, 0, CDROM_PHYSICAL_DATA_SECTOR_SIZE);

        {
            m_foreground_read_pending.store(true);
            std::unique_lock<std::mutex> lock(m_drive_mutex);
            m_foreground_read_pending.store(false);
            read = m_drive.ReadDataSector2048(lba, buffer, report_errors);
        }

        if (read)
        {
            if ((attempt > 0) && ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM recovered data sector read at LBA %u after %u retry attempts", lba, attempt);
            return true;
        }

        if ((attempt + 1) < CDROM_PHYSICAL_READ_RETRIES)
        {
            Debug("Physical CD-ROM retrying data sector read at LBA %u (attempt %u)", lba, attempt + 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(CDROM_PHYSICAL_RETRY_DELAY_MS));
        }
    }

    return false;
}

bool CdRomPhysicalImage::ReadDataBlock(u32 block_lba, u8* buffer)
{
    if ((block_lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    u32 sector_count = MIN((u32)CDROM_PHYSICAL_SECTORS_PER_BLOCK, m_toc.sector_count - block_lba);

    for (u32 attempt = 0; attempt < CDROM_PHYSICAL_READ_RETRIES; attempt++)
    {
        bool read = true;
        bool report_errors = (attempt + 1) >= CDROM_PHYSICAL_READ_RETRIES;
        memset(buffer, 0, cache_block_size(true));

        {
            m_foreground_read_pending.store(true);
            std::unique_lock<std::mutex> lock(m_drive_mutex);
            m_foreground_read_pending.store(false);
            for (u32 i = 0; i < sector_count; i++)
            {
                if (!m_drive.ReadDataSector2048(block_lba + i, buffer + (i * CDROM_PHYSICAL_DATA_SECTOR_SIZE), report_errors))
                {
                    read = false;
                    break;
                }
            }
        }

        if (read)
        {
            if ((attempt > 0) && ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM recovered data block read at LBA %u after %u retry attempts", block_lba, attempt);
            return true;
        }

        if ((attempt + 1) < CDROM_PHYSICAL_READ_RETRIES)
        {
            Debug("Physical CD-ROM retrying data block read at LBA %u (attempt %u)", block_lba, attempt + 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(CDROM_PHYSICAL_RETRY_DELAY_MS));
        }
    }

    return false;
}

bool CdRomPhysicalImage::ReadDataBlockReadAhead(u32 block_lba, u8* buffer)
{
    if ((block_lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    u32 sector_count = MIN((u32)CDROM_PHYSICAL_SECTORS_PER_BLOCK, m_toc.sector_count - block_lba);
    memset(buffer, 0, cache_block_size(true));

    for (u32 i = 0; i < sector_count; i++)
    {
        std::unique_lock<std::mutex> lock(m_drive_mutex, std::defer_lock);
        if (!TryLockDriveForReadAhead(lock))
            return false;

        if (!m_drive.ReadDataSector2048(block_lba + i, buffer + (i * CDROM_PHYSICAL_DATA_SECTOR_SIZE), false))
            return false;
    }

    return true;
}

bool CdRomPhysicalImage::ReadCachedRange(u32 lba, u32 offset, u8* buffer, u32 size)
{
    if (m_disc_error.load())
        return false;

    if (!IsValidPointer(buffer) || (offset >= CDROM_PHYSICAL_SECTOR_SIZE) || (size > CDROM_PHYSICAL_SECTOR_SIZE) || ((offset + size) > CDROM_PHYSICAL_SECTOR_SIZE))
        return false;

    if (lba >= m_toc.sector_count)
    {
        Error("Physical CD-ROM raw read out of bounds - LBA %u, max %u", lba, m_toc.sector_count - 1);
        return false;
    }

    s32 track_index = FindTrackFromLBA(lba, true);
    if (track_index < 0)
        return false;

    Track& track = m_toc.tracks[(size_t)track_index];
    if (lba < FirstReadableLBA(track))
        return false;

    u32 block_lba = BlockStartLBAForTrack(lba, track);
    u32 sector_offset = lba - block_lba;
    u32 block_offset = (sector_offset * CDROM_PHYSICAL_SECTOR_SIZE) + offset;

    if (!IsBlockWithinTrack(block_lba, track))
    {
        u8 sector[CDROM_PHYSICAL_SECTOR_SIZE];
        if (!ReadRawSector(lba, sector))
        {
            Error("Physical CD-ROM sector read failed after retries at LBA %u", lba);
            SetDiscError();
            return false;
        }

        memcpy(buffer, sector + offset, size);
        m_last_read_lba.store(lba);
        QueueReadAhead(block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK, track_index, ReadAheadBlocksForTrack(track));
        return true;
    }

    if (!FindCacheRange(block_lba, false, block_offset, buffer, size))
    {
        u8 block[CDROM_PHYSICAL_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK];
        if (!ReadRawBlock(block_lba, block))
        {
            if (ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM block read fallback at LBA %u", block_lba);

            u8 sector[CDROM_PHYSICAL_SECTOR_SIZE];
            if (!ReadRawSector(lba, sector))
            {
                Error("Physical CD-ROM sector read failed after retries at LBA %u", lba);
                SetDiscError();
                return false;
            }

            memcpy(buffer, sector + offset, size);
            m_last_read_lba.store(lba);
            QueueReadAhead(block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK, track_index, ReadAheadBlocksForTrack(track));
            return true;
        }

        StoreCacheBlock(block_lba, false, block);
        memcpy(buffer, block + block_offset, size);
    }

    m_last_read_lba.store(lba);
    QueueReadAhead(block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK, track_index, ReadAheadBlocksForTrack(track));

    return true;
}

bool CdRomPhysicalImage::ReadRawBlock(u32 block_lba, u8* buffer)
{
    if (block_lba >= m_toc.sector_count)
        return false;

    u32 sector_count = MIN((u32)CDROM_PHYSICAL_SECTORS_PER_BLOCK, m_toc.sector_count - block_lba);
    bool audio = IsAudioSector(block_lba);
    bool mixed = false;
    for (u32 i = 1; i < sector_count; i++)
    {
        if (IsAudioSector(block_lba + i) != audio)
        {
            mixed = true;
            break;
        }
    }

    for (u32 attempt = 0; attempt < CDROM_PHYSICAL_READ_RETRIES; attempt++)
    {
        bool read = false;
        bool report_errors = (attempt + 1) >= CDROM_PHYSICAL_READ_RETRIES;
        memset(buffer, 0, CDROM_PHYSICAL_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK);

        {
            m_foreground_read_pending.store(true);
            std::unique_lock<std::mutex> lock(m_drive_mutex);
            m_foreground_read_pending.store(false);

            if (!mixed)
            {
                read = m_drive.ReadRawSectors2352(block_lba, sector_count, buffer, audio, report_errors);
            }
            else
            {
                read = true;
                for (u32 i = 0; i < sector_count; i++)
                {
                    if (!m_drive.ReadRawSector2352(block_lba + i, buffer + (i * CDROM_PHYSICAL_SECTOR_SIZE), IsAudioSector(block_lba + i), report_errors))
                    {
                        read = false;
                        break;
                    }
                }
            }
        }

        if (read)
        {
            bool valid = true;
            for (u32 i = 0; i < sector_count; i++)
            {
                u32 sector_lba = block_lba + i;
                if (!IsAudioSector(sector_lba) && !raw_sector_has_mode1_sync(buffer + (i * CDROM_PHYSICAL_SECTOR_SIZE)))
                {
                    if (ShouldLogReadDiagnostic())
                        Debug("Physical CD-ROM raw data sync check failed at LBA %u", sector_lba);
                    valid = false;
                    break;
                }
            }

            if (valid && (attempt > 0) && ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM recovered block read at LBA %u after %u retry attempts", block_lba, attempt);

            if (valid)
                return true;
        }

        if ((attempt + 1) < CDROM_PHYSICAL_READ_RETRIES)
        {
            Debug("Physical CD-ROM retrying block read at LBA %u (attempt %u)", block_lba, attempt + 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(CDROM_PHYSICAL_RETRY_DELAY_MS));
        }
    }

    return false;
}

bool CdRomPhysicalImage::ReadRawBlockReadAhead(u32 block_lba, u8* buffer)
{
    if ((block_lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    u32 sector_count = MIN((u32)CDROM_PHYSICAL_SECTORS_PER_BLOCK, m_toc.sector_count - block_lba);
    memset(buffer, 0, CDROM_PHYSICAL_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK);

    for (u32 i = 0; i < sector_count; i++)
    {
        u32 sector_lba = block_lba + i;
        bool audio = IsAudioSector(sector_lba);
        u8* sector = buffer + (i * CDROM_PHYSICAL_SECTOR_SIZE);

        std::unique_lock<std::mutex> lock(m_drive_mutex, std::defer_lock);
        if (!TryLockDriveForReadAhead(lock))
            return false;

        if (!m_drive.ReadRawSector2352(sector_lba, sector, audio, false))
            return false;

        if (!audio && !raw_sector_has_mode1_sync(sector))
            return false;
    }

    return true;
}

bool CdRomPhysicalImage::ReadRawSector(u32 lba, u8* buffer)
{
    if ((lba >= m_toc.sector_count) || !IsValidPointer(buffer))
        return false;

    for (u32 attempt = 0; attempt < CDROM_PHYSICAL_READ_RETRIES; attempt++)
    {
        bool read = false;
        bool report_errors = (attempt + 1) >= CDROM_PHYSICAL_READ_RETRIES;
        memset(buffer, 0, CDROM_PHYSICAL_SECTOR_SIZE);

        {
            m_foreground_read_pending.store(true);
            std::unique_lock<std::mutex> lock(m_drive_mutex);
            m_foreground_read_pending.store(false);
            read = m_drive.ReadRawSector2352(lba, buffer, IsAudioSector(lba), report_errors);
        }

        if (read)
        {
            if (IsAudioSector(lba) || raw_sector_has_mode1_sync(buffer))
            {
                if ((attempt > 0) && ShouldLogReadDiagnostic())
                    Debug("Physical CD-ROM recovered sector read at LBA %u after %u retry attempts", lba, attempt);
                return true;
            }

            if (ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM raw data sync check failed at LBA %u", lba);
        }

        if ((attempt + 1) < CDROM_PHYSICAL_READ_RETRIES)
        {
            Debug("Physical CD-ROM retrying sector read at LBA %u (attempt %u)", lba, attempt + 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(CDROM_PHYSICAL_RETRY_DELAY_MS));
        }
    }

    return false;
}

bool CdRomPhysicalImage::FindCacheRange(u32 block_lba, bool data_block, u32 block_offset, u8* buffer, u32 size)
{
    if (!IsValidPointer(buffer) || ((block_offset + size) > cache_block_size(data_block)))
        return false;

    u32 index = CacheIndex(block_lba);

    std::lock_guard<std::mutex> lock(m_cache_mutex);
    if (m_cache[index].valid && (m_cache[index].block_lba == block_lba) && (m_cache[index].data_block == data_block))
    {
        memcpy(buffer, m_cache[index].data + block_offset, size);
        return true;
    }

    return false;
}

bool CdRomPhysicalImage::HasCachedBlock(u32 block_lba, bool data_block)
{
    u32 index = CacheIndex(block_lba);

    std::lock_guard<std::mutex> lock(m_cache_mutex);
    return m_cache[index].valid && (m_cache[index].block_lba == block_lba) && (m_cache[index].data_block == data_block);
}

void CdRomPhysicalImage::StoreCacheBlock(u32 block_lba, bool data_block, const u8* buffer)
{
    if (!IsValidPointer(buffer))
        return;

    u32 index = CacheIndex(block_lba);
    u32 size = cache_block_size(data_block);

    std::lock_guard<std::mutex> lock(m_cache_mutex);
    m_cache[index].block_lba = block_lba;
    m_cache[index].data_block = data_block;
    memcpy(m_cache[index].data, buffer, size);
    m_cache[index].valid = true;
}

void CdRomPhysicalImage::QueueReadAhead(u32 lba, s32 track_index, u32 max_blocks)
{
    if (m_disc_error.load())
        return;

    if (max_blocks == 0)
        return;

    if ((track_index < 0) || (track_index >= (s32)m_toc.tracks.size()))
        return;

    Track& track = m_toc.tracks[(size_t)track_index];
    u32 block_lba = BlockStartLBAForTrack(lba, track);

    for (u32 i = 0; i < max_blocks; i++)
    {
        u32 next_lba = block_lba + (i * CDROM_PHYSICAL_SECTORS_PER_BLOCK);
        if (next_lba >= m_toc.sector_count)
            break;

        if (!IsBlockWithinTrack(next_lba, track))
            break;

        QueueBlock(next_lba);
    }
}

void CdRomPhysicalImage::QueueBlock(u32 block_lba)
{
    if (!m_worker_running.load() || m_disc_error.load())
        return;

    if (block_lba >= m_toc.sector_count)
        return;

    s32 track_index = FindTrackFromLBA(block_lba, true);
    if (track_index < 0)
        return;

    Track& track = m_toc.tracks[(size_t)track_index];
    block_lba = BlockStartLBAForTrack(block_lba, track);

    bool data_block = track.type != GG_CDROM_AUDIO_TRACK;
    if (HasCachedBlock(block_lba, data_block))
        return;

    std::lock_guard<std::mutex> lock(m_queue_mutex);

    for (u32 i = 0; i < m_request_count; i++)
    {
        u32 index = (m_request_head + i) % CDROM_PHYSICAL_REQUEST_QUEUE_SIZE;
        if (m_request_queue[index] == block_lba)
            return;
    }

    if (m_request_count >= CDROM_PHYSICAL_REQUEST_QUEUE_SIZE)
    {
        Debug("Physical CD-ROM read-ahead queue full, dropping LBA %u", block_lba);
        return;
    }

    m_request_queue[m_request_tail] = block_lba;
    m_request_tail = (m_request_tail + 1) % CDROM_PHYSICAL_REQUEST_QUEUE_SIZE;
    m_request_count++;
    m_queue_condition.notify_one();
}

void CdRomPhysicalImage::StartWorker()
{
    if (m_worker_running.load())
        return;

    m_worker_running.store(true);
    Debug("Physical CD-ROM read-ahead worker starting");
    m_worker_thread = std::thread(&CdRomPhysicalImage::WorkerThread, this);
}

void CdRomPhysicalImage::StopWorker()
{
    if (!m_worker_running.load() && !m_worker_thread.joinable())
        return;

    m_worker_running.store(false);
    m_queue_condition.notify_one();

    if (m_worker_thread.joinable())
        m_worker_thread.join();

    Debug("Physical CD-ROM read-ahead worker stopped");
}

bool CdRomPhysicalImage::ReadKeepAliveSector(u32 lba)
{
    if (lba >= m_toc.sector_count)
        return false;

    if (IsAudioSector(lba))
    {
        bool read = false;
        u8 sector[CDROM_PHYSICAL_SECTOR_SIZE];
        {
            std::unique_lock<std::mutex> lock(m_drive_mutex, std::defer_lock);
            if (!TryLockDriveForReadAhead(lock))
                return false;
            read = m_drive.ReadRawSector2352(lba, sector, true, false);
        }
        return read;
    }

    bool read = false;
    u8 sector[CDROM_PHYSICAL_DATA_SECTOR_SIZE];
    {
        std::unique_lock<std::mutex> lock(m_drive_mutex, std::defer_lock);
        if (!TryLockDriveForReadAhead(lock))
            return false;
        read = m_drive.ReadDataSector2048(lba, sector, false);
    }
    return read;
}

void CdRomPhysicalImage::UpdateForegroundTrack(s32 track_index)
{
    s32 previous = m_last_foreground_track.exchange(track_index);
    if ((previous >= 0) && (previous != track_index))
    {
        ResetQueue();
        Debug("Physical CD-ROM cleared read-ahead queue on track change %d -> %d", previous, track_index);
    }
}

void CdRomPhysicalImage::WorkerThread()
{
    std::chrono::steady_clock::time_point last_keep_alive = std::chrono::steady_clock::now();

    while (m_worker_running.load() && !m_disc_error.load())
    {
        u32 block_lba = 0;
        bool has_request = false;

        {
            std::unique_lock<std::mutex> lock(m_queue_mutex);
            if (m_request_count == 0)
                m_queue_condition.wait_for(lock, std::chrono::milliseconds(250));

            if (!m_worker_running.load())
                break;

            if (m_disc_error.load())
                break;

            if (m_request_count != 0)
            {
                block_lba = m_request_queue[m_request_head];
                m_request_head = (m_request_head + 1) % CDROM_PHYSICAL_REQUEST_QUEUE_SIZE;
                m_request_count--;
                has_request = true;
            }
        }

        if (has_request)
        {
            u8 block[CDROM_PHYSICAL_SECTOR_SIZE * CDROM_PHYSICAL_SECTORS_PER_BLOCK];
            bool data_block = !IsAudioSector(block_lba);
            bool read = data_block ? ReadDataBlockReadAhead(block_lba, block) : ReadRawBlockReadAhead(block_lba, block);
            if (read)
            {
                StoreCacheBlock(block_lba, data_block, block);
            }
            else if (ShouldLogReadDiagnostic())
                Debug("Physical CD-ROM read-ahead failed at LBA %u", block_lba);

            last_keep_alive = std::chrono::steady_clock::now();
            continue;
        }

        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - last_keep_alive).count() >= CDROM_PHYSICAL_KEEPALIVE_SECONDS)
        {
            u32 lba = m_last_read_lba.load();
            bool keep_alive = ReadKeepAliveSector(lba);
            if (!keep_alive)
                Debug("Physical CD-ROM keepalive read failed at LBA %u", lba);

            last_keep_alive = now;
        }
    }
}

bool CdRomPhysicalImage::HasDiscError() const
{
    return m_disc_error.load();
}

bool CdRomPhysicalImage::TryLockDriveForReadAhead(std::unique_lock<std::mutex>& lock)
{
    if (m_foreground_read_pending.load())
        return false;

    if (!lock.try_lock())
        return false;

    if (m_foreground_read_pending.load())
    {
        lock.unlock();
        return false;
    }

    return true;
}

void CdRomPhysicalImage::SetDiscError()
{
    if (!m_disc_error.exchange(true))
        Error("Physical CD-ROM media read failed, stopping physical CD-ROM emulation");

    m_worker_running.store(false);
    ResetQueue();
    m_queue_condition.notify_all();
}

void CdRomPhysicalImage::ResetCache()
{
    std::lock_guard<std::mutex> lock(m_cache_mutex);
    for (u32 i = 0; i < CDROM_PHYSICAL_CACHE_BLOCKS; i++)
    {
        m_cache[i].valid = false;
        m_cache[i].data_block = false;
        m_cache[i].block_lba = 0;
    }
}

void CdRomPhysicalImage::ResetQueue()
{
    std::lock_guard<std::mutex> lock(m_queue_mutex);
    m_request_head = 0;
    m_request_tail = 0;
    m_request_count = 0;
}

bool CdRomPhysicalImage::ShouldLogReadDiagnostic()
{
#if defined(GG_DEBUG)
    return m_read_diagnostic_count.fetch_add(1) < CDROM_PHYSICAL_MAX_READ_DIAGNOSTICS;
#else
    return false;
#endif
}

u32 CdRomPhysicalImage::CacheIndex(u32 block_lba) const
{
    u32 block = block_lba / CDROM_PHYSICAL_SECTORS_PER_BLOCK;
    // Fold high bits into the cache index to reduce repeated sequential collisions.
    block ^= block >> CDROM_PHYSICAL_CACHE_BITS;
    return block & (CDROM_PHYSICAL_CACHE_BLOCKS - 1);
}

u32 CdRomPhysicalImage::FirstReadableLBA(const Track& track) const
{
    return track.lead_in_stored ? track.lead_in_lba : track.start_lba;
}

u32 CdRomPhysicalImage::BlockStartLBAForTrack(u32 lba, const Track& track) const
{
    u32 first_lba = FirstReadableLBA(track);
    u32 track_sector_count = track.end_lba - first_lba + 1;

    if (track_sector_count <= CDROM_PHYSICAL_SECTORS_PER_BLOCK)
        return first_lba;

    if (lba < first_lba)
        return first_lba;

    u32 block_lba = first_lba + (((lba - first_lba) / CDROM_PHYSICAL_SECTORS_PER_BLOCK) * CDROM_PHYSICAL_SECTORS_PER_BLOCK);

    if (block_lba < first_lba)
        block_lba = first_lba;

    u32 last_block_lba = track.end_lba + 1 - CDROM_PHYSICAL_SECTORS_PER_BLOCK;
    if (block_lba > last_block_lba)
        return last_block_lba;

    return block_lba;
}

u32 CdRomPhysicalImage::ReadAheadBlocksForTrack(const Track& track) const
{
    return (track.type == GG_CDROM_AUDIO_TRACK) ? CDROM_PHYSICAL_AUDIO_PREFETCH_BLOCKS : CDROM_PHYSICAL_PREFETCH_BLOCKS;
}

bool CdRomPhysicalImage::IsBlockWithinTrack(u32 block_lba, const Track& track) const
{
    u32 block_end_lba = block_lba + CDROM_PHYSICAL_SECTORS_PER_BLOCK - 1;
    return (block_lba >= FirstReadableLBA(track)) && (block_end_lba <= track.end_lba);
}

bool CdRomPhysicalImage::IsAudioSector(u32 lba)
{
    return CdRomImage::IsAudioSector(lba, true);
}

#endif /* GG_ENABLE_PHYSICAL_CDROM */
