# 6. From a clock to a picture

The white tower of the lighthouse stands straight above the harbor. To draw it on a television, the console sends white for a short time on each line that crosses the tower. If that time moves a little earlier on each successive line, the tower leans. If the starting time stays fixed but the white lasts twice as long, the tower doubles in width.

The successive horizontal sweeps form a **raster**. A pulse called horizontal sync tells the receiver when to start a new line. Vertical sync marks the return to the top of the picture. During the return the signal goes through **blanking**, an interval in which the receiver should draw nothing. A colored border can be visible between blanking and the edge of the game picture.

The HuC6260 **video color encoder** (VCE) provides the timing. It also makes the final color signal. Between those two jobs, the HuC6270 **video display controller** (VDC) must decide what to draw. It receives a clock for each pixel interval, or **dot**, and returns a number that selects a color.

```text
                     dot clock, horizontal and vertical sync
                +----------------------------------------------+
                |                                              v
master clock -> VCE                                         VDC <-> video RAM
                |                                              |
                +---- palette <------- 9-bit color index ------+
                         |
                         v
                   video output
```

This chapter follows the timing signals to the VDC and the indices back to the VCE. The next two chapters look inside the VDC.

## A line has a fixed duration

Count master clocks from the start of horizontal sync. The first clock is 0 and the last is 1364. At 21.47727 MHz the 1,365 clocks take about 63.56 microseconds. A fast CPU cycle takes three clocks, so there are exactly 455 such cycles per line. The CPU and video dividers can start in different phases. After power-on, a machine can have a CPU cycle boundary at clock 0, 1 or 2, followed by another every three clocks. The phase then repeats each line at high speed.

The VCE can divide the same master clock by four, three or two to make the dots. A smaller divisor gives shorter dots. The receiver still sweeps the same distance in the same time. This is how a row of 512 pixels can occupy the same width as a row of 256. The display changes its drawing speed while the receiver keeps its sweep speed.

The CPU reaches the VCE at offsets `$0400–$07FF` of hardware bank `$FF`. Only the bottom three address bits select a register, so the following group repeats every eight bytes.

| Offset | Write | Read |
|---|---|---|
| `$0400` | Control | `$FF` |
| `$0401` | Unused | `$FF` |
| `$0402` | Palette address bits 0–7 | `$FF` |
| `$0403` | Palette address bit 8 in bit 0 | `$FF` |
| `$0404` | Color bits 0–7 | Color bits 0–7 |
| `$0405` | Color bit 8 in bit 0 | Color bit 8 in bit 0 |
| `$0406–$0407` | Unused | `$FF` |

In the control byte, bits 0–1 select the dot clock (DCC), bit 2 selects the frame length (FL) and bit 7 selects monochrome output (BW). Write zero to bits 3–6. Keep a copy of the control byte in RAM if a program will change just one field.

| DCC | Clocks per ordinary dot, D | Dot frequency | Dots per settled line | Example picture width |
|---:|---:|---:|---:|---:|
| 0 | 4 | 5.369 MHz | 341 | 256 pixels |
| 1 | 3 | 7.159 MHz | 455 | 352 pixels |
| 2 | 2 | 10.739 MHz | 682 | 512 pixels |
| 3 | 2 | 10.739 MHz | Alternately 682 and 683 | Unstable edge positions |

The example widths are choices made in the VDC. The rest of the line gives the display circuits time for the borders, blanking and other work.

### Keeping the tower straight

With three clocks per dot, `455 × 3 = 1365`. The divider can run continuously. With four clocks per dot, `341 × 4 = 1364`. One clock remains. The same problem arises with two clocks per dot.

A two-bit divider counts from zero to `D − 1`. Each return to zero starts a dot. Near the start of sync it can hold its count for one extra clock. In a settled line with DCC 0 or 2, this makes one dot longer while the beam is blanked. Here are the counts, one per master clock.

```text
clock     0  1  2  3  4  5  6  7  8  9 10
DCC 0     3  0  1  2  3  3  0  1  2  3  0
DCC 1     1  2  0  1  2  0  1  2  0  1  2
DCC 2     1  0  1  0  1  1  0  1  0  1  0
```

The decision takes place on the step from clock 4 to clock 5. DCC 0 holds on count 3, DCC 1 on 0 or 1, DCC 2 on 1 or 3. DCC 3 never holds. This explains the two settings for division by two. With DCC 3 the edges alternate by one master clock on successive lines.

