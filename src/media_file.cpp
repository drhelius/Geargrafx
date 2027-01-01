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

#include "media_file.h"
#include "media_file_native.h"
#include "common.h"

#if defined(__LIBRETRO__)
#include "media_file_libretro.h"
#endif

MediaFile::~MediaFile()
{

}

MediaFile* MediaFile::OpenFile(const char* path, bool frequent_access)
{
#if defined(__LIBRETRO__)
    if (MediaFileLibretro::HasVfsInterface())
    {
        MediaFile* file = new MediaFileLibretro(frequent_access);
        if (file->Open(path))
            return file;

        SafeDelete(file);
        return NULL;
    }

    if (MediaFileLibretro::IsCdRomUriPath(path))
        return NULL;
#else
    UNUSED(frequent_access);
#endif

    MediaFile* file = new MediaFileNative;
    if (file->Open(path))
        return file;

    SafeDelete(file);
    return NULL;
}

bool MediaFile::ListDirectory(const char* path, std::vector<std::string>& names)
{
    names.clear();

#if defined(__LIBRETRO__)
    if (MediaFileLibretro::HasVfsInterface())
        return MediaFileLibretro::ListDirectory(path, names);
#endif

    return MediaFileNative::ListDirectory(path, names);
}

void MediaFile::SetVfsInterface(const retro_vfs_interface* iface, unsigned version)
{
#if defined(__LIBRETRO__)
    MediaFileLibretro::SetVfsInterface(iface, version);
#else
    (void)iface;
    (void)version;
#endif
}

bool MediaFile::ReadExact(void* buffer, u64 size)
{
    if ((size > (u64)SIZE_MAX) || (!IsValidPointer(buffer) && (size != 0)))
        return false;

    u8* destination = reinterpret_cast<u8*>(buffer);
    u64 total = 0;

    while (total < size)
    {
        s64 read = Read(destination + total, size - total);
        if ((read <= 0) || ((u64)read > (size - total)))
            return false;

        total += (u64)read;
    }

    return true;
}

bool MediaFile::ReadAt(u64 offset, void* buffer, u64 size)
{
    if (!CanSeek() || (offset > (u64)INT64_MAX))
        return false;

    if (!Seek((s64)offset))
        return false;

    return ReadExact(buffer, size);
}
