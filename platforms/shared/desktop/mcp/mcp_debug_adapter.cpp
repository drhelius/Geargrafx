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

#include "mcp_debug_adapter.h"
#include "input.h"
#include "log.h"
#include "../utils.h"
#include "../emu.h"
#include "../gui.h"
#include "../gui_actions.h"
#include "../gui_cheats.h"
#include "../gui_debug_constants.h"
#include "../gui_debug_disassembler.h"
#include "../gui_debug_memory.h"
#include "../gui_debug_memeditor.h"
#include "../gui_debug_rewind.h"
#include "../gui_debug_trace_logger.h"
#include "../gui_debug_profiler.h"
#include "../trace_logger_formatter.h"
#include "../config.h"
#include "../events.h"
#include "../rewind.h"
#include "../video_recorder.h"
#include <cstring>
#include <cctype>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <vector>
#include <algorithm>
#include "mmi_archive.h"
#include "laseractive.h"

static const int k_mcp_mouse_motion_step = 4;

static bool replace_mcp_disassembly_operand(GG_Disassembler_Record* record,
    std::string& instruction, const char* replacement)
{
    if (record->operand_length <= 0 || record->operand_offset < 0 ||
        (record->operand_offset + record->operand_length) > (int)instruction.length())
        return false;

    instruction.replace(record->operand_offset, record->operand_length, replacement);
    return true;
}

static int get_mcp_relative_displacement_index(GG_Disassembler_Record* record)
{
    GG_OPCode_Type type = k_huc6280_opcode_names[record->opcodes[0]].type;
    if (type == GG_OPCode_Type_1b_Relative)
        return 1;
    if (type == GG_OPCode_Type_1b_1b_Relative)
        return 2;
    return -1;
}

static u8 get_mcp_disassembly_bank(Memory* memory, u16 address,
    bool use_explicit_bank, u8 explicit_bank, u8 source_window)
{
    if (use_explicit_bank && (address >> 13) == source_window)
        return explicit_bank;
    return memory->GetBank(address);
}

static bool resolve_mcp_disassembly_symbol(GG_Disassembler_Record* record,
    std::string& instruction, u16 address, bool is_zp, u8 bank)
{
    u16 bank_address = is_zp ? (0x2000 | address) : address;
    DebugSymbol* symbol = gui_debug_get_symbol(bank, bank_address);
    if (!IsValidPointer(symbol))
        return false;

    return replace_mcp_disassembly_operand(record, instruction, symbol->text);
}

static bool resolve_mcp_disassembly_label(GG_Disassembler_Record* record,
    std::string& instruction, u16 address, bool is_zp, u8 bank)
{
    if (bank != 0xFF)
        return false;

    u16 label_lookup = is_zp ? (0x2000 | address) : address;
    u16 hardware_offset = label_lookup & 0xE000;

    const stDebugLabel* labels = k_debug_labels;
    int label_count = k_debug_label_count;
    u16 offset = label_lookup - hardware_offset;
    if (emu_get_core()->GetMedia()->IsLaserActive() &&
        ((offset >= 0x18C0 && offset <= 0x18C3) || (offset >= 0x1920 && offset <= 0x195F)))
    {
        labels = k_debug_laseractive_labels;
        label_count = k_debug_laseractive_label_count;
    }

    for (int i = 0; i < label_count; i++)
    {
        if (labels[i].address + hardware_offset == label_lookup)
        {
            char replacement[64];
            snprintf(replacement, sizeof(replacement), "%s_%04X",
                labels[i].label, address);
            return replace_mcp_disassembly_operand(record, instruction, replacement);
        }
    }

    return false;
}

static void format_cdrom_msf(u32 lba, char* buffer, size_t size)
{
    GG_CdRomMSF msf;
    LbaToMsf(lba, &msf);
    snprintf(buffer, size, "%02u:%02u:%02u", msf.minutes, msf.seconds, msf.frames);
}

static void format_cdrom_signed_msf(s32 lba, char* buffer, size_t size)
{
    if (lba < 0)
    {
        char msf[12];
        format_cdrom_msf((u32)-lba, msf, sizeof(msf));
        snprintf(buffer, size, "-%s", msf);
    }
    else
        format_cdrom_msf((u32)lba, buffer, size);
}

static double cdrom_cycles_to_ms(s32 cycles)
{
    if (cycles <= 0)
        return 0.0;

    return (double)cycles * 1000.0 / (double)GG_MASTER_CLOCK_RATE;
}

static json cheat_to_json(int index, const gui_CheatEntry* entry)
{
    json cheat;
    cheat["index"] = index;
    cheat["code"] = entry->code;
    cheat["description"] = entry->description;
    cheat["enabled"] = entry->enabled;
    cheat["valid"] = entry->valid;
    cheat["active"] = entry->active;
    return cheat;
}

static bool is_mouse_motion_button(const std::string& button)
{
    return button == "up" || button == "down" || button == "left" || button == "right";
}

static void get_mouse_motion_delta(const std::string& button, int* delta_x, int* delta_y)
{
    *delta_x = 0;
    *delta_y = 0;

    if (button == "up")
        *delta_y = -k_mcp_mouse_motion_step;
    else if (button == "down")
        *delta_y = k_mcp_mouse_motion_step;
    else if (button == "left")
        *delta_x = -k_mcp_mouse_motion_step;
    else if (button == "right")
        *delta_x = k_mcp_mouse_motion_step;
}

struct DisassemblerBookmark
{
    u16 address;
    char name[32];
};

static bool NormalizeMemoryAreaAddress(const MemoryAreaInfo& info, u32 address, u32* offset)
{
    bool virtual_area = info.id == MEMORY_EDITOR_LOGICAL || info.id == MEMORY_EDITOR_PHYSICAL;
    if (!IsValidPointer(offset) || (!virtual_area && !IsValidPointer(info.data)) || info.size == 0)
        return false;

    if (address < info.size)
    {
        *offset = address;
        return true;
    }

    return false;
}

static u32 GetMemoryAreaByteSize(const MemoryAreaInfo& info)
{
    return info.size * info.unit_size;
}

static int GetMemoryAreaAddressDigits(const MemoryAreaInfo& info)
{
    int digits = 1;
    u32 address = info.size > 0 ? info.size - 1 : 0;
    while (address >>= 4)
        digits++;
    return digits;
}

void DebugAdapter::Pause()
{
    emu_debug_enable();
    emu_debug_break();
}

void DebugAdapter::Resume()
{
    if (config_debug.debug)
        emu_debug_continue();
    else
        emu_resume();
}

json DebugAdapter::PauseEmulation(const json& paused)
{
    if (emu_is_empty())
        return {{"error", "No media loaded"}};

    bool resume = paused.is_boolean() && !paused.get<bool>();

    if (resume)
        emu_resume();
    else if (paused.is_boolean())
        emu_pause();

    json result = {{"paused", emu_is_debug_idle() || emu_is_paused()}};

    if (resume && emu_is_debug_idle())
        result["note"] = "Stopped in the debugger, use debug_continue";

    return result;
}

void DebugAdapter::StepInto()
{
    emu_debug_enable();
    emu_debug_step_into();
}

void DebugAdapter::StepOver()
{
    emu_debug_enable();
    emu_debug_step_over();
}

void DebugAdapter::StepOut()
{
    emu_debug_enable();
    emu_debug_step_out();
}

void DebugAdapter::StepFrame(int frames)
{
    emu_debug_enable();
    emu_debug_step_frames(frames);
}

json DebugAdapter::Reset(const json& stop_at_start)
{
    OverrideStart(stop_at_start);
    emu_resume();
    emu_reset();

    if (emu_get_start_paused() && !config_debug.debug)
        emu_pause();

    json result = {{"success", true}};
    FinishStart(stop_at_start, result);
    return result;
}

static void reset_option(const json& arguments, json& result, const char* name, int& value)
{
    if (arguments.contains(name))
    {
        const json& option = arguments[name];
        value = option == "zero" ? 1 : (option == "ones" ? 2 : 0);
    }

    result[name] = value == 1 ? "zero" : (value == 2 ? "ones" : "random");
}

static void phase_option(const json& arguments, json& result, const char* name, int& value)
{
    static const char* const phases[] = { "random", "0", "1", "2" };

    for (int i = 0; i < 4; i++)
    {
        if (arguments.value(name, "") == phases[i])
            value = i;
    }

    result[name] = phases[value];
}

static void line_option(const json& arguments, json& result, const char* name, int& value)
{
    if (arguments.contains(name))
    {
        const json& option = arguments[name];
        value = option.is_number_integer() ? CLAMP(option.get<int>(), 0, HUC6260_LINES - 2) + 1 : 0;
    }

    if (value > 0)
        result[name] = value - 1;
    else
        result[name] = "random";
}

json DebugAdapter::SetResetValues(const json& arguments)
{
    config_ResetValues values = arguments.value("restore_config", false) ? config_debug.reset : emu_get_reset_values();
    json result;
    reset_option(arguments, result, "registers", values.registers);
    reset_option(arguments, result, "mpr", values.mpr);
    reset_option(arguments, result, "ram", values.ram);
    reset_option(arguments, result, "card_ram", values.card_ram);
    reset_option(arguments, result, "arcade_card_ram", values.arcade_card);
    reset_option(arguments, result, "color_table", values.color_table);
    reset_option(arguments, result, "scsi_read_delay", values.scsi_read_delay);

    phase_option(arguments, result, "dot_clock_phase", values.dot_phase);
    line_option(arguments, result, "start_line", values.start_line);
    phase_option(arguments, result, "timer_phase", values.timer_phase);

    if (!arguments.empty())
        emu_set_reset_values(values);

    return result;
}

void DebugAdapter::OverrideStart(const json& stop_at_start)
{
    if (!stop_at_start.is_boolean())
        return;

    emu_debug_override_start(stop_at_start.get<bool>());
}

void DebugAdapter::FinishStart(const json& stop_at_start, json& result)
{
    emu_debug_clear_start_override();

    if (result.contains("error"))
        return;

    if (stop_at_start.is_boolean() && config_debug.debug)
        emu_resume();

    result["paused"] = emu_is_debug_idle() || emu_is_paused();
}

json DebugAdapter::GetDebugStatus()
{
    json result;

    if (!m_core)
    {
        result["error"] = "Core not initialized";
        return result;
    }

    bool is_paused = emu_is_debug_idle() || emu_is_paused();

    result["paused"] = is_paused;

    if (is_paused)
    {
        HuC6280* cpu = m_core->GetHuC6280();
        u16 pc = cpu->GetState()->PC->GetValue();

        bool at_breakpoint = cpu->BreakpointHit();

        result["at_breakpoint"] = at_breakpoint;

        std::ostringstream pc_ss;
        pc_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << pc;
        result["pc"] = pc_ss.str();
    }
    else
    {
        result["at_breakpoint"] = false;
    }

    return result;
}

bool DebugAdapter::SetBreakpoint(u32 address, int type, bool read, bool write, bool execute)
{
    HuC6280* cpu = m_core->GetHuC6280();
    if (!cpu->AddBreakpoint(type, address, 0, false, read, write, execute))
        return false;

    emu_debug_enable();
    return true;
}

bool DebugAdapter::SetBreakpointRange(u32 start_address, u32 end_address, int type, bool read, bool write, bool execute)
{
    HuC6280* cpu = m_core->GetHuC6280();
    if (!cpu->AddBreakpoint(type, start_address, end_address, true, read, write, execute))
        return false;

    emu_debug_enable();
    return true;
}

bool DebugAdapter::ClearBreakpointByAddress(u32 address, int type, bool range, u32 end_address)
{
    HuC6280* cpu = m_core->GetHuC6280();
    return range ? cpu->RemoveBreakpointRange(type, address, end_address)
        : cpu->RemoveBreakpoint(type, address);
}

std::vector<BreakpointInfo> DebugAdapter::ListBreakpoints()
{
    std::vector<BreakpointInfo> result;
    HuC6280* cpu = m_core->GetHuC6280();
    const std::vector<HuC6280::GG_Breakpoint>* breakpoints = cpu->GetBreakpoints();

    for (const HuC6280::GG_Breakpoint& brk : *breakpoints)
    {
        BreakpointInfo info;
        info.enabled = brk.enabled;
        info.type = brk.type;
        info.address1 = brk.address1;
        info.address2 = brk.address2;
        info.read = brk.read;
        info.write = brk.write;
        info.execute = brk.execute;
        info.range = brk.range;
        info.type_name = GetBreakpointTypeName(brk.type);
        result.push_back(info);
    }

    return result;
}

void DebugAdapter::SetRegister(const std::string& name, u32 value)
{
    HuC6280* cpu = m_core->GetHuC6280();
    HuC6280::HuC6280_State* state = cpu->GetState();

    if (name == "PC")
        state->PC->SetValue((u16)value);
    else if (name == "A")
        state->A->SetValue((u8)value);
    else if (name == "X")
        state->X->SetValue((u8)value);
    else if (name == "Y")
        state->Y->SetValue((u8)value);
    else if (name == "S")
        state->S->SetValue((u8)value);
    else if (name == "P")
        state->P->SetValue((u8)value);
}

std::vector<MemoryAreaInfo> DebugAdapter::ListMemoryAreas()
{
    std::vector<MemoryAreaInfo> result;

    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        MemoryAreaInfo info = GetMemoryAreaInfo(i);
        bool virtual_area = i == MEMORY_EDITOR_LOGICAL || i == MEMORY_EDITOR_PHYSICAL;
        if ((info.data != NULL || virtual_area) && info.size > 0)
        {
            result.push_back(info);
        }
    }

    return result;
}

std::vector<u8> DebugAdapter::ReadMemoryArea(int area, u32 offset, size_t size)
{
    std::vector<u8> result;
    MemoryAreaInfo info = GetMemoryAreaInfo(area);

    bool virtual_area = area == MEMORY_EDITOR_LOGICAL || area == MEMORY_EDITOR_PHYSICAL;
    if ((!virtual_area && info.data == NULL) || info.unit_size == 0 || offset >= info.size)
        return result;

    u32 byte_offset = offset * info.unit_size;
    u32 byte_size = GetMemoryAreaByteSize(info);
    u32 bytes_to_read = (u32)size;
    u32 bytes_remaining = byte_size - byte_offset;
    if (size > bytes_remaining)
        bytes_to_read = bytes_remaining;
    Memory* memory = virtual_area ? m_core->GetMemory() : NULL;

    for (u32 i = 0; i < bytes_to_read; i++)
    {
        if (!virtual_area)
        {
            result.push_back(info.data[byte_offset + i]);
            continue;
        }

        u32 address = byte_offset + i;
        u8 value = 0xFF;

        if (area == MEMORY_EDITOR_LOGICAL)
            memory->TryPeek((u16)address, &value);
        else
            memory->TryPeek((u16)(address & 0x1FFF), (u8)(address >> 13), &value);

        result.push_back(value);
    }

    return result;
}

size_t DebugAdapter::WriteMemoryArea(int area, u32 offset, const std::vector<u8>& data)
{
    MemoryAreaInfo info = GetMemoryAreaInfo(area);
    bool virtual_area = area == MEMORY_EDITOR_LOGICAL || area == MEMORY_EDITOR_PHYSICAL;

    if ((!virtual_area && info.data == NULL) || info.unit_size == 0 || offset >= info.size)
        return 0;

    u32 byte_offset = offset * info.unit_size;
    u32 byte_size = GetMemoryAreaByteSize(info);
    size_t bytes_written = 0;
    Memory* memory = virtual_area ? m_core->GetMemory() : NULL;

    if (data.size() > byte_size - byte_offset)
        return 0;

    for (size_t i = 0; virtual_area && i < data.size(); i++)
    {
        u32 address = byte_offset + (u32)i;
        bool writable = false;

        if (area == MEMORY_EDITOR_LOGICAL)
            writable = memory->CanPoke((u16)address);
        else
            writable = memory->CanPoke((u16)(address & 0x1FFF), (u8)(address >> 13));

        if (!writable)
            return 0;
    }

    for (size_t i = 0; i < data.size(); i++)
    {
        if (!virtual_area)
        {
            info.data[byte_offset + i] = data[i];
            bytes_written++;
            continue;
        }

        u32 address = byte_offset + (u32)i;
        bool written = false;

        if (area == MEMORY_EDITOR_LOGICAL)
            written = memory->TryPoke((u16)address, data[i]);
        else
            written = memory->TryPoke((u16)(address & 0x1FFF), (u8)(address >> 13), data[i]);

        if (written)
            bytes_written++;
    }

    return bytes_written;
}