The condition also restores alignment after a change. Suppose DCC is now 0 and the count at clock 4 is 1. This line gets no extra clock. After 1,365 steps the count at the same point on the next line is 2. A line later it is 3. From then on the extra clock holds the alignment.

## Three instants in a dot

Number the new dots of the line from 0. A dot already in progress at sync belongs to the preceding line. In the unusual case of a dot starting exactly at clock 0, count that start with the preceding line too.

A counter can change on one edge of a clock while a data output changes on the other. We need three times to describe a dot numbered `n`. Let `B(n)` be its beginning, `K(n)` the control edge at which the VDC advances its counters and `P(n)` the pixel edge at which the index leaves the VDC. For a settled line from dot 2 onward the following expressions give master clocks. The D = 2 row applies to DCC 2. DCC 3 never settles.

| D | Beginning B(n) | Control K(n) | Pixel P(n) |
|---:|---:|---:|---:|
| 4 | `2 + 4n` | `2 + 4n` | `4 + 4n` |
| 3 | `2 + 3n` | `3 + 3n` | `4 + 3n` |
| 2 | `2 + 2n` | `2 + 2n` | `3 + 2n` |

For example, dot 34 with D = 4 begins at clock 138. Its control edge is also at 138. Its pixel edge is at 140. With D = 3, these three times are 104, 105 and 106. The distinction matters when a register write comes close to an edge.

![The clock numbers of dot 34 at three speeds, with beginning, control and pixel edges marked.](figures/dot.svg)

*Figure 6.1. Each box lasts one master clock. At D = 3 the control edge comes a clock after the beginning of the dot.*

We will use `z` for the end of a CPU access, including the extra video cycle and any waits. If a store is the last operation of an instruction, `z` is the first clock of the next instruction. A **deadline** is the last value of `z` that works. It can precede or follow a hardware edge because the address and data spend part of the access on the bus. Deadlines below assume the fast CPU unless stated otherwise.

### Changing speed during a line

The dot divider uses a new control setting at `z − 1`. The sync generator keeps counting master clocks. The remaining dots of this line can therefore be closer together or farther apart, and a VDC event still a hundred dots away changes its time on the CPU clock.

On a CoreGrafx, the divider checks for equality with the new terminal count. Suppose the count is 2 and D changes from 4 to 2. The new terminal count is 1. The divider proceeds to 3, then wraps to 0 because it has only two bits. The first dot after the change can thus begin later than a simple division suggests.

On a SuperGrafx, a write to the control byte restarts the divider even if the value stays the same. Away from the hold, a nonzero count goes to zero and a zero count advances to one. On this model even a write intended only to change BW can move the picture.

Both machines apply the hold rule at clock 5 using the setting active in that clock. If DCC changes from 2 exactly at that step with an odd count, treat the old count as 3 before applying the new hold rule. Allow several lines for alignment to settle after a switch.

## How the VDC positions a row

