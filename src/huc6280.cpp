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

#include <string>
#include <stdexcept>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "huc6280.h"
#include "memory.h"
#include "random.h"
#include "trace_logger.h"
#include "profiler.h"

HuC6280::HuC6280(Random* random)
{
    m_random = random;
    InitOPCodeTable();
    InitPointer(m_trace_logger);
    InitPointer(m_profiler);
    InitPointer(m_clock_hardware_fn);
    InitPointer(m_clock_hardware_context);
    m_overclock_ratio = 0;
    m_overclock_fraction = 0;
    m_breakpoints_enabled = false;
    m_breakpoints_irq_enabled = false;
    m_cpu_breakpoint_hit = false;
    m_memory_breakpoint_hit = false;
    m_debug_brk_breakpoint_hit = false;
    m_breakpoint_hit_address_valid = false;
    m_breakpoint_hit_address = 0xFFFF;
    m_run_to_breakpoint_hit = false;
    m_run_to_breakpoint_requested = false;
    m_debug_brk_enabled = false;
    m_debug_brk_value = 0;
    m_debug_brk_trigger_irq = false;
    m_prev_opcode_address = 0xFFFF;
    m_disassembler_syntax = GG_Disassembler_Syntax_Geargrafx;
    m_reset_value = -1;
    m_timer_phase = -1;
    m_processor_state.A = &m_A;
    m_processor_state.X = &m_X;
    m_processor_state.Y = &m_Y;
    m_processor_state.S = &m_S;
    m_processor_state.P = &m_P;
    m_processor_state.PC = &m_PC;
    m_processor_state.SPEED = &m_speed;
    m_processor_state.TIMER = &m_timer_enabled;
    m_processor_state.TIMER_COUNTER = &m_timer_counter;
    m_processor_state.TIMER_RELOAD = &m_timer_reload;
    m_processor_state.IDR = &m_interrupt_disable_register;
    m_processor_state.IRR = &m_interrupt_request_register;
    for (int i = 0; i < HuC6280_BREAKPOINT_ACCESS_COUNT; i++)
        m_vblank_watch[i] = false;
    m_vblank_watch_address = 0;
    ResetVBlankWatch();
    RefreshBreakpointFlags();
}

HuC6280::~HuC6280()
{
}

void HuC6280::Init(Memory* memory, HuC6202* huc6202, const u64* master_clock)
{
    m_memory = memory;
    m_huc6202 = huc6202;
    m_master_clock = master_clock;
    CreateZNFlagsTable();
}

void HuC6280::SetTraceLogger(TraceLogger* trace_logger)
{
    m_trace_logger = trace_logger;
}

void HuC6280::SetProfiler(Profiler* profiler)
{
    m_profiler = profiler;
}

void HuC6280::ProfilerEnter(u16 address, bool irq)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    m_profiler->Enter(m_memory->GetPhysicalAddress(address), address, m_memory->GetBank(address), m_S.GetValue(), irq, GetPendingMasterCycles());
#else
    UNUSED(address);
    UNUSED(irq);
#endif
}

void HuC6280::LogCpuEvent()
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    if (m_transfer_state != 0)
        return;

    GG_Trace_Entry e = {};
    e.type = TRACE_CPU;
    e.cpu.pc = m_PC.GetValue();
    e.cpu.bank = m_memory->GetBank(e.cpu.pc);
    e.cpu.a = m_A.GetValue();
    e.cpu.x = m_X.GetValue();
    e.cpu.y = m_Y.GetValue();
    e.cpu.s = m_S.GetValue();
    e.cpu.p = m_P.GetValue();

    u8 opcode;
    if (m_memory->TryPeek(e.cpu.pc, &opcode))
    {
        e.cpu.size = k_huc6280_opcode_sizes[opcode];
        for (u8 i = 0; i < e.cpu.size; i++)
        {
            if (!m_memory->TryPeek(e.cpu.pc + i, &e.cpu.opcodes[i]))
            {
                e.cpu.size = i;
                break;
            }
        }
    }

    GG_Disassembler_Record* record = m_memory->GetDisassemblerRecord(e.cpu.pc, e.cpu.bank);
    if (IsValidPointer(record))
        strncpy_fit(e.cpu.name, record->name, sizeof(e.cpu.name));

    m_trace_logger->TraceLog(e);
#endif
}

void HuC6280::LogCpuIrqEvent(u16 pc, u16 vector)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_CPU_IRQ;
    e.irq.pc = pc;
    e.irq.vector = vector;
    e.irq.irq_mask = m_interrupt_disable_register;
    m_trace_logger->TraceLog(e);
#else
    UNUSED(pc);
    UNUSED(vector);
#endif
}

void HuC6280::LogTimerEvent(u8 event, u8 value)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_TIMER;
    e.timer.event = event;
    e.timer.value = value;
    e.timer.counter = m_timer_counter;
    e.timer.reload = m_timer_reload;
    e.timer.enabled = m_timer_enabled ? 1 : 0;
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(value);
#endif
}

