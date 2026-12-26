# 7. Drawing and scrolling the background

The harbor has a long row of identical white crests. Suppose each crest fits in a square eight pixels on a side. With four bits per pixel a drawing takes 32 bytes. Placing 32 copies side by side would take 1,024 bytes. We can save space by keeping one drawing and writing its number 32 times. At two bytes per reference that takes just 96 bytes, including the drawing.

The square is a **tile**. The array of references is the **background attribute table** (BAT), often called the map. A reference gives a tile number and a choice of colors. Two parts of the sea can use the same drawing with different shades of blue.

## Finding a tile

The HuC6270 has a 16-bit connection to its video RAM. Each address selects a **word** of two bytes. The 64 KiB of VRAM therefore occupies word addresses `$0000–$7FFF`. Although the address registers hold 16 bits, there is no installed memory above this range. Keep addresses within it, including any automatic increments.

The map begins at word `$0000`. Consecutive words describe a row of tiles, followed immediately by the next row. If a row has `W` tiles, the address of column `a` in tile row `b` is `b × W + a`. The top left tile has coordinates (0, 0).

```text
one map word
15              12 11 10                              0
+-----------------+--+---------------------------------+
|  palette group  |0 |           tile number           |
+-----------------+--+---------------------------------+
```

Bits 0–10 select one of 2,048 tile positions, bits 12–15 select a background palette group and bit 11 should be zero. Multiply the tile number by 16 to get the first word of the drawing. The tile positions include the storage occupied by the map itself. The VDC simply interprets the same words differently depending on what it is fetching.

For a 64 by 32 map the first 2,048 words, `$0000–$07FF`, are map entries. The first free tile number is `$080`, at word `$0800`. Here is one possible arrangement. The divisions after the map are entirely up to the program.

| Word addresses | Contents | Space |
|---|---|---:|
| `$0000–$07FF` | 64 × 32 map | 4 KiB |
| `$0800–$3FFF` | 896 tile drawings | 28 KiB |
| `$4000–$7EFF` | 252 sprite cells | 31.5 KiB |
| `$7F00–$7FFF` | List of 64 sprites | 512 bytes |

Suppose the crest is tile `$0A0` in group 2. At column 5 of tile row 3 the VDC reads word `3 × 64 + 5 = $00C5`. The word there is `$20A0`. It points to a drawing at word `$0A00`.

## Reading eight pixels in two words

One way to store eight four-bit numbers would be to put two complete pixels in each byte. The VDC instead groups bits of the same weight. A byte holding bit 0 of each of the eight pixels forms one row of **bit plane** 0. Another byte holds all the bits of weight 2, and so on. The leftmost pixel occupies bit 7 in every byte.

Here is row 2 of the crest, with color numbers in decimal.

```text
column       0  1  2  3  4  5  6  7       byte
color        0  1  5  7 15  6  4  0
plane 0      0  1  1  1  1  0  0  0        $78
plane 1      0  0  0  1  1  1  0  0        $1C
plane 2      0  0  1  1  1  1  1  0        $3E
plane 3      0  0  0  0  1  0  0  0        $08
```

For row `r` from 0 to 7, the first word is at `base + r` and the second at `base + 8 + r`.

| Word address for row 2 | Low byte | High byte | Word value |
|---|---|---|---|
| `$0A02` | Plane 0 | Plane 1 | `$1C78` |
| `$0A0A` | Plane 2 | Plane 3 | `$083E` |

![The eight columns of one crest row, with the bits of column 2 highlighted across four bytes.](figures/planes.svg)

*Figure 7.1. Read along a row for a byte in memory. Read down a column for a pixel. The colors illustrate one possible palette.*

Trace the pixel at map position (42, 26). Dividing each coordinate by eight gives tile (5, 3) and leaves remainders (2, 2). The map lookup above supplies tile `$0A0`. Its row 2 comes from the two words in the table. At column 2, bit 5 of each byte gives 1, 0, 1, 0 from low plane to high. The color number is `1 + 4 = 5`. Group 2 turns this into index `$025` for the VCE. That is the entry we made yellow in [Chapter 6](06-raster.md).

Color zero makes a hole. Even in group 2 it contributes a transparent pixel. If nothing else shows there, the final background index is `$000`.

## Reaching the controller from the CPU

The CPU cannot put a VRAM word address directly on the video memory bus. Instead it selects a VDC register and transfers one byte at a time through two **data ports**. On a PC Engine these four offsets repeat throughout `$0000–$03FF` of hardware bank `$FF`. [Chapter 10](10-supergrafx.md) gives the SuperGrafx decoding.

| Offset | Write | Read |
|---|---|---|
| `$0000` | Register number in bits 0–4 | Status, acknowledging all six event flags |
| `$0001` | Unused | Unspecified value, leaves flags alone |
| `$0002` | Low byte of selected register | Low byte of VRAM read buffer |
| `$0003` | High byte of selected register | High byte of VRAM read buffer |

