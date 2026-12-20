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

#define GUI_DEBUG_DISASSEMBLER_IMPORT
#include "gui_debug_disassembler.h"

#include <algorithm>
#include <sstream>
#include "imgui.h"
#include "fonts/IconsMaterialDesign.h"
#include "geargrafx.h"
#include "gui_debug_constants.h"
#include "gui_debug_text.h"
#include "gui_debug_memory.h"
#include "gui.h"
#include "gui_notifications.h"
#include "gui_filedialogs.h"
#include "config.h"
#include "emu.h"
#include "utils.h"

struct DisassemblerLine
{
    u16 address;
    bool is_breakpoint;
    GG_Disassembler_Record* record;
    char name_enhanced[128];
    char name_context[64];
    char tooltip_name[64];
    const char* tooltip_color;
    u16 tooltip_address;
    int name_real_length;
    DebugSymbol* symbol;
    bool is_auto_symbol;
    u16 jump_address;
    u8 jump_bank;
    u8 operand_bank;
};

struct EffectiveAddress
{
    bool valid;
    bool jump;
    bool indirect;
    char index;
    u8 offset;
    u16 pointer;
    u16 base;
    u16 address;
    int value;
    u8 bank;
    int editor;
    int editor_address;
};

struct DisassemblerBookmark
{
    u16 address;
    char name[32];
};

struct SymbolEntry
{
    DebugSymbol* symbol;
    bool is_manual;
    int bank;
};

struct AssemblerDefinition
{
    char name[64];
    u32 value;
    u32 conflicting_value;
    bool conflict;
};

enum DisassemblerViewMode
{
    DisassemblerViewMode_Live,
    DisassemblerViewMode_PhysicalBank
};

enum GotoRequest
{
    GotoNone,
    GotoAddress,
    GotoSymbol,
    GotoDecodeSymbol
};

static bool symbols_dirty = true;
static bool show_auto_symbols = false;
static DebugSymbol*** fixed_symbols = NULL;
static DebugSymbol*** dynamic_symbols = NULL;
static std::vector<SymbolEntry> fixed_symbol_list;
static std::vector<SymbolEntry> dynamic_symbol_list;
static std::vector<AssemblerDefinition> fixed_symbol_definitions;
static std::vector<DisassemblerLine> disassembler_lines(0x10000);
static std::vector<DisassemblerBookmark> bookmarks;
static int selected_address = -1;
static int selected_bank = -1;
static int disassembler_view_mode = DisassemblerViewMode_Live;
static u8 disassembler_physical_bank = 0;
static u8 disassembler_physical_slot = 0;
static int new_breakpoint_type = HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS;
static char new_breakpoint_buffer[32] = "";
static bool new_breakpoint_read = false;
static bool new_breakpoint_write = false;
static bool new_breakpoint_execute = true;
static char runto_address[5] = "";
static char goto_address[5] = "";
static GotoRequest goto_request = GotoNone;
static u16 goto_address_target = 0;
static bool reveal_disassembler = false;
static char symbol_message[128] = "";
static u8 goto_symbol_bank = 0;
static bool goto_back_requested = false;
static int goto_back = 0;
static int goto_back_view_mode = DisassemblerViewMode_Live;
static u8 goto_back_physical_bank = 0;
static u8 goto_back_physical_slot = 0;
static int pc_pos = 0;
static int goto_address_pos = 0;
static bool add_bookmark_open = false;
static bool add_symbol_open = false;
static const int k_symbol_bank_count = 0x100;
static const int k_symbol_address_count = 0x10000;

static void draw_controls(void);
static void draw_disassembler_view_controls(void);
static void draw_breakpoints(void);
static void draw_breakpoints_content(void);
static bool symbol_bank_available(u16 address, u8 bank);
static bool resolve_symbol_address(u16 address, u8 bank, bool decode);
static void show_missing_symbol(u16 address, u8 bank);
static void prepare_drawable_lines(void);
static void draw_disassembly(void);
static EffectiveAddress resolve_effective_address(const DisassemblerLine* line);
static bool target_mapping_matches(const EffectiveAddress& target);
static void draw_context_menu(DisassemblerLine* line, const EffectiveAddress* effective);
static void add_cdrom_symbols();
static void add_symbol(const char* line);
static void add_symbol_definition(const char* line, bool pceas_format);
static void add_breakpoint(int type);
static bool breakpoint_type_supports_execute(int type);
static void save_disassembler_view_for_back(void);
static void request_goto_live_address(u16 address);
static void request_goto_bank_address(u16 address, u8 bank);
static void request_goto_physical_address(u16 address, u8 bank);
static bool is_return_instruction(u8 opcode);
static bool replace_operand_in_string(GG_Disassembler_Record* record, std::string& instr, const char* replacement_text);
static void initialize_disassembler_line(DisassemblerLine* line, GG_Disassembler_Record* record, u16 address);
static int get_relative_displacement_index(GG_Disassembler_Record* record);
static void set_disassembler_line_view_context(DisassemblerLine* line, bool live_view);
static void format_data_statement(const u8* data, int count, char* output, int output_size);
static bool format_assembler_relative_instruction(GG_Disassembler_Record* record, char* output, int output_size);
static void remove_disassembler_visual_aid(char* instruction);
static void format_wla_direct_page_operand(GG_Disassembler_Record* record, char* instruction, int instruction_size);
static bool full_disassembler_record_is_code(GG_Disassembler_Record* record, int bank_offset, bool assembler_syntax);
static bool full_disassembler_bank_is_assembleable(Memory* memory, u8 bank);
static const char* get_memory_bank_type_name(Memory::MemoryBankType type);
static void write_full_disassembler_header(FILE* file, int highest_assembleable_bank);
static void write_full_disassembler_bank_header(FILE* file, Memory* memory, u8 bank, bool assembleable);
static void write_full_disassembler_line(FILE* file, bool assembler_syntax, bool commented_out,
    int physical_address, u8 bank, const char* name, const char* bytes, const char* note);
static void draw_disassembler_tooltip(DisassemblerLine* line, const EffectiveAddress& effective);
static void set_disassembler_tooltip(DisassemblerLine* line, const char* color, const char* name, u16 address);
static bool resolve_line_symbol(DisassemblerLine* line, std::string& instr,
    const char* color, const char* original_color, const char** out_name, u16* out_address);
static bool resolve_line_label(DisassemblerLine* line, std::string& instr,
    const char* color, const char* original_color, const char** out_name, u16* out_address);
static void replace_symbols(DisassemblerLine* line, const char* jump_color, const char* operand_color, const char* auto_color, const char* original_color);
static bool replace_labels(DisassemblerLine* line, const char* color, const char* original_color);
static bool collect_assembler_symbol_definition(DisassemblerLine* line,
    std::vector<AssemblerDefinition>& definitions, bool check_exported_label = true);
static bool collect_assembler_label_definition(DisassemblerLine* line, std::vector<AssemblerDefinition>& definitions);
static void add_assembler_definition(std::vector<AssemblerDefinition>& definitions, const char* name, u32 value);
static void add_assembler_label_definition(std::vector<AssemblerDefinition>& definitions, const char* label, u16 address);
static bool format_auto_symbol_context(const char* symbol, u8 bank, u16 address,
    char* output, int output_size);
static void write_assembler_definitions(FILE* file, const std::vector<AssemblerDefinition>& definitions);
static void draw_instruction_name(DisassemblerLine* line, bool is_pc);
static void disassembler_menu(void);
static void add_bookmark_popup(void);
static void add_symbol_popup(void);
static void save_full_disassembler(FILE* file);
static void save_current_disassembler(FILE* file);
static bool symbol_sort_address_asc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_address_desc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_addr_only_asc(const SymbolEntry& a, const SymbolEntry& b);
static bool disassembler_uses_assembler_syntax(void);
static bool symbol_sort_addr_only_desc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_name_asc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_name_desc(const SymbolEntry& a, const SymbolEntry& b);

void gui_debug_disassembler_init(void)
{
    fixed_symbols = new DebugSymbol**[k_symbol_bank_count];
    dynamic_symbols = new DebugSymbol**[k_symbol_bank_count];

    for (int i = 0; i < k_symbol_bank_count; i++)
    {
        fixed_symbols[i] = new DebugSymbol*[k_symbol_address_count];
        dynamic_symbols[i] = new DebugSymbol*[k_symbol_address_count];
    }

    for (int i = 0; i < k_symbol_bank_count; i++)
    {
        for (int j = 0; j < k_symbol_address_count; j++)
        {
            InitPointer(fixed_symbols[i][j]);
            InitPointer(dynamic_symbols[i][j]);
        }
    }
}

void gui_debug_disassembler_destroy(void)
{
    if (!IsValidPointer(fixed_symbols) || !IsValidPointer(dynamic_symbols))
        return;

    for (int i = 0; i < k_symbol_bank_count; i++)
    {
        for (int j = 0; j < k_symbol_address_count; j++)
        {
            SafeDelete(fixed_symbols[i][j]);
            SafeDelete(dynamic_symbols[i][j]);
        }

        SafeDeleteArray(fixed_symbols[i]);
        SafeDeleteArray(dynamic_symbols[i]);
    }

    SafeDeleteArray(fixed_symbols);
    SafeDeleteArray(dynamic_symbols);
}

void gui_debug_disassembler_reset(void)
{
    goto_request = GotoNone;
    goto_back_requested = false;
    goto_back = 0;
    reveal_disassembler = false;
    symbol_message[0] = 0;
    selected_address = -1;
    selected_bank = -1;
    disassembler_view_mode = DisassemblerViewMode_Live;
    disassembler_physical_bank = 0;
    disassembler_physical_slot = 0;
    goto_back_view_mode = DisassemblerViewMode_Live;
    goto_back_physical_bank = 0;
    goto_back_physical_slot = 0;
}

void gui_debug_reset_symbols(void)
{
    if (!IsValidPointer(fixed_symbols) || !IsValidPointer(dynamic_symbols))
        return;

    for (int i = 0; i < k_symbol_bank_count; i++)
    {
        for (int j = 0; j < k_symbol_address_count; j++)
        {
            SafeDelete(fixed_symbols[i][j]);
            SafeDelete(dynamic_symbols[i][j]);
        }
    }

    fixed_symbol_list.clear();
    dynamic_symbol_list.clear();
    fixed_symbol_definitions.clear();
    symbols_dirty = true;

    if (emu_get_core()->GetMedia()->IsCDROM())
    {
        add_cdrom_symbols();
    }
}

void gui_debug_reset_breakpoints(void)
{
    emu_get_core()->GetHuC6280()->ResetBreakpoints();
    new_breakpoint_buffer[0] = 0;
}

bool gui_debug_load_symbols_file(const char* file_path)
{
    std::ifstream file;
    open_ifstream_utf8(file, file_path, std::ios::in);

    if (file.is_open())
    {
        Log("Loading symbol file %s", file_path);

        enum SymbolFileSection
        {
            SymbolFileSection_Symbols,
            SymbolFileSection_Definitions,
            SymbolFileSection_Ignore
        };

        std::string line;
        SymbolFileSection section = SymbolFileSection_Symbols;
        bool wla_symbol_file = false;

        while (std::getline(file, line))
        {
            size_t comment = line.find_first_of(';');
            if (comment != std::string::npos)
                line = line.substr(0, comment);
            line = line.erase(0, line.find_first_not_of(" \t\r\n"));
            line = line.erase(line.find_last_not_of(" \t\r\n") + 1);

            if (line.find("Bank") == 0)
                continue;

            if (line.find("-") == 0)
            {
                add_symbol_definition(line.c_str(), true);
                continue;
            }

            if (line.empty())
                continue;

            if (line.find("[") != std::string::npos)
            {
                section = SymbolFileSection_Ignore;
                if (line.find("[symbols]") != std::string::npos ||
                    line.find("[labels]") != std::string::npos)
                    section = SymbolFileSection_Symbols;
                else if (line.find("[definitions]") != std::string::npos)
                    section = SymbolFileSection_Definitions;

                continue;
            }

            if (line.find("Sections:") != std::string::npos)
            {
                section = SymbolFileSection_Ignore;
                continue;
            }

            if (line.find("Source:") != std::string::npos)
            {
                section = SymbolFileSection_Ignore;
                continue;
            }

            if (line.find("Symbols by name:") != std::string::npos)
            {
                section = SymbolFileSection_Ignore;
                continue;
            }

            if (line.find("Symbols by value:") != std::string::npos)
            {
                section = SymbolFileSection_Symbols;
                continue;
            }

            if (line.find("wlasymbol true") != std::string::npos)
            {
                wla_symbol_file = true;
                continue;
            }

            if (section == SymbolFileSection_Symbols)
                add_symbol(line.c_str());
            else if (section == SymbolFileSection_Definitions)
                add_symbol_definition(line.c_str(), !wla_symbol_file);
        }

        file.close();
        return true;
    }
    else
    {
        Debug("Symbol file %s not found", file_path);
        return false;
    }
}

void gui_debug_toggle_breakpoint(void)
{
    if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
        return;

    if (selected_address >= 0)
    {
        if (emu_get_core()->GetHuC6280()->IsBreakpoint(HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS, selected_address))
            emu_get_core()->GetHuC6280()->RemoveBreakpoint(HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS, selected_address);
        else
            emu_get_core()->GetHuC6280()->AddBreakpoint(selected_address);
    }
}

void gui_debug_add_bookmark(void)
{
    if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
        return;

    add_bookmark_open = true;
}

void gui_debug_add_symbol(void)
{
    add_symbol_open = true;
}

void gui_debug_runtocursor(void)
{
    if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
        return;

    if (selected_address >= 0)
    {
        gui_debug_runto_address(selected_address);
    }
}

void gui_debug_runto_address(u16 address)
{
    emu_get_core()->GetHuC6280()->AddRunToBreakpoint(address);
    emu_debug_continue();
}

void gui_debug_go_back(void)
{
    goto_request = GotoNone;
    symbol_message[0] = 0;
    int view_mode = disassembler_view_mode;
    u8 bank = disassembler_physical_bank;
    u8 slot = disassembler_physical_slot;
    disassembler_view_mode = goto_back_view_mode;
    disassembler_physical_bank = goto_back_physical_bank;
    disassembler_physical_slot = goto_back_physical_slot;
    goto_back_view_mode = view_mode;
    goto_back_physical_bank = bank;
    goto_back_physical_slot = slot;
    goto_back_requested = true;
}

void gui_debug_window_disassembler(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(166, 26), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(458, 553), ImGuiCond_FirstUseEver);

    ImGuiWindowFlags flags = ImGuiWindowFlags_MenuBar;
    bool keep_symbols_focus = reveal_disassembler && symbol_message[0];
    if (reveal_disassembler)
    {
        reveal_disassembler = false;
        ImGui::SetNextWindowCollapsed(false);
        if (keep_symbols_focus)
            flags |= ImGuiWindowFlags_NoFocusOnAppearing;
        else
            ImGui::SetNextWindowFocus();
    }

    ImGui::Begin("Disassembler", &config_debug.show_disassembler, flags);
    if (keep_symbols_focus)
        ImGui::SetWindowFocus("Symbols");

    disassembler_menu();
    draw_controls();

    ImGui::Separator();

    draw_breakpoints();

    ImGui::Separator();

    draw_disassembler_view_controls();

    if (symbol_message[0])
        ImGui::TextWrapped("%s", symbol_message);
    draw_disassembly();

    add_bookmark_popup();
    add_symbol_popup();

    ImGui::End();
    ImGui::PopStyleVar();
}

bool gui_debug_save_disassembler(const char* file_path, bool full)
{
    FILE* file = fopen_utf8(file_path, "w");

    if (IsValidPointer(file))
    {
        if (full)
            save_full_disassembler(file);
        else
            save_current_disassembler(file);

        fclose(file);
        return true;
    }

    return false;
}

