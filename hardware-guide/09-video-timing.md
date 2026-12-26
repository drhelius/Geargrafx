# 9. Sharing video memory and timing an interrupt

The program has moved the boat. It writes the new position into the sprite list as soon as the VDC announces vertical blank. The write succeeds, yet the next picture still shows the old position. Where did the time go?

There are three separate events. The CPU hands a word to the VDC. The VDC finds time to write that word to VRAM. A transfer copies the list from VRAM into the internal sprite table. In this example the transfer has already taken control of memory by the time the CPU learns about the blank. The new position must wait another frame.

This chapter follows the three events on one clock scale. We use the notation of [Chapter 6](06-raster.md). Dot `n` starts at `B(n)`, the control edge is `K(n)` and the pixel edge is `P(n)`. The display work runs from dot L up to E. A CPU access ends at master clock `z`, including the fixed video cycle and all additional waits. The detailed CPU deadlines below assume high speed.

## The dots that count

VRAM can serve one operation at a time. The circuit that decides which operation gets a turn is an **arbiter**. It follows the phase of a character, the group of eight dots used by the VDC. Call the phase `C`. From dot 2 onward it is `(n − 2) mod 8`. In dots 0 and 1 it continues from the preceding line. If that line had `r` dots left after the last complete character, use `(n + r − 2) mod 8` for these two dots.

Resetting the phase at dot 2 repeats some values. The memory sequence pauses while those values pass again. It helps to draw the first few dots of a steady line at D = 4.

```text
dot           0  1  2  3  4  5  6  7  8  9 10 11 12
phase C       3  4  0  1  2  3  4  5  6  7  0  1  2
memory        +  +  .  .  .  .  .  +  +  +  +  +  +
```

A plus sign marks an **active dot**. A period marks an **idle dot**. These names describe the memory sequence. The television scan continues through every dot.

| D | Idle dots | Active dots per steady line |
|---:|---|---:|
| 4 | 2–6 | 336 |
| 3 | 2–8 | 448 |
| 2 | 2–3 | 680 |

For example, the active dot following dot 340 at D = 4 is dot 0 on the next line. Three active dots after 340 we reach dot 7, having counted 0, 1 and 7. A memory operation already in progress takes correspondingly longer in master clocks. In formulas for memory operations, add distances in active dots, carrying into the next line when necessary.

## The CPU leaves a request

Writing the high byte of VWR requests a word write. Writing the high byte of MARR requests a read. Both requests reach the arbiter at `z`. Reading the high data port with register `$02` selected requests the next word at `z − 1`.

The VDC can hold **one pending CPU request**. The instruction that leaves it can finish. The CPU may then calculate a position, select another VDC register, change a scroll value or read status while the word is still waiting. If the CPU writes either byte of MAWR, MARR or VWR, or reads either data port with `$02` selected, that access must wait for the pending request. This also keeps a new address from taking the place of one still needed for a write.

A **slot** is a possible admission time for a CPU request. For a slot at dot `n`, a request arriving by `P(n) − 3` can use it. A request one clock later has to find another slot. The two low bits of MWR, the VRAM mode VM, determine the candidates and how long completion takes.

| VM | Candidate phases C outside background fetches | During background fetches | Active dots to finish a write | To finish a read |
|---:|---|---|---:|---:|
| 0 | 0, 2, 4, 6 | 0, 2, 4, 6 | 3 | 4 |
| 1, 2 | 0, 2, 4, 6 | 6 | 3 | 5 |
| 3 | 2, 6 | None | 7 | 9 |

The table shows why the time between slots can be shorter than the time to finish one request. A slot gives a possible start. The CPU must still wait for the old request to clear before submitting a second one.

### Reservations for the picture

Use the following steps for a regular picture row. In VM = 3 a long memory access needs four extra active dots of clearance. Define `q = n + 4` in that mode and `q = n` otherwise.

1. For `L + 2 < q ≤ E + 18` use the background column of the slot table. Elsewhere use the ordinary column.
2. Remove the time reserved for sprite fetches. From [Chapter 8](08-sprites.md), let `F` be the free active dots, `t` the dots per cell and `s` the number of qualifying cells for the upcoming row. The reservation lasts `H = min(F, min(16, s) × t)` active dots. A slot is blocked if `0 < q − (E + 18) ≤ H`. Carry this count through sync if necessary.
3. Remove idle dots and the time claimed by internal transfers.

At D = 4, L = 34 and E = 290, the background occupies 272 active dots. In VM = 0 there is still a CPU slot every other dot in that interval. In VM = 3 the last candidate before it is dot 32 because `32 + 4 = 36` and phase C is 6. With no sprites, dot 308 is the first candidate after it. The two slot deadlines are 129 and 1233. Missing the first by one clock can leave the request waiting more than 360 fast CPU cycles just to start.

