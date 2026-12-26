# C. Clock tables

For a line in progress, find the row of interest in the event table. For a CPU instruction, work backward from the corresponding write deadline. They can differ by several clocks. All three columns use steady dot timing and the horizontal registers given below. A different display origin moves the events even if the width stays the same.

## Units

| Interval | Nominal length |
|---|---|
| Master clock | `1 / 21,477,270` second, about 46.56 ns |
| Fast or slow CPU cycle | 3 or 12 master clocks |
| Steady timer period at reload R | `3,072 × (R + 1)` master clocks |
| Ordinary waveform step, F = 1–4,095 | `6 × F` master clocks |
| One horizontal line | 1,365 master clocks, 455 fast CPU cycles |
| 262, 263 or 264 lines | 357,630, 358,995 or 360,360 master clocks |
| One digital disc sector at normal speed | 1/75 second, 588 stereo sample pairs |
| One NTSC video field on LaserDisc | 1,001/60,000 second, 262½ lines |

Treat the disc intervals as separate clock domains. One digital sector lasts about 95,454.53 fast CPU cycles at nominal rates. A fixed count of 95,455 cycles cannot follow a drive indefinitely.

## Three steady lines

Use [the line timing equations](06-raster.md#three-instants-in-a-dot) from dot 2 onward. The CPU and VCE need not start their cycles together. Count master clocks from horizontal sync at zero.

| Setting or edge | 256 pixels | 352 pixels | 512 pixels |
|---|---:|---:|---:|
| DCC | 0 | 1 | 2 |
| D | 4 | 3 | 2 |
| HSR | `$0202` | `$0303` | `$0B02` |
| HDR | `$031F` | `$062B` | `$053F` |
| L, first work dot | 34 | 50 | 106 |
| E, first dot after the work interval | 290 | 402 | 618 |
| Beginning of dot n, B | 4n + 2 | 3n + 2 | 2n + 2 |
| VDC control edge, K | 4n + 2 | 3n + 3 | 2n + 2 |
| VDC pixel edge, P | 4n + 4 | 3n + 4 | 2n + 3 |
| Color output, V | 4n + 16 | 3n + 13 | 2n + 8 |
| Memory-active dots in one line | 336 | 448 | 680 |

The formula for V assumes a successful palette access. Use [the conflict intervals](06-raster.md#why-a-palette-write-can-stretch-a-pixel) when the CPU also selects the color encoder. The dot positions near sync and after a speed change need the divider rules in Chapter 6.

## Events on a picture line

Request times assume that the corresponding condition occurs and the event is enabled. An interrupt handler begins later. A label such as `P(L)` means the pixel edge of dot L.

| Event | Edge | 256 | 352 | 512 |
|---|---|---:|---:|---:|
| SuperGrafx priority settings copied | Sync | 0 | 0 | 0 |
| Horizontal start delay sampled | K at start of delay | 42 | 57 | 22 |
| Layer enables, CM and vertical reload request sampled | `K(L − 1)` | 134 | 150 | 212 |
| Display width sampled, vertical sequence advances | `K(L)` | 138 | 153 | 214 |
| Scroll values sampled | `P(L)` | 140 | 154 | 215 |
| Overflow request | `K(L + 9)` | 174 | 180 | 232 |
| First index and earliest collision | `P(L + 31)` | 264 | 247 | 277 |
| First color | `V(L + 31)` | 276 | 256 | 282 |
| End delay sampled | `K(E)` | 1,162 | 1,209 | 1,238 |
| Row counter compared | `K(E + 16)` | 1,226 | 1,257 | 1,270 |
| Normal raster request and next sprite selection | `K(E + 17)` | 1,230 | 1,260 | 1,272 |
| End of the last color interval | `V(E + 30) + D` | 1,300 | 1,312 | 1,306 |

## Last timely end of a high-speed write

Each value is the latest `z` that meets the indicated condition. Only one of every three master clocks can be a given machine's fast CPU boundary. Round a deadline **down** to a reachable boundary before subtracting the instruction time.

| Write and purpose | 256 | 352 | 512 |
|---|---:|---:|---:|
| HSR high, change start delay | 40 | 55 | 20 |
| CR layers, MWR plane pair or BYR reload request | 132 | 148 | 210 |
| HDR low, set width | 136 | 151 | 212 |
| VSR, VDR or VCR on entry to the corresponding interval | 136 | 151 | 212 |
| BXR or value for an already requested BYR reload | 138 | 152 | 213 |
| Enable overflow | 174 | 180 | 232 |
| Enable collision at pixel zero | 264 | 247 | 276 |
| HDR high, change end delay | 1,160 | 1,207 | 1,236 |
| RCR, set the comparison value | 1,224 | 1,255 | 1,268 |
| Disable the raster request | 1,228 | 1,258 | 1,270 |
| Enable the raster request | 1,232 | 1,261 | 1,272 |

Two writes can meet different parts of a single scroll update. For the distinction between the vertical request and the value it loads, see [the repeated row](07-background.md#how-a-row-can-repeat).

## First blank line and the next picture

The first four rows give absolute master clocks on the first blank line. The final two give elapsed clocks from the vertical blank request to the sprite completion request at `$1403`. See [the transfer rules](09-video-timing.md#loading-the-sprite-table) for recognition by the CPU.

| Action | 256 | 352 | 512 |
|---|---:|---:|---:|
| Last write requesting this sprite load | 140 | 154 | 215 |
| Blank request and VM, SM, SCREEN sample | 164 | 172 | 227 |
| Last write selecting the source of this load | 170 | 176 | 229 |
| Source address sampled | 172 | 178 | 231 |
| Elapsed to completion, VM 0–2 | 4,161 | 3,116 | 2,054 |
| Elapsed to completion, VM 3 | 8,320 | 6,230 | 4,112 |

## Working backward across sync

A handler changes horizontal scroll for the next row. With the 352-pixel geometry, its request comes at clock 1,260. The latest high-speed end for the write is 152 on the next line. The gross allowance is `1,365 − 1,260 + 152 = 257` master clocks.

Suppose this CPU can finish a cycle at clocks 0, 3, 6 and so on. The last useful end is 150, leaving 255 clocks, or 85 fast cycles. Interrupt entry costs eight. Finishing the current instruction and reaching an eligible interrupt decision also cost time. Subtract them before budgeting the handler. If a final `ST2` costs five cycles with no waits, it must start by clock 135 on the new line. A wait or a higher-priority timer interrupt can use up the remaining margin.

Changing a SuperGrafx window for the same row has a much earlier deadline. Its safe end is clock 1,360 of the preceding line. In this example the last reachable clock is 1,359. That leaves only 99 clocks, or 33 fast cycles from the request. The [window controls](10-supergrafx.md#which-line-receives-a-change) and the [scroll latch](07-background.md#moving-the-view) act at different points in the line.

---

[← Register and signal index](appendix-registers.md) · [Guide contents](README.md)
