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

#define GUI_DEBUG_HUC6270_SPRITES_IMPORT
#include "gui_debug_huc6270_sprites.h"

#include "imgui.h"
#include "geargrafx.h"
#include "gui_filedialogs.h"
#include "gui_debug_constants.h"
#include "gui_debug_memory.h"
#include "gui.h"
#include "config.h"
#include "emu.h"
#include "ogl_renderer.h"
#include "utils.h"
#include <cmath>

static void draw_context_menu_sprites(int vdc, int index);

static const float k_scale_levels[3] = { 1.0f, 1.5f, 2.0f };

void gui_debug_window_huc6270_sprites(int vdc)
{
    if (vdc < 1 || vdc > 2)
        return;

    GeargrafxCore* core = emu_get_core();
    HuC6270* huc6270 = vdc == 1 ? core->GetHuC6270_1() : core->GetHuC6270_2();
    u16* sat = huc6270->GetSAT();
    HuC6270::HuC6270_State* huc6270_state = huc6270->GetState();
    GG_Runtime_Info runtime;
    emu_get_runtime(runtime);
    bool* show = ((vdc == 1) ? &config_debug.show_huc6270_1_sprites : &config_debug.show_huc6270_2_sprites);
    char title[32];
    if (core->GetMedia()->IsSGX())
        snprintf(title, sizeof(title), "HuC6270 (%d) Sprites", vdc);
    else
        strncpy_fit(title, "HuC6270 Sprites", sizeof(title));

    float scale = 4.0f;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(78.0f + ((vdc == 1) ? 0 : 64), 56.0f + ((vdc == 1) ? 0 : 34)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(546, 500), ImGuiCond_FirstUseEver);
    ImGui::Begin(title, show);

    static int selected_sprite[2] = {-1, -1};
    bool& sprites_only = config_debug.huc6270_sprites_only[vdc - 1];
    int& zoom = config_debug.huc6270_sprites_zoom[vdc - 1];

    if (ImGui::IsWindowAppearing())
        selected_sprite[vdc - 1] = -1;

    ImGui::PushFont(gui_default_font);

    ImGuiIO& io = ImGui::GetIO();

    ImGui::Columns(2, "spr", false);
    ImGui::SetColumnOffset(1, 180.0f);

    ImGui::BeginChild("sprites", ImVec2(0, 0.0f), ImGuiChildFlags_Borders);
    bool window_hovered = ImGui::IsWindowHovered();
    int hovered_sprite = -1;

    ImVec2 p[64];

    for (int s = 0; s < 64; s++)
    {
        p[s] = ImGui::GetCursorScreenPos();

        u16 sprite_flags = sat[(s * 4) + 3] & 0xB98F;
        float fwidth = k_huc6270_sprite_width[(sprite_flags >> 8) & 0x01] * scale;
        float fheight = k_huc6270_sprite_height[(sprite_flags >> 12) & 0x03] * scale;
        float tex_h = fwidth / 32.0f / scale;
        float tex_v = fheight / 64.0f / scale;
        ImVec2 p_max = ImVec2(p[s].x + fwidth, p[s].y + fheight);

        if (ImGui::IsRectVisible(p[s], p_max))
        {
            float checker_scale = scale * EMU_DEBUG_CHECKER_SIZE * 2.0f;
            ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)ogl_renderer_emu_debug_checkerboard, p[s], p_max,
                ImVec2(0.0f, 0.0f), ImVec2(fwidth / checker_scale, fheight / checker_scale));
        }

        ImGui::Image((ImTextureID)(intptr_t)ogl_renderer_emu_debug_huc6270_sprites[vdc - 1][s], ImVec2(fwidth, fheight), ImVec2(0.0f, 0.0f), ImVec2(tex_h, tex_v));

        draw_context_menu_sprites(vdc, s);

        float mouse_x = io.MousePos.x - p[s].x;
        float mouse_y = io.MousePos.y - p[s].y;

        bool is_hovered = window_hovered && (mouse_x >= 0.0f) && (mouse_x < fwidth) && (mouse_y >= 0.0f) && (mouse_y < fheight);

        if (is_hovered)
        {
            hovered_sprite = s;
            if (ImGui::IsMouseClicked(0))
                selected_sprite[vdc - 1] = (selected_sprite[vdc - 1] == s) ? -1 : s;
        }

        if (is_hovered && selected_sprite[vdc - 1] != s)
        {
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            draw_list->AddRect(ImVec2(p[s].x, p[s].y), ImVec2(p[s].x + fwidth, p[s].y + fheight), ImColor(cyan), 2.0f, 3.0f, ImDrawFlags_StrokeCenterBiased);
        }

        if (selected_sprite[vdc - 1] == s)
        {
            float t = (float)(0.5 + 0.5 * sin(ImGui::GetTime() * 4.0));
            ImVec4 pulse_color = gui_lerp_color(red, white, t);
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            draw_list->AddRect(ImVec2(p[s].x, p[s].y), ImVec2(p[s].x + fwidth, p[s].y + fheight), ImColor(pulse_color), 2.0f, 3.0f, ImDrawFlags_StrokeCenterBiased);
        }
    }

    ImGui::EndChild();

    ImGui::NextColumn();

    ImGui::PopFont();
    ImGui::PushItemWidth(60.0f);
    ImGui::Combo("Zoom##zoom_sprites", &zoom, "1x\0""1.5x\0""2x\0\0");
    ImGui::PopItemWidth();
    ImGui::SameLine(0.0f, 20.0f);
    ImGui::TextColored(gray, "|");
    ImGui::SameLine(0.0f, 20.0f);
    ImGui::Checkbox("Sprites Only##sprites_only", &sprites_only);
    ImGui::PushFont(gui_default_font);

    float screen_scale = k_scale_levels[zoom];
    float tex_h = (float)runtime.screen_width / (float)(SYSTEM_TEXTURE_WIDTH);
    float tex_v = (float)runtime.screen_height / (float)(SYSTEM_TEXTURE_HEIGHT);

    int overscan_x_offset = 0;
    if (config_debug.overscan)
        overscan_x_offset = (runtime.screen_width == 560) ? 24 : ((runtime.screen_width == 373) ? 16 : 12);
    int screen_width = runtime.screen_width - (overscan_x_offset * 2);

    const float hds_scale = (screen_width == 512) ? 2.0f : 8.0f;
    const int base_x_offset = (screen_width == 512) ? 64 : 32;
    int per_res_x_offset = 0;
    int hds = (int)((huc6270_state->R[HUC6270_REG_HSR] >> 8) & 0x7F);
    int base_hds = 4;
    int hds_delta = hds - base_hds;
    if (screen_width != 256)
        per_res_x_offset = (int)roundf(hds_delta * hds_scale);

    int screen_offset_x = per_res_x_offset + overscan_x_offset - base_x_offset;
    int screen_offset_y = -64 - config_debug.scanline_start;

    ImVec2 screen_size = ImVec2(runtime.screen_width * screen_scale, runtime.screen_height * screen_scale);
    ImVec2 available = ImGui::GetContentRegionAvail();
    float details_height = 11.0f * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y
        + ImGui::GetStyle().SeparatorSize;
    float preview_height = ceilf(screen_size.y);
    if (screen_size.x > available.x)
        preview_height += ImGui::GetStyle().ScrollbarSize;
    preview_height = fminf(preview_height, fmaxf(96.0f, available.y - details_height));

    ImGui::BeginChild("##sprite_screen", ImVec2(0.0f, preview_height), ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav);
    ImVec2 p_screen = ImGui::GetCursorScreenPos();

    if (sprites_only)
    {
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 screen_max = ImVec2(p_screen.x + screen_size.x, p_screen.y + screen_size.y);
        float layer_x = p_screen.x + (screen_offset_x * screen_scale);
        float layer_y = p_screen.y + ((screen_offset_y + 3) * screen_scale);
        ImVec2 layer_max = ImVec2(layer_x + (EMU_DEBUG_SPRITE_LAYER_WIDTH * screen_scale), layer_y + (EMU_DEBUG_SPRITE_LAYER_HEIGHT * screen_scale));

        draw_list->AddRectFilled(p_screen, screen_max, ImColor(black));
        draw_list->PushClipRect(p_screen, screen_max, true);
        draw_list->AddImage((ImTextureID)(intptr_t)ogl_renderer_emu_debug_huc6270_sprite_layer[vdc - 1], ImVec2(layer_x, layer_y), layer_max);
        draw_list->PopClipRect();

        ImGui::Dummy(screen_size);
    }
    else
        ImGui::Image((ImTextureID)(intptr_t)ogl_renderer_emu_texture, screen_size, ImVec2(0, 0), ImVec2(tex_h, tex_v));

    int s = (hovered_sprite >= 0) ? hovered_sprite : selected_sprite[vdc - 1];
    u16 sprite_flags = 0;
    int width = 0;
    int height = 0;
    int sprite_x = 0;
    int sprite_y = 0;

    if (s >= 0)
    {
        sprite_flags = sat[(s * 4) + 3] & 0xB98F;
        width = k_huc6270_sprite_width[(sprite_flags >> 8) & 0x01];
        height = k_huc6270_sprite_height[(sprite_flags >> 12) & 0x03];
        sprite_y = (sat[s * 4] & 0x03FF) + 3;
        sprite_x = sat[(s * 4) + 1] & 0x03FF;

        float real_x = (float)(sprite_x + screen_offset_x);
        float real_y = (float)(sprite_y + screen_offset_y);
        float width_f = (float)width;
        float height_f = (float)height;

        float rectx_min = p_screen.x + (real_x * screen_scale);
        float rectx_max = p_screen.x + ((real_x + width_f) * screen_scale);
        float recty_min = p_screen.y + (real_y * screen_scale);
        float recty_max = p_screen.y + ((real_y + height_f) * screen_scale);

        rectx_min = fminf(fmaxf(rectx_min, p_screen.x), p_screen.x + (runtime.screen_width * screen_scale));
        rectx_max = fminf(fmaxf(rectx_max, p_screen.x), p_screen.x + (runtime.screen_width * screen_scale));
        recty_min = fminf(fmaxf(recty_min, p_screen.y), p_screen.y + (runtime.screen_height * screen_scale));
        recty_max = fminf(fmaxf(recty_max, p_screen.y), p_screen.y + (runtime.screen_height * screen_scale));

        float t = (float)(0.5 + 0.5 * sin(ImGui::GetTime() * 4.0));
        ImVec4 pulse_color = gui_lerp_color(red, white, t);
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->AddRect(ImVec2(rectx_min, recty_min), ImVec2(rectx_max, recty_max), ImColor(pulse_color), 2.0f, 2.0f, ImDrawFlags_StrokeCenterBiased);
    }

    ImGui::EndChild();

    if (s >= 0)
    {
        u16 pattern = (sat[(s * 4) + 2] >> 1) & 0x03FF;
        bool h_flip = (sprite_flags & 0x0800) != 0;
        bool v_flip = (sprite_flags & 0x8000) != 0;
        int palette = sprite_flags & 0x0F;
        bool priority = (sprite_flags & 0x0080) != 0;

        ImGui::TextColored(cyan, "DETAILS:");
        ImGui::Separator();
        ImGui::TextColored(violet, " SAT ENTRY:"); ImGui::SameLine();
        ImGui::Text("%d", s);

        ImGui::TextColored(violet, " SPRITE X: "); ImGui::SameLine();
        ImGui::Text("%03X (%d)", sprite_x, sprite_x);

        ImGui::TextColored(violet, " SPRITE Y: "); ImGui::SameLine();
        ImGui::Text("%03X (%d)", sprite_y, sprite_y);

        ImGui::TextColored(violet, " SIZE:     "); ImGui::SameLine();
        ImGui::Text("%dx%d", width, height);

        ImGui::TextColored(violet, " PATTERN:  "); ImGui::SameLine();
        ImGui::Text("%03X (%d)", pattern, pattern);

        ImGui::TextColored(violet, " VRAM ADDR:"); ImGui::SameLine();
        ImGui::Text("$%04X", pattern << 6);

        ImGui::TextColored(violet, " PALETTE:  "); ImGui::SameLine();
        ImGui::Text("%01X (%d)", palette, palette);

        ImGui::TextColored(violet, " H FLIP:   "); ImGui::SameLine();
        ImGui::TextColored(h_flip ? green : gray, "%s", h_flip ? "YES" : "NO ");

        ImGui::TextColored(violet, " V FLIP:   "); ImGui::SameLine();
        ImGui::TextColored(v_flip ? green : gray, "%s", v_flip ? "YES" : "NO ");

        ImGui::TextColored(violet, " PRIORITY: "); ImGui::SameLine();
        ImGui::TextColored(priority ? green : gray, "%s", priority ? "YES" : "NO ");
    }

    ImGui::Columns(1);

    ImGui::PopFont();

    ImGui::End();
    ImGui::PopStyleVar();
}

static void draw_context_menu_sprites(int vdc, int index)
{
    ImGui::PopFont();

    char ctx_id[16];
    snprintf(ctx_id, sizeof(ctx_id), "##spr_ctx_%d_%02d", vdc, index);

    if (ImGui::BeginPopupContextItem(ctx_id))
    {
        if (ImGui::Selectable("Save Sprite As..."))
            gui_file_dialog_save_sprite(vdc - 1, index);
        if (ImGui::Selectable("Save All Sprites To Folder..."))
            gui_file_dialog_save_all_sprites(vdc - 1);

        ImGui::Separator();
        ImGui::Checkbox("Include Checkerboard in PNG", &config_debug.sprite_png_checkerboard);

        ImGui::EndPopup();
    }

    ImGui::PushFont(gui_default_font);
}