void HuC6280::LogSystemInterruptEvent(u8 event, u16 address, u8 raw)
{
#if !defined(GG_DISABLE_DISASSEMBLER)
    GG_Trace_Entry e = {};
    e.type = TRACE_SYSTEM;
    e.system.event = event;
    e.system.address = address;
    e.system.raw = raw;
    u8 mask = m_interrupt_disable_register;
    u8 request = m_interrupt_request_register;
    if (event == TRACE_SYSTEM_IRQ_MASK_WRITE)
    {
        e.system.old_value = mask;
        mask = raw & 0x07;
        e.system.new_value = mask;
    }
    else
    {
        e.system.old_value = request;
        request = UNSET_BIT(request, 2);
        e.system.new_value = request;
    }
    e.system.mask = mask;
    e.system.request = request;
    e.system.state = request & ~mask & 0x07;
    m_trace_logger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(address);
    UNUSED(raw);
#endif
}

void HuC6280::Reset()
{
    m_PC.SetLow(m_memory->Read(0xFFFE));
    m_PC.SetHigh(m_memory->Read(0xFFFF));
    m_debug_next_irq = 1;
    DisassembleNextOPCode();

    if (m_reset_value < 0)
    {
        u32 rnd = m_random->Next();
        m_A.SetValue((u8)rnd);
        m_X.SetValue((u8)(rnd >> 8));
        m_Y.SetValue((u8)(rnd >> 16));
        m_S.SetValue((u8)(rnd >> 24));
        m_P.SetValue(m_random->Next8Bit());
    }
    else
    {
        m_A.SetValue(m_reset_value & 0xFF);
        m_X.SetValue(m_reset_value & 0xFF);
        m_Y.SetValue(m_reset_value & 0xFF);
        m_S.SetValue(m_reset_value & 0xFF);
        m_P.SetValue(m_reset_value & 0xFF);
    }

#if defined(GG_TESTING)
    SetFlag(FLAG_TRANSFER);
#else
    ClearFlag(FLAG_TRANSFER);
#endif
    ClearFlag(FLAG_DECIMAL);
    SetFlag(FLAG_INTERRUPT);
    ClearFlag(FLAG_BREAK);
    m_cycles = 0;
    m_irq_enabled = 0;
    m_irq_released = 0;
    for (int i = 0; i < 3; i++)
    {
        m_irq_clock[i] = 0;
        m_irq_release_clock[i] = 0;
        m_irq_released_clock[i] = 0;
    }
    m_speed = 0;
    m_transfer_state = 0;
    m_transfer_count = 0;
    m_transfer_length = 0;
    m_transfer_source = 0;
    m_transfer_dest = 0;
    m_transfer_opcode = 0;
    m_timer_cycles = 0;
    m_timer_delay = k_huc6280_timer_count_delay;
    s32 timer_phase = (m_timer_phase < 0) ? (s32)m_random->Next(k_huc6280_timer_phases) : m_timer_phase;
#if defined(GG_HARDWARE_TEST)
    if (IsValidPointer(getenv("PCE_TEST_TIMER")))
        timer_phase = atoi(getenv("PCE_TEST_TIMER"));
#endif
    m_timer_tick = (timer_phase + 2) % k_huc6280_timer_phases;
    m_timer_enabled = false;
    m_timer_running = false;
    m_timer_underflow = false;
    m_timer_counter = 0x7F;
    m_timer_reload = 0;
    m_interrupt_disable_register = 0;
    m_interrupt_request_register = 0;
    m_transfer_flag = false;
    m_clocked_master_cycles = 0;
    m_extra_master_cycles = 0;
    m_access_clocks = 0;
    m_access_end_clocks = 0;
    m_event_delay = 0;
    m_overclock_fraction = 0;
    m_cpu_breakpoint_hit = false;
    m_memory_breakpoint_hit = false;
    m_debug_brk_breakpoint_hit = false;
    m_breakpoint_hit_address_valid = false;
    m_breakpoint_hit_address = 0xFFFF;
    m_run_to_breakpoint_hit = false;
    m_run_to_breakpoint_requested = false;
    m_debug_brk_enabled = false;
    m_debug_brk_value = 0;
    m_debug_brk_trigger_irq = false;
    m_prev_opcode_address = 0xFFFF;
    ClearDisassemblerCallStack();
    ResetVBlankWatch();
}

HuC6280::HuC6280_State* HuC6280::GetState()
{
    return &m_processor_state;
}

void HuC6280::SetResetValue(int value)
{
    m_reset_value = value;
}

void HuC6280::SetTimerPhase(int phase)
{
    m_timer_phase = phase;
}

void HuC6280::SetOverclock(int percent)
{
    percent = CLAMP(percent, 100, 300);
    m_overclock_ratio = (percent > 100) ? (u32)((100 << 16) / percent) : 0;
}

void HuC6280::SetDisassemblerSyntax(GG_Disassembler_Syntax syntax)
{
    if (syntax < GG_Disassembler_Syntax_Geargrafx || syntax >= GG_Disassembler_Syntax_Count)
        syntax = GG_Disassembler_Syntax_Geargrafx;

    m_disassembler_syntax = syntax;
}

