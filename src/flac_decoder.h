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

#ifndef FLAC_DECODER_H
#define FLAC_DECODER_H

#include "audio_decoder.h"

class FlacDecoder : public AudioDecoder
{
public:
    FlacDecoder();
    virtual ~FlacDecoder();
    virtual bool Open(MediaFile* file, const char* path) override;
    virtual void Close() override;
    virtual bool ReadPcm(u64 offset, u8* buffer, u32 size) override;
    virtual u64 GetFrameCount() const override;

private:
    struct DecoderState;

private:
    FlacDecoder(const FlacDecoder&);
    FlacDecoder& operator=(const FlacDecoder&);

    DecoderState* m_state;
    u64 m_frame_count;
};

#endif /* FLAC_DECODER_H */
