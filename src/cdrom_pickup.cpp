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
#include "cdrom_pickup.h"
#include "geargrafx_core.h"

// The spiral of the disc: 1.2115 m/s, a pitch of 1.5 um and a program area that starts at 25 mm
static const double k_pickup_pi = 3.14159265358979323846;
static const double k_pickup_speed = 1.2115;
static const double k_pickup_pitch = 0.0000015;
static const double k_pickup_first_radius = 0.025;
static const double k_pickup_lead_in_sectors = 150.0;

static const double k_pickup_sectors_per_second = 75.0;
static const double k_pickup_sector_cycles = (double)GG_MASTER_CLOCK_RATE / k_pickup_sectors_per_second;
static const double k_pickup_frame_cycles = (double)GG_MASTER_CLOCK_RATE / 60.0;

static const double k_pickup_first_frame = 15.0;
static const double k_pickup_last_frame = 6.0;
static const double k_pickup_audio_delay = 0.00235 * k_pickup_sectors_per_second;
static const double k_pickup_audio_window_end = 4.92 - k_pickup_audio_delay;
static const double k_pickup_play_sectors = 5.0;    // From the delays in https://github.com/pce-devel/PCECD_seek
static const double k_pickup_data_window_end = 10.0;
static const double k_pickup_jump_sectors = 1.2 - k_pickup_audio_delay;
static const double k_pickup_data_sectors = 2.0;

static const double k_pickup_pause_sectors = 0.0205 * k_pickup_sectors_per_second;
static const double k_pickup_pause_delay = 0.0024 * GG_MASTER_CLOCK_RATE;
static const double k_pickup_status_delay = 0.0043 * GG_MASTER_CLOCK_RATE;
static const double k_pickup_data_phase_delay = 0.00375 * GG_MASTER_CLOCK_RATE;
static const double k_pickup_subcode_delay = 0.00595 * GG_MASTER_CLOCK_RATE;

static const u64 k_pickup_max_landing_cycles = 10 * (u64)GG_MASTER_CLOCK_RATE;
static const double k_pickup_max_sector = 500000.0;

static double ValidSector(double sector)
{
    return (fabs(sector) <= k_pickup_max_sector) ? MAX(sector, -k_pickup_lead_in_sectors * 10.0) : 0.0;
}

CdRomPickup::CdRomPickup(GeargrafxCore* core)
{
    m_core = core;
    m_clock = 0;
    m_start_clock = 0;
    m_position = 0.0;
    m_start_position = 0.0;
    m_origin = 0.0;
    m_window_end = 0.0;
    m_hold = false;
}

CdRomPickup::~CdRomPickup()
{

}

void CdRomPickup::Reset(double angle)
{
    double window_end = -k_pickup_audio_window_end;

    m_clock = GetClock();
    m_start_clock = m_clock;
    m_position = window_end - (SectorsPerTurn(0.0) * angle);
    m_start_position = m_position;
    m_origin = 0.0;
    m_window_end = window_end;
    m_hold = true;
}

u32 CdRomPickup::SeekData(u32 lba, u32* acquired_cycles)
{
    u64 now = GetClock();
    double end = (double)lba + k_pickup_data_sectors;

    Land(end, end - k_pickup_data_window_end, LandingTime(lba));
    m_origin = (double)lba;
    m_window_end = m_position;
    m_hold = false;

    double ready = (double)(m_clock - now) + ((end - m_position) * k_pickup_sector_cycles);
    double delay = k_pickup_data_phase_delay / k_pickup_sector_cycles;
    double sectors = MIN(floor(end - m_position + delay), k_pickup_first_frame);

    *acquired_cycles = (u32)(ready - ((sectors - delay) * k_pickup_sector_cycles));
    return (u32)ready;
}

u32 CdRomPickup::SeekAudio(u32 lba, bool play)
{
    u64 now = GetClock();
    double sector = (double)lba;
    double target = sector;
    double position = Position(now);
    double status_delay = k_pickup_status_delay;

    if (IsMoving() || (position < (sector - k_pickup_first_frame)) || (position > (sector - k_pickup_last_frame)))
    {
        if (play)
            target -= k_pickup_play_sectors;

        Land(sector, target - k_pickup_audio_window_end, LandingTime(sector));
        status_delay += k_pickup_sector_cycles;
        position = m_position;
    }
    else
    {
        m_clock = now;
        m_position = position;
    }

    m_origin = sector;
    m_window_end = target - k_pickup_audio_window_end;
    m_hold = true;

    double turn = SectorsPerTurn(sector);
    double first_frame = ceil(MAX(m_window_end - turn + k_pickup_jump_sectors, target - k_pickup_first_frame));
    double frame = MAX(ceil(position), first_frame);
    double wait = frame - position;

    if (frame > (target - k_pickup_last_frame))
        wait = turn - (position - first_frame);

    return (u32)((double)(m_clock - now) + (wait * k_pickup_sector_cycles) + status_delay);
}