void HuC6280::EnableBreakpoints(bool enable, bool irqs)
{
    m_breakpoints_enabled = enable;
    m_breakpoints_irq_enabled = irqs;
    RefreshMemoryHooks();
}

void HuC6280::ResetBreakpoints()
{
    m_breakpoints.clear();
    RefreshBreakpointFlags();
}

static const u32 k_breakpoint_max_address[HuC6280::HuC6280_BREAKPOINT_TYPE_COUNT] =
{
    0xFFFF,   // CPU Address
    0x7FFF,   // VRAM
    0x01FF,   // Palette RAM
    0x0013,   // HuC6270 Reg
    0x0006,   // HuC6260 Reg
    0x7FFF,   // WRAM
    0x00FF,   // ZP
    0x27FFFF, // ROM
    0x2FFFF,  // Card RAM
    0xFFFF,   // CD RAM
    0x07FF,   // BRAM
};

bool HuC6280::GetBreakpointMaxAddress(const GG_Breakpoint& brk, u32& max_address)
{
    if (brk.type < 0 || brk.type >= HuC6280_BREAKPOINT_TYPE_COUNT)
        return false;

    switch (brk.type)
    {
        case HuC6280_BREAKPOINT_TYPE_WRAM:
        {
            int size = m_memory->GetWorkingRAMSize();
            if (size <= 0)
                return false;

            max_address = (u32)(size - 1);
            return true;
        }
        case HuC6280_BREAKPOINT_TYPE_ROM:
        {
            int size = m_memory->GetROMSize();
            if (size <= 0)
                return false;

            max_address = (u32)(size - 1);
            return true;
        }

        case HuC6280_BREAKPOINT_TYPE_CARD_RAM:
        {
            int size = m_memory->GetCardRAMSize();
            if (size <= 0)
                return false;

            max_address = (u32)(size - 1);
            return true;
        }

        case HuC6280_BREAKPOINT_TYPE_CDROM_RAM:
        {
            int size = m_memory->GetCDROMRAMSize();
            if (size <= 0)
                return false;

            max_address = (u32)(size - 1);
            return true;
        }

        default:
            max_address = k_breakpoint_max_address[brk.type];
            return true;
    }
}

bool HuC6280::BreakpointAddressValid(const GG_Breakpoint &brk)
{
    u32 max_address = 0;
    if (!GetBreakpointMaxAddress(brk, max_address))
        return false;

    if (brk.range)
    {
        if (brk.address1 > brk.address2)
            return false;

        if (brk.address1 > max_address || brk.address2 > max_address)
            return false;
    }
    else
    {
        if (brk.address1 > max_address)
            return false;
    }

    return true;
}

void HuC6280::RefreshBreakpointFlags()
{
    memset(m_breakpoint_cache, 0, sizeof(m_breakpoint_cache));
    memset(m_physical_breakpoint_cache, 0, sizeof(m_physical_breakpoint_cache));

    for (long unsigned int i = 0; i < m_breakpoints.size(); i++)
    {
        GG_Breakpoint* brk = &m_breakpoints[i];

        if (!brk->enabled)
            continue;

        if (brk->type < 0 || brk->type >= HuC6280_BREAKPOINT_TYPE_COUNT)
            continue;

        if (brk->read && BreakpointAccessSupported(brk->type, HuC6280_BREAKPOINT_ACCESS_READ))
            m_breakpoint_cache[brk->type][HuC6280_BREAKPOINT_ACCESS_READ] = true;

        if (brk->write && BreakpointAccessSupported(brk->type, HuC6280_BREAKPOINT_ACCESS_WRITE))
            m_breakpoint_cache[brk->type][HuC6280_BREAKPOINT_ACCESS_WRITE] = true;

        if (brk->execute && BreakpointAccessSupported(brk->type, HuC6280_BREAKPOINT_ACCESS_EXECUTE))
            m_breakpoint_cache[brk->type][HuC6280_BREAKPOINT_ACCESS_EXECUTE] = true;
    }

    m_physical_breakpoint_cache[HuC6280_BREAKPOINT_ACCESS_READ] =
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_WRAM][HuC6280_BREAKPOINT_ACCESS_READ] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_ZERO_PAGE][HuC6280_BREAKPOINT_ACCESS_READ] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_ROM][HuC6280_BREAKPOINT_ACCESS_READ] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CARD_RAM][HuC6280_BREAKPOINT_ACCESS_READ] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CDROM_RAM][HuC6280_BREAKPOINT_ACCESS_READ] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_BACKUP_RAM][HuC6280_BREAKPOINT_ACCESS_READ];

    m_physical_breakpoint_cache[HuC6280_BREAKPOINT_ACCESS_WRITE] =
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_WRAM][HuC6280_BREAKPOINT_ACCESS_WRITE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_ZERO_PAGE][HuC6280_BREAKPOINT_ACCESS_WRITE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CARD_RAM][HuC6280_BREAKPOINT_ACCESS_WRITE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CDROM_RAM][HuC6280_BREAKPOINT_ACCESS_WRITE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_BACKUP_RAM][HuC6280_BREAKPOINT_ACCESS_WRITE];

    m_physical_breakpoint_cache[HuC6280_BREAKPOINT_ACCESS_EXECUTE] =
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_ROM][HuC6280_BREAKPOINT_ACCESS_EXECUTE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CARD_RAM][HuC6280_BREAKPOINT_ACCESS_EXECUTE] ||
        m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CDROM_RAM][HuC6280_BREAKPOINT_ACCESS_EXECUTE];

    RefreshMemoryHooks();
}

