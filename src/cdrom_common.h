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

#ifndef CDROM_COMMON_H
#define CDROM_COMMON_H

#include "common.h"

static const u32 k_cdrom_track_type_size[3] = { 2352, 2048, 2352};
static const char* const k_cdrom_track_type_name[3] = { "AUDIO", "MODE1/2048", "MODE1/2352" };

enum GG_CdRomTrackType
{
    GG_CDROM_AUDIO_TRACK,
    GG_CDROM_DATA_TRACK_MODE1_2048,
    GG_CDROM_DATA_TRACK_MODE1_2352
};

INLINE u32 TrackTypeSectorSize(GG_CdRomTrackType type)
{
    return k_cdrom_track_type_size[type];
}

INLINE const char* TrackTypeName(GG_CdRomTrackType type)
{
    return k_cdrom_track_type_name[type];
}

static const u32 k_cdrom_subcode_frames = 98;

struct GG_CdRomMSF
{
    u8 minutes;
    u8 seconds;
    u8 frames;
};

INLINE void LbaToMsf(u32 lba, GG_CdRomMSF* msf)
{
    msf->minutes = (u8)(lba / 75 / 60);
    msf->seconds = (u8)(lba / 75 % 60);
    msf->frames = (u8)(lba % 75);
}

INLINE u32 MsfToLba(GG_CdRomMSF* msf)
{
    return (msf->minutes * 60 + msf->seconds) * 75 + msf->frames;
}

INLINE u8 DecToBcd(u8 val)
{
    return ((val / 10) << 4) | (val % 10);
}

INLINE bool IsBcd(u8 value)
{
    return ((value & 0x0F) < 0x0A) && (value < 0xA0);
}

INLINE u8 BcdToDec(u8 bcd)
{
    return ((bcd >> 4) * 10) + (bcd & 0x0F);
}

INLINE u16 SubchannelQCrc(const u8* data)
{
    u16 crc = 0;

    for (u32 i = 0; i < 10; i++)
    {
        crc ^= (u16)data[i] << 8;

        for (u32 bit = 0; bit < 8; bit++)
            crc = (crc & 0x8000) ? (u16)((crc << 1) ^ 0x1021) : (u16)(crc << 1);
    }

    return (u16)~crc;
}

INLINE u32 TimeToCycles(u32 us)
{
    // Convert microseconds to PCE master clock cycles (21.47727 MHz) using integer math
    assert(us <= 199000000); // 199 seconds
    return (u32)(((u64)us * 21477273ULL) / 1000000ULL);
}

#endif /* CDROM_COMMON_H */