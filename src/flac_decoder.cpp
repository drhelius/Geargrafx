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

#define DR_FLAC_NO_STDIO
#include <dr_libs/dr_flac.h>
#include "flac_decoder.h"
#include "media_file.h"
#include "common.h"

struct FlacStream
{
    MediaFile* file;
    s64 start;
};

struct FlacDecoder::DecoderState
{
    drflac* flac;
    FlacStream stream;
};

static size_t flac_read_callback(void* user_data, void* buffer, size_t size)
{
    if ((user_data == NULL) || (buffer == NULL) || (size == 0))
        return 0;

    MediaFile* file = static_cast<FlacStream*>(user_data)->file;
    size_t total = 0;

    while (total < size)
    {
        s64 read = file->Read((u8*)buffer + total, (u64)(size - total));

        if ((read <= 0) || ((u64)read > (u64)(size - total)))
            break;

        total += (size_t)read;
    }

    return total;
}

static drflac_bool32 flac_seek_callback(void* user_data, int offset, drflac_seek_origin origin)
{
    if (user_data == NULL)
        return DRFLAC_FALSE;

    if ((origin != DRFLAC_SEEK_SET) && (origin != DRFLAC_SEEK_CUR))
        return DRFLAC_FALSE;

    FlacStream* stream = static_cast<FlacStream*>(user_data);
    s64 base = (origin == DRFLAC_SEEK_CUR) ? stream->file->Tell() : stream->start;

    if ((base < 0) || ((base + offset) < stream->start))
        return DRFLAC_FALSE;

    return stream->file->Seek(base + offset) ? DRFLAC_TRUE : DRFLAC_FALSE;
}

static s64 flac_skip_id3_tags(MediaFile* file)
{
    s64 start = 0;
    u8 header[10];

    while (file->Seek(start) && (file->Read(header, 10) == 10) && (memcmp(header, "ID3", 3) == 0))
    {
        u32 tag_size = ((u32)(header[6] & 0x7F) << 21) | ((u32)(header[7] & 0x7F) << 14) |
            ((u32)(header[8] & 0x7F) << 7) | (u32)(header[9] & 0x7F);
        start += 10 + tag_size + (((header[5] & 0x10) != 0) ? 10 : 0);
    }

    return start;
}

FlacDecoder::FlacDecoder()
{
    m_state = NULL;
    m_frame_count = 0;
}

FlacDecoder::~FlacDecoder()
{
    Close();
}

bool FlacDecoder::Open(MediaFile* file, const char* path)
{
    Close();

    if (!IsValidPointer(file) || !IsValidPointer(path))
    {
        Error("Unable to open FLAC stream: invalid file or path");
        return false;
    }

    s64 start = flac_skip_id3_tags(file);
    u8 magic[4];
    bool has_magic = file->Seek(start) && (file->Read(magic, 4) == 4);

    if (has_magic && (memcmp(magic, "OggS", 4) == 0))
    {
        Error("Ogg FLAC file %s is not supported", path);
        return false;
    }

    if (!has_magic || (memcmp(magic, "fLaC", 4) != 0) || !file->Seek(start))
    {
        Error("Invalid FLAC file %s", path);
        return false;
    }

    m_state = new DecoderState;
    m_state->stream.file = file;
    m_state->stream.start = start;
    m_state->flac = drflac_open(flac_read_callback, flac_seek_callback, NULL, &m_state->stream, NULL);

    if (m_state->flac == NULL)
    {
        Error("Invalid FLAC file %s", path);
        SafeDelete(m_state);
        return false;
    }

    drflac* flac = m_state->flac;

    if ((flac->sampleRate != 44100) || (flac->channels != 2) || (flac->bitsPerSample != 16))
    {
        Error("FLAC file %s has incorrect format. Required: 44100Hz, 16-bit, stereo. Found: %uHz, %u-bit, %u channel(s)", path, flac->sampleRate, flac->bitsPerSample, flac->channels);
        Close();
        return false;
    }

    if (flac->totalPCMFrameCount == 0)
    {
        Error("FLAC file %s has no decoded audio frames or an unknown length", path);
        Close();
        return false;
    }

    if (flac->totalPCMFrameCount > (0xFFFFFFFFFFFFFFFFULL / 4))
    {
        Error("FLAC file %s is too large", path);
        Close();
        return false;
    }

    m_frame_count = flac->totalPCMFrameCount;

    Debug("FLAC format verified: 44100Hz, 16-bit, 2 channels, %llu frames", (unsigned long long)m_frame_count);

    return true;
}

void FlacDecoder::Close()
{
    if (m_state != NULL)
    {
        drflac_close(m_state->flac);
        SafeDelete(m_state);
    }

    m_frame_count = 0;
}

bool FlacDecoder::ReadPcm(u64 offset, u8* buffer, u32 size)
{
    if ((m_state == NULL) || !IsValidPointer(buffer))
    {
        Error("Unable to decode FLAC PCM: decoder is not open or buffer is invalid");
        return false;
    }

    if (((offset & 3) != 0) || ((size & 3) != 0))
    {
        Error("Unable to decode FLAC PCM: offset %llu and size %u must be aligned to 4 bytes", (unsigned long long)offset, size);
        return false;
    }

    u64 pcm_size = m_frame_count * 4;

    if ((offset > pcm_size) || ((u64)size > (pcm_size - offset)))
    {
        Error("Unable to decode FLAC PCM: offset %llu + size %u exceeds decoded size %llu", (unsigned long long)offset, size, (unsigned long long)pcm_size);
        return false;
    }

    if (size == 0)
        return true;

    u64 frame = offset / 4;
    u64 frame_count = size / 4;

    if (!drflac_seek_to_pcm_frame(m_state->flac, frame))
    {
        Error("Unable to seek FLAC PCM to frame %llu", (unsigned long long)frame);
        return false;
    }

    u64 read = drflac_read_pcm_frames_s16(m_state->flac, frame_count, (drflac_int16*)buffer);

    if (read != frame_count)
    {
        Error("FLAC PCM decode ended early at frame %llu", (unsigned long long)(frame + read));
        return false;
    }

#if defined(GG_BIG_ENDIAN)
    for (u32 i = 0; i < size; i += 2)
    {
        u8 high = buffer[i];
        buffer[i] = buffer[i + 1];
        buffer[i + 1] = high;
    }
#endif

    return true;
}

u64 FlacDecoder::GetFrameCount() const
{
    return m_frame_count;
}