void HuC6280::RefreshMemoryHooks()
{
    for (int i = 0; i < HuC6280_BREAKPOINT_ACCESS_COUNT; i++)
    {
        m_memory_hook_cache[i] = m_vblank_watch[i] || (m_breakpoints_enabled &&
            (m_breakpoint_cache[HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS][i] || m_physical_breakpoint_cache[i]));
    }
}

bool HuC6280::BreakpointAccessSupported(int type, GG_Breakpoint_Access access) const
{
    if (type < 0 || type >= HuC6280_BREAKPOINT_TYPE_COUNT)
        return false;

    switch (access)
    {
        case HuC6280_BREAKPOINT_ACCESS_READ:
            return true;

        case HuC6280_BREAKPOINT_ACCESS_WRITE:
            return type != HuC6280_BREAKPOINT_TYPE_ROM;

        case HuC6280_BREAKPOINT_ACCESS_EXECUTE:
            return type == HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS ||
                type == HuC6280_BREAKPOINT_TYPE_ROM ||
                type == HuC6280_BREAKPOINT_TYPE_CARD_RAM ||
                type == HuC6280_BREAKPOINT_TYPE_CDROM_RAM;

        default:
            return false;
    }
}

bool HuC6280::BreakpointHasAccess(const GG_Breakpoint& brk, GG_Breakpoint_Access access) const
{
    switch (access)
    {
        case HuC6280_BREAKPOINT_ACCESS_READ:
            return brk.read;
        case HuC6280_BREAKPOINT_ACCESS_WRITE:
            return brk.write;
        case HuC6280_BREAKPOINT_ACCESS_EXECUTE:
            return brk.execute;
        default:
            return false;
    }
}

void HuC6280::SetBreakpointAccess(GG_Breakpoint& brk, GG_Breakpoint_Access access, bool enabled)
{
    switch (access)
    {
        case HuC6280_BREAKPOINT_ACCESS_READ:
            brk.read = enabled;
            break;
        case HuC6280_BREAKPOINT_ACCESS_WRITE:
            brk.write = enabled;
            break;
        case HuC6280_BREAKPOINT_ACCESS_EXECUTE:
            brk.execute = enabled;
            break;
        default:
            break;
    }
}

bool HuC6280::BreakpointAccessesValid(const GG_Breakpoint& brk) const
{
    bool active = false;

    if (brk.read)
    {
        if (!BreakpointAccessSupported(brk.type, HuC6280_BREAKPOINT_ACCESS_READ))
            return false;
        active = true;
    }

    if (brk.write)
    {
        if (!BreakpointAccessSupported(brk.type, HuC6280_BREAKPOINT_ACCESS_WRITE))
            return false;
        active = true;
    }

    if (brk.execute)
    {
        if (!BreakpointAccessSupported(brk.type, HuC6280_BREAKPOINT_ACCESS_EXECUTE))
            return false;
        active = true;
    }

    return active;
}

static bool parse_breakpoint_address_text(const char* text, u32& address1, u32& address2, bool& range)
{
    if (!IsValidPointer(text))
        return false;

    const char* dash = strchr(text, '-');

    if (dash == NULL)
    {
        // Single address
        if (!parse_hex_string(text, strlen(text), &address1))
            return false;

        address2 = 0;
        range = false;
        return true;
    }

    // Range

    // Reject multiple dashes.
    if (strchr(dash + 1, '-') != NULL)
        return false;

    size_t left_len = dash - text;
    size_t right_len = strlen(dash + 1);

    if (left_len == 0 || right_len == 0)
        return false;

    char left[9];
    char right[9];

    if (left_len >= sizeof(left) || right_len >= sizeof(right))
        return false;

    memcpy(left, text, left_len);
    left[left_len] = 0;

    memcpy(right, dash + 1, right_len);
    right[right_len] = 0;

    if ((!parse_hex_string(left, left_len, &address1)) ||
        (!parse_hex_string(right, right_len, &address2)) ||
        (address1 > address2))
        return false;

    range = true;
    return true;
}

bool HuC6280::AddBreakpoint(int type, const char* text, bool read, bool write, bool execute)
{
    u32 address1 = 0;
    u32 address2 = 0;
    bool range = false;

    if (!parse_breakpoint_address_text(text, address1, address2, range))
        return false;

    return AddBreakpoint(type, address1, address2, range, read, write, execute);
}

bool HuC6280::AddBreakpoint(u16 address)
{
    return AddBreakpoint(
        HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS,
        address, 0, false, false, false, true);
}

