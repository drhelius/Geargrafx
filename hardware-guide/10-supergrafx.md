# 10. Two displays in the SuperGrafx

Watch the harbor through a gap in a fence. As the view moves sideways, the fence passes quickly, the boats pass more slowly and the lighthouse barely moves. Several speeds give the scene depth. This effect is called **parallax**. It is easy to scroll two strips of one background at different speeds if one strip lies above the other. The fence poses a different problem. We must see the harbor through its gaps on the very same row.

The SuperGrafx has two complete HuC6270 display controllers. One can draw the fence, the other the harbor. Each has a map, a scroll position, a sprite table and 64 KiB of VRAM. A third chip, the **HuC6202 video priority controller** (VPC), chooses between the two results on each dot.

![Two separate VRAM buses and controllers feed nine-bit indices to the HuC6202. One index goes on to the palette.](figures/dual.svg)

*Figure 10.1. The two paths meet after each controller has selected its own pixel. Both controllers follow the timing of the color encoder.*

There are two sets of video memory addresses and one palette. Word `$4000` in A can contain a fence post while word `$4000` in B contains a boat. Both controllers can use index `$139`, but the VCE will give that index the same red wherever it came from. A program that needs two different reds assigns them different indices.

## Address selection

The CPU still has one data bus. The low five address bits now divide the first part of the hardware page into groups of 32 bytes. This group repeats through offset `$03FF` of bank `$FF`.

| Offsets | Circuit |
|---|---|
| `$0000–$0003` and `$0004–$0007` | VDC A and a mirror of its four ports |
| `$0008–$000F` | VPC |
| `$0010–$0013` and `$0014–$0017` | VDC B and a mirror of its four ports |
| `$0018–$001F` | Unassigned, reads give `$FF` |

Each VDC uses the ports of [Chapter 7](07-background.md). It remembers its own selected register, addresses, read buffer and increment. One can be receiving a column of map entries with an increment of 64 while the other receives consecutive pattern words. The two video memories also have separate DMA circuits. A copy on A moves words within A's memory. To move data from one controller to the other, pass it through the CPU interface.

The SuperGrafx also has more work RAM on the CPU bus. Banks `$F8–$FB` provide four distinct 8 KiB blocks, a total of 32 KiB. This makes room for such things as two lists of sprite positions and tables of changes for individual picture rows.

### The priority controller registers

| Offset | Name | Bits | Function |
|---|---|---|---|
| `$0008` | PR1 | 0–3 | Rule inside both windows |
| `$0008` | PR1 | 4–7 | Rule inside window 2 alone |
| `$0009` | PR2 | 0–3 | Rule inside window 1 alone |
| `$0009` | PR2 | 4–7 | Rule outside both windows |
| `$000A` | WD1 low | 0–7 | Window 1 end, bits 0–7 |
| `$000B` | WD1 high | 0–1 | Window 1 end, bits 8–9 |
| `$000C` | WD2 low | 0–7 | Window 2 end, bits 0–7 |
| `$000D` | WD2 high | 0–1 | Window 2 end, bits 8–9 |
| `$000E` | ST | 0 | Destination of the three immediate video stores |
| `$000F` | — | — | Unused, reads as zero |

Each byte can be read back. Unused bits read as zero. Initialize the active registers before displaying the picture. The register value and the copy currently controlling the picture can differ for part of a line.

The HuC6280 has three immediate stores to a display controller. Which one should receive `ST0`, `ST1` and `ST2`? A zero in ST sends them to A and a one sends them to B. The next instruction already uses the new choice, even when the CPU has mapped something else into its first page. Ordinary instructions such as `STA` and `TIA` always follow their mapped addresses. Here is a sequence with hardware bank `$FF` at `$0000`. Use absolute addressing for the four-digit port addresses.

```asm
    LDA #$01
    STA $000E
    ST0 #$07
    ST1 #$20
    ST2 #$00
    LDA #$07
    STA $0000
    STZ $0002
    STZ $0003
```

