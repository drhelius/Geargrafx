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

#include <stdlib.h>
#include "memory.h"
#include "huc6260.h"
#include "huc6202.h"
#include "huc6280.h"
#include "media.h"
#include "input.h"
#include "audio.h"
#include "cdrom.h"
#include "sf2_mapper.h"
#include "arcade_card_mapper.h"
#include "random.h"
#include "trace_logger.h"
#include "laseractive.h"

Memory::Memory(HuC6260* huc6260, HuC6202* huc6202, HuC6280* huc6280, Media* media, Input* input, Audio* audio, CdRom* cdrom, Random* random, LaserActive* laseractive)
{
    m_huc6260 = huc6260;
    m_huc6202 = huc6202;
    m_huc6280 = huc6280;
    m_media = media;
    m_input = input;
    m_audio = audio;
    m_cdrom = cdrom;
    m_random = random;
    m_laseractive = laseractive;
    InitPointer(m_trace_logger);
    InitPointer(m_disassembler);
    InitPointer(m_test_memory);
    InitPointer(m_current_mapper);
    InitPointer(m_sf2_mapper);
    InitPointer(m_arcade_card_mapper);
    m_mpr_reset_value = -1;
    m_wram_reset_value = 0;
    m_card_ram_reset_value = 0;
    m_arcade_card_reset_value = 0;
    m_backup_ram_enabled = true;
    m_cdrom_ram_size = 0;
    m_card_ram_size = 0;
    m_card_ram_start = 0;
    m_card_ram_end = 0;
    m_ram_cheat_count = 0;
}

Memory::~Memory()
{
    SafeDeleteArray(m_test_memory);
    if (IsValidPointer(m_disassembler))
    {
        for (int i = 0; i < 0x200000; i++)
        {
            SafeDelete(m_disassembler[i]);
        }
        SafeDeleteArray(m_disassembler);
    }
    SafeDelete(m_sf2_mapper);
    SafeDelete(m_arcade_card_mapper);
}

void Memory::Init()
{
    for (int i = 0; i < 0x100; i++)
        InitPointer(m_memory_map[i]);

#if !defined(GG_DISABLE_DISASSEMBLER)
    m_disassembler = new GG_Disassembler_Record*[0x200000];
    for (int i = 0; i < 0x200000; i++)
        InitPointer(m_disassembler[i]);
#endif

#if defined(GG_TESTING)
    m_test_memory = new u8[0x10000];
#endif

    m_current_mapper = NULL;
    m_sf2_mapper = new SF2Mapper(m_media, this);
    m_arcade_card_mapper = new ArcadeCardMapper(m_media, this);

    Reset();
}

void Memory::Reset()
{
    m_io_buffer = 0xFF;
    m_mpr_buffer = 0x00;
    m_mpr[7] = 0x00;

    for (int i = 0; i < 7; i++)
    {
        if (m_mpr_reset_value < 0)
        {
            do
            {
                m_mpr[i] = m_random->Next8Bit();
            }
            while (m_mpr[i] == 0x00);
        }
        else
            m_mpr[i] = m_mpr_reset_value & 0xFF;
    }

    for (int i = 0; i < 0x8000; i++)
    {
        if (m_wram_reset_value < 0)
            m_wram[i] = m_random->Next8Bit();
        else
            m_wram[i] = m_wram_reset_value & 0xFF;
    }

#if defined(GG_TESTING)
    for (int i = 0; i < 0x10000; i++)
        m_test_memory[i] = m_random->Next8Bit();
#endif

    if (m_media->GetMapper() == Media::SF2_MAPPER)
    {
        m_sf2_mapper->Reset();
        m_current_mapper = m_sf2_mapper;
    }
    else if (m_media->GetMapper() == Media::ARCADE_CARD_MAPPER)
    {
        m_arcade_card_mapper->Reset();
        m_current_mapper = m_arcade_card_mapper;
    }
    else
        m_current_mapper = NULL;

    m_cdrom_ram_size = m_media->IsCDROMHardwareEnabled() ? 0x10000 : 0;

    for (u32 i = 0; i < m_cdrom_ram_size; i++)
    {
        if (m_wram_reset_value < 0)
            m_cdrom_ram[i] = m_random->Next8Bit();
        else
            m_cdrom_ram[i] = m_wram_reset_value & 0xFF;
    }

    m_card_ram_size = m_media->GetCardRAMSize();

    if (m_card_ram_size == 0x8000)
    {
        m_card_ram_start = 0x40;
        m_card_ram_end = 0x5F;
    }
    else if (m_card_ram_size == 0x30000)
    {
        m_card_ram_start = 0x68;
        m_card_ram_end = 0x7F;
    }
    else
    {
        m_card_ram_start = 0x00;
        m_card_ram_end = 0x00;
    }

    for (u32 i = 0; i < m_card_ram_size; i++)
    {
        if (m_card_ram_reset_value < 0)
            m_card_ram[i] = m_random->Next8Bit();
        else
            m_card_ram[i] = m_card_ram_reset_value & 0xFF;
    }

    u8* arcade_ram = m_arcade_card_mapper->GetRAM();

    for (u32 i = 0; i < 0x200000; i++)
    {
        if (m_arcade_card_reset_value < 0)
            arcade_ram[i] = m_random->Next8Bit();
        else
            arcade_ram[i] = m_arcade_card_reset_value & 0xFF;
    }

    memset(m_backup_ram, 0xFF, 0x2000);
    memset(m_backup_ram, 0x00, 0x800);
    memcpy(m_backup_ram, k_backup_ram_init_string, 8);

    memset(m_unused_memory, 0xFF, 0x2000);

    ReloadMemoryMap();
}