std::vector<DisasmLine> DebugAdapter::GetDisassembly(u16 start_address, u16 end_address, int bank, bool resolve_symbols)
{
    std::vector<DisasmLine> result;
    Memory* memory = m_core->GetMemory();

    bool use_explicit_bank = (bank >= 0 && bank <= 0xFF);
    u8 explicit_bank = use_explicit_bank ? (u8)bank : 0;

    // Scan backwards from to find any instruction that might span into our range
    u16 scan_start = start_address;
    const int MAX_INSTRUCTION_SIZE = 7;

    for (int lookback = 1; lookback < MAX_INSTRUCTION_SIZE && scan_start > 0; lookback++)
    {
        u16 check_addr = start_address - lookback;

        if (use_explicit_bank)
        {
            u16 start_offset = start_address & 0x1FFF;
            if (lookback > start_offset)
                break;  // Would go past bank boundary
            check_addr = (start_address & 0xE000) | (start_offset - lookback);
        }

        GG_Disassembler_Record* record = NULL;

        if (use_explicit_bank)
        {
            record = memory->GetDisassemblerRecord(check_addr, (u8)bank);
        }
        else
        {
            record = memory->GetDisassemblerRecord(check_addr);
        }

        if (IsValidPointer(record) && record->name[0] != 0)
        {
            // Check if this instruction spans into our range
            u16 instr_end = check_addr + record->size - 1;
            if (instr_end >= start_address)
            {
                // This instruction overlaps with our range, start from here
                scan_start = check_addr;
                break;
            }
        }
    }

    u32 addr = scan_start;

    while (addr <= (u32)end_address)
    {
        GG_Disassembler_Record* record = NULL;

        if (use_explicit_bank)
            record = memory->GetDisassemblerRecord((u16)addr, (u8)bank);
        else
            record = memory->GetDisassemblerRecord((u16)addr);

        if (IsValidPointer(record) && record->name[0] != 0)
        {
            DisasmLine line;
            line.address = (u16)addr;
            line.bank = record->bank;
            line.name = record->name;
            line.bytes = record->bytes;
            line.segment = record->segment;
            line.size = record->size;
            line.jump = record->jump;
            line.jump_address = record->jump_address;
            line.jump_bank = record->jump_bank;
            line.has_operand_address = record->has_operand_address;
            line.operand_address = record->operand_address;
            line.operand_is_zp = record->operand_is_zp;
            line.subroutine = record->subroutine;
            line.irq = record->irq;

            u8 source_window = (u16)addr >> 13;

            if (line.jump)
            {
                int relative_index = get_mcp_relative_displacement_index(record);
                bool project_context = use_explicit_bank;
                if (!use_explicit_bank && relative_index >= 0)
                {
                    u16 recorded_source = (u16)(record->jump_address - record->size -
                        (s8)record->opcodes[relative_index]);
                    project_context = line.address != recorded_source;
                }

                if (project_context && relative_index >= 0)
                {
                    line.jump_address = (u16)(line.address + record->size +
                        (s8)record->opcodes[relative_index]);

                    if (config_debug.dis_syntax != GG_Disassembler_Syntax_WLADX)
                    {
                        char target[8];
                        snprintf(target, sizeof(target), "$%04X", line.jump_address);
                        replace_mcp_disassembly_operand(record, line.name, target);
                    }
                }

                if (project_context)
                {
                    line.jump_bank = get_mcp_disassembly_bank(memory, line.jump_address,
                        use_explicit_bank, explicit_bank, source_window);
                }
            }

            if (resolve_symbols)
            {
                u16 operand_address = 0;
                bool operand_is_zp = false;
                u8 operand_bank = 0;
                bool has_operand = false;

                if (line.jump)
                {
                    operand_address = line.jump_address;
                    operand_bank = line.jump_bank;
                    has_operand = true;
                }
                else if (line.has_operand_address)
                {
                    operand_address = line.operand_address;
                    operand_is_zp = line.operand_is_zp;
                    u16 bank_address = operand_is_zp ?
                        (0x2000 | operand_address) : operand_address;
                    operand_bank = use_explicit_bank ?
                        get_mcp_disassembly_bank(memory, bank_address, true,
                            explicit_bank, source_window) : record->operand_bank;
                    has_operand = true;
                }

                if (has_operand)
                {
                    bool resolved = resolve_mcp_disassembly_symbol(record, line.name,
                        operand_address, operand_is_zp, operand_bank);

                    if (!resolved)
                    {
                        resolved = resolve_mcp_disassembly_label(record, line.name,
                            operand_address, operand_is_zp, operand_bank);
                    }

                    if (!resolved && line.jump)
                    {
                        char auto_symbol[64];
                        if (gui_debug_get_auto_symbol(operand_bank, operand_address,
                            line.subroutine, auto_symbol, sizeof(auto_symbol)))
                        {
                            resolved = replace_mcp_disassembly_operand(record,
                                line.name, auto_symbol);
                        }
                    }
                }
            }

            strip_color_tags(line.name);
            result.push_back(line);

            u32 next_addr;

            // Move to next instruction
            // Handle wrap-around within the bank when explicit bank is used
            if (use_explicit_bank)
            {
                u16 offset_in_bank = (u16)addr & 0x1FFF;
                offset_in_bank += (u16)record->size;
                if (offset_in_bank >= 0x2000)
                {
                    // Reached end of bank
                    break;
                }
                next_addr = ((u16)addr & 0xE000) | offset_in_bank;
            }
            else
            {
                next_addr = addr + (u32)record->size;
            }

            if ((record->size == 0) || (next_addr <= addr))
                next_addr = addr + 1;

            addr = next_addr;
        }
        else
        {
            // No record at this address, try next byte
            addr++;
        }
    }

    return result;
}

const char* DebugAdapter::GetBreakpointTypeName(int type)
{
    switch (type)
    {
        case HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS:
            return "CPU ADDRESS";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM:
            return "VRAM";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM:
            return "PALETTE";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER:
            return "6270 REG";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER:
            return "6260 REG";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_WRAM:
            return "SYSTEM RAM";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_ZERO_PAGE:
            return "ZERO PAGE";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_ROM:
            return "ROM";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_CARD_RAM:
            return "CARD RAM";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_CDROM_RAM:
            return "CDROM RAM";
        case HuC6280::HuC6280_BREAKPOINT_TYPE_BACKUP_RAM:
            return "BACKUP RAM";
        default:
            return "UNKNOWN";
    }
}

MemoryAreaInfo DebugAdapter::GetMemoryAreaInfo(int area)
{
    MemoryAreaInfo info;
    info.id = area;
    info.data = NULL;
    info.size = 0;
    info.unit_size = 1;

    Memory* memory = m_core->GetMemory();
    Media* media = m_core->GetMedia();
    HuC6260* huc6260 = m_core->GetHuC6260();
    HuC6270* huc6270_1 = m_core->GetHuC6270_1();
    HuC6270* huc6270_2 = m_core->GetHuC6270_2();
    Adpcm* adpcm = m_core->GetAdpcm();
    bool is_sgx = media->IsSGX();

    switch (area)
    {
        case MEMORY_EDITOR_LOGICAL:
            info.name = "LOGICAL";
            info.size = 0x10000;
            break;
        case MEMORY_EDITOR_PHYSICAL:
            info.name = "PHYSICAL";
            info.size = 0x200000;
            break;
        case MEMORY_EDITOR_RAM:
            info.name = "SYSTEM RAM";
            info.data = memory->GetWorkingRAM();
            info.size = 0x2000 * (is_sgx ? 4 : 1);
            break;
        case MEMORY_EDITOR_ZERO_PAGE:
            info.name = "ZP";
            info.data = memory->GetWorkingRAM();
            info.size = 0x100;
            break;
        case MEMORY_EDITOR_ROM:
            info.name = media->IsLaserActive() ? "BIOS" : "ROM";
            info.data = media->IsLaserActive() ? media->GetMappedBios() : media->GetROM();
            info.size = media->IsLaserActive() ? media->GetMappedBiosSize() : media->GetROMSize();
            break;
        case MEMORY_EDITOR_CARD_RAM:
            info.name = media->IsLaserActive() ? "PAC SRAM" : "CARD RAM";
            info.data = memory->GetCardRAM();
            info.size = memory->GetCardRAMSize();
            break;
        case MEMORY_EDITOR_BACKUP_RAM:
            info.name = "BRAM";
            info.data = memory->GetBackupRAM();
            info.size = memory->GetBackupRAMSize();
            break;
        case MEMORY_EDITOR_PALETTES:
            info.name = "PALETTES";
            info.data = (u8*)huc6260->GetColorTable();
            info.size = 512;
            info.unit_size = sizeof(u16);
            break;
        case MEMORY_EDITOR_VRAM_1:
            info.name = is_sgx ? "VRAM 1" : "VRAM";
            info.data = (u8*)huc6270_1->GetVRAM();
            info.size = HUC6270_VRAM_SIZE;
            info.unit_size = sizeof(u16);
            break;
        case MEMORY_EDITOR_VRAM_2:
            if (is_sgx)
            {
                info.name = "VRAM 2";
                info.data = (u8*)huc6270_2->GetVRAM();
                info.size = HUC6270_VRAM_SIZE;
                info.unit_size = sizeof(u16);
            }
            break;
        case MEMORY_EDITOR_SAT_1:
            info.name = is_sgx ? "SAT 1" : "SAT";
            info.data = (u8*)huc6270_1->GetSAT();
            info.size = HUC6270_SAT_SIZE;
            info.unit_size = sizeof(u16);
            break;
        case MEMORY_EDITOR_SAT_2:
            if (is_sgx)
            {
                info.name = "SAT 2";
                info.data = (u8*)huc6270_2->GetSAT();
                info.size = HUC6270_SAT_SIZE;
                info.unit_size = sizeof(u16);
            }
            break;
        case MEMORY_EDITOR_CDROM_RAM:
            if (media->IsCDROMHardwareEnabled())
            {
                info.name = "CDROM RAM";
                info.data = memory->GetCDROMRAM();
                info.size = memory->GetCDROMRAMSize();
            }
            break;
        case MEMORY_EDITOR_ADPCM_RAM:
            if (media->IsCDROMHardwareEnabled())
            {
                info.name = "ADPCM";
                info.data = adpcm->GetRAM();
                info.size = 0x10000;
            }
            break;
        case MEMORY_EDITOR_ARCADE_RAM:
            if (media->IsArcadeCard())
            {
                info.name = "ARCADE";
                info.data = memory->GetArcadeRAM();
                info.size = memory->GetArcadeCardRAMSize();
            }
            break;
        case MEMORY_EDITOR_MB128:
            if (m_core->GetInput()->GetMB128()->IsConnected())
            {
                info.name = "MB128";
                info.data = m_core->GetInput()->GetMB128()->GetRAM();
                info.size = 0x20000;
            }
            break;
        default:
            break;
    }

    return info;
}

json DebugAdapter::GetMediaInfo()
{
    json info;
    Media* media = m_core->GetMedia();

    info["emulator"] = GG_TITLE;
    info["emulator_version"] = GG_VERSION;
    info["ready"] = media->IsReady();
    info["file_path"] = media->GetFilePath();
    info["file_name"] = media->GetFileName();
    info["file_directory"] = media->GetFileDirectory();
    info["file_extension"] = media->GetFileExtension();

    std::ostringstream crc_ss;
    crc_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(8) << media->GetCRC();
    info["crc"] = crc_ss.str();

    info["is_hes"] = media->IsHES();
    info["is_sgx"] = media->IsSGX();
    info["is_cdrom"] = media->IsCDROM();
    info["is_cdrom_hardware_enabled"] = media->IsCDROMHardwareEnabled();
    info["laseractive"] = media->IsLaserActive();
    info["is_gameexpress"] = media->IsGameExpress();
    info["is_arcade_card"] = media->IsArcadeCard();
    info["is_mb128"] = media->IsMB128();

    info["rom_size"] = media->GetROMSize();
    info["card_ram_size"] = media->GetCardRAMSize();

    GG_Console_Type console_type = media->GetConsoleType();
    switch (console_type)
    {
        case GG_CONSOLE_AUTO:
            info["console_type"] = media->IsSGX() ? "SuperGrafx" : "Auto";
            break;
        case GG_CONSOLE_PCE:
            info["console_type"] = "PC Engine";
            break;
        case GG_CONSOLE_TG16:
            info["console_type"] = "TurboGrafx-16";
            break;
        case GG_CONSOLE_SGX:
            info["console_type"] = "SuperGrafx";
            break;
        default:
            info["console_type"] = "Unknown";
            break;
    }

    if (media->IsCDROMHardwareEnabled())
    {
        if (media->IsLaserActive())
            info["cdrom_type"] = "LaserActive LD-ROM²";
        else
        {
            GG_CDROM_Type cdrom_type = media->GetCDROMType();
            switch (cdrom_type)
            {
                case GG_CDROM_AUTO:
                    info["cdrom_type"] = media->IsArcadeCard() ? "Arcade CD-ROM²" :
                        (media->GetCardRAMSize() > 0 ? "Super CD-ROM²" : "CD-ROM²");
                    break;
                case GG_CDROM_STANDARD:
                    info["cdrom_type"] = "CD-ROM²";
                    break;
                case GG_CDROM_SUPER_CDROM:
                    info["cdrom_type"] = "Super CD-ROM²";
                    break;
                case GG_CDROM_ARCADE_CARD:
                    info["cdrom_type"] = "Arcade CD-ROM²";
                    break;
                default:
                    info["cdrom_type"] = "Unknown";
                    break;
            }
        }
    }

    Media::HuCardMapper mapper = media->GetMapper();
    switch (mapper)
    {
        case Media::STANDARD_MAPPER:
            info["mapper"] = "Standard";
            break;
        case Media::SF2_MAPPER:
            info["mapper"] = "Street Fighter II";
            break;
        case Media::ARCADE_CARD_MAPPER:
            info["mapper"] = "Arcade Card";
            break;
        default:
            info["mapper"] = "Unknown";
            break;
    }

    bool bios_ready = media->IsBiosReady();
    info["loaded_bios"] = bios_ready;
    if (bios_ready)
    {
        if (media->IsLaserActive())
        {
            const GG_MmiInfo* mmi = m_core->GetCDROMMedia()->GetMmiInfo();
            if (mmi && (mmi->card == "System Card 1.0"))
            {
                info["bios_name"] = media->GetBiosName(true);
                info["valid_bios"] = media->IsSyscardBiosValid();
                info["laseractive_card"] = mmi->card;
            }
            else if (mmi && (mmi->card == "Games Express"))
            {
                info["bios_name"] = media->GetBiosName(false);
                info["valid_bios"] = media->IsGameExpressBiosValid();
                info["laseractive_card"] = mmi->card;
            }
            else
            {
                GG_LaserActive_Region region = media->GetSelectedLaserActiveRegion();
                info["bios_name"] = media->GetPacBiosName(region);
                info["valid_bios"] = media->IsPacBiosValid(region);
                info["bios_crc32"] = media->GetPacBiosCRC(region);
                info["laseractive_region"] = region == GG_LASERACTIVE_REGION_US ? "US" : "Japan";
            }
        }
        else
        {
            bool syscard = !media->IsGameExpress();
            info["bios_name"] = media->GetBiosName(syscard);
            info["valid_bios"] = syscard ? media->IsSyscardBiosValid() : media->IsGameExpressBiosValid();
        }
    }

    if (m_core->GetCDROMMedia()->IsMmi())
    {
        CdRomMedia* cdrom_media = m_core->GetCDROMMedia();
        const GG_MmiInfo* mmi = cdrom_media->GetMmiInfo();
        const GG_MmiMediaInfo* selected = cdrom_media->GetSelectedMmiMedia();
        info["mmi_media_count"] = mmi ? mmi->media.size() : 0;
        info["mmi_ejected"] = cdrom_media->IsMmiEjected();
        if (mmi)
        {
            info["mmi_system"] = mmi->system;
            info["mmi_catalog_id"] = mmi->catalog_id;
            info["mmi_region_code"] = mmi->region_code;
        }
        if (selected)
        {
            info["mmi_selected_name"] = selected->name;
            info["mmi_selected_sequence"] = selected->sequence_number;
            info["mmi_selected_volume"] = selected->volume_number;
            info["mmi_selected_side"] = selected->side_number;
            info["mmi_selected_type"] = selected->type;
            info["mmi_selected_format"] = selected->format;
        }
    }

    info["backup_ram_forced"] = media->IsBackupRAMForced();
    info["preload_cdrom"] = media->IsPreloadCdRomEnabled();
    info["softpatch_applied"] = media->IsSoftpatchApplied();
    if (media->IsSoftpatchApplied())
        info["softpatch_path"] = media->GetSoftpatchPath();

    return info;
}