### When the CPU can continue

Let a request take slot `n` and let `w` be the duration from the table. The status bit BSY normally clears at `P(n + w)`. The earliest end of a waiting CPU access is three clocks later on a PC Engine and four later on a SuperGrafx. When completion lands on the stretched dot 0 at D = 4, use clock 7 for the PC Engine and 8 for the SuperGrafx. Allow a clock of uncertainty in the BSY transition on that long dot.

The actual access can end only on a CPU cycle boundary. Round the earliest permitted time up to an available boundary, using the phase of this CPU. At low speed the CPU waits in units of twelve clocks. The precise offsets inside a slow VRAM access are less well determined.

Take D = 4, VM = 0 and a fast CPU whose cycle boundaries include clock 402. Suppose a high-byte write ends there, followed immediately by `ST1` to load the next low byte.

| Master clock | Event |
|---:|---|
| 401 | Dot 100 closes its slot |
| 402 | The word write arrives one clock late |
| 409 | Dot 102 accepts it, since `P(102) − 3 = 409` |
| 417 | The following five-cycle `ST1` would normally finish here |
| 424 | Three active dots after slot 102, `P(105)` clears BSY |
| 427 | The PC Engine permits the waiting access to finish |
| 429 | First available CPU boundary, so `ST1` finishes |

![A write at 402 misses the slot at 401. The next store has four extra cycles before it finishes at 429.](figures/wait.svg)

*Figure 9.1. Slot acceptance, word completion and release of the waiting CPU access fall at different clocks. The blue numbers are CPU cycle boundaries.*

The CPU has waited four cycles, at 417, 420, 423 and 426. Four cycles of useful work between the writes could have occupied that time. A read requested by MARR at 402 would take one more dot, moving release to 431 and completion of the waiting access to 432.

## Releasing the whole memory

Clearing the two layer bits in CR during a picture hides the background and sprites. The VDC sends index `$000` inside the picture. The memory reservations remain. Hidden sprites still cost fetch time even though they generate neither collision nor overflow reports.

There is another opportunity to turn the layers off. At `K(L − 1)` on the last line of VSW the VDC looks at both BB and SB. If both are clear, it enters **burst mode** for the coming frame. The decision has a write deadline two clocks before that edge. In our 263-line example the decision is on line 262 at clock 134 and the deadline is 132. Even with a one-line VSW the decision occurs on that line.

In burst mode the VDC fills the screen with the border index `$100`. It releases the picture reservations and allows internal VRAM copies to run throughout the frame. Raster and blank interrupts continue. Setting BB or SB later in that frame cannot bring the picture back until the next decision. A program loading a new harbor scene can use this interval to prepare an entire map.

## Letting the VDC move words

A **direct memory access** (DMA) circuit moves data without the CPU issuing a load and a store for each word. The VDC can copy a sequence within VRAM or load the 256-word sprite table from VRAM. Both operations take the memory slots away from the CPU. The CPU itself can keep running. It can even leave one request pending and continue until it next needs the same interface.

The transfer control register DCR is register `$0F`. Each field is independent. Clear bits 5–15.

| Bit | Name | Effect when set |
|---:|---|---|
| 0 | DSC | Request an interrupt at the end of a sprite table load |
| 1 | DVC | Request an interrupt at the end of a VRAM copy |
| 2 | SI/D | Decrement the source address after a word, otherwise increment |
| 3 | DI/D | Decrement the destination address after a word, otherwise increment |
| 4 | DSR | Load the sprite table at every vertical blank |

### A copy within VRAM

Set SOUR (`$10`) to the starting source word and DESR (`$11`) to the starting destination word. LENR (`$12`) holds the 16-bit count less one. Writing its high byte requests the copy. A zero value copies one word. A count field of `$FFFF` describes 65,536 word operations, more than the installed VRAM can hold.

The order matters when regions overlap. Suppose words `$0100–$0103` contain A, B, C and D and we want the same sequence one word higher. A forward copy writes A over B, then reads that new A and writes it over C. Repeating the operation fills all four destinations with A. For a move preserving the sequence, set both direction bits, start SOUR at `$0103` and DESR at `$0104`, and write `$0003` to LENR. The first word moved is D and the last is A.

After a complete copy the addresses point one step beyond the last words in the chosen directions. Another LENR write can continue from there. LENR itself has counted down to `$FFFF`. Writing only its high byte with zero now requests 256 words.

