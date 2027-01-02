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

#ifndef CDROM_PICKUP_H
#define CDROM_PICKUP_H

#include <iostream>
#include "common.h"

class GeargrafxCore;

class CdRomPickup
{
public:
    CdRomPickup(GeargrafxCore* core);
    ~CdRomPickup();
    void Reset(double angle);
    u32 SeekData(u32 lba, u32* acquired_cycles);
    u32 SeekAudio(u32 lba, bool play);
    u32 PlayAudio();
    void FollowAudio(double sector);
    void FollowData(u32 lba, double sectors_left);
    void Hold(double sector);
    u64 GetPauseClock();
    u32 ReadPosition(u32* lba);
    bool ReadSubcode(u32* sector, u32* index, u32* cycles);
    bool IsMoving();
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream);

private:
    u64 GetClock();
    double Turns(double sector);
    double SectorsPerTurn(double sector);
    double FirstFrame();
    double Position(u64 clock);
    double Angle(u64 clock);
    double LandingTime(double sector);
    void Follow(double sector);
    void Land(double sector, double window_end, double landing_time);

private:
    GeargrafxCore* m_core;
    u64 m_clock;
    u64 m_start_clock;
    double m_position;
    double m_start_position;
    double m_origin;
    double m_window_end;
    bool m_hold;
};

#endif /* CDROM_PICKUP_H */