json DebugAdapter::ListMmiMedia()
{
    json result;
    const GG_MmiInfo* info = m_core->GetCDROMMedia()->GetMmiInfo();
    if (!info)
        return {{"error", "No MMI media loaded"}};

    json media = json::array();
    for (size_t i = 0; i < info->media.size(); i++)
    {
        const GG_MmiMediaInfo& item = info->media[i];
        media.push_back({
            {"index", i},
            {"name", item.name},
            {"sequence", item.sequence_number},
            {"volume", item.volume_number},
            {"side", item.side_number},
            {"type", item.type},
            {"format", item.format},
            {"selected", i == m_core->GetCDROMMedia()->GetSelectedMmiMediaIndex()}
        });
    }
    result["ejected"] = m_core->GetCDROMMedia()->IsMmiEjected();
    result["media"] = media;
    return result;
}

json DebugAdapter::EjectMmiMedia()
{
    if (!m_core->EjectLaserDisc())
        return {{"error", "Unable to eject MMI media"}};
    emu_audio_reset();
    rewind_reset();
    return {{"success", true}, {"ejected", true}};
}

json DebugAdapter::InsertMmiMedia()
{
    if (!m_core->InsertLaserDisc())
        return {{"error", "Unable to insert MMI media"}};
    emu_audio_reset();
    rewind_reset();
    return {{"success", true}, {"ejected", false}};
}

json DebugAdapter::SelectMmiMedia(u32 index)
{
    if (!m_core->GetCDROMMedia()->IsMmiEjected())
        return {{"error", "Eject MMI media before selecting a side"}};
    if (!m_core->SelectLaserDiscMedia(index))
        return {{"error", "Invalid or unloadable MMI media index"}};
    emu_audio_reset();
    rewind_reset();
    return {{"success", true}, {"index", index}, {"ejected", true}};
}

json DebugAdapter::ListRecentMedia()
{
    json result;
    json recent_media = json::array();

    for (int index = 0; index < config_max_recent_roms; index++)
    {
        const std::string& path = config_emulator.recent_roms[index];

        if (path.empty())
            continue;

        json entry;
        entry["index"] = index;
        entry["file_path"] = path;
        entry["file_name"] = get_filename(path.c_str());
        recent_media.push_back(entry);
    }

    result["count"] = recent_media.size();
    result["recent_media"] = recent_media;

    return result;
}

json DebugAdapter::GetHuC6280Status()
{
    json status;
    HuC6280* processor = m_core->GetHuC6280();
    HuC6280::HuC6280_State* proc_state = processor->GetState();
    Memory* memory = m_core->GetMemory();
    Input* input = m_core->GetInput();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // Status register (P)
    ss << std::setw(2) << (int)proc_state->P->GetValue();
    status["P"] = ss.str();
    ss.str("");

    // Program Counter
    ss << std::setw(4) << proc_state->PC->GetValue();
    status["PC"] = ss.str();
    ss.str("");

    // Physical PC
    ss << std::setw(6) << memory->GetPhysicalAddress(proc_state->PC->GetValue());
    status["physical_PC"] = ss.str();
    ss.str("");

    // Stack Pointer
    ss << std::setw(4) << (0x2100 | proc_state->S->GetValue());
    status["SP"] = ss.str();
    ss.str("");

    // Registers
    ss << std::setw(2) << (int)proc_state->A->GetValue();
    status["A"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)proc_state->X->GetValue();
    status["X"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)proc_state->Y->GetValue();
    status["Y"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)proc_state->S->GetValue();
    status["S"] = ss.str();
    ss.str("");

    // MPR registers
    json mpr_array = json::array();
    for (int i = 0; i < 8; i++)
    {
        json mpr_info;
        ss << std::setw(2) << (int)memory->GetMpr(i);
        mpr_info["value"] = ss.str();
        ss.str("");
        mpr_info["index"] = i;
        mpr_array.push_back(mpr_info);
    }
    status["MPR"] = mpr_array;

    // I/O register
    ss << std::setw(2) << (int)input->GetIORegister();
    status["IO"] = ss.str();
    ss.str("");

    // Timer
    status["TIMER"] = (*proc_state->TIMER) ? true : false;
    ss << std::setw(2) << (int)*proc_state->TIMER_COUNTER;
    status["TIMER_COUNTER"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)*proc_state->TIMER_RELOAD;
    status["TIMER_RELOAD"] = ss.str();
    ss.str("");

    // Interrupt registers
    ss << std::setw(2) << (int)*proc_state->IDR;
    status["IDR"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)*proc_state->IRR;
    status["IRR"] = ss.str();
    ss.str("");

    // IRQ status
    status["IRQ1_enabled"] = (*proc_state->IDR & 0x02) == 0;
    status["IRQ1_asserted"] = (*proc_state->IRR & 0x02) != 0;
    status["IRQ2_enabled"] = (*proc_state->IDR & 0x01) == 0;
    status["IRQ2_asserted"] = (*proc_state->IRR & 0x01) != 0;
    status["TIQ_enabled"] = (*proc_state->IDR & 0x04) == 0;
    status["TIQ_asserted"] = (*proc_state->IRR & 0x04) != 0;

    // I/O status
    status["IO_SEL"] = input->GetSel();
    status["IO_CLR"] = input->GetClr();

    // Speed
    status["SPEED"] = *proc_state->SPEED ? "7.16 MHz" : "1.79 MHz";

    return status;
}

json DebugAdapter::GetHuC6270Registers(int vdc)
{
    if (vdc < 1 || vdc > 2)
        return json::object();

    HuC6270* huc6270 = (vdc == 1) ? m_core->GetHuC6270_1() : m_core->GetHuC6270_2();
    HuC6270::HuC6270_State* huc6270_state = huc6270->GetState();

    json registers = json::array();

    // HuC6270 has 20 valid registers (0x00-0x13), although the array has 32 slots
    for (int i = 0; i < 20; i++)
    {
        json reg = json::array();
        reg.push_back(i);

        std::ostringstream ss;
        ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << huc6270_state->R[i];
        reg.push_back(ss.str());

        registers.push_back(reg);
    }

    // Add address register
    json ar = json::array();
    ar.push_back("AR");
    std::ostringstream ar_ss;
    ar_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << *huc6270_state->AR;
    ar.push_back(ar_ss.str());
    registers.push_back(ar);

    // Add status register (read-only)
    json sr = json::array();
    sr.push_back("SR");
    std::ostringstream sr_ss;
    sr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << *huc6270_state->SR;
    sr.push_back(sr_ss.str());
    registers.push_back(sr);

    json result;
    result["fields"] = json::array({"index", "value"});
    result["registers"] = registers;

    return result;
}

json DebugAdapter::WriteHuC6270Register(int vdc, int reg, u16 value)
{
    json result;

    if (vdc < 1 || vdc > 2)
    {
        result["error"] = "Invalid VDC number (must be 1 or 2)";
        return result;
    }

    if (reg < 0 || reg > 20)
    {
        result["error"] = "Invalid register number (must be 0-19 or 20 for AR)";
        return result;
    }

    HuC6270* huc6270 = (vdc == 1) ? m_core->GetHuC6270_1() : m_core->GetHuC6270_2();

    if (!huc6270)
    {
        result["error"] = "VDC not available";
        return result;
    }

    HuC6270::HuC6270_State* huc6270_state = huc6270->GetState();

    if (reg == 20)
    {
        // Write to Address Register
        *huc6270_state->AR = value;
        result["register"] = "AR";
    }
    else
    {
        // Write to data registers (0-19)
        huc6270_state->R[reg] = value;
        result["register"] = reg;
    }

    result["success"] = true;
    result["vdc"] = vdc;

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << value;
    result["value"] = ss.str();

    return result;
}

json DebugAdapter::GetHuC6270Status(int vdc)
{
    if (vdc < 1 || vdc > 2)
        return json::object();

    json status;
    HuC6260* huc6260 = m_core->GetHuC6260();
    HuC6270* huc6270 = (vdc == 1) ? m_core->GetHuC6270_1() : m_core->GetHuC6270_2();
    HuC6270::HuC6270_State* huc6270_state = huc6270->GetState();

    std::ostringstream ss;

    // Speed
    const char* speed_names[] = { "5.36 MHz", "7.16 MHz", "10.8 MHz" };
    status["speed"] = speed_names[huc6260->GetSpeed()];

    // Position
    status["x"] = *huc6270_state->HPOS;
    status["y"] = *huc6270_state->VPOS;

    // States
    const char* h_states[] = { "HDS", "HDW", "HDE", "HSW" };
    const char* v_states[] = { "VDS", "VDW", "VCR", "VSW" };
    status["h_state"] = h_states[*huc6270_state->H_STATE];
    status["v_state"] = v_states[*huc6270_state->V_STATE];

    // Control register
    status["background_enabled"] = (huc6270_state->R[HUC6270_REG_CR] & 0x0080) != 0;
    status["sprites_enabled"] = (huc6270_state->R[HUC6270_REG_CR] & 0x0040) != 0;

    const char* disp_output[] = { "DISP", "~BURST", "~INTHSYNC", "INVALID" };
    status["display_output"] = disp_output[(huc6270_state->R[HUC6270_REG_CR] >> 8) & 0x03];

    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) 
       << (int)k_huc6270_read_write_increment[(huc6270_state->R[HUC6270_REG_CR] >> 11) & 0x03];
    status["rw_increment"] = ss.str();
    ss.str("");

    // Interrupt requests
    status["int_collision"] = (huc6270_state->R[HUC6270_REG_CR] & HUC6270_CONTROL_COLLISION) != 0;
    status["int_overflow"] = (huc6270_state->R[HUC6270_REG_CR] & HUC6270_CONTROL_OVERFLOW) != 0;
    status["int_scanline"] = (huc6270_state->R[HUC6270_REG_CR] & HUC6270_CONTROL_SCANLINE) != 0;
    status["int_vblank"] = (huc6270_state->R[HUC6270_REG_CR] & HUC6270_CONTROL_VBLANK) != 0;

    // Status register
    status["collision_detected"] = (*huc6270_state->SR & HUC6270_STATUS_COLLISION) != 0;
    status["overflow_detected"] = (*huc6270_state->SR & HUC6270_STATUS_OVERFLOW) != 0;
    status["scanline_interrupt"] = (*huc6270_state->SR & HUC6270_STATUS_SCANLINE) != 0;
    status["vblank_active"] = (*huc6270_state->SR & HUC6270_STATUS_VBLANK) != 0;
    status["vram_dma_end"] = (*huc6270_state->SR & HUC6270_STATUS_VRAM_END) != 0;
    status["sat_dma_end"] = (*huc6270_state->SR & HUC6270_STATUS_SAT_END) != 0;
    status["busy"] = (*huc6270_state->SR & HUC6270_STATUS_BUSY) != 0;

    return status;
}

json DebugAdapter::GetHuC6260Status()
{
    json status;
    HuC6260* huc6260 = m_core->GetHuC6260();
    HuC6260::HuC6260_State* huc6260_state = huc6260->GetState();

    // Speed
    const char* speed_names[] = { "5.36 MHz", "7.16 MHz", "10.8 MHz" };
    status["speed"] = speed_names[huc6260->GetSpeed()];

    // Position
    status["x"] = *huc6260_state->HPOS;
    status["y"] = *huc6260_state->VPOS;

    // Lines
    status["lines"] = huc6260->GetTotalLines();

    // Sync signals
    status["hsync"] = *huc6260_state->HSYNC ? "HIGH" : "LOW";
    status["vsync"] = *huc6260_state->VSYNC ? "HIGH" : "LOW";

    // Control register
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)*huc6260_state->CR;
    status["control_reg"] = ss.str();
    ss.str("");

    // CTA register
    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << *huc6260_state->CTA;
    status["cta"] = ss.str();
    ss.str("");

    // Blur and B&W
    status["blur"] = (*huc6260_state->CR & 0x04) != 0;
    status["black_white"] = (*huc6260_state->CR & 0x80) != 0;

    return status;
}