void Memory::ReloadMemoryMap()
{
    bool arcade_card = m_media->IsCDROM() && m_media->IsArcadeCard();

    // 0x00 - 0x7F
    for (int i = 0x00; i <= 0x7F; i++)
    {
        // Card RAM
        if ((m_card_ram_size > 0) && (i >= m_card_ram_start) && (i <= m_card_ram_end))
        {
            m_memory_map_write[i] = true;
            m_memory_map[i] = &m_card_ram[((i - m_card_ram_start) * 0x2000) % m_card_ram_size];
        }
        // Unused
        else if (arcade_card && (i >= 0x20))
        {
            m_memory_map_write[i] = false;
            m_memory_map[i] = m_unused_memory;
        }
        // ROM
        else
        {
            m_memory_map_write[i] = false;
            m_memory_map[i] = m_media->GetROMMap()[i];
        }
    }

    // 0x80 - 0xFF
    for (int i = 0x80; i <= 0xFF; i++)
    {
        m_memory_map_write[i] = false;
        m_memory_map[i] = m_unused_memory;
    }

    // 0x80 - 0x87
    if (m_media->IsCDROMHardwareEnabled())
        for (int i = 0x80; i <= 0x87; i++)
        {
            // CDROM RAM
            m_memory_map_write[i] = true;
            m_memory_map[i] = &m_cdrom_ram[(i - 0x80) * 0x2000];
        }

    // 0xF7
    if (m_backup_ram_enabled)
    {
        // Backup RAM
        m_memory_map_write[0xF7] = true;
        m_memory_map[0xF7] = m_backup_ram;
    }

    // 0xF8 - 0xFB
    for (int i = 0xF8; i <= 0xFB; i++)
    {
        // RAM
        m_memory_map_write[i] = true;
        if (m_media->IsSGX())
            m_memory_map[i] = &m_wram[(i - 0xF8) * 0x2000];
        else
            m_memory_map[i] = &m_wram[0];
    }

    if (m_media->IsLaserActive())
    {
        for (int i = 0x40; i <= 0x7F; i++)
        {
            m_memory_map_write[i] = false;
            m_memory_map[i] = m_unused_memory;
        }
        UpdateLaserActiveSram();
    }
}

void Memory::UpdateLaserActiveSram()
{
    if (!m_media->IsLaserActive())
        return;

    bool enabled = m_laseractive->IsSramEnabled();

    for (int i = 0x68; i <= 0x7F; i++)
    {
        m_memory_map_write[i] = enabled;
        m_memory_map[i] = enabled ? &m_card_ram[(i - 0x68) * 0x2000] : m_unused_memory;
    }
}

bool Memory::CanAddRamCheats(int count)
{
    return (m_ram_cheat_count + count) <= GG_MAX_CHEATS;
}

void Memory::AddRamCheat(const GG_Cheat& cheat)
{
    if (m_ram_cheat_count >= GG_MAX_CHEATS)
        return;

    m_ram_cheats[m_ram_cheat_count] = cheat;
    m_ram_cheat_count++;
}

void Memory::ClearRamCheats()
{
    m_ram_cheat_count = 0;
}

