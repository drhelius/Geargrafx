# Third-party software and assets

Component names link to source files or license notices. A plus sign after a license version means “or later.”

## Emulation, audio and media

| Component | Copyright holders and contributors | License |
| --- | --- | --- |
| [LaserActive PD6103A, transport and mixing reference](src/laseractive.cpp) | 2004–2025 ares team, Near and contributors | ISC |
| [PCECD_seek CD-ROM seek timing](https://github.com/pce-devel/PCECD_seek) | 2019 David Shadoff | [MIT](src/LICENSE-PCECD_seek.txt) |
| [TG16_Palette composite palette generator](https://github.com/Kitrinx/TG16_Palette/blob/main/tg16color.c) | 2020 Jamie Blanks (Kitrinx) | MIT |
| [QON and QOI2, based on QOI](platforms/shared/dependencies/qon) | 2025 Roger Sanders and 2021 Dominic Szablewski (QOI) | [MIT](platforms/shared/dependencies/qon/LICENSE.MIT) |
| [minivorbis (libogg and libvorbis)](platforms/shared/dependencies/minivorbis/LICENSE.txt) | 2002–2020 Xiph.org Foundation and 2020 Eduardo Bart | BSD-3-Clause |
| [libchdr and MAME CHD code](platforms/shared/dependencies/libchdr) | Romain Tisserand, Aaron Giles and contributors | BSD-3-Clause |
| [dr_flac](platforms/shared/dependencies/libchdr/include/dr_libs/dr_flac.h) | 2023 David Reid | Public domain or MIT-0 |
| [LZMA SDK](platforms/shared/dependencies/lzma/LICENSE) | Igor Pavlov | Public domain |
| [Zstandard (including FSE and xxHash)](platforms/shared/dependencies/zstd/LICENSE) | Yann Collet, Meta Platforms, Inc. and affiliates | BSD-3-Clause or GPL-2.0 |
| [miniz](platforms/shared/dependencies/miniz) | Rich Geldreich, Tenacious Software LLC, RAD Game Tools, Valve Software and Martin Raiber | MIT and Unlicense |

The [composite palette and luma tables](src/huc6260.h) use Kitrinx’s palette and VCE color ROM data from [TG16_Palette](https://github.com/Kitrinx/TG16_Palette).

## Desktop, libretro and iOS

| Component | Copyright holders and contributors | License |
| --- | --- | --- |
| [libretro API header](platforms/libretro/libretro.h) | 2010–2024 The RetroArch team | MIT |
| [SDL3](https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt) | 1997–2026 Sam Lantinga and contributors | zlib |
| [SDL Game Controller DB](https://github.com/mdqinc/SDL_GameControllerDB/blob/master/LICENSE) | 1997–2025 Sam Lantinga and contributors | zlib |
| [Dear ImGui](platforms/shared/dependencies/imgui/LICENSE.txt) | 2014–2026 Omar Cornut | MIT |
| [UTF-8 decoder in Dear ImGui](https://github.com/skeeto/branchless-utf8/blob/master/utf8.h) | Christopher Wellons | Public domain |
| [Kanji lists in Dear ImGui](platforms/shared/dependencies/imgui/imgui_draw.cpp) | Agency for Cultural Affairs and Ministry of Justice, Japan | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [ImPlot](platforms/shared/dependencies/imgui/implot.h) | 2020–2024 Evan Pezent and 2025–2026 Breno Cunha Queiroz | MIT |
| [glad OpenGL loader](platforms/shared/dependencies/glad/glad.h) | David Herberth, glad contributors and The Khronos Group | (WTFPL or CC0-1.0) and [Apache-2.0](platforms/shared/dependencies/glad/LICENSE-APACHE-2.0) |
| [ImGui OpenGL loader (gl3w)](platforms/shared/dependencies/imgui/imgui_impl_opengl3_loader.h) | gl3w contributors and The Khronos Group | Public domain and MIT |
| [stb_image_write and ImGui stb headers](platforms/shared/dependencies/stb/stb_image_write.h) | Sean Barrett and contributors | MIT or public domain |
| [mINI](platforms/shared/dependencies/mINI/ini.h) | 2018 Danijel Durakovic | MIT |
| [nlohmann/json](platforms/shared/dependencies/json/LICENSE.MIT) | 2013–2025 Niels Lohmann, 2008–2009 Björn Hoehrmann and 2009 Florian Loitsch | MIT |
| [Hedley in nlohmann/json](platforms/shared/dependencies/json/json.hpp) | 2016–2021 Evan Nemerson | CC0-1.0 |
| [Abseil in nlohmann/json](platforms/shared/dependencies/json/json.hpp) | 2018 The Abseil Authors | [Apache-2.0](platforms/shared/dependencies/json/LICENSE-APACHE-2.0) |
| [Recipes sample code in the iOS app](https://developer.apple.com/tutorials/mac-catalyst/displaying-the-sidebar) | 2021 Apple Inc. | [MIT](platforms/ios/LICENSE/Apple-Recipes.txt) |

## Fonts and shaders

| Component | Copyright holders and contributors | License |
| --- | --- | --- |
| [Roboto Medium and Material Icons](platforms/shared/dependencies/imgui/fonts) | 2011 and 2018 Google Inc. | [Apache-2.0](platforms/shared/dependencies/imgui/fonts/LICENSE-APACHE-2.0) |
| [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders/blob/main/licence.txt) | 2017 Juliette Foucaut and Doug Binks | zlib |
| [ProggyClean and ProggyForever](platforms/shared/dependencies/imgui/imgui_draw.cpp) | Tristan Grimmer and Disco Hello | MIT |
| [CRT Guest Advanced, Grade and NTSC](platforms/shared/desktop/shaders/crt_guest_sonkun_composite.gshader) | guest(r), Dogway (Jose Linares), Jed Smith and Themaister, with preset values by Sonkun | GPL-2.0+ |
| [CRT Guest noise function](platforms/shared/desktop/shaders/crt_guest_deconvergence.glsl) | Adapted from ChuckNorris | Public domain |
| [CRT Consumer and zfast CRT](platforms/shared/desktop/shaders/) | DariusG, libretro contributors and Greg Hogan (SoltanGris42) | GPL-2.0+ |
| [MMPX (via mGBA) and MMPX Enhanced](platforms/shared/desktop/shaders/mmpx_enhanced.glsl) | 2020 Morgan McGuire and Mara Gagiu, with adaptations by hunterk and CrashGG | MIT |
| [SGENPT-MIX](platforms/shared/desktop/shaders/sgenpt_mix.glsl) | 2011–2024 Hyllian | MIT |
| [CRT Lottes and Sharp Bilinear](platforms/shared/desktop/shaders/) | Timothy Lottes, rsn8887 and TheMaister | Public domain |

## Test tools

| Component | Copyright holders and contributors | License |
| --- | --- | --- |
| [RSJp-cpp JSON parser](tests/RSJparser.tcc) | 2018 Subhrajit Bhattacharya | GPL-3.0+ |