json DebugAdapter::GetHuC6202Status()
{
    if (!m_core->GetMedia()->IsSGX())
        return json::object();

    json status;
    HuC6202* huc6202 = m_core->GetHuC6202();
    HuC6202::HuC6202_State* huc6202_state = huc6202->GetState();

    status["selected_vdc"] = *huc6202_state->VDC2_SELECTED ? 2 : 1;
    status["window_1"] = *huc6202_state->WINDOW_1;
    status["window_2"] = *huc6202_state->WINDOW_2;

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    ss << std::setw(2) << (int)*huc6202_state->PRIORITY_1;
    status["priority_1"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*huc6202_state->PRIORITY_2;
    status["priority_2"] = ss.str();
    ss.str("");

    status["irq_vdc1"] = *huc6202_state->IRQ1_1;
    status["irq_vdc2"] = *huc6202_state->IRQ1_2;

    // Window priority regions
    const char* window_names[] = { "none", "window_1", "window_2", "both" };
    json window_priority = json::array();
    for (int i = 0; i < 4; i++)
    {
        json region;
        region["region"] = window_names[i];
        region["vdc1_enabled"] = huc6202_state->WINDOW_PRIORITY[i].vdc_1_enabled;
        region["vdc2_enabled"] = huc6202_state->WINDOW_PRIORITY[i].vdc_2_enabled;
        region["priority_mode"] = huc6202_state->WINDOW_PRIORITY[i].priority_mode;
        window_priority.push_back(region);
    }
    status["window_priority"] = window_priority;

    return status;
}

json DebugAdapter::GetPSGStatus()
{
    json status;
    HuC6280PSG* psg = m_core->GetAudio()->GetPSG();
    HuC6280PSG::HuC6280PSG_State* psg_state = psg->GetState();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    status["channel_select"] = *psg_state->CHANNEL_SELECT;

    ss << std::setw(2) << (int)*psg_state->MAIN_AMPLITUDE;
    status["main_amplitude"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*psg_state->LFO_FREQUENCY;
    status["lfo_frequency"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*psg_state->LFO_CONTROL;
    status["lfo_control"] = ss.str();
    ss.str("");

    // Channel info
    json channels = json::array();
    for (int i = 0; i < 6; i++)
    {
        json channel;
        HuC6280PSG::HuC6280PSG_Channel* psg_channel = &psg_state->CHANNELS[i];

        channel["index"] = i;
        channel["mute"] = psg_channel->mute;
        channel["enabled"] = psg_channel->enabled;
        channel["frequency"] = psg_channel->frequency;
        channel["dda"] = psg_channel->dda_enabled;
        channel["noise"] = psg_channel->noise_enabled;

        ss << std::setw(2) << (int)psg_channel->vol_left;
        channel["vol_left"] = ss.str();
        ss.str("");

        ss << std::setw(2) << (int)psg_channel->vol_right;
        channel["vol_right"] = ss.str();
        ss.str("");

        ss << std::setw(2) << (int)psg_channel->amplitude;
        channel["amplitude"] = ss.str();
        ss.str("");

        channel["wave_index"] = psg_channel->wave_index;

        channels.push_back(channel);
    }
    status["channels"] = channels;

    return status;
}

json DebugAdapter::GetCDROMStatus()
{
    if (!m_core->GetMedia()->IsCDROMHardwareEnabled())
        return json::object();

    json status;
    CdRom* cdrom = m_core->GetCDROM();
    CdRomMedia* cdrom_media = m_core->GetCDROMMedia();
    ScsiController* scsi_controller = m_core->GetScsiController();
    CdRom::CdRom_State* cdrom_state = cdrom->GetState();
    ScsiController::Scsi_State* scsi_state = scsi_controller->GetState();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // CD-ROM state
    status["reset"] = *cdrom_state->RESET;
    status["bram_enabled"] = *cdrom_state->BRAM_ENABLED;

    // IRQs
    ss << std::setw(2) << (int)*cdrom_state->ENABLED_IRQS;
    status["enabled_irqs"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*cdrom_state->ACTIVE_IRQS;
    status["active_irqs"] = ss.str();
    ss.str("");

    status["irq_adpcm_half"] = (*cdrom_state->ACTIVE_IRQS & CDROM_IRQ_ADPCM_HALF) != 0;
    status["irq_adpcm_end"] = (*cdrom_state->ACTIVE_IRQS & CDROM_IRQ_ADPCM_END) != 0;
    status["irq_status"] = (*cdrom_state->ACTIVE_IRQS & CDROM_IRQ_STATUS_AND_MSG_IN) != 0;
    status["irq_data"] = (*cdrom_state->ACTIVE_IRQS & CDROM_IRQ_DATA_IN) != 0;

    // SCSI
    status["scsi_phase"] = k_scsi_phase_names[*scsi_state->PHASE];

    ss << std::setw(2) << (int)*scsi_state->DB;
    status["scsi_data_bus"] = ss.str();
    ss.str("");

    // SCSI signals
    status["scsi_bsy"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_BSY) != 0;
    status["scsi_sel"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_SEL) != 0;
    status["scsi_cd"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_CD) != 0;
    status["scsi_io"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_IO) != 0;
    status["scsi_msg"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_MSG) != 0;
    status["scsi_req"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_REQ) != 0;
    status["scsi_ack"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_ACK) != 0;
    status["scsi_atn"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_ATN) != 0;
    status["scsi_rst"] = (*scsi_state->SIGNALS & ScsiController::SCSI_SIGNAL_RST) != 0;

    // Events
    status["next_event"] = k_scsi_event_names[*scsi_state->NEXT_EVENT];
    status["cycles_to_event"] = *scsi_state->NEXT_EVENT_CYCLES;
    status["next_sector_load"] = *scsi_state->LOAD_SECTOR;
    status["cycles_to_load"] = *scsi_state->NEXT_LOAD_CYCLES;
    status["sectors_left"] = *scsi_state->LOAD_SECTOR_COUNT;

    ss << std::setw(2) << (int)*cdrom_state->FADER;
    status["fader"] = ss.str();
    ss.str("");

    // Media info
    status["media_type"] = cdrom_media->GetFileExtension();
    status["tracks"] = cdrom_media->GetTrackCount();

    GG_CdRomMSF length = cdrom_media->GetCdRomLength();
    char time_str[16];
    snprintf(time_str, sizeof(time_str), "%02d:%02d:%02d", length.minutes, length.seconds, length.frames);
    status["length"] = time_str;
    status["sector_count"] = cdrom_media->GetSectorCount();

    if (m_core->GetMedia()->IsLaserActive())
    {
        LaserActive::Status laseractive;
        m_core->GetLaserActive()->GetStatus(laseractive);
        status["laseractive"] = true;
        status["laseractive_head_lba"] = laseractive.head_lba;
        status["laseractive_seek_latency"] = laseractive.seek_latency;
        status["laseractive_track"] = laseractive.current_track;
        status["laseractive_drive_state"] = laseractive.current_drive_state;
        status["laseractive_paused"] = laseractive.paused;
        status["laseractive_sram_enabled"] = laseractive.sram_enabled;
        status["laseractive_ejected"] = laseractive.ejected;
        status["laseractive_drive_mode"] = (int)laseractive.drive_mode;
        status["laseractive_sample"] = laseractive.sample;
        status["laseractive_video_frame"] = laseractive.video_frame;
        status["laseractive_search_sectors"] = laseractive.search_sectors;
        status["laseractive_analog_fade_samples_left"] = laseractive.analog_fade_samples_left;
        status["laseractive_analog_fade_samples_right"] = laseractive.analog_fade_samples_right;
        status["laseractive_analog_muted_left"] = laseractive.analog_muted_left;
        status["laseractive_analog_muted_right"] = laseractive.analog_muted_right;
        status["pd6103a_input_frozen"] = laseractive.input_frozen;
        status["pd6103a_output_frozen"] = laseractive.output_frozen;
        status["pd6103a_input"] = json::array();
        status["pd6103a_output"] = json::array();
        for (int i = 0; i < 0x20; i++)
        {
            status["pd6103a_input"].push_back(laseractive.input_registers[i]);
            status["pd6103a_output"].push_back(laseractive.output_registers[i]);
        }
    }

    return status;
}

json DebugAdapter::ListCDROMTracks()
{
    if (!m_core->GetMedia()->IsCDROM())
    {
        json err;
        err["error"] = "No CD-ROM media loaded";
        return err;
    }

    CdRomMedia* cdrom_media = m_core->GetCDROMMedia();
    const std::vector<CdRomImage::Track>& tracks = cdrom_media->GetTracks();
    u32 current_lba = cdrom_media->GetCurrentSector();
    s32 current_track = cdrom_media->FindTrackFromLBA(current_lba, true);
    int audio_tracks = 0;
    int data_tracks = 0;

    json result;
    json track_list = json::array();

    for (size_t i = 0; i < tracks.size(); i++)
    {
        const CdRomImage::Track& t = tracks[i];
        json track;

        track["number"] = (int)(i + 1);
        track["type"] = TrackTypeName(t.type);
        track["is_audio"] = t.type == GG_CDROM_AUDIO_TRACK;
        track["is_current"] = (s32)i == current_track;
        track["sector_size"] = t.sector_size;
        track["start_lba"] = t.start_lba;
        track["end_lba"] = t.end_lba;
        track["sector_count"] = t.sector_count;

        char start_msf[16];
        snprintf(start_msf, sizeof(start_msf), "%02d:%02d:%02d", t.start_msf.minutes, t.start_msf.seconds, t.start_msf.frames);
        track["start_msf"] = start_msf;

        char end_msf[16];
        snprintf(end_msf, sizeof(end_msf), "%02d:%02d:%02d", t.end_msf.minutes, t.end_msf.seconds, t.end_msf.frames);
        track["end_msf"] = end_msf;

        char duration_msf[16];
        format_cdrom_msf(t.sector_count, duration_msf, sizeof(duration_msf));
        track["duration_msf"] = duration_msf;

        track["has_lead_in"] = t.has_lead_in;
        if (t.has_lead_in)
        {
            u32 lead_in_sectors = t.start_lba - t.lead_in_lba;
            char lead_in_msf[16];
            format_cdrom_msf(lead_in_sectors, lead_in_msf, sizeof(lead_in_msf));
            track["lead_in_lba"] = t.lead_in_lba;
            track["lead_in_sectors"] = lead_in_sectors;
            track["lead_in_msf"] = lead_in_msf;
        }

        track["file_offset"] = t.file_offset;

        track_list.push_back(track);

        if (t.type == GG_CDROM_AUDIO_TRACK)
            audio_tracks++;
        else
            data_tracks++;
    }

    GG_CdRomMSF total_length = cdrom_media->GetCdRomLength();
    char total_length_msf[16];
    snprintf(total_length_msf, sizeof(total_length_msf), "%02u:%02u:%02u",
        total_length.minutes, total_length.seconds, total_length.frames);

    result["media_name"] = cdrom_media->GetFileName();
    result["media_type"] = cdrom_media->GetFileExtension();
    result["track_count"] = (int)tracks.size();
    result["audio_track_count"] = audio_tracks;
    result["data_track_count"] = data_tracks;
    result["total_length_msf"] = total_length_msf;
    result["sector_count"] = cdrom_media->GetSectorCount();
    result["current_lba"] = current_lba;
    result["current_track"] = current_track >= 0 ? current_track + 1 : 0;
    result["tracks"] = track_list;

    return result;
}

json DebugAdapter::GetArcadeCardStatus()
{
    if (!m_core->GetMedia()->IsArcadeCard())
        return json::object();

    json status;
    Memory* memory = m_core->GetMemory();
    ArcadeCardMapper* arcade_card_mapper = memory->GetArcadeCardMapper();
    ArcadeCardMapper::ArcadeCard_State* arcade_card_state = arcade_card_mapper->GetState();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // Main registers
    ss << std::setw(8) << *arcade_card_state->REGISTER;
    status["register"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*arcade_card_state->SHIFT_AMOUNT;
    status["shift_amount"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*arcade_card_state->ROTATE_AMOUNT;
    status["rotate_amount"] = ss.str();
    ss.str("");

    // Ports
    json ports = json::array();
    for (int i = 0; i < 4; i++)
    {
        json port;
        ArcadeCardMapper::ArcadeCard_Port* port_data = &arcade_card_state->PORTS[i];

        port["index"] = i;

        ss << std::setw(8) << port_data->base;
        port["base_address"] = ss.str();
        ss.str("");

        ss << std::setw(4) << port_data->offset;
        port["offset"] = ss.str();
        ss.str("");

        ss << std::setw(4) << port_data->increment;
        port["increment"] = ss.str();
        ss.str("");

        ss << std::setw(2) << (int)port_data->control;
        port["control"] = ss.str();
        ss.str("");

        port["add_offset"] = port_data->add_offset;
        port["auto_increment"] = port_data->auto_increment;
        port["signed_offset"] = port_data->signed_offset;
        port["increment_base"] = port_data->increment_base;

        const char* trigger_names[] = { "NONE", "LOW_BYTE", "HIGH_BYTE", "REG_0A" };
        port["offset_trigger"] = trigger_names[port_data->offset_trigger];

        ports.push_back(port);
    }
    status["ports"] = ports;

    return status;
}

json DebugAdapter::GetCDROMAudioStatus()
{
    if (!m_core->GetMedia()->IsCDROMHardwareEnabled())
        return json::object();

    json status;
    CdRom* cdrom = m_core->GetCDROM();
    CdRomMedia* cdrom_media = m_core->GetCDROMMedia();
    CdRomAudio* cdrom_audio = m_core->GetCDROMAudio();
    CdRomAudio::CdRomAudio_State* cdrom_audio_state = cdrom_audio->GetState();
    bool is_laseractive = m_core->GetMedia()->IsLaserActive();
    LaserActive::Status laseractive = {};
    if (is_laseractive)
        m_core->GetLaserActive()->GetStatus(laseractive);
    CdRomAudio::CdAudioState current_state = cdrom_audio->GetCurrentState();
    u32 current_lba = is_laseractive ? (u32)MAX(laseractive.head_lba, 0) :
        *cdrom_audio_state->CURRENT_LBA;
    s32 current_track = cdrom_media->FindTrackFromLBA(current_lba, true);
    const std::vector<CdRomImage::Track>& tracks = cdrom_media->GetTracks();
    const CdRomImage::Track* track = NULL;

    if ((current_track >= 0) && ((size_t)current_track < tracks.size()))
        track = &tracks[(size_t)current_track];

    // State
    const char* state_names[] = { "PLAYING", "IDLE", "PAUSED", "STOPPED" };
    status["state"] = state_names[current_state];

    // Stop event
    const char* stop_event_names[] = { "STOP", "LOOP", "IRQ" };
    status["stop_event"] = stop_event_names[*cdrom_audio_state->STOP_EVENT];

    bool audio_sector = cdrom_media->IsAudioSector(current_lba);
    bool audible = (current_state == CdRomAudio::CD_AUDIO_STATE_PLAYING) &&
        (*cdrom_audio_state->SEEK_CYCLES <= 0) &&
        (*cdrom_audio_state->PLAYBACK_DELAY_CYCLES <= 0) && audio_sector;
    const char* output_state = "SILENT";

    if (current_state == CdRomAudio::CD_AUDIO_STATE_PLAYING)
    {
        if (*cdrom_audio_state->SEEK_CYCLES > 0)
            output_state = "SEEKING";
        else if (*cdrom_audio_state->PLAYBACK_DELAY_CYCLES > 0)
            output_state = "DELAYED";
        else if (audio_sector)
            output_state = "AUDIBLE";
        else
            output_state = "MUTED";
    }

    status["output_state"] = output_state;
    status["audible"] = audible;
    status["audio_sector"] = audio_sector;

    // LBA positions
    status["start_lba"] = *cdrom_audio_state->START_LBA;
    status["stop_lba"] = *cdrom_audio_state->STOP_LBA;
    status["current_lba"] = current_lba;

    char start_msf[16];
    char stop_msf[16];
    char current_msf[16];
    format_cdrom_msf(*cdrom_audio_state->START_LBA, start_msf, sizeof(start_msf));
    format_cdrom_msf(*cdrom_audio_state->STOP_LBA, stop_msf, sizeof(stop_msf));
    format_cdrom_msf(current_lba, current_msf, sizeof(current_msf));
    status["start_position_msf"] = start_msf;
    status["stop_position_msf"] = stop_msf;
    status["current_position_msf"] = current_msf;

    status["current_track"] = current_track >= 0 ? current_track + 1 : 0;
    if (IsValidPointer(track))
    {
        s32 track_position_lba = (s32)current_lba - (s32)track->start_lba;
        char track_position_msf[16];
        char track_length_msf[16];
        format_cdrom_signed_msf(track_position_lba, track_position_msf, sizeof(track_position_msf));
        format_cdrom_msf(track->sector_count, track_length_msf, sizeof(track_length_msf));

        status["current_track_type"] = TrackTypeName(track->type);
        status["current_track_sector_size"] = track->sector_size;
        status["current_track_start_lba"] = track->start_lba;
        status["current_track_end_lba"] = track->end_lba;
        status["current_track_position_lba"] = track_position_lba;
        status["current_track_position_msf"] = track_position_msf;
        status["current_track_length_msf"] = track_length_msf;
    }

    // Seek info
    status["seek_cycles"] = *cdrom_audio_state->SEEK_CYCLES;
    status["seek_ms"] = cdrom_cycles_to_ms(*cdrom_audio_state->SEEK_CYCLES);
    status["playback_delay_cycles"] = *cdrom_audio_state->PLAYBACK_DELAY_CYCLES;
    status["playback_delay_ms"] = cdrom_cycles_to_ms(*cdrom_audio_state->PLAYBACK_DELAY_CYCLES);

    // Sample info
    status["frame_samples"] = *cdrom_audio_state->FRAME_SAMPLES;
    status["frame_samples_per_channel"] = *cdrom_audio_state->FRAME_SAMPLES / 2;
    status["current_sample"] = *cdrom_audio_state->CURRENT_SAMPLE;
    status["samples_per_sector"] = 2352 / 4;
    status["left_sample"] = cdrom_audio->GetLeftSample();
    status["right_sample"] = cdrom_audio->GetRightSample();

    u8 fader = *cdrom->GetState()->FADER;
    bool fader_enabled = IS_SET_BIT(fader, 3);
    bool fader_adpcm = IS_SET_BIT(fader, 1);
    bool fader_cd_audio = cdrom->IsFaderEnabled(false);
    status["fader_raw"] = fader;
    status["fader_enabled"] = fader_enabled;
    status["fader_applies_to_cd_audio"] = fader_cd_audio;
    status["fader_target"] = fader_enabled ? (fader_adpcm ? "ADPCM" : "CD_AUDIO") : "NONE";
    status["fader_speed"] = fader_enabled ? (IS_SET_BIT(fader, 2) ? "FAST" : "SLOW") : "NONE";
    status["fader_gain"] = fader_cd_audio ? cdrom->GetFaderValue() : 1.0;

    if (is_laseractive)
    {
        static const char* modes[] = { "INACTIVE", "SEEKING", "READING", "PLAYING", "PAUSED", "STOPPED" };
        status["laseractive"] = true;
        status["state"] = modes[laseractive.drive_mode];
        status["current_lba"] = laseractive.head_lba;
        status["current_track"] = laseractive.current_track;
        status["current_sample"] = laseractive.sample;
        status["seek_ms"] = laseractive.seek_latency * (1000.0 / 75.0);
        status["seek_cycles"] = (u64)laseractive.seek_latency * GG_MASTER_CLOCK_RATE / 75;
        status["playback_delay_ms"] = 0;
        status["playback_delay_cycles"] = 0;
        status["audible"] = cdrom_audio->GetLeftSample() != 0 || cdrom_audio->GetRightSample() != 0;
        status["output_state"] = laseractive.drive_mode == LaserActive::DRIVE_SEEKING ? "SEEKING" :
            (status["audible"].get<bool>() ? "AUDIBLE" : "SILENT");
        format_cdrom_signed_msf(laseractive.head_lba, current_msf, sizeof(current_msf));
        status["current_position_msf"] = current_msf;
    }
    return status;
}

json DebugAdapter::GetADPCMStatus()
{
    if (!m_core->GetMedia()->IsCDROMHardwareEnabled())
        return json::object();

    json status;
    Adpcm* adpcm = m_core->GetAdpcm();
    Adpcm::Adpcm_State* adpcm_state = adpcm->GetState();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // State
    status["playing"] = *adpcm_state->PLAYING;

    ss << std::setw(4) << (*adpcm_state->READ_POINTER >> 1);
    status["read_address"] = ss.str();
    ss.str("");

    ss << std::setw(4) << (*adpcm_state->WRITE_POINTER >> 1);
    status["write_address"] = ss.str();
    ss.str("");

    status["length"] = (*adpcm_state->LENGTH >> 1);

    float frequency = (float)((adpcm->GetClockSpeed() / (16 - (*adpcm_state->SAMPLE_RATE & 0x0F))) / 1000.0);
    status["frequency_khz"] = frequency;

    // Registers
    u8 status_reg = adpcm->GetStatusRegisterSnapshot();
    ss << std::setw(2) << (int)status_reg;
    status["status_register"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*adpcm_state->CONTROL;
    status["control"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)*adpcm_state->DMA;
    status["dma"] = ss.str();
    ss.str("");

    ss << std::setw(4) << *adpcm_state->ADDRESS;
    status["address"] = ss.str();
    ss.str("");

    // Sample info
    status["frame_samples"] = *adpcm_state->FRAME_SAMPLES;

    return status;
}

json DebugAdapter::GetScreenshot()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    // Get runtime info for screen dimensions
    GG_Runtime_Info runtime;
    m_core->GetRuntimeInfo(runtime);

    // Get PNG screenshot from emu
    unsigned char* png_buffer = NULL;
    int png_size = emu_get_screenshot_png(&png_buffer);

    if (png_size == 0 || !png_buffer)
    {
        result["error"] = "Failed to capture screenshot";
        return result;
    }

    // Encode PNG data to base64
    std::string base64_png = base64_encode(png_buffer, png_size);

    // Free the buffer allocated by stbi_write_png_to_mem (uses malloc internally)
    free(png_buffer);

    result["__mcp_image"] = true;
    result["data"] = base64_png;
    result["mimeType"] = "image/png";
    result["width"] = runtime.screen_width;
    result["height"] = runtime.screen_height;

    return result;
}

static const char* const k_video_recording_ratios[] = { "screen", "square", "4:3", "16:9", "16:10", "6:5" };
static const char* const k_video_recording_qualities[] = { "low", "medium", "high", "lossless", "lossless_compressed" };
static const int k_video_recording_ratio_count = sizeof(k_video_recording_ratios) / sizeof(k_video_recording_ratios[0]);
static const int k_video_recording_quality_count = sizeof(k_video_recording_qualities) / sizeof(k_video_recording_qualities[0]);

static int find_video_recording_option(const std::string& value, const char* const* options, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (value == options[i])
            return i;
    }
    return -1;
}

json DebugAdapter::StartVideoRecording(const std::string& file_path, int scale, const std::string& aspect_ratio, const std::string& quality)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] StartVideoRecording failed: No media loaded");
        return result;
    }

    if (emu_is_video_recording())
    {
        result["error"] = "Video recording is already active";
        return result;
    }

    int ratio = aspect_ratio.empty() ? config_video.recording_ratio : find_video_recording_option(aspect_ratio, k_video_recording_ratios, k_video_recording_ratio_count);
    int quality_index = quality.empty() ? config_video.recording_quality : find_video_recording_option(quality, k_video_recording_qualities, k_video_recording_quality_count);

    if ((scale != 0) && ((scale < 1) || (scale > 20)))
    {
        result["error"] = "Invalid scale";
        return result;
    }

    if ((ratio < 0) || (quality_index < 0))
    {
        result["error"] = "Invalid aspect ratio or quality";
        return result;
    }

    if (scale != 0)
        config_video.recording_scale = scale;
    config_video.recording_ratio = ratio;
    config_video.recording_quality = quality_index;

    if (!gui_action_start_video_recording(file_path.empty() ? NULL : file_path.c_str()))
    {
        result["error"] = "Failed to start video recording";
        Log("[MCP] StartVideoRecording failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = video_recorder_get_file_path();
    result["scale"] = config_video.recording_scale;
    result["aspect_ratio"] = k_video_recording_ratios[config_video.recording_ratio];
    result["quality"] = k_video_recording_qualities[config_video.recording_quality];

    return result;
}

json DebugAdapter::StopVideoRecording()
{
    json result;

    if (!gui_action_stop_video_recording())
    {
        const char* error = video_recorder_get_error();
        result["error"] = error ? error : "Video recording is not active";
        return result;
    }

    result["success"] = true;
    result["file_path"] = video_recorder_get_file_path();
    result["frames"] = video_recorder_get_frame_count();

    return result;
}

json DebugAdapter::StartLoadMedia(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadMedia failed: File path is required");
        return result;
    }

    if (!gui_load_rom(file_path.c_str(), NULL, gui_RomLoadNoAutoState))
    {
        result["error"] = "Another media load is already in progress";
        Log("[MCP] LoadMedia failed: load already in progress");
        return result;
    }

    result["file_path"] = file_path;

    return result;
}

bool DebugAdapter::IsMediaLoading() const
{
    return gui_is_rom_loading() && emu_is_media_loading();
}

json DebugAdapter::FinishLoadMedia(const std::string& file_path)
{
    json result;

    if ((gui_is_rom_loading() && !gui_finish_loading_rom()) || !m_core || !m_core->GetMedia()->IsReady())
    {
        bool parent_missing = m_core && m_core->GetMedia()->IsChdParentMissing();
        result["error"] = parent_missing ? "Failed to load media file: parent CHD not found in the same folder" :
            "Failed to load media file";
        Log("[MCP] LoadMedia failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;
    result["rom_name"] = m_core->GetMedia()->GetFileName();
    result["is_cdrom"] = m_core->GetMedia()->IsCDROM();
    result["is_sgx"] = m_core->GetMedia()->IsSGX();
    result["softpatch_applied"] = m_core->GetMedia()->IsSoftpatchApplied();
    if (m_core->GetMedia()->IsSoftpatchApplied())
        result["softpatch_path"] = m_core->GetMedia()->GetSoftpatchPath();

    return result;
}

json DebugAdapter::LoadBios(const std::string& file_path, bool syscard)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadBios failed: File path is required");
        return result;
    }

    bool success = emu_load_bios(file_path.c_str(), syscard);

    if (!success)
    {
        result["error"] = "Failed to load BIOS file";
        Log("[MCP] LoadBios failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;
    result["type"] = syscard ? "syscard" : "gameexpress";
    Media* media = m_core->GetMedia();
    bool valid_crc = syscard ? media->IsSyscardBiosValid() : media->IsGameExpressBiosValid();
    result["valid_crc"] = valid_crc;
    result["bios_name"] = media->GetBiosName(syscard);

    if (!valid_crc)
        result["warning"] = "CRC does not match any known BIOS";

    return result;
}

json DebugAdapter::LoadPacBios(const std::string& file_path, GG_LaserActive_Region region)
{
    if (file_path.empty())
        return {{"error", "File path is required"}};
    if (!emu_load_pac_bios(file_path.c_str(), region))
        return {{"error", "Failed to load LaserActive BIOS file"}};

    Media* media = m_core->GetMedia();
    if (media->IsLaserActive())
        gui_action_reset();
    return {
        {"success", true},
        {"file_path", file_path},
        {"type", region == GG_LASERACTIVE_REGION_US ? "pac_us" : "pac_japan"},
        {"valid_crc", media->IsPacBiosValid(region)},
        {"bios_name", media->GetPacBiosName(region)},
        {"crc32", media->GetPacBiosCRC(region)}
    };
}

json DebugAdapter::LoadSymbols(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadSymbols failed: File path is required");
        return result;
    }

    gui_debug_load_symbols_file(file_path.c_str());

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::ListSaveStateSlots()
{
    json result;
    json slots = json::array();
    json empty_slots = json::array();

    update_savestates_data();

    for (int i = 0; i < 5; i++)
    {
        json slot;
        slot["slot"] = i + 1;

        if (emu_savestates[i].rom_name[0] != 0)
        {
            slot["rom_name"] = emu_savestates[i].rom_name;
            slot["timestamp"] = emu_savestates[i].timestamp;
            slot["version"] = emu_savestates[i].version;
            slot["valid"] = (emu_savestates[i].version >= GG_SAVESTATE_MIN_VERSION && emu_savestates[i].version <= GG_SAVESTATE_VERSION);
            slot["has_screenshot"] = IsValidPointer(emu_savestates_screenshots[i].data);

            if (emu_savestates[i].emu_build[0] != 0)
                slot["emu_build"] = emu_savestates[i].emu_build;

            slots.push_back(slot);
        }
        else
        {
            empty_slots.push_back(i + 1);
        }
    }

    result["current_slot"] = config_emulator.save_slot + 1;
    result["empty_slots"] = empty_slots;
    result["slots"] = slots;

    return result;
}

json DebugAdapter::SelectSaveStateSlot(int slot)
{
    json result;

    if (slot < 1 || slot > 5)
    {
        result["error"] = "Invalid slot number (must be 1-5)";
        Log("[MCP] SelectSaveStateSlot failed: Invalid slot %d", slot);
        return result;
    }

    config_emulator.save_slot = slot - 1;

    result["success"] = true;
    result["slot"] = slot;

    return result;
}

json DebugAdapter::SaveState()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] SaveState failed: No media loaded");
        return result;
    }

    int slot = config_emulator.save_slot + 1;
    emu_save_state_slot(slot);

    result["success"] = true;
    result["slot"] = slot;
    result["rom_name"] = m_core->GetMedia()->GetFileName();

    return result;
}

json DebugAdapter::LoadState()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] LoadState failed: No media loaded");
        return result;
    }

    if (emu_turbolink_is_active())
    {
        result["error"] = "State loading is unavailable while TurboLink is active";
        Log("[MCP] LoadState failed: TurboLink is active");
        return result;
    }

    int slot = config_emulator.save_slot + 1;

    update_savestates_data();

    if (emu_savestates[config_emulator.save_slot].rom_name[0] == 0)
    {
        result["error"] = "Save state slot is empty";
        Log("[MCP] LoadState failed: Slot %d is empty", slot);
        return result;
    }

    emu_load_state_slot(slot);

    result["success"] = true;
    result["slot"] = slot;

    return result;
}