u32 CdRomPickup::PlayAudio()
{
    u64 now = GetClock();
    u64 clock = MAX(now, m_clock);
    double position = Position(clock);

    m_clock = MAX(m_clock, now - MIN(now, (u64)k_pickup_subcode_delay));
    m_position = position - ((double)(clock - m_clock) / k_pickup_sector_cycles);
    m_hold = false;

    double sectors = MAX(m_origin + k_pickup_audio_delay - position, 0.0);
    return (u32)((double)(clock - now) + (sectors * k_pickup_sector_cycles));
}

void CdRomPickup::Follow(double sector)
{
    m_clock = GetClock();
    m_start_clock = m_clock;
    m_position = sector;
    m_start_position = sector;
    m_origin = sector;
    m_hold = false;
}

void CdRomPickup::FollowAudio(double sector)
{
    Follow(sector + k_pickup_audio_delay);
}

void CdRomPickup::FollowData(u32 lba, double sectors_left)
{
    Follow((double)lba + k_pickup_data_sectors - MIN(sectors_left, k_pickup_data_window_end));
}

void CdRomPickup::Hold(double sector)
{
    if (!IsMoving())
    {
        m_position = Position(GetClock());
        m_clock = GetClock();
        m_start_clock = m_clock;
        m_start_position = m_position;
    }

    m_origin = sector;
    m_window_end = sector - k_pickup_audio_window_end;
    m_hold = true;
}

u64 CdRomPickup::GetPauseClock()
{
    double position = Position(m_clock);
    double frame = ceil(position + k_pickup_pause_sectors);

    return m_clock + (u64)(((frame - position) * k_pickup_sector_cycles) + k_pickup_pause_delay);
}

u32 CdRomPickup::ReadPosition(u32* lba)
{
    u64 now = GetClock();
    u64 delay = (u64)k_pickup_subcode_delay;
    u64 clock = (now >= m_clock) ? MAX(now - MIN(now, delay), m_clock) : now;
    double position = Position(clock);
    double frame = ceil(position);

    if ((position < m_origin) && (clock >= m_clock))
    {
        double first = FirstFrame();

        if (frame < first)
            frame = first;
        else if (m_hold && (frame > m_window_end))
        {
            frame = first;
            position -= SectorsPerTurn(m_window_end);
        }
    }

    *lba = (u32)MAX(frame, 0.0);
    return (u32)((double)((clock + delay) - now) + ((frame - position) * k_pickup_sector_cycles));
}

bool CdRomPickup::ReadSubcode(u32* sector, u32* index, u32* cycles)
{
    u64 now = GetClock();
    double position = (now < m_clock) ? ((double)now / k_pickup_sector_cycles) : Position(now);
    double whole = floor(position);
    double frame = (position - whole) * k_cdrom_subcode_frames;

    *sector = (u32)MAX(whole + 1.0, 0.0);
    *index = MIN((u32)frame, k_cdrom_subcode_frames - 1);
    *cycles = (u32)(((double)(*index + 1) - frame) * k_pickup_sector_cycles / k_cdrom_subcode_frames) + 1;

    return (now >= m_clock) && ((position >= m_origin) || ((whole + 1.0) >= FirstFrame()));
}

bool CdRomPickup::IsMoving()
{
    return GetClock() < m_clock;
}

u64 CdRomPickup::GetClock()
{
    return m_core->GetMasterClockCycles();
}

double CdRomPickup::Turns(double sector)
{
    double area = ((sector + k_pickup_lead_in_sectors) * k_pickup_speed * k_pickup_pitch) / (k_pickup_sectors_per_second * k_pickup_pi);
    return (sqrt((k_pickup_first_radius * k_pickup_first_radius) + area) - k_pickup_first_radius) / k_pickup_pitch;
}