void Memory::SetResetValues(int mpr, int wram, int card_ram, int arcade_card)
{
    m_card_ram_reset_value = card_ram;
    m_mpr_reset_value = mpr;
    m_wram_reset_value = wram;
    m_arcade_card_reset_value = arcade_card;
}

void Memory::ResetDisassemblerRecords()
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    for (int i = 0; i < 0x200000; i++)
    {
        SafeDelete(m_disassembler[i]);
    }
#endif
}

u8 Memory::ReadHardware(u16 address, bool block_transfer, u32 cycles_left)
{
    u16 offset = address & 0x1FFF;

    if (offset < 0x0800)
        return ReadVideo(offset, cycles_left);

    m_huc6280->ClockToAccess(cycles_left, 0);

    switch (offset & 0x1C00)
    {
        case 0x0800:
            // PSG
            break;
        case 0x0C00:
            // Timer Counter
            m_io_buffer = (m_huc6280->ReadTimerRegister() & 0x7F) | (m_io_buffer & 0x80);
            break;
        case 0x1000:
            // I/O
            m_io_buffer = m_input->ReadK();
            break;
        case 0x1400:
            // Interrupt registers
            if (address & 0x02)
            {
                u8 value = (m_huc6280->ReadInterruptRegister(offset) & 0x07) | (m_io_buffer & 0xF8);
                m_io_buffer = value;
                if (address & 0x01)
                    m_io_buffer |= m_huc6280->GetNextTimerRequest();
                return block_transfer ? 0x00 : value;
            }
            else
            {
                Debug("Invalid interrupt register read at %04X", address);
            }
            break;
        case 0x1800:
            // CDROM
            if (m_media->IsCDROMHardwareEnabled())
            {
                if (IsValidPointer(m_current_mapper) && (offset >= 0x1A00))
                    return m_current_mapper->ReadHardware(offset);
                else
                    return m_cdrom->ReadRegister(offset);
            }
            else
                return 0xFF;
        case 0x1C00:
            // Unused
            Debug("Unused hardware read at %04X", address);
            return 0xFF;
        default:
            Debug("Invalid hardware read at %04X", address);
            return 0xFF;
    }

    return block_transfer ? 0x00 : m_io_buffer;
}

u8 Memory::ReadVideo(u16 offset, u32 cycles_left)
{
    u8 value;
    m_huc6280->BeginAccess(cycles_left);

    if (offset < 0x0400)
    {
        // HuC6270
        bool status = (offset & 0x03) == 0;
        m_huc6280->ClockToAccess(cycles_left, status ? (2 * m_huc6280->GetCycleClocks()) / 3 : 0);
        value = m_huc6202->ReadRegister(offset);
    }
    else
    {
        // HuC6260
        s32 cycle = m_huc6280->GetCycleClocks();
        m_huc6280->ClockToAccess(cycles_left, 0);
        if (cycles_left == 2)
            m_huc6260->HoldPixels(4 * cycle, 5, cycle);
        else
            m_huc6260->HoldPixels(cycle, (cycles_left == 5) ? 3 : 2, cycle);
        value = m_huc6260->ReadRegister(offset);
    }

    m_huc6280->AddAccessCycle();
    m_huc6280->EndAccess(cycles_left);
    return value;
}

void Memory::WriteVideo(u16 offset, u8 value, u32 cycles_left)
{
    m_huc6280->BeginAccess(cycles_left);

    if (offset < 0x0400)
    {
        // HuC6270
        m_huc6280->AddAccessCycle();
        m_huc6280->ClockToAccess(cycles_left, m_huc6280->GetCycleClocks() / 3);
        m_huc6202->WriteRegister(offset, value);
    }
    else
    {
        // HuC6260
        bool color = (offset & 0x06) == 0x04;
        s32 cycle = m_huc6280->GetCycleClocks();
        s32 before = color ? 0 : m_huc6280->GetWriteClocks();
        m_huc6280->ClockToAccess(cycles_left, before);
        m_huc6280->AddAccessCycle();
        if (cycles_left == 3)
            m_huc6260->HoldPixels(before + (3 * cycle), 5, cycle);
        else
            m_huc6260->HoldPixels(before + cycle, 2, cycle);
        if (color)
            m_huc6280->ClockToAccess(cycles_left, 0);
        m_huc6260->WriteRegister(offset, value);
    }

    m_huc6280->EndAccess(cycles_left);
}