json DebugAdapter::SaveStateFile(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] SaveStateFile failed: File path is required");
        return result;
    }

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] SaveStateFile failed: No media loaded");
        return result;
    }

    if (!m_core->SaveState(file_path.c_str(), -1, false))
    {
        result["error"] = "Failed to save state file";
        Log("[MCP] SaveStateFile failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::LoadStateFile(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadStateFile failed: File path is required");
        return result;
    }

    if (emu_turbolink_is_active())
    {
        result["error"] = "State loading is unavailable while TurboLink is active";
        Log("[MCP] LoadStateFile failed: TurboLink is active");
        return result;
    }

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] LoadStateFile failed: No media loaded");
        return result;
    }

    if (!emu_load_state_file(file_path.c_str()))
    {
        result["error"] = "Failed to load state file";
        Log("[MCP] LoadStateFile failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::SetFastForwardSpeed(int speed)
{
    json result;

    if (emu_turbolink_is_active())
    {
        result["error"] = "Fast-forward is unavailable while TurboLink is active";
        return result;
    }

    if (speed < 0 || speed > 4)
    {
        result["error"] = "Invalid speed (must be 0-4: 0=1.5x, 1=2x, 2=2.5x, 3=3x, 4=Unlimited)";
        Log("[MCP] SetFastForwardSpeed failed: Invalid speed %d", speed);
        return result;
    }

    config_emulator.ffwd_speed = speed;

    result["success"] = true;
    result["speed"] = speed;
    
    const char* speed_names[] = {"1.5x", "2x", "2.5x", "3x", "Unlimited"};
    result["speed_name"] = speed_names[speed];

    return result;
}

json DebugAdapter::ToggleFastForward(bool enabled)
{
    json result;

    if (emu_turbolink_is_active() && enabled)
    {
        result["error"] = "Fast-forward is unavailable while TurboLink is active";
        return result;
    }

    config_emulator.ffwd = enabled;
    gui_action_ffwd();

    result["success"] = true;
    result["enabled"] = enabled;
    result["speed"] = config_emulator.ffwd_speed;

    return result;
}

json DebugAdapter::ControllerButton(int player, const std::string& button, const std::string& action)
{
    json result;

    // Validate action
    if (action != "press" && action != "release" && action != "press_and_release")
    {
        result["error"] = "Invalid action (must be: press, release, press_and_release)";
        return result;
    }

    // Convert player 1-5 to GG_Controllers enum (0-4)
    if (player < 1 || player > 5)
    {
        result["error"] = "Invalid player number (must be 1-5)";
        return result;
    }
    GG_Controllers controller = static_cast<GG_Controllers>(player - 1);
    bool is_mouse = IsMouseController(player);

    std::string button_lower = button;
    std::transform(button_lower.begin(), button_lower.end(), button_lower.begin(), ::tolower);

    GG_Keys key = GG_KEY_NONE;
    if (button_lower == "i") key = GG_KEY_I;
    else if (button_lower == "ii") key = GG_KEY_II;
    else if (button_lower == "select") key = GG_KEY_SELECT;
    else if (button_lower == "run") key = GG_KEY_RUN;
    else if (button_lower == "up") key = GG_KEY_UP;
    else if (button_lower == "right") key = GG_KEY_RIGHT;
    else if (button_lower == "down") key = GG_KEY_DOWN;
    else if (button_lower == "left") key = GG_KEY_LEFT;
    else if (button_lower == "iii") key = GG_KEY_III;
    else if (button_lower == "iv") key = GG_KEY_IV;
    else if (button_lower == "v") key = GG_KEY_V;
    else if (button_lower == "vi") key = GG_KEY_VI;
    else
    {
        result["error"] = "Invalid button name";
        return result;
    }

    if (is_mouse && is_mouse_motion_button(button_lower))
    {
        if (action == "press_and_release")
        {
            int delta_x = 0;
            int delta_y = 0;
            get_mouse_motion_delta(button_lower, &delta_x, &delta_y);
            ApplyMouseMotion(player, delta_x, delta_y);
            result["mouse_delta_x"] = delta_x;
            result["mouse_delta_y"] = delta_y;
        }
        else
        {
            result["__mouse_motion"] = true;
        }

        result["success"] = true;
        result["player"] = player;
        result["button"] = button;
        result["action"] = action;
        return result;
    }

    if (is_mouse && key != GG_KEY_I && key != GG_KEY_II && key != GG_KEY_SELECT && key != GG_KEY_RUN)
    {
        result["error"] = "Mouse controller only supports up, down, left, right, select, run, I, and II";
        return result;
    }

    if (action == "press")
    {
        emu_key_pressed(controller, key);
    }
    else if (action == "release")
    {
        emu_key_released(controller, key);
    }
    else if (action == "press_and_release")
    {
        emu_key_pressed(controller, key);
        // Mark for delayed release - McpManager will handle releasing after some frames
        result["__delayed_release"] = true;
    }

    result["success"] = true;
    result["player"] = player;
    result["button"] = button;
    result["action"] = action;

    return result;
}

json DebugAdapter::GetInputState()
{
    static const char* button_names[] = {"up", "down", "left", "right", "select", "run", "I", "II", "III", "IV", "V", "VI"};
    static const GG_Keys button_keys[] = {
        GG_KEY_UP, GG_KEY_DOWN, GG_KEY_LEFT, GG_KEY_RIGHT, GG_KEY_SELECT, GG_KEY_RUN,
        GG_KEY_I, GG_KEY_II, GG_KEY_III, GG_KEY_IV, GG_KEY_V, GG_KEY_VI
    };

    json players = json::array();
    Input* input = m_core->GetInput();

    for (int player = 0; player < GG_MAX_GAMEPADS; player++)
    {
        json pressed = json::array();
        GG_Controllers controller = static_cast<GG_Controllers>(player);
        bool is_mouse = IsMouseController(player + 1);

        for (size_t i = 0; i < sizeof(button_keys) / sizeof(button_keys[0]); i++)
        {
            bool mouse_button = button_keys[i] == GG_KEY_SELECT || button_keys[i] == GG_KEY_RUN ||
                button_keys[i] == GG_KEY_I || button_keys[i] == GG_KEY_II;

            if ((!is_mouse || mouse_button) && input->IsKeyPressed(controller, button_keys[i]))
                pressed.push_back(button_names[i]);
        }

        players.push_back({{"player", player + 1}, {"pressed", pressed}});
    }

    json result;
    result["players"] = players;

    return result;
}

json DebugAdapter::GetTurboLinkStatus()
{
    if (!m_core)
        return {{"error", "Core unavailable"}};

    Input* input = m_core->GetInput();
    TurboLinkStatus link = emu_turbolink_get_status();
    GG_TurboLink_Drive drive = input->GetTurboLinkDrive();
    u8 input_base = input->GetIORegister();
    u8 o = (input->GetSel() ? 0x01 : 0x00) | (input->GetClr() ? 0x02 : 0x00);
    bool sample_valid = input->HasTurboLinkSample();
    u8 lines = input->GetTurboLinkLastSampledLines();
    u8 port_result = input->GetTurboLinkLastPortResult();
    bool mux_active = input->IsTurboLinkCableConnected() && input->GetClr();
    u64 cycle = m_core->GetTurboLinkCycle();

    const char* mode = "disabled";
    if (link.mode == TurboLinkModeConnected)
        mode = "connected";
    else if (link.mode == TurboLinkModeFault)
        mode = "fault";

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    json io_port;
    io_port["address"] = "1000";
    ss << std::setw(2) << (int)input_base;
    io_port["input_base"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)o;
    io_port["output_control"] = ss.str();

    json control;
    control["sel"] = input->GetSel();
    control["clr"] = input->GetClr();
    control["input_source"] = mux_active ? "turbolink" : "controller";
    control["hardware_endpoint_active"] = input->IsTurboLinkCableConnected();
    control["pull_low_mask"] = drive.drive_mask;
    control["link1_driver"] = (drive.drive_mask & GG_TURBOLINK_LINE_1) ? "low" : "released";
    control["link2_driver"] = (drive.drive_mask & GG_TURBOLINK_LINE_2) ? "low" : "released";

    json last_sample;
    last_sample["valid"] = sample_valid;

    if (sample_valid)
    {
        last_sample["tick"] = input->GetTurboLinkLastSampleTick();
        last_sample["sel"] = input->GetTurboLinkLastSampleSel();
        last_sample["clr"] = input->GetTurboLinkLastSampleClr();
        last_sample["local_pull_low_mask"] = input->GetTurboLinkLastSamplePullLowMask();
        last_sample["physical_mask"] = lines;
        last_sample["link1"] = (lines & GG_TURBOLINK_LINE_1) ? "high" : "low";
        last_sample["link2"] = (lines & GG_TURBOLINK_LINE_2) ? "high" : "low";
        last_sample["d0"] = (port_result & 0x01) != 0;
        last_sample["d1"] = (port_result & 0x02) != 0;
        last_sample["d2"] = (port_result & 0x04) != 0;
        last_sample["d3"] = (port_result & 0x08) != 0;
        ss.str("");
        ss << std::setw(2) << (int)port_result;
        last_sample["port_result"] = ss.str();
    }

    json timing;
    timing["link_cycle"] = cycle;
    timing["last_o_write_tick"] = input->GetTurboLinkLastControlTick();
    timing["last_drive_tick"] = input->GetTurboLinkLastDriveTick();

    json transport;
    transport["type"] = "shared_memory";
    transport["mode"] = mode;
    transport["session_active"] = link.active;
    transport["local_hardware_ready"] = link.local_hardware_ready;
    transport["remote_member_active"] = link.remote_active;
    transport["remote_hardware_ready"] = link.remote_hardware_ready;
    transport["operational_cable"] = link.cable_connected;
    transport["endpoint"] = link.endpoint;
    transport["last_error"] = link.last_error;
    transport["session"] = link.session;
    transport["local_peer_id"] = link.local_peer_id;
    transport["remote_peer_id"] = link.remote_peer_id;
    transport["peer_count"] = link.peer_count;
    transport["pacing_mode"] = !link.cable_connected ? "local" : (link.pacing_peer ? "leader" : "follower");
    transport["local_generation"] = link.local_generation;
    transport["remote_generation"] = link.remote_generation;
    transport["local_anchor_tick"] = link.local_anchor_tick;
    transport["bus_anchor_tick"] = link.bus_anchor_tick;
    transport["local_tick"] = link.local_tick;
    transport["bus_tick"] = link.bus_tick;
    transport["max_lead_ticks"] = TURBOLINK_MAX_LEAD_TICKS;
    if (link.remote_hardware_ready)
        transport["remote_commit_tick"] = link.remote_tick;

    if (link.cable_connected)
    {
        transport["lead_ticks"] = link.lead_ticks;
    }
    transport["remote_heartbeat_age_us"] = link.remote_heartbeat_age_us;
    transport["published_pull_low_mask"] = link.local_pull_low_mask;

    json shared_sample;
    shared_sample["valid"] = link.sample_valid;
    if (link.sample_valid)
    {
        shared_sample["local_tick"] = link.last_sample_local_tick;
        shared_sample["bus_tick"] = link.last_sample_bus_tick;
        shared_sample["remote_generation"] = link.last_sample_remote_generation;
        shared_sample["local_pull_low_mask"] = link.last_sample_local_pull_low_mask;
        shared_sample["remote_pull_low_mask"] = link.last_sample_remote_pull_low_mask;
        shared_sample["physical_mask"] = link.last_sampled_lines;
    }
    transport["last_sample"] = shared_sample;
    transport["drive_events_published"] = link.events_published;
    transport["line_samples"] = link.line_samples;
    transport["sync_calls"] = link.sync_calls;
    transport["exact_waits"] = link.exact_waits;
    transport["barrier_waits"] = link.barrier_waits;
    transport["barrier_wait_us"] = link.barrier_wait_us;
    transport["barrier_wait_max_us"] = link.barrier_wait_max_us;
    transport["barrier_wait_over_1ms"] = link.barrier_wait_over_1ms;
    transport["barrier_wait_over_10ms"] = link.barrier_wait_over_10ms;
    transport["barrier_wait_over_50ms"] = link.barrier_wait_over_50ms;
    transport["spin_iterations"] = link.spin_iterations;
    transport["sleep_calls"] = link.sleep_calls;
    transport["sync_gap_max_us"] = link.sync_gap_max_us;
    transport["sync_gap_over_50ms"] = link.sync_gap_over_50ms;
    transport["history_overflows"] = link.history_overflows;
    transport["peer_detaches"] = link.peer_detaches;
    transport["peer_detach_max_age_us"] = link.peer_detach_max_age_us;
    transport["slot_reclaims"] = link.slot_reclaims;
    transport["seqlock_retries"] = link.seqlock_retries;
    transport["attachments"] = link.attachments;

    json result;
    result["io_port"] = io_port;
    result["control"] = control;
    result["last_sample"] = last_sample;
    result["timing"] = timing;
    result["transport"] = transport;
    return result;
}

json DebugAdapter::ResetTurboLinkMetrics()
{
    emu_turbolink_reset_metrics();
    return {{"success", true}};
}

bool DebugAdapter::IsMouseController(int player) const
{
    if (player < 1 || player > 5)
        return false;

    GG_Controllers controller = static_cast<GG_Controllers>(player - 1);
    return emu_get_pad_type(controller) == GG_CONTROLLER_MOUSE;
}

bool DebugAdapter::ApplyMouseMotion(int player, int delta_x, int delta_y)
{
    if (!IsMouseController(player))
        return false;

    if ((delta_x != 0) || (delta_y != 0))
        emu_set_mouse_delta(delta_x, delta_y);

    return true;
}

json DebugAdapter::ControllerSetType(int player, const std::string& type)
{
    json result;

    // Convert player 1-5 to GG_Controllers enum (0-4)
    if (player < 1 || player > 5)
    {
        result["error"] = "Invalid player number (must be 1-5)";
        return result;
    }
    GG_Controllers controller = static_cast<GG_Controllers>(player - 1);

    // Convert type string to GG_Controller_Type enum
    GG_Controller_Type controller_type;
    if (type == "standard")
        controller_type = GG_CONTROLLER_STANDARD;
    else if (type == "avenue_pad_3")
        controller_type = GG_CONTROLLER_AVENUE_PAD_3;
    else if (type == "avenue_pad_6")
        controller_type = GG_CONTROLLER_AVENUE_PAD_6;
    else if (type == "mouse")
        controller_type = GG_CONTROLLER_MOUSE;
    else
    {
        result["error"] = "Invalid controller type (must be: standard, avenue_pad_3, avenue_pad_6, mouse)";
        return result;
    }

    if (emu_turbolink_is_active() && controller_type != GG_CONTROLLER_STANDARD)
    {
        result["error"] = "Controller topology is unavailable while TurboLink is active";
        return result;
    }

    emu_set_pad_type(controller, controller_type);

    result["success"] = true;
    result["player"] = player;
    result["type"] = type;

    return result;
}

json DebugAdapter::ControllerSetTurboTap(bool enabled)
{
    json result;

    if (emu_turbolink_is_active() && enabled)
    {
        result["error"] = "Turbo Tap is unavailable while TurboLink is active";
        return result;
    }

    emu_set_turbo_tap(enabled);

    result["success"] = true;
    result["enabled"] = enabled;

    return result;
}

json DebugAdapter::ControllerGetType(int player)
{
    json result;

    // Convert player 1-5 to GG_Controllers enum (0-4)
    if (player < 1 || player > 5)
    {
        result["error"] = "Invalid player number (must be 1-5)";
        return result;
    }
    GG_Controllers controller = static_cast<GG_Controllers>(player - 1);

    GG_Controller_Type controller_type = emu_get_pad_type(controller);

    std::string type_name;
    switch (controller_type)
    {
        case GG_CONTROLLER_STANDARD:
            type_name = "standard";
            break;
        case GG_CONTROLLER_AVENUE_PAD_3:
            type_name = "avenue_pad_3";
            break;
        case GG_CONTROLLER_AVENUE_PAD_6:
            type_name = "avenue_pad_6";
            break;
        case GG_CONTROLLER_MOUSE:
            type_name = "mouse";
            break;
        default:
            type_name = "unknown";
            break;
    }

    result["success"] = true;
    result["player"] = player;
    result["type"] = type_name;

    return result;
}

json DebugAdapter::ListSprites(int vdc)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (vdc < 1 || vdc > 2)
    {
        result["error"] = "Invalid VDC number (must be 1 or 2)";
        return result;
    }

    HuC6270* huc6270 = (vdc == 1) ? m_core->GetHuC6270_1() : m_core->GetHuC6270_2();
    u16* sat = huc6270->GetSAT();

    json sprites = json::array();

    for (int s = 0; s < 64; s++)
    {
        u16 sprite_y_raw = sat[s * 4] & 0x03FF;
        u16 sprite_x = sat[(s * 4) + 1] & 0x03FF;
        u16 pattern = (sat[(s * 4) + 2] >> 1) & 0x03FF;
        u16 sprite_flags = sat[(s * 4) + 3] & 0xB98F;

        int width_index = (sprite_flags >> 8) & 0x01;
        int height_index = (sprite_flags >> 12) & 0x03;
        int width = k_huc6270_sprite_width[width_index];
        int height = k_huc6270_sprite_height[height_index];

        bool h_flip = (sprite_flags & 0x0800) != 0;
        bool v_flip = (sprite_flags & 0x8000) != 0;
        int palette = sprite_flags & 0x0F;
        bool priority = (sprite_flags & 0x0080) != 0;

        // Apply same Y adjustment as GUI (+3 for screen positioning)
        int sprite_y = sprite_y_raw + 3;

        // Format values to match GUI display
        std::ostringstream ss;
        ss << std::hex << std::uppercase << std::setfill('0');

        ss << std::setw(3) << sprite_x;
        std::string x_hex = ss.str();
        ss.str("");

        ss << std::setw(3) << sprite_y;
        std::string y_hex = ss.str();
        ss.str("");

        ss << std::setw(3) << pattern;
        std::string pattern_hex = ss.str();
        ss.str("");

        ss << std::setw(4) << (pattern << 6);
        std::string vram_hex = ss.str();
        ss.str("");

        ss << std::setw(1) << palette;
        std::string palette_hex = ss.str();

        json sprite_info;
        sprite_info["sat_entry"] = s;
        sprite_info["sprite_x"] = x_hex + " (" + std::to_string(sprite_x) + ")";
        sprite_info["sprite_y"] = y_hex + " (" + std::to_string(sprite_y) + ")";
        sprite_info["size"] = std::to_string(width) + "x" + std::to_string(height);
        sprite_info["pattern"] = pattern_hex + " (" + std::to_string(pattern) + ")";
        sprite_info["vram_address"] = "$" + vram_hex;
        sprite_info["palette"] = palette_hex + " (" + std::to_string(palette) + ")";
        sprite_info["h_flip"] = h_flip ? "YES" : "NO";
        sprite_info["v_flip"] = v_flip ? "YES" : "NO";
        sprite_info["priority"] = priority ? "YES" : "NO";

        sprites.push_back(sprite_info);
    }

    result["sprites"] = sprites;
    result["vdc"] = vdc;

    return result;
}

json DebugAdapter::GetSpriteImage(int sprite_index, int vdc, bool checkerboard)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (vdc < 1 || vdc > 2)
    {
        result["error"] = "Invalid VDC number (must be 1 or 2)";
        return result;
    }

    if (sprite_index < 0 || sprite_index > 63)
    {
        result["error"] = "Invalid sprite index (must be 0-63)";
        return result;
    }

    int vdc_idx = vdc - 1;

    // Get PNG sprite from emu
    unsigned char* png_buffer = NULL;
    int png_size = emu_get_sprite_png(vdc_idx, sprite_index, checkerboard, &png_buffer);

    if (png_size == 0 || !png_buffer)
    {
        result["error"] = "Failed to capture sprite";
        return result;
    }

    int width = emu_debug_sprite_widths[vdc_idx][sprite_index];
    int height = emu_debug_sprite_heights[vdc_idx][sprite_index];

    // Encode PNG data to base64
    std::string base64_png = base64_encode(png_buffer, png_size);

    // Free the buffer allocated by stbi_write_png_to_mem
    free(png_buffer);

    result["__mcp_image"] = true;
    result["data"] = base64_png;
    result["mimeType"] = "image/png";
    result["width"] = width;
    result["height"] = height;
    result["sprite_index"] = sprite_index;
    result["vdc"] = vdc;

    return result;
}

