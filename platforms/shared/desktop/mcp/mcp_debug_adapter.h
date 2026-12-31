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

#ifndef MCP_DEBUG_ADAPTER_H
#define MCP_DEBUG_ADAPTER_H

#include <vector>
#include <string>
#include "json.hpp"
#include "geargrafx.h"
#include "../gui_debug_memory.h"

using json = nlohmann::json;

struct MemoryAreaInfo
{
    int id;
    std::string name;
    u32 size;
    u32 unit_size;
    u8* data;
};

struct BreakpointInfo
{
    bool enabled;
    int type;
    u32 address1;
    u32 address2;
    bool read;
    bool write;
    bool execute;
    bool range;
    std::string type_name;
};

struct DisasmLine
{
    u32 address;
    u8 bank;
    std::string name;
    std::string bytes;
    std::string segment;
    int size;
    bool jump;
    u16 jump_address;
    u8 jump_bank;
    bool has_operand_address;
    u16 operand_address;
    bool operand_is_zp;
    bool subroutine;
    int irq;
};

class DebugAdapter
{
public:
    DebugAdapter(GeargrafxCore* core)
    {
        m_core = core;
    }

    // Execution control
    void Pause();
    void Resume();
    json PauseEmulation(const json& paused);
    void StepInto();
    void StepOver();
    void StepOut();
    void StepFrame(int frames = 1);
    json Reset(const json& stop_at_start);
    json SetResetValues(const json& arguments);
    void OverrideStart(const json& stop_at_start);
    void FinishStart(const json& stop_at_start, json& result);
    json GetDebugStatus();
    json RunToAddress(u16 address);

    // Breakpoints
    bool SetBreakpoint(u32 address, int type, bool read, bool write, bool execute);
    bool SetBreakpointRange(u32 start_address, u32 end_address, int type, bool read, bool write, bool execute);
    bool ClearBreakpointByAddress(u32 address, int type, bool range = false, u32 end_address = 0);
    std::vector<BreakpointInfo> ListBreakpoints();

    // Registers
    void SetRegister(const std::string& name, u32 value);

    // Memory areas (matching debugger memory editor)
    std::vector<MemoryAreaInfo> ListMemoryAreas();
    std::vector<u8> ReadMemoryArea(int area, u32 offset, size_t size);
    size_t WriteMemoryArea(int area, u32 offset, const std::vector<u8>& data);

    // Disassembly (using existing disassembler records)
    std::vector<DisasmLine> GetDisassembly(u16 start_address, u16 end_address, int bank = -1, bool resolve_symbols = false);

    // Chip status info
    json GetHuC6280Status();
    json GetHuC6270Registers(int vdc);
    json WriteHuC6270Register(int vdc, int reg, u16 value);
    json GetHuC6270Status(int vdc);
    json GetHuC6260Status();
    json GetHuC6202Status();
    json GetPSGStatus();
    json GetCDROMStatus();
    json ListCDROMTracks();
    json GetArcadeCardStatus();
    json GetCDROMAudioStatus();
    json GetADPCMStatus();
    json GetScreenshot();
    json StartVideoRecording(const std::string& file_path, int scale, const std::string& aspect_ratio, const std::string& quality);
    json StopVideoRecording();
    json ListSprites(int vdc);
    json GetSpriteImage(int sprite_index, int vdc, bool checkerboard);

    // Media and state management
    json GetMediaInfo();
    json ListRecentMedia();
    json ListMmiMedia();
    json EjectMmiMedia();
    json InsertMmiMedia();
    json SelectMmiMedia(u32 index);
    json StartLoadMedia(const std::string& file_path);
    bool IsMediaLoading() const;
    json FinishLoadMedia(const std::string& file_path);
    json LoadBios(const std::string& file_path, bool syscard);
    json LoadPacBios(const std::string& file_path, GG_LaserActive_Region region);
    json ListSaveStateSlots();
    json SelectSaveStateSlot(int slot);
    json SaveState();
    json LoadState();
    json SaveStateFile(const std::string& file_path);
    json LoadStateFile(const std::string& file_path);
    json SetFastForwardSpeed(int speed);
    json ToggleFastForward(bool enabled);

    // Controller input
    json ControllerButton(int player, const std::string& button, const std::string& action);
    json GetInputState();
    json GetTurboLinkStatus();
    json ResetTurboLinkMetrics();
    json ControllerSetType(int player, const std::string& type);
    json ControllerSetTurboTap(bool enabled);
    json ControllerGetType(int player);
    bool IsMouseController(int player) const;
    bool ApplyMouseMotion(int player, int delta_x, int delta_y);

    // Disassembler operations
    json AddDisassemblerBookmark(u16 address, const std::string& name);
    json RemoveDisassemblerBookmark(u16 address);
    json ListDisassemblerBookmarks();
    json AddSymbol(u8 bank, u16 address, const std::string& name);
    json RemoveSymbol(u8 bank, u16 address);
    json LoadSymbols(const std::string& file_path);
    json ListSymbols();
    json LookupSymbolByName(const std::string& name);
    json LookupSymbolAtAddress(u8 bank, u16 address);
    json ListCallStack();

    // Memory area operations
    json SelectMemoryRange(int area, int start_address, int end_address);
    json SetMemorySelectionValue(int area, u8 value);
    json GetMemorySelection(int area);
    json AddMemoryBookmark(int area, int address, const std::string& name);
    json RemoveMemoryBookmark(int area, int address);
    json ListMemoryBookmarks(int area);
    json AddMemoryWatch(int area, int address, const std::string& notes, int size);
    json RemoveMemoryWatch(int area, int address);
    json ListMemoryWatches(int area);
    json MemorySearchCapture(int area);
    json MemorySearch(int area, const std::string& op, const std::string& compare_type, int compare_value, const std::string& data_type);
    json MemoryFind(int area, const std::string& value, bool text, bool case_sensitive);
    json GetTraceLog(s64 start, int count);
    json SetTraceLog(bool enabled, u32 flags, const std::string& output,
        const std::string& memory_size, const std::string& disk_size,
        const std::string& output_path, const u32* event_filters,
        const std::string& vblank_watch_address, const std::string& vblank_watch_operation);
    json SetProfiler(const std::string& action);
    json GetProfilerData(const std::string& sort, int count, const std::string& filter);

    // Rewind
    json GetRewindStatus();
    json RewindSeek(int snapshot);

    // Cheats
    json ListCheats();
    json AddCheat(const std::string& code, const std::string& description);
    json RemoveCheat(int index);

private:
    GeargrafxCore* m_core;

    const char* GetBreakpointTypeName(int type);
    MemoryAreaInfo GetMemoryAreaInfo(int area);
};

#endif /* MCP_DEBUG_ADAPTER_H */