static void draw_controls(void)
{
    ImGui::PushFont(gui_material_icons_font);

    if (ImGui::Button(ICON_MD_PLAY_ARROW))
    {
        emu_debug_continue();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Start / Continue (%s)", config_hotkeys[config_HotkeyIndex_DebugContinue].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_STOP))
    {
        emu_debug_break();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Stop (%s)", config_hotkeys[config_HotkeyIndex_DebugBreak].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_REDO))
    {
        emu_debug_step_over();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Over (%s)", config_hotkeys[config_HotkeyIndex_DebugStepOver].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_FILE_DOWNLOAD))
    {
        emu_debug_step_into();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Into (%s)", config_hotkeys[config_HotkeyIndex_DebugStepInto].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_FILE_UPLOAD))
    {
        emu_debug_step_out();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Out (%s)", config_hotkeys[config_HotkeyIndex_DebugStepOut].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_INPUT))
    {
        emu_debug_step_frame();
        gui_debug_memory_step_frame();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Frame (%s)", config_hotkeys[config_HotkeyIndex_DebugStepFrame].str);
    }

    ImGui::SameLine();
    if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
        ImGui::BeginDisabled();

    if (ImGui::Button(ICON_MD_KEYBOARD_TAB))
    {
        gui_debug_runtocursor();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
            ImGui::SetTooltip("Unavailable in Physical Bank view");
        else
            ImGui::SetTooltip("Run to Cursor (%s)", config_hotkeys[config_HotkeyIndex_DebugRunToCursor].str);
    }
    if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_REPLAY))
    {
        emu_reset();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Reset (%s)", config_hotkeys[config_HotkeyIndex_Reset].str);
    }

    ImGui::PopFont();

    ImGui::SameLine();
    ImGui::TextColored(emu_is_debug_idle() ? red : green, emu_is_debug_idle() ? "   PAUSED" : "   RUNNING");
}

static void draw_disassembler_view_controls(void)
{
    Memory* memory = emu_get_core()->GetMemory();
    HuC6280::HuC6280_State* state = emu_get_core()->GetHuC6280()->GetState();
    u16 pc = state->PC->GetValue();
    bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
    static const char* view_names[] = { "Live MPRs", "Physical Bank" };

    ImGui::SetNextItemWidth(122.0f);
    if (ImGui::BeginCombo("##disassembler_view", view_names[disassembler_view_mode]))
    {
        for (int mode = 0; mode < 2; mode++)
        {
            bool selected = disassembler_view_mode == mode;
            if (ImGui::Selectable(view_names[mode], selected))
            {
                if (mode == DisassemblerViewMode_Live)
                    request_goto_live_address(pc);
                else
                    request_goto_physical_address(pc, memory->GetBank(pc));
                live_view = mode == DisassemblerViewMode_Live;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip(
            "Live MPRs: Current 64 KB CPU view using the eight real MPR mappings.\n"
            "Physical Bank: One decoded 8 KB bank in a selected CPU window.");
    }

    ImGui::SameLine();
    if (live_view)
        ImGui::BeginDisabled();

    u8 displayed_slot = live_view ? pc >> 13 : disassembler_physical_slot;
    u8 displayed_bank = live_view ? memory->GetBank(pc) : disassembler_physical_bank;

    ImGui::TextColored(violet, "Bank");
    ImGui::SameLine();

    char bank_name[3];
    snprintf(bank_name, sizeof(bank_name), "%02X", displayed_bank);

    ImGui::SetNextItemWidth(48.0f);

    static u8 disassembled_banks[0x100];
    static int disassembled_bank_count = 0;
    static bool refresh_disassembled_banks = true;

    ImGui::PushStyleColor(ImGuiCol_Text, violet);

    bool bank_combo_open = ImGui::BeginCombo("##physical_bank", bank_name);

    if (bank_combo_open)
    {
        if (refresh_disassembled_banks)
        {
            GG_Disassembler_Record** records = memory->GetAllDisassemblerRecords();
            disassembled_bank_count = 0;

            for (int bank = 0; bank < 0x100; bank++)
            {
                int first_address = bank << 13;
                for (int offset = 0; offset < 0x2000; offset++)
                {
                    GG_Disassembler_Record* record = records[first_address + offset];
                    if (IsValidPointer(record) && record->size > 0 && record->name[0] != 0 && record->name[0] != '?')
                    {
                        disassembled_banks[disassembled_bank_count++] = (u8)bank;
                        break;
                    }
                }
            }

            refresh_disassembled_banks = false;
        }

        if (disassembled_bank_count == 0)
            ImGui::TextDisabled("No disassembled banks");

        for (int i = 0; i < disassembled_bank_count; i++)
        {
            u8 bank = disassembled_banks[i];
            char name[3];
            snprintf(name, sizeof(name), "%02X", bank);
            bool selected = disassembler_physical_bank == bank;

            if (ImGui::Selectable(name, selected))
            {
                disassembler_physical_bank = (u8)bank;
                selected_address = -1;
                selected_bank = -1;
                symbol_message[0] = 0;
                goto_request = GotoAddress;
                goto_address_target = (u16)(disassembler_physical_slot << 13);
            }

            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    else
        refresh_disassembled_banks = true;

    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::TextColored(cyan, "Window");
    ImGui::SameLine();

    char window[16];
    snprintf(window, sizeof(window), "$%04X-$%04X", displayed_slot << 13, (displayed_slot << 13) | 0x1FFF);

    ImGui::SetNextItemWidth(122.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, cyan);

    if (ImGui::BeginCombo("##physical_window", window))
    {
        for (int slot = 0; slot < 8; slot++)
        {
            char name[16];
            snprintf(name, sizeof(name), "$%04X-$%04X", slot << 13, (slot << 13) | 0x1FFF);
            bool selected = disassembler_physical_slot == slot;
            if (ImGui::Selectable(name, selected))
            {
                disassembler_physical_slot = (u8)slot;
                selected_address = -1;
                selected_bank = -1;
                symbol_message[0] = 0;
                goto_request = GotoAddress;
                goto_address_target = (u16)(slot << 13);
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::TextColored(violet, "MPR%d", displayed_slot);
    if (ImGui::IsItemHovered())
    {
        if (live_view)
            ImGui::SetTooltip("PC $%04X uses MPR%d, currently mapped to bank %02X",
                pc, displayed_slot, displayed_bank);
        else
            ImGui::SetTooltip("Real MPR%d bank: %02X\nThe physical bank view does not modify it",
                displayed_slot, memory->GetMpr(displayed_slot));
    }

    if (live_view)
        ImGui::EndDisabled();

}

struct BreakpointTypeInfo
{
    HuC6280::GG_Breakpoint_Type type;
    const char* list_label;
    const char* combo_label;
    int address_digits;
};

static const BreakpointTypeInfo k_breakpoint_type_info[HuC6280::HuC6280_BREAKPOINT_TYPE_COUNT] =
{
    { HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS,      "CPU ADDR ", "CPU ADDR",    4 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM,             "VRAM     ", "VRAM",        4 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM,      "PALETTE  ", "Palette RAM", 3 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER, "6270     ", "HuC6270 Reg", 2 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER, "6260     ", "HuC6260 Reg", 2 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_WRAM,             "SYS RAM  ", "System RAM",  4 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_ZERO_PAGE,        "ZP       ", "Zero Page",   2 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_ROM,              "ROM      ", "ROM",         6 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_CARD_RAM,         "CARD RAM ", "CARD RAM",    5 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_CDROM_RAM,        "CD RAM   ", "CD RAM",      4 },
    { HuC6280::HuC6280_BREAKPOINT_TYPE_BACKUP_RAM,       "BRAM     ", "BRAM",        3 },
};

static const int k_breakpoint_type_info_count =
    (int)(sizeof(k_breakpoint_type_info) / sizeof(k_breakpoint_type_info[0]));

static const BreakpointTypeInfo* get_breakpoint_type_info(int type)
{
    for (int type_index = 0; type_index < k_breakpoint_type_info_count; type_index++)
    {
        if (k_breakpoint_type_info[type_index].type == type)
            return &k_breakpoint_type_info[type_index];
    }
    return NULL;
}

static void add_breakpoint_type_entry(const BreakpointTypeInfo** entries, int& count, HuC6280::GG_Breakpoint_Type type)
{
    entries[count] = &k_breakpoint_type_info[type];
    count++;
}

static int get_breakpoint_types(const BreakpointTypeInfo** entries)
{
    int count = 0;

    GeargrafxCore* core = emu_get_core();
    Memory* memory = core->GetMemory();
    Media* media = core->GetMedia();

    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_WRAM);
    add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_ZERO_PAGE);

    if (IsValidPointer(media->GetROM()))
    {
        add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_ROM);
    }

    if (memory->GetCardRAMSize() > 0)
    {
        add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_CARD_RAM);
    }

    if (memory->GetCDROMRAMSize() > 0)
    {
        add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_CDROM_RAM);
    }

    if (memory->IsBackupRamEnabled())
    {
        add_breakpoint_type_entry(entries, count, HuC6280::HuC6280_BREAKPOINT_TYPE_BACKUP_RAM);
    }

    return count;
}

static const char* breakpoint_type_range_text(int type)
{
    switch (type)
    {
        case HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS:
            return "0000-FFFF (16-bit logical)";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_VRAM:
        case HuC6280::HuC6280_BREAKPOINT_TYPE_WRAM:
            return "0000-7FFF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_CDROM_RAM:
            return "0000-FFFF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_PALETTE_RAM:
            return "000-1FF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER:
            return "00-13";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6260_REGISTER:
            return "00-06";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_ZERO_PAGE:
            return "00-FF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_ROM:
            return "000000-27FFFF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_CARD_RAM:
            return "00000-2FFFF";

        case HuC6280::HuC6280_BREAKPOINT_TYPE_BACKUP_RAM:
            return "000-7FF";

        default:
            return "";
    }
}

static void breakpoint_address_string(const HuC6280::GG_Breakpoint* brk, char* out, size_t out_size)
{
    int digits = 4;

    const BreakpointTypeInfo* info = get_breakpoint_type_info(brk->type);
    if (IsValidPointer(info))
        digits = info->address_digits;

    if (brk->range)
    {
        snprintf(out, out_size, "%0*X-%0*X", digits, brk->address1, digits, brk->address2);
    }
    else
    {
        snprintf(out, out_size, "%0*X", digits, brk->address1);
    }
}

static void dummy_button(const char* label)
{
    ImVec2 size = ImGui::CalcTextSize(label);
    const ImGuiStyle& style = ImGui::GetStyle();

    size.x += style.FramePadding.x * 2.0f;
    size.y = 0.0f;

    ImGui::Dummy(size);
}

static int previous_breakpoint_type = new_breakpoint_type;

static void draw_breakpoints_content(void)
{
    ImGui::Checkbox("Break On IRQs##irq_break", &emu_debug_irq_breakpoints); ImGui::SameLine();
    ImGui::Checkbox("Disable All##disable_mem", &emu_debug_disable_breakpoints); ImGui::SameLine();

    if (ImGui::Button("Remove All##clear_all", ImVec2(85, 0)))
    {
        gui_debug_reset_breakpoints();
    }

    ImGui::Columns(2, "breakpoints");
    ImGui::SetColumnOffset(1, 130);

    ImGui::Separator();

    const BreakpointTypeInfo* type_entries[HuC6280::HuC6280_BREAKPOINT_TYPE_COUNT];
    int type_count = get_breakpoint_types(type_entries);

    const char* current_label = type_entries[0]->combo_label;
    bool current_type_available = false;

    for (int type_index = 0; type_index < type_count; type_index++)
    {
        const BreakpointTypeInfo* entry = type_entries[type_index];

        if (entry->type == new_breakpoint_type)
        {
            current_label = entry->combo_label;
            current_type_available = true;
        }
    }

    if (!current_type_available)
    {
        new_breakpoint_type = type_entries[0]->type;
        current_label = type_entries[0]->combo_label;
    }

    ImGui::PushItemWidth(120);

    if (ImGui::BeginCombo("Type##type", current_label))
    {
        for (int type_index = 0; type_index < type_count; type_index++)
        {
            const BreakpointTypeInfo* entry = type_entries[type_index];
            bool selected = (new_breakpoint_type == entry->type);

            if (ImGui::Selectable(entry->combo_label, selected))
            {
                new_breakpoint_type = entry->type;
            }

            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (previous_breakpoint_type != new_breakpoint_type)
    {
        new_breakpoint_read = new_breakpoint_type != HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS;
        new_breakpoint_write = false;
        new_breakpoint_execute =
            (new_breakpoint_type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS ||
                new_breakpoint_type == HuC6280::HuC6280_BREAKPOINT_TYPE_ROM);

        previous_breakpoint_type = new_breakpoint_type;
    }

    ImGui::PopItemWidth();

    ImGui::PushItemWidth(120);
    if (ImGui::InputTextWithHint(
        "##add_breakpoint",
        "ADDR[-ADDR]",
        new_breakpoint_buffer,
        IM_ARRAYSIZE(new_breakpoint_buffer),
        ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue))
    {
        add_breakpoint(new_breakpoint_type);
    }
    ImGui::PopItemWidth();

    if (ImGui::IsItemHovered())
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Enter a hex address or address range.");
        ImGui::TextUnformatted("Examples: 8000, 8000-8FFF");
        ImGui::Separator();
        ImGui::TextUnformatted("Available type ranges:");
        for (int type_index = 0; type_index < type_count; type_index++)
        {
            const BreakpointTypeInfo* entry = type_entries[type_index];
            ImGui::Text("%s: %s", entry->combo_label, breakpoint_type_range_text(entry->type));
        }
        ImGui::EndTooltip();
    }

    ImGui::Checkbox("Read", &new_breakpoint_read);

    if (new_breakpoint_type != HuC6280::HuC6280_BREAKPOINT_TYPE_ROM)
    {
        ImGui::Checkbox("Write", &new_breakpoint_write);
    }

    if (breakpoint_type_supports_execute(new_breakpoint_type))
    {
        ImGui::Checkbox("Execute", &new_breakpoint_execute);
    }

    if (ImGui::Button("Add##add", ImVec2(85, 0)))
    {
        add_breakpoint(new_breakpoint_type);
    }

    ImGui::NextColumn();

    ImGui::BeginChild("breakpoints", ImVec2(0, 130), false);
    ImGui::PushFont(gui_default_font);

    int remove = -1;
    HuC6280* cpu = emu_get_core()->GetHuC6280();
    const std::vector<HuC6280::GG_Breakpoint>* breakpoints = cpu->GetBreakpoints();

    float max_address_width = 0.0f;
    char address_text[32];
    for (long unsigned int b = 0; b < breakpoints->size(); b++)
    {
        const HuC6280::GG_Breakpoint* brk = &(*breakpoints)[b];

        breakpoint_address_string(brk, address_text, sizeof(address_text));

        float width = ImGui::CalcTextSize(address_text).x;

        if (width > max_address_width)
        {
            max_address_width = width;
        }
    }

    for (long unsigned int b = 0; b < breakpoints->size(); b++)
    {
        const HuC6280::GG_Breakpoint* brk = &(*breakpoints)[b];

        ImGui::PushID((int)b);

        //ImGui::PushFont(gui_material_icons_font);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 1.0f));
        ImVec2 bp_icon_btn_size = ImGui::CalcTextSize("X");
        bp_icon_btn_size.x += ImGui::GetStyle().FramePadding.x * 2.0f;
        bp_icon_btn_size.y += ImGui::GetStyle().FramePadding.y * 2.0f;

        if (ImGui::Button("X##remove", bp_icon_btn_size))
        {
           remove = b;
           ImGui::PopStyleVar();
           //ImGui::PopFont();
           ImGui::PopID();
           continue;
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::PopFont();
            ImGui::BeginTooltip();
            ImGui::Text("Remove breakpoint");
            ImGui::EndTooltip();
            ImGui::PushFont(gui_default_font);
        }

        ImGui::SameLine(0, 2);

        if (ImGui::Button(brk->enabled ? "-##toggle_enabled" : "+##toggle_enabled", bp_icon_btn_size))
        {
            cpu->SetBreakpointEnabled((int)b, !brk->enabled);
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::PopFont();
            ImGui::BeginTooltip();
            ImGui::Text(brk->enabled ? "Disable breakpoint" : "Enable breakpoint");
            ImGui::EndTooltip();
            ImGui::PushFont(gui_default_font);
        }

        ImGui::PopStyleVar();
        //ImGui::PopFont();

        ImGui::SameLine();
        const BreakpointTypeInfo* info = get_breakpoint_type_info(brk->type);
        const char* list_label = IsValidPointer(info) ? info->list_label : "???      ";

        ImGui::TextColored(brk->enabled ? red : gray, "%s", list_label);
        ImGui::SameLine(0, 0);

        float address_x = ImGui::GetCursorPosX();

        breakpoint_address_string(brk, address_text, sizeof(address_text));
        ImGui::TextColored(brk->enabled ? cyan : gray, "%s", address_text);

        ImGui::SameLine();
        ImGui::SetCursorPosX(address_x + max_address_width + ImGui::CalcTextSize(" ").x);

        ImGui::PushStyleColor(ImGuiCol_Text, brk->enabled && brk->read ? orange : gray);
        if (ImGui::SmallButton("R##read_btn"))
        {
            cpu->ToggleBreakpointAccess((int)b, HuC6280::HuC6280_BREAKPOINT_ACCESS_READ);
        }
        ImGui::PopStyleColor();

        if (brk->type != HuC6280::HuC6280_BREAKPOINT_TYPE_ROM)
        {
            ImGui::SameLine(0, 2);
            ImGui::PushStyleColor(ImGuiCol_Text, brk->enabled && brk->write ? orange : gray);
            if (ImGui::SmallButton("W##write_btn"))
            {
                cpu->ToggleBreakpointAccess((int)b, HuC6280::HuC6280_BREAKPOINT_ACCESS_WRITE);
            }
            ImGui::PopStyleColor();
        }
        else
        {

            ImGui::SameLine(0, 2);
            dummy_button("W");
        }

        if (breakpoint_type_supports_execute(brk->type))
        {
            ImGui::SameLine(0, 2);
            ImGui::PushStyleColor(ImGuiCol_Text, brk->enabled && brk->execute ? orange : gray);
            if (ImGui::SmallButton("X##exec_btn"))
            {
                cpu->ToggleBreakpointAccess((int)b, HuC6280::HuC6280_BREAKPOINT_ACCESS_EXECUTE);
            }
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::SameLine(0, 2);
            dummy_button("X");
        }

        GG_Disassembler_Record* record = NULL;
        if (brk->type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS)
        {
            record = emu_get_core()->GetMemory()->GetDisassemblerRecord((u16)brk->address1);
        }

        bool symbol_shown = false;

        if (!brk->range && (brk->type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS) && IsValidPointer(record))
        {
            DebugSymbol* symbol = fixed_symbols[record->bank][brk->address1];
            if (!IsValidPointer(symbol))
            {
                symbol = dynamic_symbols[record->bank][brk->address1];
            }
            if (IsValidPointer(symbol))
            {
                ImGui::SameLine(0, 0);
                ImGui::TextColored(brk->enabled ? green : gray, " %s", symbol->text);
                symbol_shown = true;
            }
            else if (record->auto_symbol[0] != 0)
            {
                ImGui::SameLine(0, 0);
                ImGui::TextColored(brk->enabled ? green : gray, " %s", record->auto_symbol);
                symbol_shown = true;
            }
        }

        if (!symbol_shown &&
            brk->execute &&
            (brk->type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS) &&
            IsValidPointer(record))
        {
            ImGui::SameLine(0, 0);
            ImGui::PushStyleColor(ImGuiCol_Text, brk->enabled ? white : gray);
            TextColoredEx(" %s", record->name);
            ImGui::PopStyleColor();
        }
        else if (!brk->range && (brk->type == HuC6280::HuC6280_BREAKPOINT_TYPE_HUC6270_REGISTER) && (brk->address1 < 20))
        {
            ImGui::SameLine(0, 0);
            ImGui::TextColored(brk->enabled ? violet : gray, " %s", k_register_names[brk->address1]);
        }

        ImGui::PopID();
    }

    ImGui::PopFont();

    if (remove >= 0)
    {
        cpu->RemoveBreakpointAt(remove);
    }

    ImGui::EndChild();
    ImGui::Columns(1);
    ImGui::Separator();
}

static void draw_breakpoints(void)
{
    if (ImGui::CollapsingHeader("Breakpoints"))
    {
        draw_breakpoints_content();
    }
}

void gui_debug_window_breakpoints(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(340, 100), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(408, 264), ImGuiCond_FirstUseEver);

    ImGui::Begin("Breakpoints", &config_debug.show_breakpoints);

    draw_breakpoints_content();

    ImGui::End();
    ImGui::PopStyleVar();
}

static void format_data_statement(const u8* data, int count, char* output, int output_size)
{
    int position = snprintf(output, output_size, ".db ");

    for (int i = 0; i < count && position < output_size - 1; i++)
    {
        int written = snprintf(output + position, output_size - position, "%s$%02X", i > 0 ? "," : "", data[i]);

        if (written < 0)
            break;
        position += written;
    }
}

static void initialize_disassembler_line(DisassemblerLine* line,
    GG_Disassembler_Record* record, u16 address)
{
    line->address = address;
    line->symbol = NULL;
    line->is_breakpoint = false;
    line->record = record;
    snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", record->name);
    snprintf(line->name_context, sizeof(line->name_context), "%s", record->name);
    line->tooltip_name[0] = 0;
    line->tooltip_color = NULL;
    line->tooltip_address = 0;
    line->jump_address = record->jump_address;
    line->jump_bank = record->jump_bank;
    line->operand_bank = record->operand_bank;
}

static int get_relative_displacement_index(GG_Disassembler_Record* record)
{
    GG_OPCode_Type type = k_huc6280_opcode_names[record->opcodes[0]].type;
    if (type == GG_OPCode_Type_1b_Relative)
        return 1;
    if (type == GG_OPCode_Type_1b_1b_Relative)
        return 2;
    return -1;
}

static u8 get_disassembler_line_view_bank(u16 address, bool live_view)
{
    if (!live_view && (address >> 13) == disassembler_physical_slot)
        return disassembler_physical_bank;
    return emu_get_core()->GetMemory()->GetBank(address);
}

static void set_disassembler_line_view_context(DisassemblerLine* line, bool live_view)
{
    GG_Disassembler_Record* record = line->record;

    if (!live_view && record->has_operand_address)
    {
        u16 operand_address = record->operand_is_zp ?
            (0x2000 | record->operand_address) : record->operand_address;
        line->operand_bank = get_disassembler_line_view_bank(operand_address, live_view);
    }

    if (!record->jump)
    {
        snprintf(line->name_context, sizeof(line->name_context), "%s", line->name_enhanced);
        return;
    }

    int relative_index = get_relative_displacement_index(record);
    bool project_context = !live_view;
    if (live_view && relative_index >= 0)
    {
        u16 recorded_source = (u16)(record->jump_address - record->size -
            (s8)record->opcodes[relative_index]);
        project_context = line->address != recorded_source;
    }

    if (project_context && relative_index >= 0)
    {
        line->jump_address = line->address + record->size +
            (s8)record->opcodes[relative_index];

        if (config_debug.dis_syntax != GG_Disassembler_Syntax_WLADX)
        {
            char target[8];
            snprintf(target, sizeof(target), "$%04X", line->jump_address);
            std::string instruction = line->name_enhanced;
            if (replace_operand_in_string(record, instruction, target))
                snprintf(line->name_enhanced, sizeof(line->name_enhanced),
                    "%s", instruction.c_str());
        }
    }

    if (project_context)
        line->jump_bank = get_disassembler_line_view_bank(line->jump_address, live_view);
    snprintf(line->name_context, sizeof(line->name_context), "%s", line->name_enhanced);
}

static void prepare_drawable_lines(void)
{
    Memory* memory = emu_get_core()->GetMemory();
    HuC6280* processor = emu_get_core()->GetHuC6280();
    HuC6280::HuC6280_State* proc_state = processor->GetState();
    u16 pc = proc_state->PC->GetValue();
    u16 hit_address = 0;
    bool breakpoint_hit = processor->GetBreakpointHitAddress(&hit_address);
    u16 focus_address = breakpoint_hit ? hit_address : pc;
    u8 focus_bank = memory->GetBank(focus_address);

    disassembler_lines.clear();
    pc_pos = 0;
    goto_address_pos = goto_request == GotoAddress ? 0 : -1;

    bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
    int first_address = live_view ? 0 : disassembler_physical_slot << 13;
    int last_address = live_view ? 0x10000 : first_address + 0x2000;

    for (int i = first_address; i < last_address; i++)
    {
        GG_Disassembler_Record* record = live_view ? memory->GetDisassemblerRecord(i) :
            memory->GetDisassemblerRecord((u16)i, disassembler_physical_bank);

        if (IsValidPointer(record) && (record->name[0] != 0))
        {
            if (record->auto_symbol[0] != 0)
            {
                char contextual_auto_symbol[64];
                const char* auto_symbol = record->auto_symbol;
                if (format_auto_symbol_context(record->auto_symbol, record->bank,
                    (u16)i, contextual_auto_symbol, sizeof(contextual_auto_symbol)))
                {
                    auto_symbol = contextual_auto_symbol;
                }

                DebugSymbol* existing = dynamic_symbols[record->bank][i];

                if (!IsValidPointer(existing))
                {
                    existing = new DebugSymbol;
                    existing->address = (u16)i;
                    existing->bank = record->bank;
                    snprintf(existing->text, 64, "%s", auto_symbol);
                    dynamic_symbols[record->bank][i] = existing;

                    SymbolEntry entry;
                    entry.symbol = existing;
                    entry.is_manual = false;
                    entry.bank = record->bank;
                    dynamic_symbol_list.push_back(entry);

                    if (show_auto_symbols)
                        symbols_dirty = true;
                }
                else if (strcmp(existing->text, auto_symbol) != 0)
                {
                    snprintf(existing->text, 64, "%s", auto_symbol);
                    if (show_auto_symbols)
                        symbols_dirty = true;
                }
            }

            bool fixed_symbol_found = false;
            if (config_debug.dis_show_symbols)
            {
                DebugSymbol* symbol = fixed_symbols[record->bank][i];

                if (IsValidPointer(symbol))
                {
                    DisassemblerLine line;
                    line.address = (u16)i;
                    line.symbol = symbol;
                    line.is_auto_symbol = false;
                    disassembler_lines.push_back(line);
                    fixed_symbol_found = true;
                }
            }

            if (config_debug.dis_show_symbols && config_debug.dis_show_auto_symbols && !fixed_symbol_found)
            {
                DebugSymbol* symbol = dynamic_symbols[record->bank][i];

                if (IsValidPointer(symbol))
                {
                    DisassemblerLine line;
                    line.address = (u16)i;
                    line.symbol = symbol;
                    line.is_auto_symbol = true;
                    disassembler_lines.push_back(line);
                }
            }

            DisassemblerLine line;
            initialize_disassembler_line(&line, record, (u16)i);
            set_disassembler_line_view_context(&line, live_view);

            const std::vector<HuC6280::GG_Breakpoint>* breakpoints = emu_get_core()->GetHuC6280()->GetBreakpoints();

            if (live_view)
            {
                for (long unsigned int b = 0; b < breakpoints->size(); b++)
                {
                    const HuC6280::GG_Breakpoint* brk = &(*breakpoints)[b];

                    if (brk->type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS &&
                        brk->execute &&
                        brk->address1 == (u32)i)
                    {
                        line.is_breakpoint = true;
                        break;
                    }
                }
            }

            if (live_view && breakpoint_hit && hit_address == i)
                line.is_breakpoint = true;

            if (live_view && (u16)i == focus_address && record->bank == focus_bank)
                pc_pos = (int)disassembler_lines.size();

            if (goto_request != GotoNone && ((goto_request == GotoAddress && i <= goto_address_target) ||
                (i == goto_address_target && record->bank == goto_symbol_bank)))
            {
                goto_address_pos = (int)disassembler_lines.size();
                if ((goto_address_pos > 0) && disassembler_lines[goto_address_pos - 1].symbol)
                    goto_address_pos--;
            }

            disassembler_lines.push_back(line);
        }
    }
}

static void draw_disassembly(void)
{
    ImVec4 hover_color = (config_emulator.theme == config_Theme_Light) ?
                         ImGui::GetStyle().Colors[ImGuiCol_HeaderHovered] : (ImVec4)mid_gray;

    ImGui::PushFont(gui_default_font);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, hover_color);

    bool window_visible = ImGui::BeginChild("##dis", ImVec2(ImGui::GetContentRegionAvail().x, 0), true, ImGuiWindowFlags_HorizontalScrollbar);

    if (window_visible)
    {
        HuC6280* processor = emu_get_core()->GetHuC6280();
        HuC6280::HuC6280_State* proc_state = processor->GetState();
        u16 pc = proc_state->PC->GetValue();
        bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;

        bool symbol_request = goto_request == GotoSymbol || goto_request == GotoDecodeSymbol;
        if (symbol_request)
        {
            bool stopped = emu_is_debug_idle() || emu_is_paused();
            bool decode = goto_request == GotoDecodeSymbol && stopped;
            if (!resolve_symbol_address(goto_address_target, goto_symbol_bank, decode))
            {
                if (goto_request == GotoSymbol || !symbol_bank_available(goto_address_target, goto_symbol_bank))
                    show_missing_symbol(goto_address_target, goto_symbol_bank);
                else if (!stopped)
                    snprintf(symbol_message, sizeof(symbol_message), "Stop execution to decode %02X:$%04X.",
                        goto_symbol_bank, goto_address_target);
                else
                    snprintf(symbol_message, sizeof(symbol_message),
                        "Cannot decode %02X:$%04X. Check the memory map and instruction boundaries.",
                        goto_symbol_bank, goto_address_target);
                goto_request = GotoNone;
            }
            else
            {
                save_disassembler_view_for_back();
                live_view = emu_get_core()->GetMemory()->GetBank(goto_address_target) == goto_symbol_bank;
                disassembler_view_mode = live_view ? DisassemblerViewMode_Live : DisassemblerViewMode_PhysicalBank;
                if (!live_view)
                {
                    disassembler_physical_bank = goto_symbol_bank;
                    disassembler_physical_slot = goto_address_target >> 13;
                }
            }
        }

        prepare_drawable_lines();

        u8 pc_bank = emu_get_core()->GetMemory()->GetBank(pc);

        if (emu_debug_pc_changed && !symbol_request)
        {
            symbol_message[0] = 0;
            if (live_view)
            {
                float window_offset = ImGui::GetWindowHeight() / 2.0f;
                float offset = window_offset - (ImGui::GetTextLineHeightWithSpacing() - 2.0f);
                ImGui::SetScrollY((pc_pos * ImGui::GetTextLineHeightWithSpacing()) - offset);
            }
        }

        emu_debug_pc_changed = false;
        if (goto_request != GotoNone && goto_address_pos >= 0)
        {
            if (symbol_request)
            {
                selected_address = goto_address_target;
                selected_bank = goto_symbol_bank;
            }
            goto_back = (int)ImGui::GetScrollY();
            ImGui::SetScrollY((goto_address_pos * ImGui::GetTextLineHeightWithSpacing()) + 2);
        }

        goto_request = GotoNone;

        if (goto_back_requested)
        {
            goto_back_requested = false;
            ImGui::SetScrollY((float)goto_back);
        }

        ImGuiListClipper clipper;
        clipper.Begin((int)disassembler_lines.size(), ImGui::GetTextLineHeightWithSpacing());

        while (clipper.Step())
        {
            for (int item = clipper.DisplayStart; item < clipper.DisplayEnd; item++)
            {
                DisassemblerLine line = disassembler_lines[item];

                if (line.symbol)
                {
                    bool dim = line.is_auto_symbol && config_debug.dis_dim_auto_symbols;
                    ImGui::TextColored(dim ? dim_green : green, "%s:", line.symbol->text);
                    continue;
                }

                ImGui::PushID(item);

                bool is_selected = (selected_address == line.address) && (selected_bank == line.record->bank);
                bool is_pc = live_view && (line.address == pc) && (line.record->bank == pc_bank);

                if (ImGui::Selectable("", is_selected, ImGuiSelectableFlags_AllowDoubleClick))
                {
                    if (ImGui::IsMouseDoubleClicked(0) && line.record->jump)
                    {
                        request_goto_bank_address(line.jump_address, line.jump_bank);
                    }
                    else if (is_selected)
                    {
                        selected_address = -1;
                        selected_bank = -1;
                        new_breakpoint_buffer[0] = 0;
                    }
                    else
                    {
                        selected_address = line.address;
                        selected_bank = line.record->bank;
                    }
                }

                bool enable_bg_color = false;
                ImVec4 bg_color;

                if (is_selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
                else if (line.is_breakpoint && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    bg_color = dark_red;
                }
                else if (is_pc && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    bg_color = dark_yellow;
                }
                else if (line.record->subroutine && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    if (config_emulator.theme == config_Theme_Light)
                        bg_color = ImGui::GetStyle().Colors[ImGuiCol_Header];
                    else
                        bg_color = dark_gray;
                }

                if (enable_bg_color)
                {
                    ImVec2 p_min = ImGui::GetItemRectMin();
                    ImVec2 p_max = ImGui::GetItemRectMax();
                    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ImGui::GetColorU32(bg_color));
                }

                bool show_effective = config_debug.dis_effective_addresses == 2 ||
                    (config_debug.dis_effective_addresses == 1 && is_pc);
                EffectiveAddress effective = {};
                if (show_effective)
                    effective = resolve_effective_address(&line);

                draw_context_menu(&line, show_effective ? &effective : NULL);

                ImVec4 color_segment = line.is_breakpoint ? red : magenta;
                ImVec4 color_bank = line.is_breakpoint ? red : violet;
                ImVec4 color_addr = line.is_breakpoint ? red : cyan;
                ImVec4 color_mem = line.is_breakpoint ? red : (config_emulator.theme == config_Theme_Light ? gray : mid_gray);

                if (config_debug.dis_show_segment)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(color_segment, "%s", line.record->segment);
                }

                if (config_debug.dis_show_bank)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(color_bank, "%02X", line.record->bank);
                }

                ImGui::SameLine();
                ImGui::TextColored(color_addr, "%04X", line.address);

                ImGui::SameLine();
                if (is_pc)
                {
                    ImGui::TextColored(yellow, " ->");
                }
                else
                {
                    ImGui::TextColored(yellow, "   ");
                }

                ImGui::SameLine();
                draw_instruction_name(&line, is_pc);

                bool hovered = ImGui::IsItemHovered();
                if (config_debug.dis_show_mem || effective.valid)
                {
                    int padding = MAX(0, 28 - line.name_real_length);
                    ImGui::SameLine();
                    if (config_debug.dis_show_mem)
                    {
                        int width = effective.valid ? 12 : 0;
                        ImGui::TextColored(color_mem, "%*s;%-*s", padding, "", width, line.record->bytes);
                        padding = 0;
                    }

                    if (effective.valid)
                    {
                        ImVec4 color_value = line.is_breakpoint ? red : orange;
                        if (config_debug.dis_show_mem)
                            ImGui::SameLine();
                        ImGui::BeginGroup();
                        ImGui::TextColored(color_mem, "%*s; ", padding, "");
                        ImGui::SameLine(0, 0);
                        ImGui::TextColored(color_addr, "$%04X", effective.address);
                        if (!effective.jump)
                        {
                            ImGui::SameLine(0, 0);
                            if (effective.value >= 0)
                                ImGui::TextColored(color_value, " ($%02X)", effective.value);
                            else
                                ImGui::TextColored(color_mem, " (--)");
                        }
                        ImGui::EndGroup();
                        hovered |= ImGui::IsItemHovered();
                    }
                }

                if (hovered)
                {
                    if (!show_effective)
                        effective = resolve_effective_address(&line);
                    if (line.tooltip_name[0] || effective.valid)
                        draw_disassembler_tooltip(&line, effective);
                }

                bool is_ret = is_return_instruction(line.record->opcodes[0]);
                if (is_ret)
                {
                    ImVec4 separator_color;
                    if (config_emulator.theme == config_Theme_Light)
                        separator_color = ImGui::GetStyle().Colors[ImGuiCol_Separator];
                    else
                        separator_color = dark_green;
                    ImDrawList* draw_list = ImGui::GetWindowDrawList();
                    float y = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y * 0.5f;
                    draw_list->AddLineH(draw_list->GetClipRectMin().x, draw_list->GetClipRectMax().x,
                        y, ImGui::GetColorU32(separator_color), ImGui::GetStyle().SeparatorSize);
                }

                ImGui::PopID();
            }
        }
    }

    ImGui::EndChild();

    ImGui::PopStyleColor();
    ImGui::PopFont();
}

static void draw_context_menu(DisassemblerLine* line, const EffectiveAddress* effective)
{
    ImGui::PopFont();
    if (ImGui::BeginPopupContextItem())
    {
        selected_address = line->address;
        selected_bank = line->record->bank;

        if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
            ImGui::BeginDisabled();

        if (ImGui::Selectable("Run To Cursor"))
        {
            gui_debug_runtocursor();
        }

        if (ImGui::Selectable("Add Bookmark..."))
        {
            gui_debug_add_bookmark();
        }

        if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
            ImGui::EndDisabled();

        static EffectiveAddress target;
        if (ImGui::IsWindowAppearing())
            target = effective ? *effective : resolve_effective_address(line);

        if (target.valid && !target.jump)
        {
            ImGui::BeginDisabled(target.editor < 0 || !target_mapping_matches(target));
            if (ImGui::Selectable("Show in Memory Editor"))
            {
                symbol_message[0] = 0;
                gui_debug_memory_goto(target.editor, target.editor_address);
            }
            ImGui::EndDisabled();
        }

        if (ImGui::Selectable("Add Symbol..."))
        {
            gui_debug_add_symbol();
        }

        if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
            ImGui::BeginDisabled();

        if (ImGui::Selectable("Toggle Breakpoint"))
        {
            gui_debug_toggle_breakpoint();
        }

        if (disassembler_view_mode == DisassemblerViewMode_PhysicalBank)
            ImGui::EndDisabled();

        ImGui::EndPopup();
    }
    ImGui::PushFont(gui_default_font);
}

static void add_cdrom_symbols()
{
    for (int i = 0; i < k_cdrom_bios_symbol_count; i++)
    {
        u16 address = k_cdrom_bios_symbols[i].address;
        u8 bank = 0;

        DebugSymbol* existing = dynamic_symbols[bank][address];
        if (IsValidPointer(existing))
            continue;

        DebugSymbol* new_symbol = new DebugSymbol;
        new_symbol->address = address;
        new_symbol->bank = bank;
        snprintf(new_symbol->text, 64, "%s", k_cdrom_bios_symbols[i].label);

        dynamic_symbols[bank][address] = new_symbol;

        SymbolEntry entry;
        entry.symbol = new_symbol;
        entry.is_manual = false;
        entry.bank = bank;
        dynamic_symbol_list.push_back(entry);
    }

    symbols_dirty = true;
}

static void add_symbol(const char* line)
{
    if (!IsValidPointer(fixed_symbols) || !IsValidPointer(dynamic_symbols))
        return;

    Debug("Loading symbol %s", line);

    DebugSymbol s;
    std::string str(line);

    // Clean up the string
    str.erase(std::remove(str.begin(), str.end(), '\r'), str.end());
    str.erase(std::remove(str.begin(), str.end(), '\n'), str.end());
    std::replace(str.begin(), str.end(), '\t', ' ');

    // Trim leading/trailing whitespace
    size_t first = str.find_first_not_of(' ');
    if (std::string::npos == first)
        str = "";
    else
    {
        size_t last = str.find_last_not_of(' ');
        str = str.substr(first, (last - first + 1));
    }

    // Remove comments
    std::size_t comment = str.find(";");
    if (comment != std::string::npos)
        str = str.substr(0, comment);

    // Tokenize the string
    std::vector<std::string> tokens;
    std::istringstream iss(str);
    std::string token;
    while (iss >> token) {
        tokens.push_back(token);
    }

    // Need at least 2 tokens (bank/address and symbol) for valid format
    if (tokens.size() >= 2)
    {
        std::string bank_str = "0";
        std::string addr_str;
        std::string symbol;

        // Handle different formats
        if (tokens.size() >= 4 && tokens[2].find(':') != std::string::npos) {
            // PCEAS new format: <bank:address> <size> <filenumber:linenumber:columnnumber> <symbolname>
            std::string addr_part = tokens[0];
            symbol = tokens[3];

            std::size_t separator = addr_part.find(":");
            if (separator != std::string::npos) {
                bank_str = addr_part.substr(0, separator);
                addr_str = addr_part.substr(separator + 1);
            } else {
                addr_str = addr_part;
            }
        }
        else if (tokens[0].find(':') != std::string::npos) {
            // WLA format: <bank:address> <symbolname>
            std::string addr_part = tokens[0];
            std::size_t separator = addr_part.find(":");

            bank_str = addr_part.substr(0, separator);
            addr_str = addr_part.substr(separator + 1);
            symbol = tokens[1];
        }
        else if (tokens.size() >= 3 && tokens[0].length() <= 2) {
            // PCEAS old format: <bank> <address> <symbolname>
            bank_str = tokens[0];
            addr_str = tokens[1];
            symbol = tokens[2];
        }
        else
        {
            // VASM format: <address> <symbolname>
            addr_str = tokens[0];
            symbol = tokens[1];
        }

        // Parse the bank and address values
        u16 bank_value = 0;
        if (parse_hex_string(bank_str.c_str(), bank_str.length(), &bank_value))
        {
            u16 address_value = 0;
            if (parse_hex_string(addr_str.c_str(), addr_str.length(), &address_value))
            {
                if (bank_value >= k_symbol_bank_count)
                    return;

                s.bank = bank_value;
                s.address = address_value;
                snprintf(s.text, 64, "%s", symbol.c_str());

                // Store the symbol
                DebugSymbol* existing = fixed_symbols[s.bank][s.address];
                if (IsValidPointer(existing))
                {
                    for (size_t i = 0; i < fixed_symbol_list.size(); i++)
                    {
                        if (fixed_symbol_list[i].symbol == existing)
                        {
                            fixed_symbol_list.erase(fixed_symbol_list.begin() + i);
                            break;
                        }
                    }
                    SafeDelete(fixed_symbols[s.bank][s.address]);
                }

                DebugSymbol* new_symbol = new DebugSymbol;
                new_symbol->address = s.address;
                new_symbol->bank = s.bank;
                snprintf(new_symbol->text, 64, "%s", s.text);

                fixed_symbols[s.bank][s.address] = new_symbol;

                SymbolEntry entry;
                entry.symbol = new_symbol;
                entry.is_manual = true;
                entry.bank = s.bank;
                fixed_symbol_list.push_back(entry);
                symbols_dirty = true;
            }
        }
    }
}

static void add_symbol_definition(const char* line, bool pceas_format)
{
    std::istringstream stream(line);
    std::string value_text;
    std::string name;

    if (!(stream >> value_text))
        return;

    if (value_text.find_first_not_of('-') == std::string::npos)
    {
        if (!(stream >> value_text >> name))
            return;
    }
    else if (!(stream >> name))
        return;

    if (pceas_format)
    {
        // PCEAS writes these reserved built-ins alongside user definitions.
        static const char* k_pceas_reserved_definitions[] = {
            "MAGICKIT", "DEVELO", "CDROM", "USING_NEWPROC",
            "_bss_end", "_bank_base", "_nb_bank", "_call_bank"
        };

        size_t reserved_count = sizeof(k_pceas_reserved_definitions) / sizeof(k_pceas_reserved_definitions[0]);

        for (size_t i = 0; i < reserved_count; i++)
        {
            if (strcmp(name.c_str(), k_pceas_reserved_definitions[i]) == 0)
                return;
        }
    }

    u32 value = 0;
    if (!parse_hex_string(value_text.c_str(), value_text.length(), &value))
        return;

    for (size_t i = 0; i < fixed_symbol_definitions.size(); i++)
    {
        if (strcmp(fixed_symbol_definitions[i].name, name.c_str()) == 0)
        {
            fixed_symbol_definitions[i].value = value;
            return;
        }
    }

    add_assembler_definition(fixed_symbol_definitions, name.c_str(), value);
}

static bool breakpoint_type_supports_execute(int type)
{
    return type == HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS ||
        type == HuC6280::HuC6280_BREAKPOINT_TYPE_ROM ||
        type == HuC6280::HuC6280_BREAKPOINT_TYPE_CARD_RAM ||
        type == HuC6280::HuC6280_BREAKPOINT_TYPE_CDROM_RAM;
}

static void add_breakpoint(int type)
{
    bool read = new_breakpoint_read;
    bool write = new_breakpoint_write;
    bool execute = new_breakpoint_execute;

    if (!breakpoint_type_supports_execute(type))
    {
        if (!read && !write)
            return;
        execute = false;
    }
    else if (type == HuC6280::HuC6280_BREAKPOINT_TYPE_ROM)
    {
        if (!read && !execute)
            return;
        write = false;
    }

    if (emu_get_core()->GetHuC6280()->AddBreakpoint(type, new_breakpoint_buffer, read, write, execute))
        new_breakpoint_buffer[0] = 0;
}

static void save_disassembler_view_for_back(void)
{
    goto_back_view_mode = disassembler_view_mode;
    goto_back_physical_bank = disassembler_physical_bank;
    goto_back_physical_slot = disassembler_physical_slot;
}

static void request_goto_position(u16 address)
{
    symbol_message[0] = 0;
    goto_request = GotoAddress;
    goto_address_target = address;
}

static void request_goto_live_address(u16 address)
{
    save_disassembler_view_for_back();
    disassembler_view_mode = DisassemblerViewMode_Live;
    selected_address = -1;
    selected_bank = -1;
    request_goto_position(address);
}

static void request_goto_physical_address(u16 address, u8 bank)
{
    save_disassembler_view_for_back();
    disassembler_view_mode = DisassemblerViewMode_PhysicalBank;
    disassembler_physical_bank = bank;
    disassembler_physical_slot = address >> 13;
    selected_address = -1;
    selected_bank = -1;
    request_goto_position(address);

    GG_Disassembler_Record* record = emu_get_core()->GetMemory()->GetDisassemblerRecord(address, bank);
    if (!IsValidPointer(record) || record->name[0] == 0)
    {
        char message[96];
        snprintf(message, sizeof(message),
            "No decoded code at bank %02X, address $%04X", bank, address);
        gui_notify(gui_NotificationWarning, NULL, message);
    }
}

static void request_goto_bank_address(u16 address, u8 bank)
{
    if (emu_get_core()->GetMemory()->GetBank(address) == bank)
        request_goto_live_address(address);
    else
        request_goto_physical_address(address, bank);
}

void gui_debug_goto_address(u16 address, u8 bank)
{
    request_goto_bank_address(address, bank);
}

static bool is_return_instruction(u8 opcode)
{
    switch (opcode)
    {
        case 0x60: // RTS
        case 0x40: // RTI
            return true;
        default:
            return false;
    }
}

static bool target_mapping_matches(const EffectiveAddress& target)
{
    return target.editor == MEMORY_EDITOR_PHYSICAL ||
        emu_get_core()->GetMemory()->GetBank(target.address) == target.bank;
}

static EffectiveAddress resolve_effective_address(const DisassemblerLine* line)
{
    EffectiveAddress result = {};
    const GG_Disassembler_Record* record = line->record;
    u8 opcode = record->opcodes[0];
    GG_OPCode_Type type = k_huc6280_opcode_names[opcode].type;
    bool bit_branch = type == GG_OPCode_Type_1b_1b_Relative;
    bool tst_zp = type == GG_OPCode_Type_1b_1b;
    if (!bit_branch && !tst_zp && (!record->has_operand_address || record->jump))
        return result;
    if (record->size != k_huc6280_opcode_sizes[opcode])
        return result;

    bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
    Memory* memory = emu_get_core()->GetMemory();
    u8 value;
    for (int i = 0; i < record->size; i++)
    {
        u16 address = line->address + i;
        u8 bank = get_disassembler_line_view_bank(address, live_view);
        if (!memory->TryPeek(address, bank, &value) || value != record->opcodes[i])
            return result;
    }

    HuC6280::HuC6280_State* cpu = emu_get_core()->GetHuC6280()->GetState();
    bool zero_page = bit_branch || tst_zp || record->operand_is_zp;
    result.base = record->operand_address;
    if (zero_page)
        result.base = ZERO_PAGE_ADDR | record->opcodes[tst_zp ? 2 : 1];
    result.jump = opcode == 0x6C || opcode == 0x7C;
    switch (opcode)
    {
        case 0x01: case 0x21: case 0x41: case 0x61: case 0x81: case 0xA1: case 0xC1: case 0xE1:
        case 0x7C:
            result.indirect = true;
            result.index = 'X';
            break;
        case 0x11: case 0x31: case 0x51: case 0x71: case 0x91: case 0xB1: case 0xD1: case 0xF1:
            result.indirect = true;
            result.index = 'Y';
            break;
        case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
        case 0x6C:
            result.indirect = true;
            break;
        case 0x15: case 0x16: case 0x34: case 0x35: case 0x36: case 0x55: case 0x56: case 0x74:
        case 0x75: case 0x76: case 0x94: case 0x95: case 0xB4: case 0xB5: case 0xD5: case 0xD6:
        case 0xF5: case 0xF6: case 0xA3: case 0xB3:
        case 0x1D: case 0x1E: case 0x3C: case 0x3D: case 0x3E: case 0x5D: case 0x5E: case 0x7D:
        case 0x7E: case 0x9D: case 0x9E: case 0xBC: case 0xBD: case 0xDD: case 0xDE: case 0xFD:
        case 0xFE:
            result.index = 'X';
            break;
        case 0x96: case 0xB6:
        case 0x19: case 0x39: case 0x59: case 0x79: case 0x99: case 0xB9: case 0xBE: case 0xD9: case 0xF9:
            result.index = 'Y';
            break;
    }

    if (result.index)
        result.offset = result.index == 'X' ? cpu->X->GetValue() : cpu->Y->GetValue();

    u16 mask = zero_page ? (ZERO_PAGE_ADDR | 0xFF) : 0xFFFF;
    if (result.indirect)
    {
        result.pointer = (result.base + (result.index == 'X' ? result.offset : 0)) & mask;
        u16 next = (result.pointer + 1) & mask;
        u8 low, high;
        if (!memory->TryPeek(result.pointer, get_disassembler_line_view_bank(result.pointer, live_view), &low) ||
            !memory->TryPeek(next, get_disassembler_line_view_bank(next, live_view), &high))
            return result;

        result.base = (u16)(low | (high << 8));
        result.address = result.base + (result.index == 'Y' ? result.offset : 0);
    }
    else
        result.address = (result.base + result.offset) & mask;

    result.valid = true;
    result.bank = get_disassembler_line_view_bank(result.address, live_view);
    result.value = -1;
    result.editor = -1;
    if (!result.jump && memory->TryPeek(result.address, result.bank, &value))
    {
        result.value = value;
        result.editor = live_view ? MEMORY_EDITOR_LOGICAL : MEMORY_EDITOR_PHYSICAL;
        result.editor_address = live_view ? result.address : (result.bank << 13) | (result.address & 0x1FFF);
    }
    return result;
}


static void draw_disassembler_tooltip(DisassemblerLine* line, const EffectiveAddress& effective)
{
    ImGui::BeginTooltip();
    if (line->tooltip_name[0])
        TextColoredEx("%s%s%s = %s$%04X", line->tooltip_color, line->tooltip_name, c_white.c_str(),
            c_cyan.c_str(), line->tooltip_address);

    if (effective.valid)
    {
        if (effective.indirect)
            ImGui::Text("Pointer $%04X = $%04X", effective.pointer, effective.base);
        else if (effective.index && !line->tooltip_name[0])
            ImGui::Text("Base = $%04X", effective.base);
        if (effective.index)
            ImGui::Text("%c = $%02X", effective.index, effective.offset);

        if (!line->tooltip_name[0] || effective.indirect || effective.index ||
            effective.address != line->tooltip_address)
        {
            bool manual = false;
            const char* name = gui_debug_get_symbol_name(effective.bank, effective.address, &manual);
            const char* label = effective.jump ? "Destination" : "Address";
            ImGui::TextColored(cyan, "%s = %02X:$%04X", label, effective.bank, effective.address);
            if (name && (manual || config_debug.dis_show_auto_symbols))
            {
                ImGui::SameLine();
                ImGui::TextColored(green, "%s", name);
            }
        }
    }

    if (effective.valid && !effective.jump && effective.value < 0)
        ImGui::TextDisabled("Value unavailable");
    else if (effective.valid && effective.value >= 0)
    {
        u8 value = (u8)effective.value;
        ImGui::Separator();
        ImGui::TextColored(orange, "Hex: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "$%02X", value);
        ImGui::TextColored(orange, "Dec: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "%u (%d)", value, (s8)value);
        ImGui::TextColored(orange, "Bin: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, BYTE_TO_BINARY_PATTERN_SPACED, BYTE_TO_BINARY(value));
        ImGui::TextColored(orange, "Ascii: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "%c", (value >= 32 && value < 127) ? value : '.');
    }

    ImGui::EndTooltip();
}

static void set_disassembler_tooltip(DisassemblerLine* line, const char* color, const char* name, u16 address)
{
    snprintf(line->tooltip_name, sizeof(line->tooltip_name), "%s", name);
    line->tooltip_color = color;
    line->tooltip_address = address;
}

static bool replace_operand_in_string(GG_Disassembler_Record* record, std::string& instr, const char* replacement_text)
{
    if (record->operand_length <= 0)
        return false;

    if ((record->operand_offset < 0) || ((record->operand_offset + record->operand_length) > (int)instr.length()))
        return false;

    instr.replace(record->operand_offset, record->operand_length, replacement_text);
    return true;
}

static void add_assembler_definition(std::vector<AssemblerDefinition>& definitions, const char* name, u32 value)
{
    if (name == NULL)
        return;

    for (size_t i = 0; i < definitions.size(); i++)
    {
        if (strcmp(definitions[i].name, name) == 0)
        {
            if (definitions[i].value != value)
            {
                definitions[i].conflict = true;
                definitions[i].conflicting_value = value;
            }
            return;
        }
    }

    AssemblerDefinition definition;
    strncpy_fit(definition.name, name, sizeof(definition.name));
    definition.value = value;
    definition.conflicting_value = 0;
    definition.conflict = false;
    definitions.push_back(definition);
}

static void add_assembler_label_definition(std::vector<AssemblerDefinition>& definitions, const char* label, u16 address)
{
    if (label == NULL)
        return;

    char name[64];
    snprintf(name, sizeof(name), "%s_%04X", label, address);
    add_assembler_definition(definitions, name, address);
}

static bool symbol_label_is_exported(const char* name, u16 address, u8 bank)
{
    if (name == NULL)
        return false;

    for (size_t i = 0; i < disassembler_lines.size(); i++)
    {
        DisassemblerLine& line = disassembler_lines[i];
        if (line.symbol && line.address == address && line.symbol->bank == bank && strcmp(line.symbol->text, name) == 0)
            return true;
    }

    return false;
}

static bool format_auto_symbol_context(const char* symbol, u8 bank, u16 address,
    char* output, int output_size)
{
    if (symbol == NULL || output == NULL || output_size <= 0)
        return false;

    size_t length = strlen(symbol);
    if (length < 8 || symbol[length - 8] != '_' || symbol[length - 5] != '_')
        return false;

    u16 symbol_bank = 0;
    u16 symbol_address = 0;
    if (!parse_hex_string(symbol + length - 7, 2, &symbol_bank) ||
        !parse_hex_string(symbol + length - 4, 4, &symbol_address))
        return false;

    snprintf(output, output_size, "%.*s%02X_%04X",
        (int)(length - 7), symbol, bank, address);
    return true;
}

bool gui_debug_get_auto_symbol(u8 bank, u16 address, bool subroutine,
    char* output, int output_size)
{
    if (output == NULL || output_size <= 0)
        return false;

    output[0] = 0;
    bool generated_dynamic_symbol = false;
    if (IsValidPointer(dynamic_symbols) && IsValidPointer(dynamic_symbols[bank]))
    {
        DebugSymbol* dynamic_symbol = dynamic_symbols[bank][address];
        if (IsValidPointer(dynamic_symbol))
        {
            generated_dynamic_symbol = format_auto_symbol_context(dynamic_symbol->text,
                bank, address, output, output_size);
            if (!generated_dynamic_symbol)
            {
                snprintf(output, output_size, "%s", dynamic_symbol->text);
                return output[0] != 0;
            }
        }
    }

    GG_Disassembler_Record* target = emu_get_core()->GetMemory()->GetDisassemblerRecord(
        address, bank);
    if (IsValidPointer(target) && target->auto_symbol[0] != 0)
    {
        if (!format_auto_symbol_context(target->auto_symbol, bank, address,
            output, output_size))
        {
            snprintf(output, output_size, "%s", target->auto_symbol);
        }
        return output[0] != 0;
    }

    if (generated_dynamic_symbol)
        return true;

    snprintf(output, output_size, subroutine ? "SUB_%02X_%04X" : "TAG_%02X_%04X",
        bank, address);

    return output[0] != 0;
}

static void write_assembler_definitions(FILE* file, const std::vector<AssemblerDefinition>& definitions)
{
    for (size_t i = 0; i < definitions.size(); i++)
    {
        if (definitions[i].value <= 0xFFFF)
            fprintf(file, "%s = $%04X\n", definitions[i].name, definitions[i].value);
        else
            fprintf(file, "%s = $%08X\n", definitions[i].name, definitions[i].value);

        if (definitions[i].conflict)
        {
            if (definitions[i].conflicting_value <= 0xFFFF)
                fprintf(file, "; WARNING: %s also resolves to $%04X; first value retained\n",
                    definitions[i].name, definitions[i].conflicting_value);
            else
                fprintf(file, "; WARNING: %s also resolves to $%08X; first value retained\n",
                    definitions[i].name, definitions[i].conflicting_value);
        }
    }

    if (!definitions.empty())
        fprintf(file, "\n");
}

static bool get_record_operand(GG_Disassembler_Record* record, u16* out_address, bool* out_is_zp)
{
    if (record->jump)
    {
        *out_address = record->jump_address;
        *out_is_zp = false;
        return true;
    }
    else if (record->has_operand_address)
    {
        *out_address = record->operand_address;
        *out_is_zp = record->operand_is_zp;
        return true;
    }
    return false;
}

static bool get_line_operand(DisassemblerLine* line, u16* out_address, bool* out_is_zp)
{
    if (line->record->jump)
    {
        *out_address = line->jump_address;
        *out_is_zp = false;
        return true;
    }
    return get_record_operand(line->record, out_address, out_is_zp);
}

static bool resolve_symbol_with_context(GG_Disassembler_Record* record, std::string& instr,
    const char* color, const char* original_color, u16 lookup_address, bool is_zp,
    u8 bank, const char** out_name, u16* out_address)
{
    u16 bank_address = is_zp ? (0x2000 | lookup_address) : lookup_address;
    DebugSymbol* symbol = fixed_symbols[bank][bank_address];

    if (IsValidPointer(symbol))
    {
        std::string replacement = std::string(color) + symbol->text + original_color;
        if (replace_operand_in_string(record, instr, replacement.c_str()))
        {
            if (out_name) *out_name = symbol->text;
            if (out_address) *out_address = lookup_address;
            return true;
        }
    }

    return false;
}

static bool resolve_line_symbol(DisassemblerLine* line, std::string& instr,
    const char* color, const char* original_color, const char** out_name, u16* out_address)
{
    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_line_operand(line, &lookup_address, &is_zp))
        return false;

    u8 bank = line->record->jump ? line->jump_bank : line->operand_bank;

    return resolve_symbol_with_context(line->record, instr, color, original_color,
        lookup_address, is_zp, bank, out_name, out_address);
}

static bool resolve_label_with_context(GG_Disassembler_Record* record, std::string& instr,
    const char* color, const char* original_color, u16 lookup_address, bool is_zp,
    u8 operand_bank, const char** out_name, u16* out_address)
{
    u16 label_lookup = is_zp ? (0x2000 | lookup_address) : lookup_address;
    u16 hardware_offset = label_lookup & 0xE000;

    if (record->jump || !record->has_operand_address || operand_bank != 0xFF)
    {
        hardware_offset = 0x0000;
        for (int i = 0; i < 8; i++)
        {
            if (emu_get_core()->GetMemory()->GetMpr(i) == 0xFF)
            {
                hardware_offset = i * 0x2000;
                break;
            }
        }
    }

    const stDebugLabel* labels = k_debug_labels;
    int label_count = k_debug_label_count;
    u16 offset = label_lookup - hardware_offset;

    if (emu_get_core()->GetMedia()->IsLaserActive() && ((offset >= 0x18C0 && offset <= 0x18C3) || (offset >= 0x1920 && offset <= 0x195F)))
    {
        labels = k_debug_laseractive_labels;
        label_count = k_debug_laseractive_label_count;
    }

    for (int i = 0; i < label_count; i++)
    {
        if (labels[i].address + hardware_offset == label_lookup)
        {
            char label_address[5];
            snprintf(label_address, 5, "%04X", lookup_address);
            std::string replacement = std::string(color) + labels[i].label + "_" + label_address + original_color;

            if (replace_operand_in_string(record, instr, replacement.c_str()))
            {
                if (out_name) *out_name = labels[i].label;
                if (out_address) *out_address = lookup_address;
                return true;
            }
        }
    }

    return false;
}

static bool resolve_line_label(DisassemblerLine* line, std::string& instr,
    const char* color, const char* original_color, const char** out_name, u16* out_address)
{
    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_line_operand(line, &lookup_address, &is_zp))
        return false;

    return resolve_label_with_context(line->record, instr, color, original_color,
        lookup_address, is_zp, line->operand_bank, out_name, out_address);
}

static void replace_symbols(DisassemblerLine* line, const char* jump_color, const char* operand_color, const char* auto_color, const char* original_color)
{
    std::string instr = line->name_context;
    const char* color = line->record->jump ? jump_color : operand_color;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (resolve_line_symbol(line, instr, color, original_color, &resolved_name, &resolved_address))
    {
        snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
        set_disassembler_tooltip(line, color, resolved_name, resolved_address);
        return;
    }

    if (!config_debug.dis_show_auto_symbols)
        return;

    if (!line->record->jump)
        return;

    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_line_operand(line, &lookup_address, &is_zp))
        return;

    char auto_symbol_text[64];
    if (gui_debug_get_auto_symbol(line->jump_bank, lookup_address,
        line->record->subroutine, auto_symbol_text, sizeof(auto_symbol_text)))
    {
        std::string replacement = std::string(auto_color) + auto_symbol_text + original_color;
        if (replace_operand_in_string(line->record, instr, replacement.c_str()))
        {
            snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
            set_disassembler_tooltip(line, auto_color, auto_symbol_text, lookup_address);
        }
    }
}

static bool collect_assembler_symbol_definition(DisassemblerLine* line,
    std::vector<AssemblerDefinition>& definitions, bool check_exported_label)
{
    std::string instr = line->name_context;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (resolve_line_symbol(line, instr, "", "", &resolved_name, &resolved_address))
    {
        u8 bank = line->record->jump ? line->jump_bank : line->operand_bank;
        u16 definition_address = line->record->operand_is_zp ? (0x2000 | resolved_address) : resolved_address;

        if (!check_exported_label ||
            !symbol_label_is_exported(resolved_name, definition_address, bank))
            add_assembler_definition(definitions, resolved_name, definition_address);
        return true;
    }

    if (!config_debug.dis_show_auto_symbols)
        return false;

    if (!line->record->jump)
        return false;

    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_line_operand(line, &lookup_address, &is_zp))
        return false;

    char auto_symbol_text[64];
    if (gui_debug_get_auto_symbol(line->jump_bank, lookup_address,
        line->record->subroutine, auto_symbol_text, sizeof(auto_symbol_text)))
    {
        if (replace_operand_in_string(line->record, instr, auto_symbol_text))
        {
            if (!check_exported_label ||
                !symbol_label_is_exported(auto_symbol_text, lookup_address, line->jump_bank))
                add_assembler_definition(definitions, auto_symbol_text, lookup_address);
            return true;
        }
    }

    return false;
}

static bool collect_assembler_label_definition(DisassemblerLine* line, std::vector<AssemblerDefinition>& definitions)
{
    std::string instr = line->name_context;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (resolve_line_label(line, instr, "", "", &resolved_name, &resolved_address))
    {
        add_assembler_label_definition(definitions, resolved_name, resolved_address);
        return true;
    }

    return false;
}

static bool replace_labels(DisassemblerLine* line, const char* color, const char* original_color)
{
    std::string instr = line->name_context;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (resolve_line_label(line, instr, color, original_color, &resolved_name, &resolved_address))
    {
        snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
        if (!line->tooltip_name[0])
            set_disassembler_tooltip(line, color, resolved_name, resolved_address);
        return true;
    }

    return false;
}

static void draw_instruction_name(DisassemblerLine* line, bool is_pc)
{
    const char* name_color;
    const char* operands_color;
    const char* symbol_color;
    const char* label_color;
    const char* extra_color;

    if (is_pc)
    {
        name_color = c_yellow;
        operands_color = c_yellow;
        symbol_color = c_yellow;
        label_color = c_yellow;
        extra_color = c_yellow;
    }
    else if (line->is_breakpoint)
    {
        name_color = c_red;
        operands_color = c_red;
        symbol_color = c_red;
        label_color = c_red;
        extra_color = c_red;
    }
    else
    {
        name_color = c_white;
        operands_color = c_brown;
        symbol_color = c_green;
        label_color = c_orange;
        extra_color = c_blue;
    }

    if (config_debug.dis_replace_symbols)
    {
        const char* auto_symbol_color = config_debug.dis_dim_auto_symbols ? c_dim_green : symbol_color;
        replace_symbols(line, symbol_color, label_color, auto_symbol_color, operands_color);
    }

    if (config_debug.dis_replace_labels)
    {
        replace_labels(line, label_color, operands_color);
    }

    std::string instr = line->name_enhanced;
    size_t pos = instr.find("{n}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, name_color);
    pos = instr.find("{e}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, extra_color);
    pos = instr.find("{o}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, operands_color);

    ImGui::BeginGroup();
    line->name_real_length = TextColoredEx("%s%s", name_color, instr.c_str());
    ImGui::EndGroup();
}

static void disassembler_menu(void)
{
    ImGui::BeginMenuBar();

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("Save All Disassembled Code As..."))
        {
            gui_file_dialog_save_disassembler(true);
        }

        if (ImGui::MenuItem("Save Current View As..."))
        {
            gui_file_dialog_save_disassembler(false);
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Opcodes", NULL, &config_debug.dis_show_mem);
        ImGui::MenuItem("Symbols", NULL, &config_debug.dis_show_symbols);
        ImGui::MenuItem("Segment", NULL, &config_debug.dis_show_segment);
        ImGui::MenuItem("Bank", NULL, &config_debug.dis_show_bank);

        if (ImGui::BeginMenu("Effective Addresses"))
        {
            ImGui::SetNextItemWidth(ImGui::CalcTextSize("Current Instruction").x + ImGui::GetFrameHeight() * 2);
            ImGui::Combo("##effective_addresses", &config_debug.dis_effective_addresses,
                "Off\0Current Instruction\0All Instructions\0\0");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Uses current registers and memory for every instruction.\n"
                    "Earlier instructions in the listing are not simulated.");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("Syntax"))
        {
            static const char* syntax_names[GG_Disassembler_Syntax_Count] = { GG_TITLE, "PCEAS", "WLA-DX" };

            for (int i = 0; i < GG_Disassembler_Syntax_Count; i++)
            {
                if (ImGui::MenuItem(syntax_names[i], NULL, config_debug.dis_syntax == i))
                {
                    config_debug.dis_syntax = i;
                    emu_set_disassembler_syntax(i);
                }
            }

            ImGui::Separator();
            ImGui::TextDisabled("Reload media to apply");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("Decode Ahead"))
        {
            ImGui::PushItemWidth(200.0f);
            ImGui::SliderInt("##lookahead", &config_debug.dis_look_ahead_count, 0, 100, "%d instructions");
            ImGui::PopItemWidth();
            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Go"))
    {
        if (ImGui::MenuItem("Back", config_hotkeys[config_HotkeyIndex_DebugGoBack].str))
        {
            gui_debug_go_back();
        }

        if (ImGui::MenuItem("Go To PC"))
        {
            HuC6280* processor = emu_get_core()->GetHuC6280();
            HuC6280::HuC6280_State* proc_state = processor->GetState();
            u16 pc = proc_state->PC->GetValue();
            request_goto_live_address(pc);
        }

        if (ImGui::BeginMenu("Go To Address..."))
        {
            bool go = false;
            ImGui::PushItemWidth(45);
            if (ImGui::InputTextWithHint("##goto_address", "XXXX", goto_address, IM_ARRAYSIZE(goto_address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                go = true;

            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("Go!", ImVec2(40, 0)))
                go = true;

            if (go)
            {
                u16 address_value = 0;
                if (parse_hex_string(goto_address, strlen(goto_address), &address_value))
                {
                    request_goto_live_address(address_value);
                }
                goto_address[0] = 0;
            }

            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }


    if (ImGui::BeginMenu("Run"))
    {
        if (ImGui::MenuItem("Start", config_hotkeys[config_HotkeyIndex_DebugContinue].str))
        {
            emu_debug_continue();
        }

        if (ImGui::MenuItem("Stop", config_hotkeys[config_HotkeyIndex_DebugBreak].str))
        {
            emu_debug_break();
        }

        if (ImGui::MenuItem("Step Over", config_hotkeys[config_HotkeyIndex_DebugStepOver].str))
        {
            emu_debug_step_over();
        }

        if (ImGui::MenuItem("Step Into", config_hotkeys[config_HotkeyIndex_DebugStepInto].str))
        {
            emu_debug_step_into();
        }

        if (ImGui::MenuItem("Step Out", config_hotkeys[config_HotkeyIndex_DebugStepOut].str))
        {
            emu_debug_step_out();
        }

        if (ImGui::MenuItem("Step Frame", config_hotkeys[config_HotkeyIndex_DebugStepFrame].str))
        {
            emu_debug_step_frame();
            gui_debug_memory_step_frame();
        }

        bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
        if (ImGui::MenuItem("Run to Cursor", config_hotkeys[config_HotkeyIndex_DebugRunToCursor].str, false, live_view))
        {
            gui_debug_runtocursor();
        }

        if (ImGui::MenuItem("Reset", config_hotkeys[config_HotkeyIndex_Reset].str))
        {
            emu_reset();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("Run To Address..."))
        {
            bool go = false;
            ImGui::PushItemWidth(45);
            if (ImGui::InputTextWithHint("##runto_address", "XXXX", runto_address, IM_ARRAYSIZE(runto_address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                go = true;

            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("Run!", ImVec2(50, 0)))
                go = true;

            if (go)
            {
                u16 address_value = 0;
                if (parse_hex_string(runto_address, strlen(runto_address), &address_value))
                {
                    gui_debug_runto_address(address_value);
                }
                runto_address[0] = 0;
            }

            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Breakpoints"))
    {
        ImGui::MenuItem("Breakpoints Window", NULL, &config_debug.show_breakpoints);

        ImGui::Separator();

        bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
        if (ImGui::MenuItem("Toggle Selected Line", config_hotkeys[config_HotkeyIndex_DebugBreakpoint].str, false, live_view))
        {
            gui_debug_toggle_breakpoint();
        }

        ImGui::MenuItem("Break On IRQs", 0, &emu_debug_irq_breakpoints);

        ImGui::Separator();

        if (ImGui::BeginMenu("BRK #n"))
        {
            ImGui::MenuItem("Pause on BRK #n", NULL, &config_debug.pause_on_brk);

            ImGui::AlignTextToFramePadding();
            ImGui::Text("#n");
            ImGui::SameLine();
            u8 brk_value = (u8)(config_debug.pause_on_brk_value & 0xFF);
            u8 step = 1;
            u8 step_fast = 16;
            ImGui::PushItemWidth(80.0f);
            if (ImGui::InputScalar("##brk_value", ImGuiDataType_U8, &brk_value, &step, &step_fast, "%02X", ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                config_debug.pause_on_brk_value = brk_value;
            ImGui::PopItemWidth();

            ImGui::MenuItem("Trigger IRQ", NULL, &config_debug.pause_on_brk_trigger_irq);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("When disabled, matching BRK #n pauses and runs as NOP");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::MenuItem("Remove All"))
        {
            gui_debug_reset_breakpoints();
        }

        ImGui::MenuItem("Disable All", 0, &emu_debug_disable_breakpoints);

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Bookmarks"))
    {
        bool live_view = disassembler_view_mode == DisassemblerViewMode_Live;
        if (ImGui::MenuItem("Add Bookmark...", NULL, false, live_view))
        {
            gui_debug_add_bookmark();
        }

        if (ImGui::MenuItem("Remove All"))
        {
            bookmarks.clear();
        }

        if (bookmarks.size() > 0)
            ImGui::Separator();

        for (long unsigned int i = 0; i < bookmarks.size(); i++)
        {
            char label[80];
            snprintf(label, 80, "$%04X: %s", bookmarks[i].address, bookmarks[i].name);
            if (ImGui::MenuItem(label))
            {
                request_goto_live_address(bookmarks[i].address);
            }
        }

        ImGui::EndMenu();
    }

    bool open_symbols = false;

    if (ImGui::BeginMenu("Symbols"))
    {
        ImGui::MenuItem("Symbols Window", NULL, &config_debug.show_symbols);

        ImGui::Separator();
        ImGui::MenuItem("Hardware Labels", NULL, &config_debug.dis_replace_labels);

        ImGui::MenuItem("Automatic Symbols", NULL, &config_debug.dis_show_auto_symbols);
        if (!config_debug.dis_show_auto_symbols) ImGui::BeginDisabled();
        ImGui::MenuItem("Dim Automatic Symbols", NULL, &config_debug.dis_dim_auto_symbols);
        if (!config_debug.dis_show_auto_symbols) ImGui::EndDisabled();
        ImGui::MenuItem("Replace Address With Symbol", NULL, &config_debug.dis_replace_symbols);

        ImGui::Separator();

        if (ImGui::MenuItem("Add Symbol..."))
        {
            gui_debug_add_symbol();
        }

        if (ImGui::MenuItem("Load Symbols..."))
        {
            open_symbols = true;
        }

        if (ImGui::MenuItem("Clear Symbols"))
        {
            gui_debug_reset_symbols();
        }

        ImGui::EndMenu();
    }

    if (open_symbols)
        gui_file_dialog_load_symbols();

    ImGui::EndMenuBar();
}

static void add_bookmark_popup(void)
{
    if (add_bookmark_open)
    {
        ImGui::OpenPopup("Add Bookmark");
        add_bookmark_open = false;
    }

    gui_center_next_window();

    if (ImGui::BeginPopupModal("Add Bookmark", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        static char address_bookmark[5] = "";
        static char name_bookmark[32] = "";
        static bool bookmark_modified = false;
        u16 bookmark_address = (u16)selected_address;

        if (!bookmark_modified && selected_address >= 0)
            snprintf(address_bookmark, 5, "%04X", bookmark_address);

        ImGui::Text("Name:");
        ImGui::PushItemWidth(200);ImGui::SetItemDefaultFocus();
        ImGui::InputText("##name", name_bookmark, IM_ARRAYSIZE(name_bookmark));

        ImGui::Text("Address:");
        ImGui::PushItemWidth(50);
        if (ImGui::InputTextWithHint("##bookaddr", "XXXX", address_bookmark, IM_ARRAYSIZE(address_bookmark), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
        {
            bookmark_modified = true;
        }

        ImGui::Separator();

        if (ImGui::Button("OK", ImVec2(90, 0)))
        {
            u16 bookmark_address = 0;
            if (parse_hex_string(address_bookmark, strlen(address_bookmark), &bookmark_address))
            {
                if (strlen(name_bookmark) == 0)
                {
                    Memory* memory = emu_get_core()->GetMemory();
                    GG_Disassembler_Record* record = memory->GetDisassemblerRecord(bookmark_address);

                    if (IsValidPointer(record) && (record->name[0] != 0))
                    {
                        std::string instr = record->name;
                        size_t pos = instr.find("{}");
                        if (pos != std::string::npos)
                            instr.replace(pos, 2, "");
                        snprintf(name_bookmark, 32, "%s", instr.c_str());
                    }
                    else
                    {
                        snprintf(name_bookmark, 32, "Bookmark_%04X", bookmark_address);
                    }
                }

                DisassemblerBookmark bookmark;
                bookmark.address = bookmark_address;
                snprintf(bookmark.name, 32, "%s", name_bookmark);
                bookmarks.push_back(bookmark);
                ImGui::CloseCurrentPopup();

                address_bookmark[0] = 0;
                name_bookmark[0] = 0;
                bookmark_modified = false;
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90, 0)))
        {
            address_bookmark[0] = 0;
            name_bookmark[0] = 0;
            bookmark_modified = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

static void add_symbol_popup(void)
{
    if (add_symbol_open)
    {
        ImGui::OpenPopup("Add Symbol");
        add_symbol_open = false;
    }

    gui_center_next_window();

    if (ImGui::BeginPopupModal("Add Symbol", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        static char address[8] = "";
        static char name[32] = "";
        static bool symbol_modified = false;

        if (!symbol_modified && selected_address >= 0 && selected_bank >= 0)
            snprintf(address, 8, "%02X:%04X", (u8)selected_bank, (u16)selected_address);

        ImGui::Text("Name:");
        ImGui::PushItemWidth(200);ImGui::SetItemDefaultFocus();
        ImGui::InputText("##symname", name, IM_ARRAYSIZE(name));

        ImGui::Text("Address:");
        ImGui::PushItemWidth(70);
        if (ImGui::InputTextWithHint("##symaddr", "XX:XXXX", address, IM_ARRAYSIZE(address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsUppercase))
        {
            symbol_modified = true;
        }

        ImGui::Separator();

        if (ImGui::Button("OK", ImVec2(90, 0)))
        {
            if (strlen(name) != 0 && strlen(address) != 0)
            {
                char symbol[128] = { };
                snprintf(symbol, 128, "%s %s", address, name);
                add_symbol(symbol);

                ImGui::CloseCurrentPopup();
                address[0] = 0;
                name[0] = 0;
                symbol_modified = false;
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90, 0)))
        {
            ImGui::CloseCurrentPopup();
            address[0] = 0;
            name[0] = 0;
            symbol_modified = false;
        }

        ImGui::EndPopup();
    }
}

void gui_debug_window_call_stack(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(140, 122), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(330, 240), ImGuiCond_FirstUseEver);

    ImGui::Begin("Call Stack", &config_debug.show_call_stack);

    GeargrafxCore* core = emu_get_core();
    Memory* memory = core->GetMemory();
    HuC6280* processor = core->GetHuC6280();
    std::stack<HuC6280::GG_CallStackEntry> temp_stack = *processor->GetDisassemblerCallStack();

    char symbol_text[64] = { };

    ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable;

    if (ImGui::BeginTable("call_stack", 3, flags))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Function", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableSetupColumn("Return", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableHeadersRow();

        ImGui::PushFont(gui_default_font);

        int row_index = 0;
        while (!temp_stack.empty())
        {
            ImGui::TableNextRow();

            HuC6280::GG_CallStackEntry entry = temp_stack.top();
            temp_stack.pop();

            symbol_text[0] = 0;

            GG_Disassembler_Record* record = memory->GetDisassemblerRecord(entry.dest, entry.bank);

            if (IsValidPointer(record) && (record->name[0] != 0))
            {
                DebugSymbol* symbol = fixed_symbols[entry.bank][entry.dest];

                if (!IsValidPointer(symbol))
                    symbol = dynamic_symbols[entry.bank][entry.dest];

                if (IsValidPointer(symbol))
                    snprintf(symbol_text, sizeof(symbol_text), "%s", symbol->text);
                else if (record->auto_symbol[0] != 0)
                    snprintf(symbol_text, sizeof(symbol_text), "%s", record->auto_symbol);
            }

            ImGui::TableNextColumn();
            char selectable_id[32];
            snprintf(selectable_id, sizeof(selectable_id), "##cs%d", row_index);
            if (ImGui::Selectable(selectable_id, false, ImGuiSelectableFlags_SpanAllColumns))
            {
                request_goto_bank_address(entry.dest, entry.bank);
            }

            ImGui::PopFont();
            if (ImGui::BeginPopupContextItem())
            {
                if (ImGui::Selectable("Add Breakpoint"))
                {
                    if (!emu_get_core()->GetHuC6280()->IsBreakpoint(HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS, entry.dest))
                        emu_get_core()->GetHuC6280()->AddBreakpoint(entry.dest);
                }

                ImGui::EndPopup();
            }
            ImGui::PushFont(gui_default_font);

            ImGui::SameLine(0, 0);
            ImGui::TextColored(cyan, "%04X", entry.dest);
            ImGui::SameLine();
            ImGui::TextColored(green, " %s", symbol_text);

            ImGui::TableNextColumn();
            ImGui::TextColored(cyan, "%04X", entry.src);

            ImGui::TableNextColumn();
            ImGui::TextColored(cyan, "%04X", entry.back);

            row_index++;
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "----- Bottom of Stack");
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "-----");
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "-----");

        ImGui::PopFont();

        ImGui::EndTable();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

static bool symbol_bank_available(u16 address, u8 bank)
{
    if (emu_is_empty())
        return false;
    u8 value;
    return emu_get_core()->GetMemory()->TryPeek(address, bank, &value);
}

static int peek_symbol_byte(u16 address, u16 origin, u8 bank)
{
    Memory* memory = emu_get_core()->GetMemory();
    if ((address >> 13) != (origin >> 13))
    {
        if (memory->GetBank(origin) != bank)
            return -1;
        bank = memory->GetBank(address);
    }
    u8 value;
    return memory->TryPeek(address, bank, &value) ? value : -1;
}

static bool resolve_symbol_address(u16 address, u8 bank, bool decode)
{
    if (!symbol_bank_available(address, bank))
        return false;

    Memory* memory = emu_get_core()->GetMemory();
    GG_Disassembler_Record* record = memory->GetDisassemblerRecord(address, bank);
    if (!decode && (!record || !record->size))
        return false;

    GG_Disassembler_Record preview = {};
    int available = 0;
    while (available < (int)sizeof(preview.opcodes) && address + available <= 0xFFFF)
    {
        int value = peek_symbol_byte((u16)(address + available), address, bank);
        if (value < 0)
            break;
        preview.opcodes[available++] = (u8)value;
        if (record && available == record->size && record->name[0] && record->name[0] != '?' &&
            memcmp(record->opcodes, preview.opcodes, available) == 0)
            return true;
    }
    if (!decode || available == 0)
        return false;

    preview.bank = bank;
    emu_get_core()->GetHuC6280()->PopulateDisassemblerRecord(&preview, preview.opcodes[0], address, true);
    if (preview.size <= 0 || preview.size > available || !preview.name[0])
        return false;

    GG_Disassembler_Record* stale[2 * sizeof(preview.opcodes)];
    int stale_count = 0;
    for (int i = 1 - (int)sizeof(preview.opcodes); i < preview.size; i++)
    {
        if (i == 0 || address + i < 0)
            continue;
        u16 start = (u16)(address + i);
        if ((start >> 13) != (address >> 13) && memory->GetBank(address) != bank)
            continue;
        GG_Disassembler_Record* other = memory->GetDisassemblerRecord(start,
            (start >> 13) == (address >> 13) ? bank : memory->GetBank(start));
        if (!other || other->size <= 0 || !other->name[0] || i + other->size <= 0)
            continue;
        if (other->size > (int)sizeof(other->opcodes))
            return false;

        bool current = other->name[0] != '?';
        for (int j = 0; current && j < other->size; j++)
        {
            int value = peek_symbol_byte((u16)(start + j), address, bank);
            if (value < 0)
                return false;
            if (value != other->opcodes[j])
            {
                current = false;
                break;
            }
        }
        if (current)
            return false;
        stale[stale_count++] = other;
    }

    record = memory->GetOrCreateDisassemblerRecord(address, bank);
    if (!record)
        return false;
    for (int i = 0; i < stale_count; i++)
    {
        stale[i]->size = 0;
        stale[i]->name[0] = 0;
        stale[i]->bytes[0] = 0;
    }
    preview.irq = record->irq;
    memcpy(preview.auto_symbol, record->auto_symbol, sizeof(preview.auto_symbol));
    *record = preview;
    return true;
}

static void show_missing_symbol(u16 address, u8 bank)
{
    if (!symbol_bank_available(address, bank))
        snprintf(symbol_message, sizeof(symbol_message), "Bank %02X is unavailable at $%04X.", bank, address);
    else
        snprintf(symbol_message, sizeof(symbol_message),
            "No instruction at %02X:$%04X. Double-click to decode while stopped or right-click to view memory.",
            bank, address);
}

static void request_symbol_address(u16 address, u8 bank, bool decode)
{
    config_debug.show_disassembler = true;
    reveal_disassembler = true;
    goto_back_requested = false;
    goto_address_target = address;
    goto_symbol_bank = bank;
    symbol_message[0] = 0;
    goto_request = decode ? GotoDecodeSymbol : GotoSymbol;

    if (!decode && !resolve_symbol_address(address, bank, false))
    {
        goto_request = GotoNone;
        emu_debug_pc_changed = false;
        show_missing_symbol(address, bank);
    }
}

static void draw_symbol_memory_action(u16 address, u8 bank)
{
    int editor = -1;
    int target = address;
    if (symbol_bank_available(address, bank))
    {
        if (emu_get_core()->GetMemory()->GetBank(address) == bank)
            editor = MEMORY_EDITOR_LOGICAL;
        else
        {
            editor = MEMORY_EDITOR_PHYSICAL;
            target = (bank << 13) | (address & 0x1FFF);
        }
    }
    ImGui::BeginDisabled(editor < 0);
    if (ImGui::Selectable("Show in Memory Editor"))
    {
        symbol_message[0] = 0;
        gui_debug_memory_goto(editor, target);
    }
    ImGui::EndDisabled();
    if (editor < 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("No matching memory editor for %02X:$%04X.", bank, address);
}

void gui_debug_window_symbols(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(340, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(356, 370), ImGuiCond_FirstUseEver);

    ImGui::Begin("Symbols", &config_debug.show_symbols);

    static char symbol_filter[64] = "";
    static std::vector<SymbolEntry> sorted_symbols;
    static int last_sort_column = -1;
    static int last_sort_direction = -1;

    bool prev_auto = show_auto_symbols;
    ImGui::Checkbox("Automatic Symbols", &show_auto_symbols);
    if (show_auto_symbols != prev_auto)
        symbols_dirty = true;
    ImGui::SameLine();
    ImGui::PushItemWidth(-1);
    if (ImGui::InputTextWithHint("##symbol_filter", "Filter...", symbol_filter, IM_ARRAYSIZE(symbol_filter)))
        symbols_dirty = true;
    ImGui::PopItemWidth();

    ImGui::Separator();

    ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable;

    if (ImGui::BeginTable("symbols_table", 4, flags))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Bank", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultSort, 44.0f);
        ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, 66.0f);
        ImGui::TableSetupColumn("Symbol", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, 44.0f);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsDirty || symbols_dirty)
            {
                sort_specs->SpecsDirty = false;
                symbols_dirty = true;
            }

            if (sort_specs->SpecsCount > 0)
            {
                last_sort_column = sort_specs->Specs[0].ColumnIndex;
                last_sort_direction = sort_specs->Specs[0].SortDirection;
            }
        }

        if (symbols_dirty)
        {
            symbols_dirty = false;
            sorted_symbols.clear();

            for (size_t i = 0; i < fixed_symbol_list.size(); i++)
            {
                SymbolEntry& e = fixed_symbol_list[i];

                if (symbol_filter[0] != 0)
                {
                    char addr_str[8];
                    snprintf(addr_str, sizeof(addr_str), "%04X", e.symbol->address);

                    char filter_upper[64];
                    char text_upper[64];
                    for (int j = 0; j < 63 && symbol_filter[j]; j++) { filter_upper[j] = toupper(symbol_filter[j]); filter_upper[j + 1] = 0; }
                    for (int j = 0; j < 63 && e.symbol->text[j]; j++) { text_upper[j] = toupper(e.symbol->text[j]); text_upper[j + 1] = 0; }

                    if (strstr(text_upper, filter_upper) == NULL && strstr(addr_str, filter_upper) == NULL)
                        continue;
                }

                sorted_symbols.push_back(e);
            }

            if (show_auto_symbols)
            {
                for (size_t i = 0; i < dynamic_symbol_list.size(); i++)
                {
                    SymbolEntry& e = dynamic_symbol_list[i];

                    if (IsValidPointer(fixed_symbols[e.bank][e.symbol->address]))
                        continue;

                    if (symbol_filter[0] != 0)
                    {
                        char addr_str[8];
                        snprintf(addr_str, sizeof(addr_str), "%04X", e.symbol->address);

                        char filter_upper[64];
                        char text_upper[64];
                        for (int j = 0; j < 63 && symbol_filter[j]; j++) { filter_upper[j] = toupper(symbol_filter[j]); filter_upper[j + 1] = 0; }
                        for (int j = 0; j < 63 && e.symbol->text[j]; j++) { text_upper[j] = toupper(e.symbol->text[j]); text_upper[j + 1] = 0; }

                        if (strstr(text_upper, filter_upper) == NULL && strstr(addr_str, filter_upper) == NULL)
                            continue;
                    }

                    sorted_symbols.push_back(e);
                }
            }

            if (last_sort_column >= 0)
            {
                bool ascending = (last_sort_direction == ImGuiSortDirection_Ascending);

                if (last_sort_column == 0)
                {
                    std::sort(sorted_symbols.begin(), sorted_symbols.end(), ascending ? symbol_sort_address_asc : symbol_sort_address_desc);
                }
                else if (last_sort_column == 1)
                {
                    std::sort(sorted_symbols.begin(), sorted_symbols.end(), ascending ? symbol_sort_addr_only_asc : symbol_sort_addr_only_desc);
                }
                else if (last_sort_column == 2)
                {
                    std::sort(sorted_symbols.begin(), sorted_symbols.end(), ascending ? symbol_sort_name_asc : symbol_sort_name_desc);
                }
            }
        }

        ImGui::PushFont(gui_default_font);

        int remove_bank = -1;
        u16 remove_address = 0;
        ImGuiListClipper clipper;
        clipper.Begin((int)sorted_symbols.size());
        while (clipper.Step())
        {
            for (int idx = clipper.DisplayStart; idx < clipper.DisplayEnd; idx++)
            {
                DebugSymbol* symbol = sorted_symbols[idx].symbol;
                bool is_manual = sorted_symbols[idx].is_manual;
                int b = sorted_symbols[idx].bank;

                ImGui::TableNextRow();

                ImGui::TableNextColumn();
                char selectable_id[32];
                u16 address = symbol->address;
                snprintf(selectable_id, sizeof(selectable_id), "##sym%02X%04X", b, address);
                if (ImGui::Selectable(selectable_id, false,
                    ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
                {
                    bool double_click = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                    bool already_revealed = selected_address == address && goto_address_target == address &&
                        goto_symbol_bank == b && !symbol_message[0];
                    if (!double_click || !already_revealed)
                        request_symbol_address(address, (u8)b, double_click);
                }
                if (symbol_message[0] && goto_address_target == address && goto_symbol_bank == b && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", symbol_message);

                ImGui::PopFont();
                if (ImGui::BeginPopupContextItem())
                {
                    if (ImGui::Selectable("Show in Disassembler"))
                        request_symbol_address(address, (u8)b, true);
                    draw_symbol_memory_action(address, (u8)b);
                    ImGui::Separator();

                    if (ImGui::Selectable("Add Breakpoint"))
                    {
                        if (!emu_get_core()->GetHuC6280()->IsBreakpoint(HuC6280::HuC6280_BREAKPOINT_TYPE_CPU_ADDRESS, symbol->address))
                            emu_get_core()->GetHuC6280()->AddBreakpoint(symbol->address);
                    }

                    if (is_manual)
                    {
                        if (ImGui::Selectable("Remove Symbol"))
                        {
                            remove_bank = b;
                            remove_address = address;
                        }
                    }

                    ImGui::EndPopup();
                }
                ImGui::PushFont(gui_default_font);

                ImGui::SameLine(0, 0);
                ImGui::TextColored(violet, " %02X", b);

                ImGui::TableNextColumn();
                ImGui::TextColored(cyan, " %04X", symbol->address);

                ImGui::TableNextColumn();
                ImGui::TextColored(is_manual ? green : yellow, "%s", symbol->text);

                ImGui::TableNextColumn();
                if (is_manual)
                    ImGui::TextColored(orange, "Manual");
                else
                    ImGui::TextColored(brown, "Auto");
            }
        }

        if (remove_bank >= 0)
            gui_debug_remove_symbol((u8)remove_bank, remove_address);

        ImGui::PopFont();

        ImGui::EndTable();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void gui_debug_add_symbol(const char* symbol_str)
{
    add_symbol(symbol_str);
}

void gui_debug_remove_symbol(u8 bank, u16 address)
{
    DebugSymbol* symbol = fixed_symbols[bank][address];
    if (IsValidPointer(symbol))
    {
        for (size_t i = 0; i < fixed_symbol_list.size(); i++)
        {
            if (fixed_symbol_list[i].symbol == symbol)
            {
                fixed_symbol_list.erase(fixed_symbol_list.begin() + i);
                break;
            }
        }
        delete symbol;
        fixed_symbols[bank][address] = NULL;
        symbols_dirty = true;
    }
}

void gui_debug_add_disassembler_bookmark(u16 address, const char* name)
{
    DisassemblerBookmark bookmark;
    bookmark.address = address;

    if (name && strlen(name) > 0)
    {
        snprintf(bookmark.name, 32, "%s", name);
    }
    else
    {
        // Auto-generate name from instruction
        Memory* memory = emu_get_core()->GetMemory();
        GG_Disassembler_Record* record = memory->GetDisassemblerRecord(address);

        if (IsValidPointer(record) && (record->name[0] != 0))
        {
            std::string instr = record->name;
            size_t pos = instr.find("{}");
            if (pos != std::string::npos)
                instr.replace(pos, 2, "");
            snprintf(bookmark.name, 32, "%s", instr.c_str());
        }
        else
        {
            snprintf(bookmark.name, 32, "Bookmark_%04X", address);
        }
    }

    bookmarks.push_back(bookmark);
}

void gui_debug_remove_disassembler_bookmark(u16 address)
{
    for (std::vector<DisassemblerBookmark>::iterator it = bookmarks.begin(); it != bookmarks.end(); ++it)
    {
        if (it->address == address)
        {
            bookmarks.erase(it);
            break;
        }
    }
}

int gui_debug_get_disassembler_bookmarks(void** bookmarks_ptr)
{
    *bookmarks_ptr = (void*)&bookmarks;
    return (int)bookmarks.size();
}

void gui_debug_reset_disassembler_bookmarks(void)
{
    bookmarks.clear();
}

int gui_debug_get_symbols(void** symbols_ptr)
{
    *symbols_ptr = (void*)fixed_symbols;
    return 0x100; // 256 banks
}

DebugSymbol* gui_debug_get_symbol(u8 bank, u16 address)
{
    if (!IsValidPointer(fixed_symbols) || !IsValidPointer(fixed_symbols[bank]))
        return NULL;

    return fixed_symbols[bank][address];
}

const char* gui_debug_get_symbol_name(u16 bank, u16 address, bool* is_manual)
{
    *is_manual = false;

    if (IsValidPointer(fixed_symbols) && IsValidPointer(dynamic_symbols))
    {
        DebugSymbol* symbol = fixed_symbols[(u8)bank][address];
        if (IsValidPointer(symbol))
        {
            *is_manual = true;
            return symbol->text;
        }

        symbol = dynamic_symbols[(u8)bank][address];
        if (IsValidPointer(symbol))
            return symbol->text;
    }

    GG_Disassembler_Record* record = emu_get_core()->GetMemory()->GetDisassemblerRecord(address, (u8)bank);
    if (IsValidPointer(record) && (record->auto_symbol[0] != 0))
        return record->auto_symbol;

    return NULL;
}

void gui_debug_find_symbols(const char* name, std::vector<DebugSymbol*>& symbols)
{
    symbols.clear();

    for (size_t i = 0; i < fixed_symbol_list.size(); i++)
    {
        DebugSymbol* symbol = fixed_symbol_list[i].symbol;
        if (IsValidPointer(symbol) && strcmp(symbol->text, name) == 0)
            symbols.push_back(symbol);
    }
}

static bool format_assembler_relative_instruction(GG_Disassembler_Record* record, char* output, int output_size)
{
    GG_OPCode_Type type = k_huc6280_opcode_names[record->opcodes[0]].type;
    const char* format = k_huc6280_opcode_names[record->opcodes[0]].name[config_debug.dis_syntax];

    if (type != GG_OPCode_Type_1b_Relative && type != GG_OPCode_Type_1b_1b_Relative)
        return false;

    if (config_debug.dis_syntax == GG_Disassembler_Syntax_WLADX)
    {
        if (type == GG_OPCode_Type_1b_Relative)
            snprintf(output, output_size, format, record->opcodes[1]);
        else
            snprintf(output, output_size, format, record->opcodes[1], record->opcodes[2]);
        return true;
    }

    if (config_debug.dis_syntax != GG_Disassembler_Syntax_PCEAS)
        return false;

    static const char* target_marker = "$A55A";
    char formatted_instruction[64];
    if (type == GG_OPCode_Type_1b_Relative)
        snprintf(formatted_instruction, sizeof(formatted_instruction), format, 0xA55A);
    else
        snprintf(formatted_instruction, sizeof(formatted_instruction), format, record->opcodes[1], 0xA55A);

    std::string instruction = formatted_instruction;
    size_t target_position = instruction.rfind(target_marker);
    if (target_position == std::string::npos)
        return false;

    int relative_index = type == GG_OPCode_Type_1b_Relative ? 1 : 2;
    int target_delta = record->size + (s8)record->opcodes[relative_index];
    char target[16];
    if (target_delta >= 0)
        snprintf(target, sizeof(target), "*+%d", target_delta);
    else
        snprintf(target, sizeof(target), "*-%d", -target_delta);

    instruction.replace(target_position, strlen(target_marker), target);
    snprintf(output, output_size, "%s", instruction.c_str());
    return true;
}

static void remove_disassembler_visual_aid(char* instruction)
{
    char* visual_aid = strstr(instruction, "  [");
    if (visual_aid != NULL && strchr(visual_aid, ']') != NULL)
        *visual_aid = 0;
}

static void format_wla_direct_page_operand(GG_Disassembler_Record* record, char* instruction, int instruction_size)
{
    if (config_debug.dis_syntax != GG_Disassembler_Syntax_WLADX ||
        !record->has_operand_address || !record->operand_is_zp)
        return;

    std::string original = record->name;
    std::string formatted = instruction;
    if (formatted == original)
        return;

    int suffix_length = (int)original.length() - record->operand_offset - record->operand_length;
    if (record->operand_offset < 0 || suffix_length < 0 ||
        record->operand_offset > (int)formatted.length() ||
        suffix_length > (int)formatted.length() - record->operand_offset)
        return;

    formatted.insert(record->operand_offset, "<");
    snprintf(instruction, instruction_size, "%s", formatted.c_str());
}

static bool full_disassembler_record_is_code(GG_Disassembler_Record* record, int bank_offset, bool assembler_syntax)
{
    if (!IsValidPointer(record) || record->size <= 0 ||
        record->name[0] == 0 || record->name[0] == '?')
        return false;

    if (!assembler_syntax)
        return true;

    if ((bank_offset + record->size) > 0x2000)
        return false;

    if (config_debug.dis_syntax == GG_Disassembler_Syntax_PCEAS ||
        config_debug.dis_syntax == GG_Disassembler_Syntax_WLADX)
    {
        GG_OPCode_Type type = k_huc6280_opcode_names[record->opcodes[0]].type;
        if (type == GG_OPCode_Type_1b_Relative || type == GG_OPCode_Type_1b_1b_Relative)
        {
            char instruction[64];
            if (!format_assembler_relative_instruction(record, instruction, sizeof(instruction)))
                return false;
        }
    }

    return true;
}

static bool full_disassembler_bank_is_assembleable(Memory* memory, u8 bank)
{
    Memory::MemoryBankType type = memory->GetBankType(bank);
    return type == Memory::MEMORY_BANK_TYPE_ROM || type == Memory::MEMORY_BANK_TYPE_BIOS;
}

static const char* get_memory_bank_type_name(Memory::MemoryBankType type)
{
    switch (type)
    {
        case Memory::MEMORY_BANK_TYPE_ROM:        return "ROM";
        case Memory::MEMORY_BANK_TYPE_BIOS:       return "BIOS";
        case Memory::MEMORY_BANK_TYPE_CARD_RAM:   return "Card RAM";
        case Memory::MEMORY_BANK_TYPE_BACKUP_RAM: return "Backup RAM";
        case Memory::MEMORY_BANK_TYPE_WRAM:       return "SYSTEM RAM";
        case Memory::MEMORY_BANK_TYPE_CDROM_RAM:  return "CD-ROM RAM";
        case Memory::MEMORY_BANK_TYPE_HARDWARE:   return "Hardware";
        case Memory::MEMORY_BANK_TYPE_UNUSED:     return "Unused";
        default:                                  return "Unknown";
    }
}

static void write_full_disassembler_header(FILE* file, int highest_assembleable_bank)
{
    fprintf(file, "; Geargrafx Save All disassembly\n");

    if (config_debug.dis_syntax == GG_Disassembler_Syntax_PCEAS)
    {
        fprintf(file, "; Assemble with: pceas --raw --trim -o output.pce export.asm\n");
        fprintf(file, "; ROM and BIOS banks use the canonical CPU window $E000-$FFFF.\n");
        fprintf(file, "; Runtime-memory banks are retained below as commented listings.\n\n");
    }
    else if (config_debug.dis_syntax == GG_Disassembler_Syntax_WLADX)
    {
        int bank_count = highest_assembleable_bank >= 0 ? highest_assembleable_bank + 1 : 1;
        fprintf(file, "; Assemble with: wla-huc6280 -o output.o export.asm\n");
        fprintf(file, "; Link with: wlalink -b export.link output.pce\n");
        fprintf(file, "; export.link must contain:\n");
        fprintf(file, "; [objects]\n");
        fprintf(file, "; output.o\n");
        fprintf(file, "; ROM and BIOS banks use the canonical CPU window $E000-$FFFF.\n");
        fprintf(file, "; Runtime-memory banks are retained below as commented listings.\n\n");
        fprintf(file, ".MEMORYMAP\n");
        fprintf(file, "    DEFAULTSLOT 0\n");
        fprintf(file, "    SLOTSIZE $2000\n");
        fprintf(file, "    SLOT 0 $E000\n");
        fprintf(file, ".ENDME\n\n");
        fprintf(file, ".ROMBANKMAP\n");
        fprintf(file, "    BANKSTOTAL %d\n", bank_count);
        fprintf(file, "    BANKSIZE $2000\n");
        fprintf(file, "    BANKS %d\n", bank_count);
        fprintf(file, ".ENDRO\n\n");
    }
}

static void write_full_disassembler_bank_header(FILE* file, Memory* memory, u8 bank, bool assembleable)
{
    if (!assembleable)
    {
        fprintf(file, "; Physical bank $%02X (%s) is runtime memory and is not assembled.\n",
            bank, get_memory_bank_type_name(memory->GetBankType(bank)));
        return;
    }

    if (config_debug.dis_syntax == GG_Disassembler_Syntax_PCEAS)
    {
        fprintf(file, "    .bank $%02X\n", bank);
        fprintf(file, "    .org $E000\n");
    }
    else if (config_debug.dis_syntax == GG_Disassembler_Syntax_WLADX)
    {
        fprintf(file, ".BANK $%02X SLOT 0\n", bank);
        fprintf(file, ".ORG 0\n");
    }
}

static void write_full_disassembler_line(FILE* file, bool assembler_syntax, bool commented_out,
    int physical_address, u8 bank, const char* line_name, const char* bytes, const char* line_note)
{
    char name[64];
    snprintf(name, sizeof(name), "%s", line_name);
    RemoveColorFromString(name);
    if (assembler_syntax)
        remove_disassembler_visual_aid(name);

    char note[96];
    note[0] = 0;
    if (line_note != NULL)
    {
        snprintf(note, sizeof(note), "%s", line_note);
        RemoveColorFromString(note);
        remove_disassembler_visual_aid(note);
    }

    int len = (int)strlen(name);
    char spaces[32];
    int offset = 28 - len;
    if (offset < 0)
        offset = 0;
    for (int i = 0; i < offset; i++)
        spaces[i] = ' ';
    spaces[offset] = 0;

    if (assembler_syntax && note[0] != 0)
        fprintf(file, "%s    %s%s; %s | %06X-%02X: %s\n", commented_out ? "; " : "",
            name, spaces, note, physical_address, bank, bytes);
    else if (assembler_syntax)
        fprintf(file, "%s    %s%s; %06X-%02X: %s\n", commented_out ? "; " : "",
            name, spaces, physical_address, bank, bytes);
    else
        fprintf(file, "%06X-%02X:    %s%s;%s\n", physical_address, bank, name, spaces, bytes);
}

static void save_full_disassembler(FILE* file)
{
    Memory* memory = emu_get_core()->GetMemory();
    GG_Disassembler_Record** records = memory->GetAllDisassemblerRecords();
    bool assembler_syntax = disassembler_uses_assembler_syntax();
    std::vector<AssemblerDefinition> definitions;
    bool active_banks[k_symbol_bank_count] = {};
    bool assembleable_banks[k_symbol_bank_count] = {};
    int highest_assembleable_bank = -1;

    for (int i = 0; i < 0x200000; i++)
    {
        GG_Disassembler_Record* record = records[i];
        int bank = i >> 13;
        if (full_disassembler_record_is_code(record, i & 0x1FFF, false))
        {
            active_banks[bank] = true;
            assembleable_banks[bank] = full_disassembler_bank_is_assembleable(memory, (u8)bank);
            if (assembleable_banks[bank])
                highest_assembleable_bank = bank;
        }
    }

    if (assembler_syntax)
        write_full_disassembler_header(file, highest_assembleable_bank);

    for (size_t i = 0; i < fixed_symbol_list.size(); i++)
    {
        DebugSymbol* symbol = fixed_symbol_list[i].symbol;
        if (IsValidPointer(symbol))
            add_assembler_definition(definitions, symbol->text, symbol->address);
    }

    for (size_t i = 0; i < fixed_symbol_definitions.size(); i++)
        add_assembler_definition(definitions, fixed_symbol_definitions[i].name,
            fixed_symbol_definitions[i].value);

    if (config_debug.dis_replace_symbols || config_debug.dis_replace_labels)
    {
        for (int i = 0; i < 0x200000; i++)
        {
            GG_Disassembler_Record* record = records[i];
            if (!full_disassembler_record_is_code(record, i & 0x1FFF, false))
                continue;

            DisassemblerLine line;
            initialize_disassembler_line(&line, record, (u16)i);
            if (config_debug.dis_replace_symbols)
                collect_assembler_symbol_definition(&line, definitions, false);
            if (config_debug.dis_replace_labels)
                collect_assembler_label_definition(&line, definitions);
        }
    }

    write_assembler_definitions(file, definitions);

    bool first_bank = true;
    for (int bank = 0; bank < k_symbol_bank_count; bank++)
    {
        if (!active_banks[bank])
            continue;

        if (!first_bank)
            fprintf(file, "\n");
        first_bank = false;

        bool commented_out = assembler_syntax && !assembleable_banks[bank];
        if (assembler_syntax)
        {
            write_full_disassembler_bank_header(file, memory, (u8)bank, assembleable_banks[bank]);
            fprintf(file, "\n");
        }

        int offset = 0;
        bool has_output = false;
        bool previous_was_data = false;
        bool blank_line_written = false;
        while (offset < 0x2000)
        {
            int physical_address = (bank << 13) | offset;
            GG_Disassembler_Record* record = records[physical_address];

            if (full_disassembler_record_is_code(record, offset, assembler_syntax))
            {
                if (has_output && !blank_line_written &&
                    (previous_was_data || record->subroutine || record->irq))
                {
                    fprintf(file, "\n");
                    blank_line_written = true;
                }

                DisassemblerLine line;
                initialize_disassembler_line(&line, record, (u16)physical_address);

                if (config_debug.dis_replace_symbols)
                    replace_symbols(&line, "", "", "", "");
                if (config_debug.dis_replace_labels)
                    replace_labels(&line, "", "");

                if (assembler_syntax)
                    format_wla_direct_page_operand(record, line.name_enhanced,
                        sizeof(line.name_enhanced));

                char note[96];
                note[0] = 0;
                char decoded_name[64];
                snprintf(decoded_name, sizeof(decoded_name), "%s", line.name_enhanced);
                if (assembler_syntax &&
                    format_assembler_relative_instruction(record, line.name_enhanced, sizeof(line.name_enhanced)))
                {
                    RemoveColorFromString(decoded_name);
                    char exported_name[64];
                    snprintf(exported_name, sizeof(exported_name), "%s", line.name_enhanced);
                    RemoveColorFromString(exported_name);
                    if (strcmp(decoded_name, exported_name) != 0)
                        snprintf(note, sizeof(note), "decoded as %s", decoded_name);
                }

                write_full_disassembler_line(file, assembler_syntax, commented_out,
                    physical_address, record->bank, line.name_enhanced, record->bytes,
                    note[0] != 0 ? note : NULL);

                has_output = true;
                previous_was_data = false;
                blank_line_written = false;

                if (is_return_instruction(record->opcodes[0]))
                {
                    fprintf(file, "\n");
                    blank_line_written = true;
                }

                offset += record->size > 0 ? record->size : 1;
                continue;
            }

            u8 data[8];
            int count = 0;
            while (count < 8 && (offset + count) < 0x2000)
            {
                int data_address = physical_address + count;
                GG_Disassembler_Record* data_record = records[data_address];
                if (full_disassembler_record_is_code(data_record, offset + count, assembler_syntax))
                    break;

                if (!memory->TryPeek((u16)(offset + count), (u8)bank, &data[count]))
                    break;

                count++;
            }

            if (count == 0)
            {
                offset++;
                continue;
            }

            char name[64];
            format_data_statement(data, count, name, sizeof(name));

            char bytes[25];
            int bytes_position = 0;
            for (int i = 0; i < count; i++)
            {
                int written = snprintf(bytes + bytes_position, sizeof(bytes) - bytes_position,
                    "%02X ", data[i]);
                if (written < 0)
                    break;
                bytes_position += written;
            }

            if (has_output && !previous_was_data && !blank_line_written)
                fprintf(file, "\n");

            write_full_disassembler_line(file, assembler_syntax, commented_out,
                physical_address, (u8)bank, name, bytes, NULL);
            has_output = true;
            previous_was_data = true;
            blank_line_written = false;
            offset += count;
        }
    }
}

static void save_current_disassembler(FILE* file)
{
    int total_lines = (int)disassembler_lines.size();
    bool assembler_syntax = disassembler_uses_assembler_syntax();
    std::vector<AssemblerDefinition> definitions;

    if (assembler_syntax && (config_debug.dis_replace_symbols || config_debug.dis_replace_labels))
    {
        for (int i = 0; i < total_lines; i++)
        {
            DisassemblerLine line = disassembler_lines[i];
            if (!line.symbol)
            {
                if (config_debug.dis_replace_symbols)
                    collect_assembler_symbol_definition(&line, definitions);
                if (config_debug.dis_replace_labels)
                    collect_assembler_label_definition(&line, definitions);
            }
        }

        write_assembler_definitions(file, definitions);
    }

    for (int i = 0; i < total_lines; i++)
    {
        DisassemblerLine line = disassembler_lines[i];

        if (line.symbol)
        {
            fprintf(file, "%s:\n", line.symbol->text);
            continue;
        }

        if (!assembler_syntax)
        {
            fprintf(file, "  ");

            if (config_debug.dis_show_segment)
                fprintf(file, "%s ", line.record->segment);
            if (config_debug.dis_show_bank)
                fprintf(file, "%02X ", line.record->bank);

            fprintf(file, " %04X ", line.address);
        }

        if (config_debug.dis_replace_symbols)
        {
            replace_symbols(&line, "", "", "", "");
        }

        if (config_debug.dis_replace_labels)
        {
            replace_labels(&line, "", "");
        }

        char instr[64];
        snprintf(instr, sizeof(instr), "%s", line.name_enhanced);
        RemoveColorFromString(instr);

        if (assembler_syntax)
        {
            int len = (int)strlen(instr);
            char spaces[39];
            int offset = 38 - len;
            if (offset < 0)
                offset = 0;
            for (int i = 0; (i < offset) && (i < 38); i++)
                spaces[i] = ' ';
            spaces[offset] = 0;

            fprintf(file, "    %s%s", instr, spaces);

            if (config_debug.dis_show_mem)
            {
                fprintf(file, "; ");
                if (config_debug.dis_show_segment)
                    fprintf(file, "%s ", line.record->segment);
                if (config_debug.dis_show_bank)
                    fprintf(file, "%02X ", line.record->bank);
                fprintf(file, "%04X %s", line.address, line.record->bytes);
            }
        }
        else
        {
            fprintf(file, "   %s ", instr);

            if (config_debug.dis_show_mem)
            {
                int len = (int)strlen(instr);
                char spaces[39];
                int offset = 38 - len;
                if (offset < 0)
                    offset = 0;
                for (int i = 0; (i < offset) && (i < 38); i++)
                    spaces[i] = ' ';
                spaces[offset] = 0;

                fprintf(file, "%s;%s", spaces, line.record->bytes);
            }
        }

        fprintf(file, "\n");

        if (is_return_instruction(line.record->opcodes[0]))
        {
            fprintf(file, "\n\n");
        }
    }
}

static bool symbol_sort_address_asc(const SymbolEntry& a, const SymbolEntry& b)
{
    if (a.bank != b.bank)
        return a.bank < b.bank;
    return a.symbol->address < b.symbol->address;
}

static bool symbol_sort_address_desc(const SymbolEntry& a, const SymbolEntry& b)
{
    if (a.bank != b.bank)
        return a.bank > b.bank;
    return a.symbol->address > b.symbol->address;
}

static bool symbol_sort_addr_only_asc(const SymbolEntry& a, const SymbolEntry& b)
{
    if (a.symbol->address != b.symbol->address)
        return a.symbol->address < b.symbol->address;
    return a.bank < b.bank;
}

static bool symbol_sort_addr_only_desc(const SymbolEntry& a, const SymbolEntry& b)
{
    if (a.symbol->address != b.symbol->address)
        return a.symbol->address > b.symbol->address;
    return a.bank > b.bank;
}

static bool disassembler_uses_assembler_syntax(void)
{
    return config_debug.dis_syntax == GG_Disassembler_Syntax_PCEAS ||
        config_debug.dis_syntax == GG_Disassembler_Syntax_WLADX;
}

static bool symbol_sort_name_asc(const SymbolEntry& a, const SymbolEntry& b)
{
    return strcmp(a.symbol->text, b.symbol->text) < 0;
}

static bool symbol_sort_name_desc(const SymbolEntry& a, const SymbolEntry& b)
{
    return strcmp(a.symbol->text, b.symbol->text) > 0;
}