bool HuC6280::AddBreakpoint(int type, u32 address1, u32 address2,
    bool range, bool read, bool write, bool execute)
{
    GG_Breakpoint brk{};
    brk.enabled = true;
    brk.type = type;
    brk.address1 = address1;
    brk.address2 = range ? address2 : 0;
    brk.range = range;
    brk.read = read;
    brk.write = write;
    brk.execute = execute;

    if (!BreakpointAccessesValid(brk) || !BreakpointAddressValid(brk))
        return false;

    bool changed = false;

    for (long unsigned int b = 0; b < m_breakpoints.size(); b++)
    {
        GG_Breakpoint* item = &m_breakpoints[b];

        if (item->type != brk.type)
            continue;

        bool same_breakpoint = false;

        if (brk.range)
            same_breakpoint = item->range && item->address1 == brk.address1 && item->address2 == brk.address2;
        else
            same_breakpoint = !item->range && item->address1 == brk.address1;

        if (!same_breakpoint)
            continue;

        bool old_read = item->read;
        bool old_write = item->write;
        bool old_execute = item->execute;
        bool old_enabled = item->enabled;

        item->read |= brk.read;
        item->write |= brk.write;
        item->execute |= brk.execute;
        item->enabled = true;

        changed =
            item->read != old_read ||
            item->write != old_write ||
            item->execute != old_execute ||
            item->enabled != old_enabled;

        if (changed)
            RefreshBreakpointFlags();

        return true;
    }

    m_breakpoints.push_back(brk);
    RefreshBreakpointFlags();

    return true;
}

void HuC6280::AddRunToBreakpoint(u16 address)
{
    m_run_to_breakpoint.enabled = true;
    m_run_to_breakpoint.type = HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS;
    m_run_to_breakpoint.address1 = address;
    m_run_to_breakpoint.address2 = 0;
    m_run_to_breakpoint.range = false;
    m_run_to_breakpoint.read = false;
    m_run_to_breakpoint.write = false;
    m_run_to_breakpoint.execute = true;
    m_run_to_breakpoint_requested = true;
}

void HuC6280::ClearRunToBreakpoint()
{
    m_run_to_breakpoint_requested = false;
}

bool HuC6280::RemoveBreakpoint(int type, u32 address)
{
    for (long unsigned int b = 0; b < m_breakpoints.size(); b++)
    {
        GG_Breakpoint* item = &m_breakpoints[b];

        if (!item->range && (item->address1 == address) && (item->type == type))
        {
            m_breakpoints.erase(m_breakpoints.begin() + b);
            RefreshBreakpointFlags();
            return true;
        }
    }

    return false;
}

bool HuC6280::RemoveBreakpointRange(int type, u32 address1, u32 address2)
{
    for (long unsigned int b = 0; b < m_breakpoints.size(); b++)
    {
        GG_Breakpoint* item = &m_breakpoints[b];

        if (item->range && item->address1 == address1 && item->address2 == address2 && item->type == type)
        {
            m_breakpoints.erase(m_breakpoints.begin() + b);
            RefreshBreakpointFlags();
            return true;
        }
    }

    return false;
}

bool HuC6280::RemoveBreakpointAt(int index)
{
    if (index < 0 || index >= (int)m_breakpoints.size())
        return false;

    m_breakpoints.erase(m_breakpoints.begin() + index);
    RefreshBreakpointFlags();
    return true;
}

bool HuC6280::SetBreakpointEnabled(int index, bool enabled)
{
    if (index < 0 || index >= (int)m_breakpoints.size())
        return false;

    if (m_breakpoints[index].enabled == enabled)
        return true;

    m_breakpoints[index].enabled = enabled;
    RefreshBreakpointFlags();
    return true;
}

bool HuC6280::ToggleBreakpointAccess(int index, GG_Breakpoint_Access access)
{
    if (index < 0 || index >= (int)m_breakpoints.size())
        return false;

    GG_Breakpoint& brk = m_breakpoints[index];

    if (!BreakpointAccessSupported(brk.type, access))
        return false;

    bool current = BreakpointHasAccess(brk, access);

    if (!brk.enabled)
    {
        brk.enabled = true;
        SetBreakpointAccess(brk, access, true);
        RefreshBreakpointFlags();
        return true;
    }

    int active_flags = 0;

    for (int i = 0; i < HuC6280_BREAKPOINT_ACCESS_COUNT; i++)
    {
        GG_Breakpoint_Access item = (GG_Breakpoint_Access)i;
        if (BreakpointAccessSupported(brk.type, item) && BreakpointHasAccess(brk, item))
            active_flags++;
    }

    if (current && active_flags <= 1)
    {
        brk.enabled = false;
        RefreshBreakpointFlags();
        return true;
    }

    SetBreakpointAccess(brk, access, !current);

    RefreshBreakpointFlags();
    return true;
}

bool HuC6280::IsBreakpoint(int type, u32 address)
{
    for (long unsigned int b = 0; b < m_breakpoints.size(); b++)
    {
        GG_Breakpoint* item = &m_breakpoints[b];

        if (!item->range && (item->address1 == address) && (item->type == type))
        {
            return true;
        }
    }

    return false;
}