double CdRomPickup::SectorsPerTurn(double sector)
{
    double radius = k_pickup_first_radius + (Turns(sector) * k_pickup_pitch);
    return (2.0 * k_pickup_pi * radius * k_pickup_sectors_per_second) / k_pickup_speed;
}

double CdRomPickup::FirstFrame()
{
    return ceil(m_window_end - SectorsPerTurn(m_window_end) + k_pickup_jump_sectors);
}

double CdRomPickup::Position(u64 clock)
{
    if (clock < m_clock)
    {
        double completed = (double)(clock - m_start_clock) / (double)(m_clock - m_start_clock);
        return m_start_position + ((m_position - m_start_position) * completed);
    }

    double position = m_position + ((double)(clock - m_clock) / k_pickup_sector_cycles);

    if (m_hold && (position > m_window_end))
    {
        double turn = SectorsPerTurn(m_window_end);
        position -= ceil((position - m_window_end) / turn) * turn;
    }

    return position;
}

double CdRomPickup::Angle(u64 clock)
{
    if (clock < m_clock)
        return Turns(m_position) - ((double)(m_clock - clock) / (SectorsPerTurn(m_position) * k_pickup_sector_cycles));

    return Turns(Position(clock));
}

// Based on the measurements by Dave Shadoff: https://github.com/pce-devel/PCECD_seek
// They are the mean time to the data, which has the turn of the disc and the window before the sector
double CdRomPickup::LandingTime(double sector)
{
    double origin = (m_hold && !IsMoving()) ? m_origin : Position(GetClock());
    double distance = fabs(sector - origin);
    double tracks = fabs(Turns(sector) - Turns(origin));
    double frames = 0.0;

    if (distance < 5.0)
        frames = 9.5;
    else if (tracks <= 80.0)
        frames = 16.0;
    else if (tracks <= 160.0)
        frames = 22.0;
    else if (tracks <= 644.0)
        frames = 22.0 + ((tracks - 161.0) / 80.0);
    else
        frames = 36.0 + ((tracks - 644.0) / 214.0);

    return (frames * k_pickup_frame_cycles) - (k_pickup_data_window_end * k_pickup_sector_cycles);
}

void CdRomPickup::Land(double sector, double window_end, double landing_time)
{
    u64 now = GetClock();
    double turn = SectorsPerTurn(sector);
    double angle = Angle(now) + (landing_time / (turn * k_pickup_sector_cycles));
    double offset = Turns(window_end) - angle;

    m_start_position = Position(now);
    m_start_clock = now;
    m_position = window_end - (turn * (offset - floor(offset)));
    m_clock = now + (u64)landing_time;
}

void CdRomPickup::SaveState(std::ostream& stream)
{
    using namespace std;
    stream.write(reinterpret_cast<const char*> (&m_clock), sizeof(m_clock));
    stream.write(reinterpret_cast<const char*> (&m_start_clock), sizeof(m_start_clock));
    stream.write(reinterpret_cast<const char*> (&m_position), sizeof(m_position));
    stream.write(reinterpret_cast<const char*> (&m_start_position), sizeof(m_start_position));
    stream.write(reinterpret_cast<const char*> (&m_origin), sizeof(m_origin));
    stream.write(reinterpret_cast<const char*> (&m_window_end), sizeof(m_window_end));
    stream.write(reinterpret_cast<const char*> (&m_hold), sizeof(m_hold));
}

void CdRomPickup::LoadState(std::istream& stream)
{
    using namespace std;
    stream.read(reinterpret_cast<char*> (&m_clock), sizeof(m_clock));
    stream.read(reinterpret_cast<char*> (&m_start_clock), sizeof(m_start_clock));
    stream.read(reinterpret_cast<char*> (&m_position), sizeof(m_position));
    stream.read(reinterpret_cast<char*> (&m_start_position), sizeof(m_start_position));
    stream.read(reinterpret_cast<char*> (&m_origin), sizeof(m_origin));
    stream.read(reinterpret_cast<char*> (&m_window_end), sizeof(m_window_end));
    stream.read(reinterpret_cast<char*> (&m_hold), sizeof(m_hold));

    u64 now = GetClock();
    m_clock = MIN(m_clock, now + k_pickup_max_landing_cycles);
    m_start_clock = MIN(m_start_clock, MIN(m_clock, now));
    m_position = ValidSector(m_position);
    m_start_position = ValidSector(m_start_position);
    m_origin = ValidSector(m_origin);
    m_window_end = ValidSector(m_window_end);
}