A request made during ordinary picture rows waits for the first line of vertical blank. While waiting it uses the latest addresses, length and control settings. In blank or burst mode a request can take the next eligible word start. For the common CoreGrafx timing this is the first eligible dot `n` with `K(n) − 3 ≥ z`. A Japanese PC Engine Duo timing allows `K(n) − 2 ≥ z`.

### Word rate and completion

Let `T` be the number of active dots per word. Both DMA operations have the same rate. The phase column gives the allowed starts of words.

| VM | T | Phase C | Words per whole line at D = 4 | D = 3 | D = 2 |
|---|---:|---|---:|---:|---:|
| 0, 1, 2 | 4 | 3 or 7 | 84 | 112 | 170 |
| 3 | 8 | 1 | 42 | 56 | 85 |

For a transfer waiting at the start of blank, the decision is at `P(L)`. The first word begins at `f = L + 3` for T = 4 or `f = L + 1` for T = 8. Successive words start T active dots apart. After the last one the circuit needs time to finish writing and signal completion. For M words the completion dot is

```text
m = f + M × T + T/2 + 2
```

Count active dots. The normal request time is `K(m)`. The last CPU slot before a transfer has `P(n) − 3 ≤ K(f) − 3`. The first one after it must have `P(n) − 3 > K(m) − 3` as well as being an available slot.

There is an edge case at horizontal sync. If a transfer word start, sprite table address sample or transfer completion falls on the first active dot after the pause, `r + 2`, use the corresponding edge of dot 2 for that event. Subsequent spacing still counts from `r + 2`. At D = 3 a word due on dot 9 can thus start at `K(2) = 9`, with the next word four active dots later on dot 13.

### Loading the sprite table

Write the source word address to DVSSR (`$13`). Writing the high byte while idle requests one load at the next vertical blank. The low byte alone changes the address. Set DSR in DCR to repeat the transfer automatically. Without another transfer the working table retains its contents.

The VDC decides to start the transfer before it samples the source address. Here is the beginning of blank on line 249 in the 256 by 224 example, with VM = 0.

| Clock | What happens |
|---:|---|
| 140 | `P(L)` checks the request and DSR. A write ending now qualifies |
| 145 | Last CPU slot deadline for changing the list in VRAM |
| 150 | `K(37)` starts the transfer sequence |
| 164 | `P(L + 6)` samples VM, SM and SCREEN and can request the blank interrupt |
| 170 | Last timely end of a write changing the address of this load |
| 172 | `P(L + 8)` takes the address from DVSSR |

The early word start marks the reservation of the transfer machinery. The later address sample explains why a change to DVSSR can redirect a load whose request is already settled. Once a load is running, avoid relying on another high-byte write to queue a second one. Wait for completion before requesting the next manual load.

This answers the question about the boat. The blank interrupt at 164 already comes nineteen clocks after the last opportunity to change the list. Prepare the list during the preceding picture, or deliberately accept one more frame of delay. A second list in another part of VRAM lets the program choose a complete one by changing DVSSR in advance.

For 256 words at T = 4, `m = 37 + 256 × 4 + 2 + 2 = 1065` in active-dot coordinates. Subtract three lines of 336 to get dot 57 of line 252. Its control edge is clock 230. From the blank interrupt this takes `3 × 1365 + 230 − 164 = 4161` master clocks. The following intervals end when the request appears in the CPU's `$1403` register.

| T | 256 pixels | 352 pixels | 512 pixels |
|---:|---:|---:|---:|
| 4 | 4,161 | 3,116 | 2,054 |
| 8 | 8,320 | 6,230 | 4,112 |

### How much fits in the blank?

If both operations are waiting, the sprite table load goes first. The VRAM copy can begin at the first valid word start from the completion dot of the load. In burst mode a VRAM copy can already be running when the table load becomes due. A word already started finishes, the table load takes priority and the rest of the copy resumes afterward.

The next normal picture sets a hard end to a VRAM copy. At `K(E + 16)` on the line preparing row 0, the VDC cancels any words that have yet to start. A word starting on that dot or earlier finishes. If all words have started the completion interrupt still works. If any are lost there is no completion interrupt and no automatic continuation at the next blank. SOUR and DESR remain at the addresses after the last word actually copied. Leave time before a fresh request following cancellation. Requests within the first 51 master clocks can still be lost, and the exact recovery boundary is uncertain.

In the 263-line example there are 38 line intervals from line 249 to line 24 of the next frame. The first word can start at dot 37 and the last allowed boundary is dot `290 + 16 = 306` of line 24. With VM = 0 the number of eligible starts is