void Memory::EndBlockRead(u16 address)
{
    if ((GetBank(address) == 0xFF) && ((address & 0x1C00) == 0x0400))
    {
        m_huc6280->ClockToAccess(1, 0);
        m_huc6260->HoldPixels(m_huc6280->GetCycleClocks(), 1, m_huc6280->GetCycleClocks());
    }
}

void Memory::WriteHardware(u16 address, u8 value, u32 cycles_left, s32 paired_read)
{
    u16 offset = address & 0x1FFF;

    if (offset < 0x0800)
    {
        WriteVideo(offset, value, cycles_left);
        return;
    }

    bool acknowledge = (offset & 0x1C03) == 0x1403;
    m_huc6280->ClockToAccess(cycles_left, acknowledge ? m_huc6280->GetAcknowledgeClocks(m_media->IsSGX()) :
        m_huc6280->GetWriteClocks());

    switch (offset & 0x1C00)
    {
        case 0x0800:
            // PSG
            m_audio->WritePSG(offset, value);
            m_io_buffer = value;
            break;
        case 0x0C00:
            // Timer
            m_huc6280->WriteTimerRegister(offset, value);
            m_io_buffer = value;
            break;
        case 0x1000:
            // I/O
            m_input->WriteO(value);
            m_io_buffer = value;
            break;
        case 0x1400:
        {
            switch (address & 0x03)
            {
                case 0:
                case 1:
                {
                    Debug("Invalid interrupt register write at %04X, value=%02X", address, value);
                    break;
                }
                case 2:
                case 3:
                {
                    m_huc6280->WriteInterruptRegister(offset, value);
                    break;
                }
            }
            m_io_buffer = value;
            break;
        }
        case 0x1800:
            // CDROM
            if (m_media->IsCDROMHardwareEnabled())
            {
                if (IsValidPointer(m_current_mapper) && (offset >= 0x1A00))
                {
                    if ((paired_read < 0) || !IsArcadeCardWriteLost(address, paired_read))
                        m_current_mapper->WriteHardware(offset, value);
                }
                else
                    m_cdrom->WriteRegister(offset, value);
            }
            break;
        case 0x1C00:
            // Unused
            Debug("Unused hardware write at %04X, value=%02X", address, value);
            break;
        default:
            Debug("Invalid hardware write at %04X, value=%02X", address, value);
            break;
    }
}

void Memory::SetMprTAM(u8 bits, u8 value)
{
    //assert((bits != 0) && !(bits & (bits - 1)));

    if(bits == 0)
    {
        Debug("No TAM bit: %02X", bits);
        return;
    }

    if (bits & (bits - 1))
    {
        Debug("Invalid TAM bits: %02X", bits);
    }

    m_mpr_buffer = value;

    for (int i = 0; i < 8; i++)
    {
        if ((bits & (0x01 << i)) != 0)
        {
            TraceMprEvent(bits, (u8)i, value);
            m_mpr[i] = value;
        }
    }
}

void Memory::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
    m_sf2_mapper->SetTraceLogger(trace_logger);
}

void Memory::LogMprEvent(u8 bits, u8 index, u8 new_value)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry entry = {};
    entry.type = TRACE_SYSTEM;
    entry.system.event = TRACE_SYSTEM_MPR_WRITE;
    entry.system.index = index;
    entry.system.mask = bits;
    entry.system.old_value = m_mpr[index];
    entry.system.new_value = new_value;
    entry.system.address = (u16)index * 0x2000;
    entry.system.physical = (u32)new_value * 0x2000;
    m_trace_logger->TraceLog(entry);
#else
    UNUSED(bits);
    UNUSED(index);
    UNUSED(new_value);
#endif
}

u8 Memory::GetMprTMA(u8 bits)
{
    //assert((bits != 0) && !(bits & (bits - 1)));

    if(bits == 0)
    {
        Debug("No TAM bit: %02X", bits);
        return m_mpr_buffer;
    }

    if (bits & (bits - 1))
    {
        Debug("Invalid TAM bits: %02X", bits);
    }

    u8 ret = 0;

    for (int i = 0; i < 8; i++)
    {
        if ((bits & (0x01 << i)) != 0)
        {
            ret |= m_mpr[i];
        }
    }

    m_mpr_buffer = ret;
    return ret;
}

GG_Disassembler_Record* Memory::GetOrCreateDisassemblerRecord(u16 address)
{
    return GetOrCreateDisassemblerRecord(address, GetBank(address));
}