The first five instructions give B a horizontal scroll of 32. The remaining four set A's scroll to zero and leave the immediate stores directed to B. A handler that changes ST should save and restore it. If the handler also selects other registers on either VDC it must restore those selections separately.

## Choosing one of two pixels

The VPC sees the two nine-bit indices at the same instant. By then each VDC has already resolved its own sprite order and background priority. The VPC can determine two things from each index.

- If bits 0–3 are all zero, the pixel is transparent for this comparison.
- Otherwise bit 8 distinguishes a sprite (1) from a background pixel (0).

For example, `$139` is an opaque sprite pixel, `$025` an opaque background pixel. Both `$000` from a hole inside a picture and `$100` from its border count as transparent. The distinction between them will matter once the VPC forwards one to the palette.

Each rule in PR1 or PR2 occupies four bits. Number the bits within the selected group from zero. Bit 0, EA, admits A. Bit 1, EB, admits B. Bits 2–3 select the comparison mode.

| EB | EA | Index sent to the palette |
|---:|---:|---|
| 0 | 0 | `$000` |
| 0 | 1 | A's index, even if transparent |
| 1 | 0 | B's index, even if transparent |
| 1 | 1 | Result of the mode comparison |

If both are admitted, a transparent A always lets B through. With opaque A, the ordinary rule selects A. Mode 1 makes an exception for a B sprite against A background. Mode 2 makes an exception for B background against an A sprite. Mode 3 behaves like mode 0. Here is the full decision table. BG and SP mean opaque background and sprite pixels.

| A | B | Modes 0 and 3 | Mode 1 | Mode 2 |
|---|---|---|---|---|
| Transparent | Transparent | B | B | B |
| Transparent | BG | B | B | B |
| Transparent | SP | B | B | B |
| BG | Transparent | A | A | A |
| BG | BG | A | A | A |
| BG | SP | A | B | A |
| SP | Transparent | A | A | A |
| SP | BG | A | A | B |
| SP | SP | A | A | A |

A single example shows why the order of the circuits matters. Let A supply a solid patch of water. B has the boat behind its own pier, with SPBG clear. Use mode 1 so that a sprite from B can cover A's water.

```text
position along row             0       1       2       3
A background                 water   water   water   water
B background                  pier    hole    hole    pier
B sprite                      boat    boat    boat    boat
index chosen inside B         pier    boat    boat    pier
final picture                water    boat    boat   water
```

B sends the pier wherever the pier is opaque. A wins those background comparisons. In the two gaps B sends the boat, which wins in mode 1. The pier has hidden part of the boat without a single pier pixel reaching the television.

The first row of the decision table explains another useful effect. Give B a narrower display than A. Where A has a hole and B is already in its border, B wins with index `$100`. A hole a few dots farther in may meet B's transparent picture and show `$000`. Programming those two colors differently makes the edge of B visible through A.

## Dividing a line into regions

A **window** starts at horizontal sync and extends through a programmed dot. WD1 and WD2 give the last included dots, each in the range 0–1023. The VPC counts from sync because the two VDCs may disagree about where the picture starts. For a width value W, dot W is inside and dot `W + 1` is outside.

Since both windows start together, a line can contain at most three regions. With WD1 smaller than WD2 the line runs through these rules.

```text
dot       0                WD1      WD1+1           WD2      WD2+1
          |--- both ---------|        |--- 2 only ----|        |--- neither --->
rule           PR1 low                   PR1 high                   PR2 high
```

Reverse the two widths and the middle region uses PR2 low. Equal widths skip the middle region. The windows also apply in the border. Starting a second HDW in one physical line leaves the window counter running. Only horizontal sync restarts it.

The first picture pixel from either VDC comes at dot `L + 31` of that controller. To find the first outside pixel, subtract this start from `W + 1`. The usual geometries give the following conversions.

| Picture | First picture dot | First outside pixel x | W to cover exactly the picture through its last pixel |
|---|---:|---|---|
| 256 pixels | 65 | `W − 64` | `$140` |
| 352 pixels | 81 | `W − 80` | `$1B0` |
| 512 pixels | 137 | `W − 136` | `$288` |

