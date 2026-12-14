      ____                                 __
    / ___| ___  __ _ _ __ __ _ _ __ __ _ / _|_  __
   | |  _ / _ \/ _` | '__/ _` | '__/ _` | |_\ \/ /
   | |_| |  __/ (_| | | | (_| | | | (_| |  _|>  <
    \____|\___|\__,_|_|  \__, |_|  \__,_|_| /_/\_\
                         |___/

-----------------------------------------------------
Instructions and tips at:
https://github.com/drhelius/Geargrafx
-----------------------------------------------------
Geargrafx is an accurate cross-platform TurboGrafx-16, PC Engine and SuperGrafx emulator with PCE CD-ROM2 and NEC LaserActive LD-ROM2 support.
Created by Nacho Sánchez. Follow me on X: https://x.com/drhelius
-----------------------------------------------------
Features:
    - Accurate HuCard PCE/SGX emulation and CD-ROM2, Super CD-ROM2, Arcade CD-ROM2 and NEC LaserActive LD-ROM2 support.
    - Backup RAM, Memory Base 128, HES music ROMs, physical CD-ROMs and compressed ROM/CD images including PCE, SGX, CUE, ZIP, CHD and MMI.
    - Multi Tap for up to five players, gamepads, and mouse support.
    - Adjustable scanlines and RGB or composite color output with optional LPF.
    - Save states with preview and rewind, run-ahead, and VGM recording.
    - Internal database for automatic ROM detection and hardware selection.
    - Full debugger with disassembly, breakpoints, symbols, memory editor, PSG inspector and video viewer.
    - MCP server for AI-assisted debugging and hardware inspection.
    - Standalone builds for Windows, Linux, BSD and macOS, plus libretro support.
    - Portable mode, programmable shader chains, command-line loading, drag and drop, and modern controller support.
-----------------------------------------------------
Licensing:
    - Geargrafx code — Copyright 2024-2026 Nacho Sánchez — GPL-3.0+

Third-party software and assets
-------------------------------

Emulation, audio and media
    - LaserActive PD6103A, transport and mixing reference — 2004–2025 ares team, Near and contributors — ISC
    - PCECD_seek CD-ROM seek timing — 2019 David Shadoff — MIT
    - TG16_Palette composite palette generator — 2020 Jamie Blanks (Kitrinx) — MIT
    - QON and QOI2, based on QOI — 2025 Roger Sanders and 2021 Dominic Szablewski (QOI) — MIT
    - minivorbis (libogg and libvorbis) — 2002–2020 Xiph.org Foundation and 2020 Eduardo Bart — BSD-3-Clause
    - libchdr and MAME CHD code — Romain Tisserand, Aaron Giles and contributors — BSD-3-Clause
    - dr_flac — 2023 David Reid — Public domain or MIT-0
    - LZMA SDK — Igor Pavlov — Public domain
    - Zstandard (including FSE and xxHash) — Yann Collet, Meta Platforms, Inc. and affiliates — BSD-3-Clause or GPL-2.0
    - miniz — Rich Geldreich, Tenacious Software LLC, RAD Game Tools, Valve Software and Martin Raiber — MIT and Unlicense

The composite palette and luma tables use Kitrinx’s palette and VCE color ROM data from TG16_Palette.

Desktop, libretro and iOS
    - libretro API header — 2010–2024 The RetroArch team — MIT
    - SDL3 — 1997–2026 Sam Lantinga and contributors — zlib
    - SDL Game Controller DB — 1997–2025 Sam Lantinga and contributors — zlib
    - Dear ImGui — 2014–2026 Omar Cornut — MIT
    - UTF-8 decoder in Dear ImGui — Christopher Wellons — Public domain
    - Kanji lists in Dear ImGui — Agency for Cultural Affairs and Ministry of Justice, Japan — CC BY 4.0
    - ImPlot — 2020–2024 Evan Pezent and 2025–2026 Breno Cunha Queiroz — MIT
    - glad OpenGL loader — David Herberth, glad contributors and The Khronos Group — (WTFPL or CC0-1.0) and Apache-2.0
    - ImGui OpenGL loader (gl3w) — gl3w contributors and The Khronos Group — Public domain and MIT
    - stb_image_write and ImGui stb headers — Sean Barrett and contributors — MIT or public domain
    - mINI — 2018 Danijel Durakovic — MIT
    - nlohmann/json — 2013–2025 Niels Lohmann, 2008–2009 Björn Hoehrmann and 2009 Florian Loitsch — MIT
    - Hedley in nlohmann/json — 2016–2021 Evan Nemerson — CC0-1.0
    - Abseil in nlohmann/json — 2018 The Abseil Authors — Apache-2.0
    - Recipes sample code in the iOS app — 2021 Apple Inc. — MIT

Fonts and shaders
    - Roboto Medium and Material Icons — 2011 and 2018 Google Inc. — Apache-2.0
    - IconFontCppHeaders — 2017 Juliette Foucaut and Doug Binks — zlib
    - ProggyClean and ProggyForever — Tristan Grimmer and Disco Hello — MIT
    - CRT Guest Advanced, Grade and NTSC — guest(r), Dogway (Jose Linares), Jed Smith and Themaister, with preset values by Sonkun — GPL-2.0+
    - CRT Guest noise function — Adapted from ChuckNorris — Public domain
    - CRT Consumer and zfast CRT — DariusG, libretro contributors and Greg Hogan (SoltanGris42) — GPL-2.0+
    - MMPX (via mGBA) and MMPX Enhanced — 2020 Morgan McGuire and Mara Gagiu, with adaptations by hunterk and CrashGG — MIT
    - SGENPT-MIX — 2011–2024 Hyllian — MIT
    - CRT Lottes and Sharp Bilinear — Timothy Lottes, rsn8887 and TheMaister — Public domain

Test tools
    - RSJp-cpp JSON parser — 2018 Subhrajit Bhattacharya — GPL-3.0+

A plus sign after a license version means “or later.” For source files and license notices, see
https://github.com/drhelius/Geargrafx/blob/main/THIRD_PARTY.md