bool HuC6280::IsBreakpointRange(int type, u32 address1, u32 address2)
{
    for (long unsigned int b = 0; b < m_breakpoints.size(); b++)
    {
        GG_Breakpoint* item = &m_breakpoints[b];

        if (item->range && item->address1 == address1 && item->address2 == address2 && item->type == type)
        {
            return true;
        }
    }

    return false;
}

void HuC6280::SetBreakpoints(const std::vector<GG_Breakpoint>& breakpoints)
{
    m_breakpoints.clear();

    for (long unsigned int i = 0; i < breakpoints.size(); i++)
    {
        const GG_Breakpoint& bp = breakpoints[i];

        if (BreakpointAccessesValid(bp) && BreakpointAddressValid(bp))
            m_breakpoints.push_back(bp);
    }

    RefreshBreakpointFlags();
}

void HuC6280::SetVBlankWatch(bool read, bool write, u16 address)
{
    if ((m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_READ] == read) &&
        (m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_WRITE] == write) &&
        (m_vblank_watch_address == address))
        return;

    m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_READ] = read;
    m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_WRITE] = write;
    m_vblank_watch_address = address;
    ResetVBlankWatch();
    RefreshMemoryHooks();
}

u32 HuC6280::UpdateVBlankWatch()
{
    if (!m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_READ] && !m_vblank_watch[HuC6280_BREAKPOINT_ACCESS_WRITE])
        return 0;

    bool missed = m_vblank_watch_armed && !m_vblank_watch_hit;
    m_vblank_watch_armed = true;
    m_vblank_watch_hit = false;
    m_vblank_watch_misses = missed ? m_vblank_watch_misses + 1 : 0;

    return m_vblank_watch_misses;
}

void HuC6280::ResetVBlankWatch()
{
    m_vblank_watch_hit = false;
    m_vblank_watch_armed = false;
    m_vblank_watch_misses = 0;
}

void HuC6280::ClearDisassemblerCallStack()
{
    while(!m_disassembler_call_stack.empty())
        m_disassembler_call_stack.pop();
}

void HuC6280::ResetDebuggerExecutionState()
{
    ClearDisassemblerCallStack();
    m_run_to_breakpoint_requested = false;
    m_run_to_breakpoint.enabled = false;
    m_run_to_breakpoint_hit = false;
    m_cpu_breakpoint_hit = false;
    m_memory_breakpoint_hit = false;
    m_debug_brk_breakpoint_hit = false;
    m_breakpoint_hit_address_valid = false;
    m_breakpoint_hit_address = 0xFFFF;
    m_prev_opcode_address = 0xFFFF;

    if (IsValidPointer(m_profiler))
        m_profiler->ResetStack();
}

void HuC6280::CheckMemoryBreakpoints(int type, u32 address, bool read)
{
#if !defined(GG_DISABLE_DISASSEMBLER)

    if (!HasMemoryBreakpoints(type, read))
        return;

    for (int i = 0; i < (int)m_breakpoints.size(); i++)
    {
        GG_Breakpoint* brk = &m_breakpoints[i];

        if (!brk->enabled)
            continue;
        if (brk->type != type)
            continue;
        if (read && !brk->read)
            continue;
        if (!read && !brk->write)
            continue;

        if (brk->range)
        {
            if (address >= brk->address1 && address <= brk->address2)
            {
                m_memory_breakpoint_hit = true;
                SetBreakpointHitAddress(m_prev_opcode_address);
                m_run_to_breakpoint_requested = false;
                return;
            }
        }
        else
        {
            if (address == brk->address1)
            {
                m_memory_breakpoint_hit = true;
                SetBreakpointHitAddress(m_prev_opcode_address);
                m_run_to_breakpoint_requested = false;
                return;
            }
        }
    }
#else
    UNUSED(type);
    UNUSED(address);
    UNUSED(read);
#endif
}

u32 HuC6280::EnterInterrupt(u32 cycles)
{
    static const u16 k_vectors[3] = { 0xFFF6, 0xFFF8, 0xFFFA };

    u32 clocks = GetCycleClocks() / 3;
    u32 wait = 0;

    if (cycles == m_access_clocks)
    {
        u32 access = m_access_clocks - m_access_end_clocks;
        wait = access - MIN(access, GetCycleClocks());
        clocks += access - wait;
    }

    if (unlikely(m_overclock_ratio != 0))
        clocks = (clocks * m_overclock_ratio) >> 16;

    u64 decision = GetClock() - clocks - wait;
    int source = 2;

    for (; source >= 0; source--)
    {
        if (!IS_SET_BIT(m_irq_enabled, source))
            continue;

        if (IS_SET_BIT(m_interrupt_request_register, source) && (m_irq_clock[source] <= decision))
            break;

        if (IS_SET_BIT(m_irq_released, source) && (m_irq_released_clock[source] <= decision) &&
            (m_irq_release_clock[source] > decision))
            break;
    }

    m_irq_released = 0;

    if (source < 0)
        return 0;

    m_cycles = 8;
    m_clocked_master_cycles = 0;
    m_extra_master_cycles = 0;

    u16 vector = k_vectors[source];
    u16 pc = m_PC.GetValue();
    StackPush16(pc);
    StackPush8(m_P.GetValue() & ~FLAG_BREAK);
    SetFlag(FLAG_INTERRUPT);
    ClearFlag(FLAG_DECIMAL | FLAG_TRANSFER);

    m_PC.SetLow(m_memory->Read(vector));
    m_PC.SetHigh(m_memory->Read(vector + 1));

    TraceCpuIrqEvent(pc, vector);

#if !defined(GG_DISABLE_DISASSEMBLER)
    m_debug_next_irq = ((0xFFFA - vector) >> 1) + 3;
    u16 dest = m_PC.GetValue();
    PushCallStack(pc, dest, pc, m_memory->GetBank(dest), true);
#endif

    return GetPendingMasterCycles();
}