// Disassembler operations

json DebugAdapter::RunToAddress(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    emu_debug_enable();
    gui_debug_runto_address(address);

    result["success"] = true;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddDisassemblerBookmark(u16 address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_add_disassembler_bookmark(address, name.c_str());

    result["success"] = true;
    result["address"] = address;
    result["name"] = name.empty() ? "auto-generated" : name;

    return result;
}

json DebugAdapter::RemoveDisassemblerBookmark(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_remove_disassembler_bookmark(address);

    result["success"] = true;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddSymbol(u8 bank, u16 address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    char symbol[128];
    snprintf(symbol, sizeof(symbol), "%02X:%04X %s", bank, address, name.c_str());
    gui_debug_add_symbol(symbol);

    result["success"] = true;
    result["bank"] = bank;
    result["address"] = address;
    result["name"] = name;

    return result;
}

json DebugAdapter::RemoveSymbol(u8 bank, u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_remove_symbol(bank, address);

    result["success"] = true;
    result["bank"] = bank;
    result["address"] = address;

    return result;
}

// Memory editor operations

json DebugAdapter::SelectMemoryRange(int editor, int start_address, int end_address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    MemoryAreaInfo info = GetMemoryAreaInfo(editor);
    bool virtual_area = editor == MEMORY_EDITOR_LOGICAL || editor == MEMORY_EDITOR_PHYSICAL;
    if ((!virtual_area && !IsValidPointer(info.data)) || info.size == 0)
    {
        result["error"] = "Memory area unavailable";
        return result;
    }

    u32 start_offset = 0;
    u32 end_offset = 0;
    if (!NormalizeMemoryAreaAddress(info, (u32)start_address, &start_offset) ||
        !NormalizeMemoryAreaAddress(info, (u32)end_address, &end_offset))
    {
        result["error"] = "Selection range outside memory area";
        return result;
    }

    if (start_offset > end_offset)
        std::swap(start_offset, end_offset);

    if (!gui_debug_memory_select_range(editor, (int)start_offset, (int)end_offset))
    {
        result["error"] = "Unable to apply memory selection";
        return result;
    }

    int actual_start = -1;
    int actual_end = -1;
    gui_debug_memory_get_selection(editor, &actual_start, &actual_end);
    if (actual_start < 0 || actual_end < actual_start || (u32)actual_end >= info.size)
    {
        result["error"] = "Unable to read applied memory selection";
        return result;
    }

    std::ostringstream start_ss, end_ss;
    int address_digits = GetMemoryAreaAddressDigits(info);
    start_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << (u32)actual_start;
    end_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << (u32)actual_end;

    result["success"] = true;
    result["area"] = editor;
    result["start_address"] = start_ss.str();
    result["end_address"] = end_ss.str();

    return result;
}

json DebugAdapter::SetMemorySelectionValue(int editor, u8 value)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    int values_written = gui_debug_memory_set_selection_value(editor, value);

    result["success"] = values_written > 0;
    result["editor"] = editor;
    result["value"] = value;
    result["values_written"] = values_written;

    return result;
}

json DebugAdapter::AddMemoryBookmark(int editor, int address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_add_bookmark(editor, address, name.c_str());

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;
    result["name"] = name.empty() ? "auto-generated" : name;

    return result;
}

json DebugAdapter::RemoveMemoryBookmark(int editor, int address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_remove_bookmark(editor, address);

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddMemoryWatch(int editor, int address, const std::string& notes, int size)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    MemoryAreaInfo info = GetMemoryAreaInfo(editor);
    u32 offset = 0;
    if (!NormalizeMemoryAreaAddress(info, (u32)address, &offset))
    {
        result["error"] = "Watch address outside memory area";
        return result;
    }

    if (!gui_debug_memory_add_watch(editor, (int)offset, notes.c_str(), size))
    {
        result["error"] = "Unable to add memory watch";
        return result;
    }

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;
    result["notes"] = notes;
    result["size"] = size;

    return result;
}

json DebugAdapter::RemoveMemoryWatch(int editor, int address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_remove_watch(editor, address);

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;

    return result;
}

json DebugAdapter::ListDisassemblerBookmarks()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    void* bookmarks_ptr = NULL;
    int count = gui_debug_get_disassembler_bookmarks(&bookmarks_ptr);

    std::vector<DisassemblerBookmark>* bookmarks = (std::vector<DisassemblerBookmark>*)bookmarks_ptr;

    json bookmarks_array = json::array();

    if (bookmarks)
    {
        for (const DisassemblerBookmark& bookmark : *bookmarks)
        {
            json bookmark_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << bookmark.address;
            bookmark_obj["address"] = addr_ss.str();
            bookmark_obj["name"] = bookmark.name;

            bookmarks_array.push_back(bookmark_obj);
        }
    }

    result["bookmarks"] = bookmarks_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::ListSymbols()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    void* symbols_ptr = NULL;
    gui_debug_get_symbols(&symbols_ptr);

    DebugSymbol*** fixed_symbols = (DebugSymbol***)symbols_ptr;

    json symbols_array = json::array();

    if (fixed_symbols)
    {
        for (int bank = 0; bank < 0x100; bank++)
        {
            if (!fixed_symbols[bank])
                continue;

            for (int address = 0; address < 0x10000; address++)
            {
                if (fixed_symbols[bank][address])
                {
                    json symbol_obj;

                    std::ostringstream bank_ss, addr_ss;
                    bank_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << bank;
                    addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address;

                    symbol_obj["bank"] = bank_ss.str();
                    symbol_obj["address"] = addr_ss.str();
                    symbol_obj["name"] = fixed_symbols[bank][address]->text;

                    symbols_array.push_back(symbol_obj);
                }
            }
        }
    }

    result["symbols"] = symbols_array;
    result["count"] = symbols_array.size();

    return result;
}