At 256 pixels a value of `$040` ends just before pixel 0. A value of `$041` includes exactly that first pixel. Neither value has a special disable function. Move the display itself and their effects change. A change to the shared dot rate during the line can also move an upcoming window edge in time.

### A strip of harbor through a fence

Suppose A supplies the fence and B supplies the harbor. On one row we want B alone from pixel 80 through 175 inclusive and A alone on either side. Use the 256-pixel geometry.

1. For the first outside pixel of window 1 at 80, set WD1 to `80 + 64 = 144`, or `$090`.
2. For the first outside pixel of window 2 at 176, set WD2 to `176 + 64 = 240`, or `$0F0`.
3. Select A alone inside both windows, rule `$1`. Where only window 2 applies, use rule `$2` to show B. Together these make PR1 = `$21`.
4. Select A alone outside both. PR2 = `$12` does that and also selects B alone where only window 1 remains, ready for a reversal of the two ends.

Pixel 79 is dot 144. It still uses the first rule. Pixel 80 is dot 145 and changes to B. Pixel 175 is dot 240, the last dot that takes B. Pixel 176 returns to A. These choices precede the color pipeline, so its common delay leaves the width of the strip at 96 pixels.

![A fence on either side of a strip of harbor extending from column 80 through 175.](figures/windows.svg)

*Figure 10.2. The boundaries are 96 pixels apart. Each label names the windows that still apply and the controller visible there.*

Change the two ends on every row and the strip can widen and narrow to form a round opening. To use priority within the opening, change its rule from `$2` to `$7`. That enables both inputs with mode 1, admitting the boat over the fence where B actually sends a sprite.

## Which line receives a change?

At horizontal sync the VPC copies PR1, PR2 and the four bytes of WD1 and WD2. That copy governs the whole line. The CPU can immediately read back a new value written during the line, while the pixels continue using the old one. The two bytes of a width are independent. If the low byte of a change from `$0FF` to `$100` arrives in time and the high byte is late, one line uses `$000`.

With sync at clock 0, a fast write ending at −5 or earlier is in time for the line beginning there. One ending at +1 or later affects the following line at the earliest. Treat the intervening clocks as uncertain. The ST selector has a separate path and no line delay.

At 256 pixels the usual raster request is at clock 1230. The next sync is at 1365, so a safe write must finish by 1360. There are 130 master clocks, just over 43 fast CPU cycles, before that deadline. The CPU spends eight cycles entering the handler and must first finish the current instruction. A handler that has time to update BXR can still be late for the VPC. For a complicated change, prepare the values earlier and write them during the line preceding the desired result.

## Independent memories, shared interrupt

Hiding B in every rule leaves its memory accesses, DMA and interrupts running. A pending CPU request on A can delay another VRAM access on A, while a request on B can proceed independently. VPC register accesses cost the fixed extra video cycle and incur no VRAM waits. For a waiting VDC access the SuperGrafx permits the CPU to continue one master clock later than the PC Engine. This costs a full extra CPU cycle only when it crosses a cycle boundary.

The sprite limits also apply independently. At 256 pixels with both controllers in sprite mode 0, each can prepare sixteen cells, for 32 across the two controllers. Set B to sprite mode 2 and its limit drops to eight while A keeps sixteen. There is no collision detector across controllers. A's sprite 0 can touch B's boat on screen without either reporting contact.

The VPC combines the two interrupt signals into **IRQ1**. With matching geometry the controllers can request the same row in the same CPU cycle. Reading status at `$0000` clears only A's flags. B can still hold IRQ1 active. A handler can read `$0000` and `$0010` once each, save both bytes and process all reported causes. Later events can still make another request, including the repeated sprite table completion described in [Chapter 9](09-video-timing.md).

The same clock drives the two displays all the way through this example. Their different scroll rates, memory budgets and even widths come from their own registers. At the final decision the VPC needs only the two indices, the current dot and four rule bits.

---

[← Sharing video memory and timing an interrupt](09-video-timing.md) · [Guide contents](README.md) · [Six voices inside the processor →](11-sound.md)