The selection persists. A write to one byte generally leaves the other byte alone. A few accesses also start operations. This is the complete set of assigned register numbers.

| Number | Name | Use |
|---|---|---|
| `$00` | MAWR | VRAM write address |
| `$01` | MARR | VRAM read address, high write starts a read |
| `$02` | VWR / VRR | VRAM data, high write sends a word, high read requests another |
| `$05` | CR | Display, interrupts and address increment |
| `$06` | RCR | Raster comparison, bits 0–9 |
| `$07` | BXR | Horizontal scroll, bits 0–9 |
| `$08` | BYR | Vertical scroll, bits 0–8, either write requests a reload |
| `$09` | MWR | Map size and memory access modes, bits 0–7 |
| `$0A–$0B` | HSR, HDR | Horizontal intervals |
| `$0C–$0E` | VSR, VDR, VCR | Vertical intervals |
| `$0F` | DCR | Transfer control, bits 0–4 |
| `$10–$11` | SOUR, DESR | Source and destination word addresses for a copy |
| `$12` | LENR | Word count less one, high write requests a copy |
| `$13` | DVSSR | Source word address of sprite list, high write requests a load |

Leave `$03`, `$04` and `$14–$1F` unused. Initialize the registers and the memory the picture will use. Most register values cannot be read back. For example, selecting BXR and reading the data ports returns the VRAM read buffer. A program that needs to change individual bits can keep copies in work RAM. If a handler changes the selected register, it must also know which number to restore.

### Writing the crest

The instructions `ST0`, `ST1` and `ST2` put an immediate byte directly into the select, low and high ports respectively. With the increment set to one word, this places the crest at columns 5 and 6.

```asm
    ST0 #$00
    ST1 #$C5
    ST2 #$00
    ST0 #$02
    ST1 #$A0
    ST2 #$20
    ST2 #$20
```

The first three instructions set MAWR to `$00C5`. The next selects VWR. Writing the low byte leaves `$A0` in a holding register. Writing the high byte starts the word write. The low byte stays available, so the final `ST2` sends the same word again at `$00C6`. A long run of unrelated words is a good use for `TIA`, which alternates its destination between `$0002` and `$0003`. Put the low byte of each word first in the source.

### Reading ahead

MARR and MAWR are independent. Writing the high byte of MARR requests a read and advances the read address by the selected increment. The VDC keeps the result in a one-word **read buffer**. With the hardware page mapped at `$0000`, this reads back the two map entries. Use absolute addressing for the four-digit port addresses.

```asm
    ST0 #$01
    ST1 #$C5
    ST2 #$00
    ST0 #$02
    LDA $0002
    LDX $0003
    LDA $0002
    LDX $0003
```

The first pair of loads takes `$A0` into A and `$20` into X. Reading the high byte starts the fetch from `$00C6`. The next pair replaces A and X with the two bytes of that word and requests one more word from `$00C7`. There is no initial word to discard. Repeated low reads return the same byte. Changing only MARR low affects the next fetch while the buffered word stays in place. Even a subsequent write to the original VRAM location leaves an already fetched word unchanged.

Selecting register `$02` matters. With another selection, data reads still return the buffer but never advance it. They can see an old word if a fetch is pending. With `$02` selected, either byte read waits as necessary. [Chapter 9](09-video-timing.md) follows that wait down to the clock.

## Choosing the map and the address step

The control register CR, number `$05`, brings together several independent functions. Set a single-bit enable to one to turn it on.

| Bits | Name | Effect |
|---|---|---|
| 0 | CC | Enable sprite 0 collision interrupt |
| 1 | OC | Enable sprite overflow interrupt |
| 2 | RC | Enable raster interrupt |
| 3 | VC | Enable vertical blank interrupt |
| 4–5 | EX | Leave zero on these consoles |
| 6 | SB | Show sprites |
| 7 | BB | Show background |
| 8–9 | TE | Leave zero on these consoles |
| 10 | DR | Leave zero on these consoles |
| 11–12 | IW | Address step for both MAWR and MARR |
| 13–15 | Reserved | Write zero |

IW values 0, 1, 2 and 3 add 1, 32, 64 and 128 words respectively. With a 64-tile map, IW = 2 makes successive writes at `$00C5`, `$0105` and `$0145` fill one column. The high byte of CR for this step is `$10`. A scrolling game can replace a whole column just beyond the screen by changing the address once. Restore the unit step for consecutive words. Allow a pending access to finish before changing IW.

The memory width register MWR, number `$09`, tells the VDC how to allocate its memory time and how to interpret the map. Clear its unused high byte.