json DebugAdapter::LookupSymbolByName(const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    std::vector<DebugSymbol*> symbols;
    gui_debug_find_symbols(name.c_str(), symbols);

    json matches = json::array();
    for (size_t i = 0; i < symbols.size(); i++)
    {
        std::ostringstream bank_ss, address_ss;
        bank_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << symbols[i]->bank;
        address_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << symbols[i]->address;

        matches.push_back({
            {"bank", bank_ss.str()},
            {"address", address_ss.str()},
            {"name", symbols[i]->text}
        });
    }

    result["matches"] = matches;
    result["count"] = matches.size();
    return result;
}

json DebugAdapter::LookupSymbolAtAddress(u8 bank, u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    std::ostringstream bank_ss, address_ss;
    bank_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)bank;
    address_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address;

    DebugSymbol* symbol = gui_debug_get_symbol(bank, address);
    result["found"] = IsValidPointer(symbol);
    result["bank"] = bank_ss.str();
    result["address"] = address_ss.str();

    if (IsValidPointer(symbol))
        result["name"] = symbol->text;

    return result;
}

json DebugAdapter::ListCallStack()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    Memory* memory = m_core->GetMemory();
    HuC6280* processor = m_core->GetHuC6280();
    std::stack<HuC6280::GG_CallStackEntry> temp_stack = *processor->GetDisassemblerCallStack();

    void* symbols_ptr = NULL;
    gui_debug_get_symbols(&symbols_ptr);
    DebugSymbol*** fixed_symbols = (DebugSymbol***)symbols_ptr;

    json stack_array = json::array();

    while (!temp_stack.empty())
    {
        HuC6280::GG_CallStackEntry entry = temp_stack.top();
        temp_stack.pop();

        json entry_obj;

        // Format addresses as hex strings
        std::ostringstream dest_ss, src_ss, back_ss;
        dest_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.dest;
        src_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.src;
        back_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.back;

        entry_obj["function"] = dest_ss.str();
        entry_obj["source"] = src_ss.str();
        entry_obj["return"] = back_ss.str();

        // Try to find symbol for destination address
        GG_Disassembler_Record* record = memory->GetDisassemblerRecord(entry.dest);
        if (IsValidPointer(record) && record->name[0] != 0)
        {
            if (fixed_symbols && fixed_symbols[record->bank] && fixed_symbols[record->bank][entry.dest])
            {
                entry_obj["symbol"] = fixed_symbols[record->bank][entry.dest]->text;
            }
        }

        stack_array.push_back(entry_obj);
    }

    result["stack"] = stack_array;
    result["depth"] = stack_array.size();

    return result;
}

json DebugAdapter::ListMemoryBookmarks(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    void* bookmarks_ptr = NULL;
    int count = gui_debug_memory_get_bookmarks(area, &bookmarks_ptr);
    int address_digits = GetMemoryAreaAddressDigits(GetMemoryAreaInfo(area));

    std::vector<MemEditor::Bookmark>* bookmarks = (std::vector<MemEditor::Bookmark>*)bookmarks_ptr;

    json bookmarks_array = json::array();

    if (bookmarks)
    {
        for (const MemEditor::Bookmark& bookmark : *bookmarks)
        {
            json bookmark_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << bookmark.address;
            bookmark_obj["address"] = addr_ss.str();
            bookmark_obj["name"] = bookmark.name;

            bookmarks_array.push_back(bookmark_obj);
        }
    }

    result["area"] = area;
    result["bookmarks"] = bookmarks_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::ListMemoryWatches(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    void* watches_ptr = NULL;
    int count = gui_debug_memory_get_watches(area, &watches_ptr);
    int address_digits = GetMemoryAreaAddressDigits(GetMemoryAreaInfo(area));

    std::vector<MemEditor::Watch>* watches = (std::vector<MemEditor::Watch>*)watches_ptr;

    json watches_array = json::array();

    if (watches)
    {
        const char* size_names[] = {"8", "16", "24", "32"};
        const char* format_names[] = {"hex", "binary", "decimal_unsigned", "decimal_signed"};

        for (const MemEditor::Watch& watch : *watches)
        {
            json watch_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << watch.address;
            watch_obj["address"] = addr_ss.str();
            watch_obj["notes"] = watch.notes;

            int size_idx = (watch.size >= 0 && watch.size <= 3) ? watch.size : 0;
            int fmt_idx = (watch.format >= 0 && watch.format <= 3) ? watch.format : 0;
            watch_obj["size"] = size_names[size_idx];
            watch_obj["format"] = format_names[fmt_idx];

            watches_array.push_back(watch_obj);
        }
    }

    result["area"] = area;
    result["watches"] = watches_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::GetMemorySelection(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    int start = -1;
    int end = -1;
    gui_debug_memory_get_selection(area, &start, &end);
    int address_digits = GetMemoryAreaAddressDigits(GetMemoryAreaInfo(area));

    result["area"] = area;

    if (start >= 0 && end >= 0 && start <= end)
    {
        std::ostringstream start_ss, end_ss;
        start_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << start;
        end_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << end;

        result["selected"] = true;
        result["start"] = start_ss.str();
        result["end"] = end_ss.str();
        result["size"] = end - start + 1;
    }
    else
    {
        result["selected"] = false;
        result["size"] = 0;
    }

    return result;
}

json DebugAdapter::MemorySearchCapture(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    gui_debug_memory_search_capture(area);

    result["success"] = true;
    result["area"] = area;

    return result;
}

json DebugAdapter::MemorySearch(int area, const std::string& op, const std::string& compare_type, int compare_value, const std::string& data_type)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    int op_index = 0;
    if (op == "<") op_index = 0;
    else if (op == ">") op_index = 1;
    else if (op == "==") op_index = 2;
    else if (op == "!=") op_index = 3;
    else if (op == "<=") op_index = 4;
    else if (op == ">=") op_index = 5;
    else
    {
        result["error"] = "Invalid operator";
        return result;
    }

    int compare_type_index = 0;
    if (compare_type == "previous") compare_type_index = 0;
    else if (compare_type == "value") compare_type_index = 1;
    else if (compare_type == "address") compare_type_index = 2;
    else
    {
        result["error"] = "Invalid compare_type";
        return result;
    }

    if (compare_type_index == 2)
    {
        MemoryAreaInfo info = GetMemoryAreaInfo(area);
        u32 compare_offset = 0;
        if (!NormalizeMemoryAreaAddress(info, (u32)compare_value, &compare_offset))
        {
            result["error"] = "Compare address outside memory area";
            return result;
        }

        compare_value = (int)compare_offset;
    }

    int data_type_index = 0;
    if (data_type == "hex") data_type_index = 0;
    else if (data_type == "signed") data_type_index = 1;
    else if (data_type == "unsigned") data_type_index = 2;
    else
    {
        result["error"] = "Invalid data_type";
        return result;
    }

    void* results_ptr = NULL;
    int count = gui_debug_memory_search(area, op_index, compare_type_index, compare_value, data_type_index, &results_ptr);
    int address_digits = GetMemoryAreaAddressDigits(GetMemoryAreaInfo(area));

    result["area"] = area;
    result["count"] = count;
    result["fields"] = json::array({"address", "value", "previous"});
    result["results"] = json::array();

    if (count > 0 && results_ptr != NULL)
    {
        std::vector<MemEditor::Search>* results = (std::vector<MemEditor::Search>*)results_ptr;

        int max_results = (count > 1000) ? 1000 : count;

        for (int i = 0; i < max_results; i++)
        {
            MemEditor::Search& search = (*results)[i];
            json item = json::array();

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << search.address;

            item.push_back(addr_ss.str());
            item.push_back(search.value);
            item.push_back(search.prev_value);

            result["results"].push_back(item);
        }

        if (count > 1000)
        {
            result["total_matches"] = count;
        }
    }

    return result;
}

json DebugAdapter::MemoryFind(int area, const std::string& value, bool text, bool case_sensitive)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    if (value.empty())
    {
        result["error"] = text ? "text is empty" : "hex_bytes is empty";
        return result;
    }

    int addresses[100];
    int count = gui_debug_memory_find(area, value.c_str(), text, case_sensitive, addresses, 100);
    int address_digits = GetMemoryAreaAddressDigits(GetMemoryAreaInfo(area));

    if (count < 0)
    {
        if (text)
            result["error"] = "text must not exceed 512 bytes";
        else
            result["error"] = "hex_bytes must contain valid hex byte pairs";
        return result;
    }

    result["area"] = area;
    result["count"] = count;
    result["addresses"] = json::array();

    int max_results = (count > 100) ? 100 : count;

    for (int i = 0; i < max_results; i++)
    {
        std::ostringstream addr_ss;
        addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(address_digits) << addresses[i];
        result["addresses"].push_back(addr_ss.str());
    }

    if (count > 100)
    {
        result["total_matches"] = count;
    }

    return result;
}

json DebugAdapter::GetTraceLog(s64 start, int count)
{
    json result;
    const char* stop_reason = gui_debug_trace_logger_get_stop_reason();
    result["enabled"] = gui_debug_trace_logger_is_enabled();

    if (IsValidPointer(stop_reason))
        result["stopped_by"] = stop_reason;


    TraceLogger* tl = m_core->GetTraceLogger();
    if (!tl)
    {
        result["error"] = "Trace logger not available";
        return result;
    }

    u32 retained = tl->GetCount();
    u64 total = tl->GetSequence();
    u64 oldest = total - retained;

    if (count < 1) count = 100;
    if (count > 1000) count = 1000;

    u64 actual_start;
    bool overrun = false;
    if (start < 0)
    {
        u64 tail = (u64)(-(start + 1)) + 1;
        actual_start = (total - oldest > tail) ? (total - tail) : oldest;
    }
    else
    {
        actual_start = (u64)start;
        if (actual_start < oldest)
        {
            actual_start = oldest;
            overrun = true;
        }
    }

    if (actual_start >= total)
    {
        result["total_entries"] = retained;
        result["total_logged"] = total;
        result["oldest_sequence"] = oldest;
        result["start"] = actual_start;
        result["next_sequence"] = actual_start;
        result["count"] = 0;
        result["overrun"] = overrun;
        result["lines"] = json::array();
        return result;
    }

    u32 actual_count = (u32)count;
    if ((u64)actual_count > total - actual_start)
        actual_count = (u32)(total - actual_start);
    u32 buffer_start = (u32)(actual_start - oldest);

    json lines = json::array();
    for (u32 i = 0; i < actual_count; i++)
    {
        const GG_Trace_Entry& entry = tl->GetEntry(buffer_start + i);
        char buf[GG_TRACE_FORMAT_BUFFER_SIZE];

        GG_Trace_Format_Options options = {};
        options.bank = true;
        options.registers = true;
        options.flags = true;
        options.bytes = true;
        options.cycles = true;
        options.previous_cycle_valid = (buffer_start + i) > 0;
        options.previous_cycle = options.previous_cycle_valid ?
            tl->GetEntry(buffer_start + i - 1).cycle : 0;
        trace_logger_format_entry(entry, options, buf, sizeof(buf));
        lines.push_back(buf);
    }

    result["total_entries"] = retained;
    result["total_logged"] = total;
    result["oldest_sequence"] = oldest;
    result["start"] = actual_start;
    result["next_sequence"] = actual_start + actual_count;
    result["count"] = actual_count;
    result["overrun"] = overrun;
    result["lines"] = lines;
    return result;
}