```text
1 + floor((38 × 336 + 306 − 37) / 4) = 3260 words
```

A sprite table load occupies 1,028 active dots before the next copy can begin. That takes 257 of the word starts, leaving **3,003 words** for a VRAM copy. Multiplying 39 apparently free lines by 84 would give too large a budget. Preparation for row 0 has already begun before the first visible pixel.

## What happens inside a copy

There is one memory bus. Reading a source and writing a destination must take turns. For a word that starts at dot `n`, the second half of its word time reads the source. The first half of the next word time writes that data to the destination. A sequence with T = 4 looks like this, with each column spanning two active dots.

```text
dot offset       0       2       4       6       8      10      12
word start       1               2               3
memory action            read 1  write 1 read 2  write 2 read 3  write 3
```

The controller must first sample an address, then update it after use. A CPU write in between can be overwritten by the VDC's own update. This explains why trying to redirect a running copy can seem to work intermittently.

For each register, let A be the last timely end of a CPU write affecting this word, and R the time of the controller's update. These expressions describe the usual steady-line timing.

| Register | A | R |
|---|---|---|
| SOUR | `P(n + T/2 + 1) − 2` | `P(n + T) − 2` |
| DESR | `P(n + T + 1) − 2` | `P(n + 3T/2) − 2` |
| LENR | `P(n + T/2 + 1) − 2` | `P(n + 3T/2) − 2` |

A write ending by A changes the current word. For `A < z < R` the VDC replaces that write with its own result. At R the current word still uses the old value but the write can survive for the following word. Each byte is independent. A Japanese PC Engine Duo has a timing in which a write at R is also lost. The first surviving write then ends at R + 1.

Consider the first word of the copy at dot 37 with D = 4 and T = 4. SOUR has A = 162 and R = 166. A write ending at 162 redirects this very word. At 163, 164 or 165 it disappears. At 166 it can redirect the next one on the first timing. DESR has the same behavior eight clocks later. LENR spans both halves, with A = 162 and R = 174. Eleven of every sixteen master clock positions can lose a length change. The direction bits in DCR affect the address update, so on the first timing they can still change its direction through R.

A write of LENR during the copy alters the existing counter if it survives. It does not queue a separate command. If nine words have finished and the low byte becomes 11 with the high byte zero, another twelve words remain, including the one now being counted. The result is a copy of 21 words. During the final update a high-byte write can even extend the old copy. At D = 4 and T = 4 the interval from the final LENR update R through R + 4 can do so. A following request at R + 12 can still be lost, while one at R + 15 starts another copy. Use the completion signal when the next operation must be independent.

Count the idle dots carefully at sync. With D = 4 and T = 4 a word starting at dot 337 has its LENR sample limit at `P(340) − 2 = 1362`. The next six active dots from 337 are 338, 339, 340, 0, 1 and 7. The update limit is `P(7) − 2 = 30` of the next line. That leaves 32 intervening clocks in which the change can be lost. Near a stretched dot 0 a SOUR update falling there moves to clock 2. Avoid scheduling register changes on these boundaries across models and clock settings.

## Asking for a particular row

To keep a score panel still while the water scrolls, a program needs time to change BXR before the first row of the panel. The VDC can signal the CPU as it prepares that row. This is the **raster interrupt**.

The counter that steps through the vertical intervals advances at `K(L)`. A second counter numbers picture rows. It advances at `K(E + 16)`, taking zero as the picture begins. It keeps counting through blank until the next picture starts. The comparator adds 64 to the new row number and compares it with the low ten bits of RCR, register `$06`.

| Wanted row | RCR | When the request occurs in the 224-row picture |
|---:|---|---|
| 0 | `$040` | On preparation line 24 |
| 100 | `$0A4` | During row 99 |
| 223 | `$11F` | During row 222 |
| 224 | `$120` | During row 223, before vertical blank |

A match with RC enabled raises the request one dot after the comparison at `K(E + 17)`. Each RCR byte must finish by `K(E + 16) − 2`. To prevent a request, clear RC by `K(E + 17) − 2`. The match remains available for one additional dot, so setting RC can still cause the request through `K(E + 17) + D − 2`. An already pending flag survives a change of RCR or RC.

In the 256-pixel example the comparison is at 1226 and the normal request at 1230. There are `1365 − 1230 = 135` clocks to sync. BXR for the new row has a deadline at clock 138 of that next line. The total is `135 + 138 = 273` clocks, or 91 fast CPU cycles from the request. This includes any time to finish the current instruction, enter the interrupt handler, save registers, read status and make the write. A block transfer can consume the whole interval before the CPU takes the interrupt.