The VDC counts groups of eight dots called **characters**. This unit matches the width of one background tile. Two numbered registers set the lengths of four successive intervals. The CPU writes the register number to a selector port and sends the low and high bytes to two [data ports](07-background.md#reaching-the-controller-from-the-cpu). The field names below give the delay before display (HDS), display width (HDW), delay after display (HDE) and sync width (HSW).

| In order of use | Register | Bits | Length in characters |
|---|---|---|---|
| Delay before display | HSR `$0A` | 8–14 | HDS + 1 |
| Display width | HDR `$0B` | 0–6 | HDW + 1 |
| Delay after display | HDR `$0B` | 8–14 | HDE + 1 |
| Sync interval | HSR `$0A` | 0–4 | HSW + 1 |

Clear unused bits. The VCE supplies the physical sync pulse. These lengths control the VDC's own progress through the line. It loads a length when that interval starts. For a start at dot `n` the write deadline is `K(n) − 2`. A change to HDW during HDS can affect the current line. Once HDW has started, that interval runs with the value it already loaded.

The VDC resets the character phase to zero at dot 2. Usually it then counts one character before starting HDS, which puts the start `S` at dot 10. A line with seven dots left over from the character groups makes it count one extra character, so `S` is 18. The remainder depends on the line just completed.

| D | Complete characters | Remaining dots | S on the next steady line |
|---:|---:|---:|---:|
| 4 | 42 | 5 | 10 |
| 3 | 56 | 7 | 18 |
| 2 | 85 | 2 | 10 |

Call the first dot of HDW `L` and the first dot after it `E`. The VDC needs 31 dots to get from the start of display work to the first picture index. This delay applies to both edges of the row.

```text
L = S + 8 × (HDS + 1)
E = L + 8 × (HDW + 1)

display work      L  through E − 1
pixel indices     L + 31 through E + 30
```

With HSR = `$0202` and HDR = `$031F` at D = 4, HDS is 2 and HDW is 31. The display work starts at dot `10 + 24 = 34` and ends as dot 290 starts. Pixel 0 leaves at `P(65) = 264`. Pixel 255 leaves at `P(320) = 1284`. Moving HDS by one step moves both by 32 master clocks.

| D | HSR | HDR | Width | L | E | Dots carrying the picture |
|---:|---|---|---:|---:|---:|---|
| 4 | `$0202` | `$031F` | 256 | 34 | 290 | 65–320 |
| 3 | `$0303` | `$062B` | 352 | 50 | 402 | 81–432 |
| 2 | `$0B02` | `$053F` | 512 | 106 | 618 | 137–648 |

### When the line does not fit

If HSW finishes before the VCE forces a restart, the VDC goes straight into HDS again. With the 256-pixel settings, reduce HDW to 11. The four intervals now total `3 + 12 + 4 + 3 = 22` characters. A second HDW starts at dot `34 + 176 = 210`. The vertical counter takes two steps in one television line.

At the other extreme, the restart at S cuts short the current interval. If it cuts HDS, the VDC never began that row. If it cuts HDW, use S as the end of display work. If it cuts HDE or HSW, the display interval already ended. Remember the partial character discarded at dot 2. For a line of `q` dots, a calculated L beyond `q + 3` is too late to start the row. At D = 4, for instance, L = 346 runs past that limit. The delayed events near a cut have another constraint which we will meet in [Chapter 9](09-video-timing.md).

## Building a frame

The VCE counts whole lines. A new picture starts at the same horizontal phase each time, so the scan is progressive. With FL clear there are 262 lines, or 357,630 clocks, about 60.05 frames per second. With FL set there are 263 lines, or 358,995 clocks, about 59.83 frames per second. For a frame of `N` lines, number them from 0 and place the start of vertical sync at clock 0 of line `N − 3`. Line 0 follows three lines later.

The VCE looks at FL at clock 28 of line 255. A zero settles the length at 262. A one makes it look again at clock 28 of line 256. If FL is still one, the frame has 263 lines. If it has become zero, the frame lasts **264 lines**. With the CPU at high speed, the control byte reaches this circuit at `z − 5`. The sample uses the value present before clock 28, so a write ending at 32 is in time and one ending at 33 is late.

The VDC advances its own vertical sequence at `K(L)`, once per HDW start. It takes each new length as that part begins, with a write deadline of `K(L) − 2`.

| Part | Register | Bits | Length in normal lines |
|---|---|---|---|
| Sync interval | VSR `$0C` | 0–4 | VSW + 1 |
| Top margin | VSR `$0C` | 8–15 | VDS + 1 |
| Display | VDR `$0D` | 0–8 | VDW + 1 |
| Bottom margin | VCR `$0E` | 0–7 | VCR + 1 |

Vertical sync forces the next step into VSW. If the bottom margin runs out first, the VDC begins another VSW on its own. A slightly generous bottom margin lets the external sync end the sequence.

Consider VSR = `$1702`, VDR = `$00DF` and VCR = `$000C` in a 263-line frame. The VDC counts 3 lines of sync, 24 of top margin and 224 of display. The programmed 13 lines of bottom margin end after 12 because the next sync arrives.

| Physical lines | Vertical counter | What happens in the picture |
|---|---|---|
| 260–262 | VSW | Sync |
| 0–23 | VDS | Top margin |
| 24 | First line of VDW | Prepare row 0 |
| 25–247 | Remaining VDW | Show rows 0–222 |
| 248 | First line of VCR | Show row 223 |
| 249–259 | Rest of VCR | Vertical blank begins on line 249 |

The first picture row arrives a line after VDW starts. The VDC needs the end of line 24 to prepare the moving objects for row 0. The final row follows the same delay. This is why the **vertical blank** used to start memory transfers begins well before the physical vertical sync. If the programmed picture is too tall, sync still forces VSW. With this VSR the counter can reach at most 236 picture rows in 263 lines, or 235 in 262. The last counted row can fall in blanking.

## Turning an index into a color

The VDC sends nine bits. A table inside the VCE, the **palette**, uses those bits as an address. Each of its 512 entries holds another nine bits. These are three intensity codes, each ranging from 0 to 7.

```text
bit         8   7 6 5 4   3 2 1 0
index       S   palette   color number

bit         8 7 6   5 4 3   2 1 0
entry       green   red     blue
```

The index bit S selects the background half (0) or sprite half (1). Each half contains sixteen groups of sixteen colors. The drawing supplies the low four bits. Within a drawing, color number zero lets something behind it show through. When everything inside the picture is transparent the VDC supplies `$000`. Around the picture it supplies `$100`. Both are ordinary programmable colors at the VCE. This leaves 240 nonzero drawing colors per half, plus those two special entries, or 482 selectable entries in a normal picture including its border.

To make background color 5 of group 2 bright yellow, the index is `$025`. Green and red are both 7 and blue is 0, so the entry is `7 × 64 + 7 × 8 = $1F8`. With hardware mapped at CPU address `$0000` the program can write it as follows. Use absolute addressing for the four-digit port addresses.

```asm
    LDA #$25
    STA $0402
    STZ $0403
    LDA #$F8
    STA $0404
    LDA #$01
    STA $0405
```

Either byte changes independently. After the first data write the new red, blue and two low green bits coexist with the old high green bit. A read or write at `$0405` advances the address by one and wraps from `$1FF` to `$000`. An access to `$0404` leaves the address in place. Mask a high-byte read with `$01`. The other bits read high on a PC Engine and can depend on previous bus traffic on a SuperGrafx.

BW selects monochrome video without rewriting the palette. The receiver's color detection can take several frames to settle, so a brief change may have little visible effect on a composite display.

## Why a palette write can stretch a pixel

Several indices can be on their way through the color circuit together. This is a **pipeline**. The VCE can accept a new index every dot, even though each one takes several dots to produce a color. For a settled line let `U` be the beginning of a pixel's use of the palette and `V` the time its color reaches the output, apart from a common analog delay.

| D | U | V | Time from U to V |
|---:|---|---|---:|
| 4 | B + 4 | B + 14 | 10 clocks |
| 3 | B + 3 | B + 11 | 8 clocks |
| 2 | B + 1 | B + 6 | 5 clocks |

Suppose the left edge of the white tower falls at pixel 0 of the 256-pixel picture. Dot 65 begins at 262, the VDC sends its index at 264, palette use begins at 266 and white appears at 276. The next color can replace it at 280.

![Three staggered intervals for display work, the VDC indices and the VCE colors on a 256-pixel line.](figures/line.svg)

*Figure 6.2. The bar ends mark the first clock outside each interval. The last index starts at 1,284 and the last color at 1,296. The colored row ends at 1,300.*

The CPU gets priority when it selects the VCE, even to read an unused port. If this selection overlaps any part of the interval from U up to V, the pixel loses its turn. The output holds the preceding color. Let `c` be one CPU cycle in master clocks. The right edge of each selection interval below is excluded.

| CPU operation | Selection interval |
|---|---|
| Ordinary byte read or write | `[z − 2c, z)` |
| Read, modify and write, z at the end of the write | `[z − 5c, z)` |
| Block transfer, each source byte in the VCE | `[z − 3c, z)` |
| Block transfer, each destination byte in the VCE | `[z − 3c, z + 2c)` |

Take a fast store ending at clock 600 with D = 4. Selection occupies clocks 594 through 599. Dot 144 uses the palette from 582 to just before 592 and succeeds. Dots 145 through 148 start using it at 586, 590, 594 and 598. All four overlap selection. Dot 149 starts at 602 and succeeds. The color of dot 144 remains from clock 592 until 612, five pixels wide.

![A CPU write from clock 594 to 600 overlaps four successive palette lookups. Dot 144 keeps its color until dot 149 succeeds.](figures/palette.svg)

*Figure 6.3. Each bar spans one use of the palette. The orange segment shows how much of that interval the CPU takes. Even a partial overlap loses the whole lookup.*

A fast block transfer to the VCE leaves just two CPU cycles, six clocks, between successive selections. With D = 4 or 3 a whole pixel cannot get through that gap. One color can stretch across much of a line. Even the last cycle of a block transfer can select the VCE if the *next* source address falls in its range. The CPU puts that address on the bus in advance.

At low CPU speed the selection intervals are longer. A pixel beginning palette use exactly as selection ends can also be lost, consistently at D = 2 and less predictably at the other rates. During a dot clock change the pipeline runs on the changing dot clock. The steady-line offsets then cease to give precise boundaries. For an uninterrupted picture, load long runs of colors during the vertical blank.

---

[← The timer and interrupts](05-interrupts.md) · [Guide contents](README.md) · [Drawing and scrolling the background →](07-background.md)