void HuC6280::TimerEvents()
{
    while (m_timer_running && (m_timer_cycles <= 0))
    {
        if (m_timer_underflow)
        {
            m_timer_underflow = false;
            m_timer_counter = m_timer_reload;
            RequestIRQ(2, GetClock() + m_timer_cycles);
            TraceTimerEvent(TRACE_TIMER_IRQ_REQUEST, 0);
            m_timer_cycles += k_huc6280_timer_divisor - k_huc6280_timer_reload_delay;
        }
        else if (m_timer_counter == 0)
        {
            m_timer_underflow = true;
            m_timer_counter = 0x7F;
            m_timer_cycles += k_huc6280_timer_reload_delay;
        }
        else
        {
            m_timer_counter--;
            m_timer_cycles += k_huc6280_timer_divisor;
        }

        if (!m_timer_enabled && !m_timer_underflow)
            m_timer_running = false;
    }
}

void HuC6280::CreateZNFlagsTable()
{
    for (int i = 0; i < 256; i++)
    {
        m_zn_flags_lut[i] = 0;

        if (i == 0)
            m_zn_flags_lut[i] |= FLAG_ZERO;
        if (i & 0x80)
            m_zn_flags_lut[i] |= FLAG_NEGATIVE;
    }
}

void HuC6280::SaveState(std::ostream& stream)
{
    m_PC.SaveState(stream);
    m_A.SaveState(stream);
    m_X.SaveState(stream);
    m_Y.SaveState(stream);
    m_S.SaveState(stream);
    m_P.SaveState(stream);

    stream.write(reinterpret_cast<const char*> (&m_cycles), sizeof(m_cycles));
    stream.write(reinterpret_cast<const char*> (&m_irq_enabled), sizeof(m_irq_enabled));
    stream.write(reinterpret_cast<const char*> (&m_irq_released), sizeof(m_irq_released));
    stream.write(reinterpret_cast<const char*> (m_irq_clock), sizeof(m_irq_clock));
    stream.write(reinterpret_cast<const char*> (m_irq_release_clock), sizeof(m_irq_release_clock));
    stream.write(reinterpret_cast<const char*> (m_irq_released_clock), sizeof(m_irq_released_clock));
    stream.write(reinterpret_cast<const char*> (&m_speed), sizeof(m_speed));
    stream.write(reinterpret_cast<const char*> (&m_transfer_state), sizeof(m_transfer_state));
    stream.write(reinterpret_cast<const char*> (&m_transfer_count), sizeof(m_transfer_count));
    stream.write(reinterpret_cast<const char*> (&m_transfer_length), sizeof(m_transfer_length));
    stream.write(reinterpret_cast<const char*> (&m_transfer_source), sizeof(m_transfer_source));
    stream.write(reinterpret_cast<const char*> (&m_transfer_dest), sizeof(m_transfer_dest));
    stream.write(reinterpret_cast<const char*> (&m_timer_enabled), sizeof(m_timer_enabled));
    stream.write(reinterpret_cast<const char*> (&m_timer_running), sizeof(m_timer_running));
    stream.write(reinterpret_cast<const char*> (&m_timer_underflow), sizeof(m_timer_underflow));
    stream.write(reinterpret_cast<const char*> (&m_timer_cycles), sizeof(m_timer_cycles));
    stream.write(reinterpret_cast<const char*> (&m_timer_delay), sizeof(m_timer_delay));
    stream.write(reinterpret_cast<const char*> (&m_timer_tick), sizeof(m_timer_tick));
    stream.write(reinterpret_cast<const char*> (&m_timer_counter), sizeof(m_timer_counter));
    stream.write(reinterpret_cast<const char*> (&m_timer_reload), sizeof(m_timer_reload));
    stream.write(reinterpret_cast<const char*> (&m_interrupt_disable_register), sizeof(m_interrupt_disable_register));
    stream.write(reinterpret_cast<const char*> (&m_interrupt_request_register), sizeof(m_interrupt_request_register));
    stream.write(reinterpret_cast<const char*> (&m_transfer_flag), sizeof(m_transfer_flag));
    stream.write(reinterpret_cast<const char*> (&m_debug_next_irq), sizeof(m_debug_next_irq));
    stream.write(reinterpret_cast<const char*> (&m_transfer_opcode), sizeof(m_transfer_opcode));
    stream.write(reinterpret_cast<const char*> (&m_overclock_fraction), sizeof(m_overclock_fraction));
}