| Bits | Name | Function |
|---|---|---|
| 0–1 | VM | Background, CPU and transfer access timing |
| 2–3 | SM | Sprite access timing and plane count |
| 4–6 | SCREEN | Width and height in tiles |
| 7 | CM | Plane pair for VM = 3 |

| SCREEN | Tiles | Pixels | Last map word |
|---|---|---|---|
| 0 | 32 × 32 | 256 × 256 | `$03FF` |
| 1 | 64 × 32 | 512 × 256 | `$07FF` |
| 2, 3 | 128 × 32 | 1,024 × 256 | `$0FFF` |
| 4 | 32 × 64 | 256 × 512 | `$07FF` |
| 5 | 64 × 64 | 512 × 512 | `$0FFF` |
| 6, 7 | 128 × 64 | 1,024 × 512 | `$1FFF` |

VM = 0 leaves frequent opportunities for CPU access. Modes 1 and 2 give fewer opportunities while retaining all four background planes. Mode 3 spends more time on each access. Only one pattern word fits alongside the map fetch. With CM clear the VDC reads planes 0 and 1, giving color numbers 0, 1, 2 or 3. With CM set it reads planes 2 and 3, giving 0, 4, 8 or 12. The bits keep their original weights. The crest pixel with color 5 becomes 1 or 4.

VM, SM and SCREEN are taken at `P(L + 6)` on the first line of vertical blank. For the 256-pixel example this is clock 164, also the last timely `z`. A program that waits for the blank interrupt before changing the map size has already missed that sample. CM is taken separately for every row, with the layer enables at `K(L − 1)` and a deadline two clocks earlier.

## Moving the view

Imagine the map rolled into a loop in both directions. Let X and Y be the map coordinates at the left of the current picture row. For screen pixel `x`, use `(X + x) mod map_width` and `Y mod map_height`, with both dimensions in pixels. On a 512-pixel map, X = 509 gives columns 509, 510, 511, 0, 1 and so on. The wrap stays on the same map row. The next tile after column 63 is column 0 of this row.

A **latch** holds a sampled value while its input changes. The horizontal scroll latch copies BXR at `P(L)` of each picture row. Either byte can change up to `z = P(L) − 2`. If a scroll from `$00FF` to `$0100` gets only its low byte in on time, the VDC samples `$0000`. The view jumps 256 pixels away from the intended position for one row.

The vertical coordinate has to advance even if the program never writes again. A counter supplies Y. On picture row 0 it loads BYR. On each later row it ordinarily increments by one. Writing either byte of BYR requests a fresh load, even if the value stays the same. On a later row the VDC loads the value **and takes the normal step**, giving `BYR + 1`. To start a panel at map line 0 halfway down the picture, write `$01FF`. The increment wraps to zero.

### How a row can repeat

The request and the value pass through separate steps. These are the times in the 256-pixel example.

| Action | Edge | Clock | Last timely z |
|---|---|---:|---:|
| Remember whether a reload was requested | `K(L − 1)` | 134 | 132 |
| Clear the request if one was seen | `K(L)` | 138 | 136 |
| Sample BYR for a reload and BXR for this row | `P(L)` | 140 | 138 |

Suppose an earlier write already requested BYR = 39 for a row below the top. A second write of the same value ends at clock 135. The VDC saw the first request. Its clear also removes the second. The row shows map line 40, followed by 41.

Delay the second write by one fast CPU cycle, to clock 138. The clear has passed. The current row still takes 39 and increments to 40. The second request survives, so the next row takes 39 and increments to 40 again. Two identical values have produced a repeated line. If there was no request at the first step, there is no conditional clear. A late request then waits for the next row.

## Editing a tile during scanout

A row can have old pixels on the left and new ones on the right. Every eight pixels the VDC needs a map word, then the drawing words it names. Each has a different last opportunity for the CPU to change it.

For X aligned to a tile boundary, count displayed tile columns `j` from zero. The following limits are CPU memory slots. If a mode offers no slot at a listed dot, the previous available slot is the last opportunity. For the first tile the clocks assume D = 4, L = 34 and VM = 0.

| Word changed | Last slot, in dots | Last request clock for j = 0 |
|---|---|---:|
| Map reference | `L + 4 + 8j` | 153 |
| Planes 0 and 1 | `L + 16 + 8j` | 201 |
| Planes 2 and 3 | `L + 18 + 8j` | 209 |

The first index will leave at clock 264. A request at 200 can still change its low planes even though the choice of tile is already settled. One at 205 can change the high planes alone. These are limits on a CPU write reaching memory in time. They tell us what the picture will contain without assigning a precise clock to every internal read.

---

[← From a clock to a picture](06-raster.md) · [Guide contents](README.md) · [Sprites and the cost of a crowded row →](08-sprites.md)
