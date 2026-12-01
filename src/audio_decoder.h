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

#ifndef AUDIO_DECODER_H
#define AUDIO_DECODER_H

#include "types.h"

class MediaFile;

class AudioDecoder
{
public:
    virtual ~AudioDecoder() { }
    virtual bool Open(MediaFile* file, const char* path) = 0;
    virtual void Close() = 0;
    virtual bool ReadPcm(u64 offset, u8* buffer, u32 size) = 0;
    virtual u64 GetFrameCount() const = 0;
};

#endif /* AUDIO_DECODER_H */