The following table gives master clocks from the start of each physical line for the three geometries of Chapter 6. The last row crosses a line boundary. It gives the time from the raster request to the latest timely BXR write for that row.

| Event | 256 | 352 | 512 |
|---|---:|---:|---:|
| Layer and BYR request sample | 134 | 150 | 212 |
| BXR and BYR value sample | 140 | 154 | 215 |
| Overflow request | 174 | 180 | 232 |
| First possible collision | 264 | 247 | 277 |
| Row comparison | 1,226 | 1,257 | 1,270 |
| Raster request | 1,230 | 1,260 | 1,272 |
| Time available to change BXR | 273 | 257 | 306 |

### When the next display starts too soon

The delay of sixteen dots to the comparison counts active dots. If HDW ends at dot 338 of a 341-dot line, the comparison falls at dot 18 of the next one. Five idle dots intervene. If another HDW begins **before** the comparison, the VDC loses the comparison and its interrupt. The row counter misses its step and so does the usual vertical scroll increment. A fresh scroll reload still works.

Suppose sync cuts a long HDW at S = 10. Comparison is due at dot 26. With HDS = 0, the next HDW begins at dot 18 and suppresses it. With HDS = 1, it begins exactly at 26. The comparison survives and uses the state preceding the new HDW. This also explains how a change of dot clock can affect the count of rows while every television line remains exactly 1,365 clocks long.

## Six events on one wire

A read at VDC offset `$0000` returns status. Bits 0–5 are event flags. The enables in CR or DCR control whether the event sets its flag, even if the CPU is polling with interrupts masked. Any set flag among those six asserts IRQ1. To poll one of them, enable it in the VDC and mask delivery at the CPU if necessary.

| Bit | Name | Event | Enable | Normal request time |
|---:|---|---|---|---|
| 0 | CR | Sprite 0 collision at x | CR bit 0 | `P(L + 31 + x)` |
| 1 | OR | Too many sprite cells | CR bit 1 | `K(L + 9)` |
| 2 | RR | Raster match | CR bit 2 | `K(E + 17)` of preceding line |
| 3 | DS | Sprite table load complete | DCR bit 0 | `K(m)` |
| 4 | DV | VRAM copy complete | DCR bit 1 | `K(m)` |
| 5 | VD | Vertical blank | CR bit 3 | `P(L + 6)` of first line without a row |
| 6 | BSY | CPU memory request pending | None | Live state |
| 7 | — | Zero | None | — |

The collision flag shares its abbreviation with the control register. BSY describes the CPU's pending operation. An internal copy by itself leaves BSY clear. For overflow, VRAM copy completion and vertical blank, a fast write ending at the event itself still enables the request. Collision has the pixel deadline in [Chapter 8](08-sprites.md). The raster and sprite table completion signals have longer enable intervals.

A status read **clears all six event flags together**. Read once and save the value. For instance `$24` reports both a raster match and vertical blank. Reading again to look for the other event could find neither. BSY is unaffected. Reading the CPU interrupt register `$1403` tells whether IRQ1 is active in bit 1 and leaves the VDC flags alone.

The VDC samples status at `z − 4` for a fast read and `z − 19` for a slow one. An event arriving at that sample is included. Acknowledgment releases the signal one clock later if no other request holds it. A fast load can therefore acknowledge the flag on the same clock that the CPU accepts the interrupt. The handler may find a clear status. Later events normally remain for the next read, with the collision clearing interval described in Chapter 8 and the following special case.

### One load can raise the flag twice

The end of the sprite table load remains active for **four dots**. With DSC enabled, status can see it at `B(m)`. The request appears in `$1403` at `K(m)`, a clock later at D = 3. At D = 4, if T = 8 or the machine is a SuperGrafx, CPU recognition can lag that request by another clock.

A fast read that finds DS set keeps the flag clear through `z`. If `z + 1 < B(m) + 4D` and DSC remains set, the same completion sets the flag again at `z + 1`. In the 256-pixel example completion starts at clock 230. A read ending at 234 samples the flag at 230 and clears it. At 235 it comes back. A read ending at 245 clears it through the last active clock, so it stays clear. The VRAM copy flag has no such repetition.

The usual deadline for clearing DSC to prevent the first request is `K(m) − 2`. A Japanese Duo at D = 4 and T = 8 can allow one more clock. Setting DSC is effective through `K(m) + 4D − 2`. These different times matter to a program that polls a transfer and then enables interrupts. A second report can refer to the same list of boats.

---

[← Sprites and the cost of a crowded row](08-sprites.md) · [Guide contents](README.md) · [Two displays in the SuperGrafx →](10-supergrafx.md)