GG_Disassembler_Record* Memory::GetOrCreateDisassemblerRecord(u16 address, u8 bank)
{
    u32 physical_address = ((u32)bank << 13) | (address & 0x1FFF);

    GG_Disassembler_Record* record = m_disassembler[physical_address];

    if (!IsValidPointer(record))
    {
        record = new GG_Disassembler_Record();
        record->bank = bank;
        record->segment[0] = 0;
        record->name[0] = 0;
        record->bytes[0] = 0;
        record->size = 0;
        for (int i = 0; i < 7; i++)
            record->opcodes[i] = 0;
        record->jump = false;
        record->jump_address = 0;
        record->jump_bank = 0;
        record->subroutine = false;
        record->irq = 0;
        record->has_operand_address = false;
        record->operand_address = 0;
        record->operand_is_zp = false;
        record->operand_bank = 0;
        record->operand_offset = 0;
        record->operand_length = 0;
        record->auto_symbol[0] = 0;
        m_disassembler[physical_address] = record;
    }

    return record;
}

Memory::MemoryBankType Memory::GetBankType(u8 bank)
{
    if (m_media->IsCDROMHardwareEnabled() && bank >= 0x80 && bank <= 0x87)
        return MEMORY_BANK_TYPE_CDROM_RAM;

    if (bank == 0xF7 && m_backup_ram_enabled)
        return MEMORY_BANK_TYPE_BACKUP_RAM;

    if (bank >= 0xF8 && bank <= 0xFB)
        return MEMORY_BANK_TYPE_WRAM;

    if (bank < 0x80)
    {
        bool card_ram = (m_card_ram_size > 0) && (bank >= m_card_ram_start) && (bank <= m_card_ram_end);

        if (!m_media->IsCDROM())
            return card_ram ? MEMORY_BANK_TYPE_CARD_RAM : MEMORY_BANK_TYPE_ROM;

        if (bank >= 0x40 && m_media->IsLaserActive())
            return (bank >= 0x68 && m_memory_map_write[bank]) ? MEMORY_BANK_TYPE_CARD_RAM : MEMORY_BANK_TYPE_UNUSED;

        if (bank >= 0x20 && !card_ram && m_media->IsArcadeCard())
            return MEMORY_BANK_TYPE_UNUSED;

        return card_ram ? MEMORY_BANK_TYPE_CARD_RAM : MEMORY_BANK_TYPE_BIOS;
    }

    if (bank == 0xFF)
        return MEMORY_BANK_TYPE_HARDWARE;

    return MEMORY_BANK_TYPE_UNUSED;
}

void Memory::SaveRam(std::ostream &file)
{
    Debug("Saving BRAM to file");

    file.write(reinterpret_cast<const char*> (m_backup_ram), sizeof(u8) * 0x800);
}

bool Memory::LoadRam(std::istream &file, s32 file_size)
{
    Debug("Loading BRAM from file");

    if (file_size != 0x800)
    {
        Log("Invalid BRAM size: %d", file_size);
        return false;
    }

    u8 loaded_data[0x800];
    file.read(reinterpret_cast<char*> (loaded_data), sizeof(loaded_data));

    if (file.gcount() != sizeof(loaded_data))
    {
        Error("Failed to read complete BRAM");
        return false;
    }

    memcpy(m_backup_ram, loaded_data, sizeof(loaded_data));

    return true;
}

void Memory::SaveState(std::ostream& stream)
{
    using namespace std;
    stream.write(reinterpret_cast<const char*> (m_mpr), sizeof(m_mpr));
    stream.write(reinterpret_cast<const char*> (m_wram), sizeof(u8) * 0x8000);
    stream.write(reinterpret_cast<const char*> (&m_cdrom_ram_size), sizeof(m_cdrom_ram_size));
    stream.write(reinterpret_cast<const char*> (m_cdrom_ram), sizeof(u8) * m_cdrom_ram_size);
    stream.write(reinterpret_cast<const char*> (&m_card_ram_size), sizeof(m_card_ram_size));
    stream.write(reinterpret_cast<const char*> (m_card_ram), sizeof(u8) * m_card_ram_size);
    stream.write(reinterpret_cast<const char*> (&m_card_ram_start), sizeof(m_card_ram_start));
    stream.write(reinterpret_cast<const char*> (&m_card_ram_end), sizeof(m_card_ram_end));
    stream.write(reinterpret_cast<const char*> (m_backup_ram), sizeof(u8) * 0x800);
    stream.write(reinterpret_cast<const char*> (&m_backup_ram_enabled), sizeof(m_backup_ram_enabled));
    stream.write(reinterpret_cast<const char*> (&m_io_buffer), sizeof(m_io_buffer));
    stream.write(reinterpret_cast<const char*> (&m_mpr_buffer), sizeof(m_mpr_buffer));

    u8 mapper_type = Media::STANDARD_MAPPER;
    if (m_current_mapper == m_sf2_mapper)
        mapper_type = Media::SF2_MAPPER;
    else if (m_current_mapper == m_arcade_card_mapper)
        mapper_type = Media::ARCADE_CARD_MAPPER;
    stream.write(reinterpret_cast<const char*> (&mapper_type), sizeof(mapper_type));

    if (IsValidPointer(m_current_mapper))
        m_current_mapper->SaveState(stream);
}