json DebugAdapter::SetTraceLog(bool enabled, u32 flags, const std::string& output,
    const std::string& memory_size, const std::string& disk_size,
    const std::string& output_path, const u32* event_filters,
    const std::string& vblank_watch_address, const std::string& vblank_watch_operation)
{
    static const char* const k_vblank_watch_operations[] = { "read", "write", "read_write" };
    json result;

    TraceLogger* tl = m_core->GetTraceLogger();
    if (!tl)
    {
        result["error"] = "Trace logger not available";
        return result;
    }

    if (enabled)
    {
        bool was_enabled = gui_debug_trace_logger_is_enabled();
        int output_value;
        if (output.empty())
            output_value = was_enabled ? config_debug.trace_output : gui_TraceOutput_Memory;
        else if (output == "memory")
            output_value = gui_TraceOutput_Memory;
        else if (output == "disk")
            output_value = gui_TraceOutput_Disk;
        else
        {
            result["error"] = "Invalid trace output";
            return result;
        }

        int memory_size_value = config_debug.trace_capacity;
        if (!memory_size.empty())
        {
            memory_size_value = gui_debug_trace_logger_memory_size_index(memory_size.c_str());
            if (memory_size_value < 0)
            {
                result["error"] = "Invalid trace memory size";
                return result;
            }
        }

        int disk_size_value = config_debug.trace_disk_size;
        if (!disk_size.empty())
        {
            disk_size_value = gui_debug_trace_logger_disk_size_index(disk_size.c_str());
            if (disk_size_value < 0)
            {
                result["error"] = "Invalid trace disk size";
                return result;
            }
        }

        int vblank_watch_address_value = config_debug.trace_vblank_watch_address;
        if (!vblank_watch_address.empty())
        {
            u16 address = 0;
            if (!parse_hex_with_prefix(vblank_watch_address, &address))
            {
                result["error"] = "Invalid vblank watch address";
                return result;
            }
            vblank_watch_address_value = address;
        }

        int vblank_watch_operation_value = config_debug.trace_vblank_watch_operation;
        if (!vblank_watch_operation.empty())
        {
            vblank_watch_operation_value = -1;
            for (int i = 0; i < 3; i++)
            {
                if (vblank_watch_operation == k_vblank_watch_operations[i])
                    vblank_watch_operation_value = i;
            }
            if (vblank_watch_operation_value < 0)
            {
                result["error"] = "Invalid vblank watch operation";
                return result;
            }
        }

        bool configuration_changed = output_value != config_debug.trace_output;
        if (output_value == gui_TraceOutput_Memory)
            configuration_changed = configuration_changed || memory_size_value != config_debug.trace_capacity;
        else
        {
            configuration_changed = configuration_changed || disk_size_value != config_debug.trace_disk_size;
            if (!output_path.empty())
            {
                configuration_changed = configuration_changed ||
                    config_debug.trace_disk_dir_option != Directory_Location_Custom ||
                    output_path != config_debug.trace_disk_path;
            }
        }

        if (was_enabled && configuration_changed && !gui_debug_trace_logger_stop())
        {
            result["error"] = "Unable to stop trace logger cleanly";
            return result;
        }

        if (!gui_debug_trace_logger_is_enabled())
        {
            if (!gui_debug_trace_logger_configure(output_value, memory_size_value, disk_size_value, output_path.c_str()))
            {
                result["error"] = "Unable to configure trace logger";
                return result;
            }
        }

        gui_debug_trace_logger_set_event_filters(event_filters);
        config_debug.trace_vblank_watch_address = vblank_watch_address_value;
        config_debug.trace_vblank_watch_operation = vblank_watch_operation_value;

        if (!gui_debug_trace_logger_start(flags))
        {
            result["error"] = "Unable to start trace logger";
            return result;
        }

        result["status"] = "started";
        result["output"] = config_debug.trace_output == gui_TraceOutput_Disk ? "disk" : "memory";
        result["memory_size"] = gui_debug_trace_logger_memory_size_name(config_debug.trace_capacity);
        result["disk_size"] = gui_debug_trace_logger_disk_size_name(config_debug.trace_disk_size);
        if (config_debug.trace_output == gui_TraceOutput_Disk)
            result["output_path"] = gui_debug_trace_logger_get_output_path();

        u32 enabled_flags = tl->GetEnabledFlags();
        json event_filter_list = json::array();
        if (enabled_flags & TRACE_FLAG_CPU) event_filter_list.push_back("cpu.instructions");
        if (enabled_flags & TRACE_FLAG_CPU_IRQ) event_filter_list.push_back("cpu.irqs");
        u32 vdc = (enabled_flags & TRACE_FLAG_VDC) ? tl->GetEventFilter(TRACE_VDC) : 0;
        u32 input = (enabled_flags & TRACE_FLAG_INPUT) ? tl->GetEventFilter(TRACE_INPUT) : 0;
        u32 timer = (enabled_flags & TRACE_FLAG_TIMER) ? tl->GetEventFilter(TRACE_TIMER) : 0;
        u32 cdrom = (enabled_flags & TRACE_FLAG_CDROM) ? tl->GetEventFilter(TRACE_CDROM) : 0;
        u32 psg = (enabled_flags & TRACE_FLAG_PSG) ? tl->GetEventFilter(TRACE_PSG) : 0;
        u32 adpcm = (enabled_flags & TRACE_FLAG_ADPCM) ? tl->GetEventFilter(TRACE_ADPCM) : 0;
        u32 vce = (enabled_flags & TRACE_FLAG_VCE) ? tl->GetEventFilter(TRACE_VCE) : 0;
        u32 scsi = (enabled_flags & TRACE_FLAG_SCSI) ? tl->GetEventFilter(TRACE_SCSI) : 0;
        u32 system = (enabled_flags & TRACE_FLAG_SYSTEM) ? tl->GetEventFilter(TRACE_SYSTEM) : 0;
        if ((vdc & TRACE_VDC_FILTER_REGISTERS) == TRACE_VDC_FILTER_REGISTERS) event_filter_list.push_back("vdc.registers");
        if ((vdc & TRACE_VDC_FILTER_IRQS) == TRACE_VDC_FILTER_IRQS) event_filter_list.push_back("vdc.irqs");
        if ((vdc & TRACE_VDC_FILTER_DMA) == TRACE_VDC_FILTER_DMA) event_filter_list.push_back("vdc.dma");
        if ((vdc & TRACE_VDC_FILTER_SPRITE_BUDGET) != 0) event_filter_list.push_back("vdc.sprite_budget");
        if ((vdc & TRACE_VDC_FILTER_SPRITE_LIMIT) != 0) event_filter_list.push_back("vdc.sprite_limit");
        if ((vdc & TRACE_VDC_FILTER_MISSED_VBLANK) != 0) event_filter_list.push_back("vdc.missed_vblank");
        if ((vce & TRACE_VCE_FILTER_REGISTERS) == TRACE_VCE_FILTER_REGISTERS) event_filter_list.push_back("vce.registers");
        if ((vce & TRACE_VCE_FILTER_TIMING) == TRACE_VCE_FILTER_TIMING) event_filter_list.push_back("vce.timing");
        if ((input & TRACE_INPUT_FILTER_READS) != 0) event_filter_list.push_back("input.reads");
        if ((input & TRACE_INPUT_FILTER_WRITES) != 0) event_filter_list.push_back("input.writes");
        if ((input & TRACE_INPUT_FILTER_TURBOLINK) == TRACE_INPUT_FILTER_TURBOLINK)
        {
            event_filter_list.push_back("input.turbolink");
        }
        else
        {
            if ((input & TRACE_INPUT_FILTER_TURBOLINK_WRITES) != 0)
                event_filter_list.push_back("input.turbolink.writes");
            if ((input & TRACE_INPUT_FILTER_TURBOLINK_DRIVE) != 0)
                event_filter_list.push_back("input.turbolink.drive");
            if ((input & TRACE_INPUT_FILTER_TURBOLINK_SAMPLES) != 0)
                event_filter_list.push_back("input.turbolink.samples");
            if ((input & TRACE_INPUT_FILTER_TURBOLINK_CABLE) != 0)
                event_filter_list.push_back("input.turbolink.cable");
        }
        if ((timer & TRACE_TIMER_FILTER_IRQS) != 0) event_filter_list.push_back("timer.irqs");
        if ((timer & TRACE_TIMER_FILTER_REGISTERS) == TRACE_TIMER_FILTER_REGISTERS) event_filter_list.push_back("timer.registers");
        if ((cdrom & TRACE_CDROM_FILTER_IRQS) == TRACE_CDROM_FILTER_IRQS) event_filter_list.push_back("cdrom.irqs");
        if ((cdrom & TRACE_CDROM_FILTER_CONTROL) == TRACE_CDROM_FILTER_CONTROL) event_filter_list.push_back("cdrom.control");
        if ((cdrom & TRACE_CDROM_FILTER_AUDIO) == TRACE_CDROM_FILTER_AUDIO) event_filter_list.push_back("cdrom.audio");
        if ((psg & TRACE_PSG_FILTER_GLOBAL) == TRACE_PSG_FILTER_GLOBAL) event_filter_list.push_back("psg.global_lfo");
        if ((psg & TRACE_PSG_FILTER_FREQUENCY) == TRACE_PSG_FILTER_FREQUENCY) event_filter_list.push_back("psg.frequency");
        if ((psg & TRACE_PSG_FILTER_CHANNEL) == TRACE_PSG_FILTER_CHANNEL) event_filter_list.push_back("psg.channel");
        if ((psg & TRACE_PSG_FILTER_WAVE) != 0) event_filter_list.push_back("psg.wave_dda");
        if ((psg & TRACE_PSG_FILTER_NOISE) != 0) event_filter_list.push_back("psg.noise");
        if ((adpcm & TRACE_ADPCM_FILTER_REGISTERS) != 0) event_filter_list.push_back("adpcm.registers");
        if ((adpcm & TRACE_ADPCM_FILTER_DMA) != 0) event_filter_list.push_back("adpcm.dma");
        if ((adpcm & TRACE_ADPCM_FILTER_PLAYBACK) == TRACE_ADPCM_FILTER_PLAYBACK) event_filter_list.push_back("adpcm.playback");
        if ((adpcm & TRACE_ADPCM_FILTER_TRANSFERS) == TRACE_ADPCM_FILTER_TRANSFERS) event_filter_list.push_back("adpcm.transfers");
        if ((adpcm & TRACE_ADPCM_FILTER_IRQS) == TRACE_ADPCM_FILTER_IRQS) event_filter_list.push_back("adpcm.irqs");
        if ((scsi & TRACE_SCSI_FILTER_COMMANDS) != 0) event_filter_list.push_back("scsi.commands");
        if ((scsi & TRACE_SCSI_FILTER_PHASES) != 0) event_filter_list.push_back("scsi.phases");
        if ((scsi & TRACE_SCSI_FILTER_RESPONSES) == TRACE_SCSI_FILTER_RESPONSES) event_filter_list.push_back("scsi.responses");
        if ((scsi & TRACE_SCSI_FILTER_RESPONSE_BYTES) != 0) event_filter_list.push_back("scsi.response_bytes");
        if ((scsi & TRACE_SCSI_FILTER_TRANSFERS) != 0) event_filter_list.push_back("scsi.transfers");
        if ((scsi & TRACE_SCSI_FILTER_PROBLEMS) == TRACE_SCSI_FILTER_PROBLEMS) event_filter_list.push_back("scsi.problems");
        if ((system & TRACE_SYSTEM_FILTER_MPR) != 0) event_filter_list.push_back("system.mpr");
        if ((system & TRACE_SYSTEM_FILTER_MAPPER) != 0) event_filter_list.push_back("system.mapper");
        if ((system & TRACE_SYSTEM_FILTER_INTERRUPTS) == TRACE_SYSTEM_FILTER_INTERRUPTS) event_filter_list.push_back("system.interrupts");
        result["filters"] = event_filter_list;

        if ((vdc & TRACE_VDC_FILTER_MISSED_VBLANK) != 0)
        {
            char address[8];
            snprintf(address, sizeof(address), "%04X", config_debug.trace_vblank_watch_address);
            result["vblank_watch_address"] = address;
            result["vblank_watch_operation"] = k_vblank_watch_operations[config_debug.trace_vblank_watch_operation];
        }
    }
    else
    {
        if (!gui_debug_trace_logger_stop())
        {
            result["error"] = "Unable to stop trace logger cleanly";
            return result;
        }
        tl->SetEnabledFlags(0);
        result["status"] = "stopped";
    }

    result["total_entries"] = tl->GetCount();
    return result;
}

json DebugAdapter::GetRewindStatus()
{
    json result;
    result["enabled"] = config_rewind.enabled;
    result["snapshot_count"] = rewind_get_snapshot_count();
    result["capacity"] = rewind_get_capacity();
    result["frames_per_snapshot"] = rewind_get_frames_per_snapshot();
    result["buffer_seconds"] = config_rewind.buffer_seconds;

    int fps = rewind_get_frames_per_snapshot();
    if (fps < 1) fps = 1;
    result["buffered_seconds"] = (double)(rewind_get_snapshot_count() * fps) / 60.0;

    return result;
}

json DebugAdapter::RewindSeek(int snapshot)
{
    if (emu_turbolink_is_active())
        return {{"error", "Rewind is unavailable while TurboLink is active"}};

    bool paused = emu_is_paused() || emu_is_debug_idle();

    if (!paused)
        return {{"error", "Pause the emulator before seeking the rewind buffer"}};

    int count = rewind_get_snapshot_count();

    if (count == 0)
        return {{"error", "No rewind snapshots available"}};

    if (snapshot < 1 || snapshot > count)
        return {{"error", "Snapshot out of range (1-" + std::to_string(count) + ")"}};

    int age = count - snapshot;

    if (!gui_debug_rewind_seek(age))
        return {{"error", "Failed to load snapshot"}};

    HuC6280::HuC6280_State* cpu = m_core->GetHuC6280()->GetState();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << cpu->PC->GetValue();

    int fps = rewind_get_frames_per_snapshot();
    if (fps < 1) fps = 1;

    json result;
    result["success"] = true;
    result["snapshot"] = snapshot;
    result["total"] = count;
    result["age_seconds"] = (double)(age * fps) / 60.0;
    result["pc"] = ss.str();
    return result;
}

struct ProfilerEntry
{
    u32 index;
    u64 key;
    std::string name;
    const char* symbol;
};

static const char* const k_profiler_type_names[] = { "root", "call", "irq" };

static bool profiler_entry_compare(const ProfilerEntry& a, const ProfilerEntry& b)
{
    if (a.key != b.key)
        return a.key > b.key;
    return a.index < b.index;
}

static double profiler_round(double value)
{
    return floor((value * 100.0) + 0.5) / 100.0;
}

json DebugAdapter::SetProfiler(const std::string& action)
{
    json result;

    Profiler* profiler = m_core->GetProfiler();
    if (!IsValidPointer(profiler))
    {
        result["error"] = "Profiler not available";
        return result;
    }

    if (action == "start")
    {
        emu_debug_enable();
        gui_debug_profiler_show(true);
    }
    else if (action == "stop")
        gui_debug_profiler_show(false);
    else if (action == "reset")
    {
        profiler->Reset();
        gui_debug_profiler_reset();
    }
    else
    {
        result["error"] = "Invalid profiler action";
        return result;
    }

    result["success"] = true;
    result["action"] = action;
    result["window_open"] = config_debug.show_profiler;
    return result;
}

json DebugAdapter::GetProfilerData(const std::string& sort, int count, const std::string& filter)
{
    json result;

    Profiler* profiler = m_core->GetProfiler();
    if (!IsValidPointer(profiler) || !IsValidPointer(profiler->GetFunctions()))
    {
        result["error"] = "Profiler not available";
        return result;
    }

    if (count < 1)
        count = 50;
    if (count > 1000)
        count = 1000;

    profiler->Sync();

    const GG_Profiler_Function* functions = profiler->GetFunctions();
    u32 function_count = profiler->GetFunctionCount();
    u64 total = profiler->GetTotalCycles();
    u32 frame_cycles = gui_debug_profiler_get_frame_cycles();
    double frames = (frame_cycles > 0) ? (double)total / (double)frame_cycles : 0.0;

    std::string filter_upper = filter;
    std::transform(filter_upper.begin(), filter_upper.end(), filter_upper.begin(), ::toupper);

    std::vector<ProfilerEntry> entries;

    for (u32 i = 0; i < function_count; i++)
    {
        const GG_Profiler_Function& function = functions[i];
        bool pseudo = (function.type == PROFILER_FUNCTION_ROOT);

        ProfilerEntry entry;
        entry.index = i;
        entry.key = 0;
        entry.symbol = "none";

        if (function.type == PROFILER_FUNCTION_ROOT)
            entry.name = "[Root]";
        else
        {
            bool is_manual = false;
            const char* name = gui_debug_get_symbol_name(function.bank, function.address, &is_manual);
            if (IsValidPointer(name))
            {
                entry.name = name;
                entry.symbol = is_manual ? "manual" : "auto";
            }
        }

        if (!filter_upper.empty())
        {
            std::string name_upper = entry.name;
            std::transform(name_upper.begin(), name_upper.end(), name_upper.begin(), ::toupper);

            char address[8];
            snprintf(address, sizeof(address), "%04X", function.address);

            bool name_match = (name_upper.find(filter_upper) != std::string::npos);
            bool address_match = !pseudo && (std::string(address).find(filter_upper) != std::string::npos);

            if (!name_match && !address_match)
                continue;
        }

        if (sort == "exclusive")
            entry.key = function.exclusive_cycles;
        else if (sort == "calls")
            entry.key = function.calls;
        else if (sort == "average")
            entry.key = (function.completed > 0) ? function.inclusive_cycles / function.completed : 0;
        else if (sort == "max")
            entry.key = (function.completed > 0) ? function.max_cycles : 0;
        else
            entry.key = function.inclusive_cycles;

        entries.push_back(entry);
    }

    std::sort(entries.begin(), entries.end(), profiler_entry_compare);

    json functions_array = json::array();

    for (size_t i = 0; (i < entries.size()) && (i < (size_t)count); i++)
    {
        const GG_Profiler_Function& function = functions[entries[i].index];
        bool root = (function.type == PROFILER_FUNCTION_ROOT);
        json item;
        char text[16];

        item["name"] = entries[i].name;
        item["type"] = k_profiler_type_names[function.type];

        if (!root)
        {
            item["symbol"] = entries[i].symbol;
            snprintf(text, sizeof(text), "%02X", function.bank);
            item["bank"] = text;
            snprintf(text, sizeof(text), "%04X", function.address);
            item["address"] = text;
        }

        if (!root)
        {
            item["calls"] = function.calls;
            item["calls_per_frame"] = (frames > 0.0) ? profiler_round((double)function.calls / frames) : 0.0;
            item["inclusive_cycles"] = function.inclusive_cycles;
            item["inclusive_percent"] = (total > 0) ? profiler_round(((double)function.inclusive_cycles * 100.0) / (double)total) : 0.0;
        }

        item["exclusive_cycles"] = function.exclusive_cycles;
        item["exclusive_percent"] = (total > 0) ? profiler_round(((double)function.exclusive_cycles * 100.0) / (double)total) : 0.0;

        if (!root && (function.completed > 0))
        {
            item["average_cycles"] = function.inclusive_cycles / function.completed;
            item["min_cycles"] = function.min_cycles;
            item["max_cycles"] = function.max_cycles;
        }

        functions_array.push_back(item);
    }

    result["collecting"] = profiler->IsEnabled();
    result["window_open"] = config_debug.show_profiler;
    result["total_cycles"] = total;
    result["frame_cycles"] = frame_cycles;
    result["frames"] = profiler_round(frames);
    result["function_count"] = function_count - 1;
    result["sort"] = sort;
    result["count"] = functions_array.size();
    result["functions"] = functions_array;

    return result;
}

json DebugAdapter::ListCheats()
{
    json result;
    json cheats = json::array();
    int count = gui_cheats_get_count();

    for (int i = 0; i < count; i++)
        cheats.push_back(cheat_to_json(i, gui_cheats_get(i)));

    result["count"] = count;
    result["max"] = GUI_CHEATS_MAX;
    result["cheats"] = cheats;

    return result;
}

json DebugAdapter::AddCheat(const std::string& code, const std::string& description)
{
    json result;
    gui_CheatEntry entry;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if ((code.length() >= sizeof(entry.code)) || !GeargrafxCore::IsValidCheat(code.c_str()))
    {
        result["error"] = "Invalid cheat code. Use AAAAAA:VV or AAAAAA?CC:VV, join codes with +";
        return result;
    }

    int index = gui_cheats_add(code.c_str(), description.c_str());

    if (index < 0)
    {
        result["error"] = "Maximum number of cheats reached";
        return result;
    }

    const gui_CheatEntry* added = gui_cheats_get(index);
    result = cheat_to_json(index, added);
    result["success"] = true;

    if (!added->active)
        result["warning"] = "Cheat code does not apply to the loaded game";

    return result;
}

json DebugAdapter::RemoveCheat(int index)
{
    json result;

    if (!gui_cheats_remove(index))
    {
        result["error"] = "Invalid cheat index";
        return result;
    }

    result["success"] = true;
    result["count"] = gui_cheats_get_count();

    return result;
}