void HuC6280::LoadState(std::istream& stream, int version)
{
    m_PC.LoadState(stream);
    m_A.LoadState(stream);
    m_X.LoadState(stream);
    m_Y.LoadState(stream);
    m_S.LoadState(stream);
    m_P.LoadState(stream);

    stream.read(reinterpret_cast<char*> (&m_cycles), sizeof(m_cycles));
    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_irq_enabled), sizeof(m_irq_enabled));
        stream.read(reinterpret_cast<char*> (&m_irq_released), sizeof(m_irq_released));
        stream.read(reinterpret_cast<char*> (m_irq_clock), sizeof(m_irq_clock));
        stream.read(reinterpret_cast<char*> (m_irq_release_clock), sizeof(m_irq_release_clock));
        stream.read(reinterpret_cast<char*> (m_irq_released_clock), sizeof(m_irq_released_clock));
    }
    else
    {
        s32 irq_pending = 0;
        stream.read(reinterpret_cast<char*> (&irq_pending), sizeof(irq_pending));
        m_irq_released = 0;
        for (int i = 0; i < 3; i++)
        {
            m_irq_clock[i] = 0;
            m_irq_release_clock[i] = 0;
            m_irq_released_clock[i] = 0;
        }
    }

    stream.read(reinterpret_cast<char*> (&m_speed), sizeof(m_speed));
    m_speed = CLAMP(m_speed, 0, 1);
    stream.read(reinterpret_cast<char*> (&m_transfer_state), sizeof(m_transfer_state));
    m_transfer_state = MIN(m_transfer_state, 2);
    stream.read(reinterpret_cast<char*> (&m_transfer_count), sizeof(m_transfer_count));
    stream.read(reinterpret_cast<char*> (&m_transfer_length), sizeof(m_transfer_length));
    stream.read(reinterpret_cast<char*> (&m_transfer_source), sizeof(m_transfer_source));
    stream.read(reinterpret_cast<char*> (&m_transfer_dest), sizeof(m_transfer_dest));
    stream.read(reinterpret_cast<char*> (&m_timer_enabled), sizeof(m_timer_enabled));
    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_timer_running), sizeof(m_timer_running));
        stream.read(reinterpret_cast<char*> (&m_timer_underflow), sizeof(m_timer_underflow));
    }
    stream.read(reinterpret_cast<char*> (&m_timer_cycles), sizeof(m_timer_cycles));
    if (version >= 46)
    {
        stream.read(reinterpret_cast<char*> (&m_timer_delay), sizeof(m_timer_delay));
        m_timer_delay = CLAMP(m_timer_delay, k_huc6280_timer_count_delay - k_huc6280_timer_phases + 1, k_huc6280_timer_count_delay);
        stream.read(reinterpret_cast<char*> (&m_timer_tick), sizeof(m_timer_tick));
        m_timer_tick = CLAMP(m_timer_tick, 0, k_huc6280_timer_phases - 1);
    }
    else
    {
        m_timer_running = m_timer_enabled;
        m_timer_underflow = false;
        m_timer_delay = k_huc6280_timer_count_delay;
        m_timer_tick = 0;
        m_timer_cycles += m_timer_delay;
    }
    stream.read(reinterpret_cast<char*> (&m_timer_counter), sizeof(m_timer_counter));
    stream.read(reinterpret_cast<char*> (&m_timer_reload), sizeof(m_timer_reload));
    stream.read(reinterpret_cast<char*> (&m_interrupt_disable_register), sizeof(m_interrupt_disable_register));
    stream.read(reinterpret_cast<char*> (&m_interrupt_request_register), sizeof(m_interrupt_request_register));
    stream.read(reinterpret_cast<char*> (&m_transfer_flag), sizeof(m_transfer_flag));
    stream.read(reinterpret_cast<char*> (&m_debug_next_irq), sizeof(m_debug_next_irq));

    if (version >= 45)
        stream.read(reinterpret_cast<char*> (&m_transfer_opcode), sizeof(m_transfer_opcode));
    else
    {
        m_transfer_opcode = 0;
        if (m_transfer_state != 0)
            m_memory->TryPeek(m_PC.GetValue(), &m_transfer_opcode);
    }

    bool transfer = (m_transfer_opcode == 0x73) || (m_transfer_opcode == 0xC3) || (m_transfer_opcode == 0xD3) ||
        (m_transfer_opcode == 0xE3) || (m_transfer_opcode == 0xF3);

    if (!transfer && (m_transfer_state == 1))
        m_transfer_opcode = 0x73;
    else if (!transfer && (m_transfer_state == 2))
        stream.setstate(std::ios::failbit);

    if (version >= 46)
        stream.read(reinterpret_cast<char*> (&m_overclock_fraction), sizeof(m_overclock_fraction));
    else
    {
        m_overclock_fraction = 0;
        UpdateEnabledIRQs();
    }

    ResetVBlankWatch();
}