void Memory::LoadState(std::istream& stream, int version, size_t end)
{
    using namespace std;
    stream.read(reinterpret_cast<char*> (m_mpr), sizeof(m_mpr));
    stream.read(reinterpret_cast<char*> (m_wram), sizeof(u8) * 0x8000);

    u32 serialized_cdrom_ram_size;
    stream.read(reinterpret_cast<char*> (&serialized_cdrom_ram_size), sizeof(serialized_cdrom_ram_size));
    u32 cdrom_ram_read_size = serialized_cdrom_ram_size;
    if (cdrom_ram_read_size > sizeof(m_cdrom_ram))
        cdrom_ram_read_size = sizeof(m_cdrom_ram);
    m_cdrom_ram_size = cdrom_ram_read_size;
    stream.read(reinterpret_cast<char*> (m_cdrom_ram), sizeof(u8) * cdrom_ram_read_size);
    if (serialized_cdrom_ram_size > cdrom_ram_read_size)
        stream.ignore(static_cast<streamsize>(serialized_cdrom_ram_size - cdrom_ram_read_size));

    u32 serialized_card_ram_size;
    stream.read(reinterpret_cast<char*> (&serialized_card_ram_size), sizeof(serialized_card_ram_size));
    u32 card_ram_read_size = serialized_card_ram_size;
    if (card_ram_read_size > sizeof(m_card_ram))
        card_ram_read_size = sizeof(m_card_ram);
    m_card_ram_size = card_ram_read_size & ~0x1FFFu;
    stream.read(reinterpret_cast<char*> (m_card_ram), sizeof(u8) * card_ram_read_size);
    if (serialized_card_ram_size > card_ram_read_size)
        stream.ignore(static_cast<streamsize>(serialized_card_ram_size - card_ram_read_size));

    stream.read(reinterpret_cast<char*> (&m_card_ram_start), sizeof(m_card_ram_start));
    stream.read(reinterpret_cast<char*> (&m_card_ram_end), sizeof(m_card_ram_end));
    stream.read(reinterpret_cast<char*> (m_backup_ram), sizeof(u8) * 0x800);
    stream.read(reinterpret_cast<char*> (&m_backup_ram_enabled), sizeof(m_backup_ram_enabled));
    stream.read(reinterpret_cast<char*> (&m_io_buffer), sizeof(m_io_buffer));
    stream.read(reinterpret_cast<char*> (&m_mpr_buffer), sizeof(m_mpr_buffer));

    Mapper* saved_mapper = m_current_mapper;

    if (version >= 43)
    {
        u8 mapper_type = Media::STANDARD_MAPPER;
        stream.read(reinterpret_cast<char*> (&mapper_type), sizeof(mapper_type));

        if (mapper_type == Media::SF2_MAPPER)
            saved_mapper = m_sf2_mapper;
        else if (mapper_type == Media::ARCADE_CARD_MAPPER)
            saved_mapper = m_arcade_card_mapper;
        else
        {
            saved_mapper = NULL;
            if (mapper_type != Media::STANDARD_MAPPER)
                stream.setstate(ios::failbit);
        }
    }
    else if (m_current_mapper != m_sf2_mapper)
    {
        // Older states don't store the mapper, but the Arcade Card RAM is larger than the rest of any state
        u64 position = static_cast<u64>(stream.tellg());
        saved_mapper = ((end > position) && ((end - position) >= 0x200000)) ? m_arcade_card_mapper : NULL;
    }

    if (IsValidPointer(saved_mapper))
        saved_mapper->LoadState(stream);

    if (saved_mapper != m_current_mapper)
    {
        Log("Save state mapper does not match current mapper");
        if (IsValidPointer(m_current_mapper))
            m_current_mapper->Reset();
    }

    ReloadMemoryMap();
}
