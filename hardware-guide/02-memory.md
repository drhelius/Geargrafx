# 2. Clocks, addresses and the first read

The machine has just come out of reset. Where does it find the address of the first instruction? The CPU can name 65,536 bytes at a time. Even a modest card can hold several times that much. We need two scales for the address, just as we need two scales to say how long a read takes.

## A common ruler for time

Take the oscillator frequency as 21.47727 MHz. One **master clock** lasts about 46.56 ns. This is the unit we will use when an event crosses from one circuit to another. The ratios matter more than the last digits of the crystal frequency.

The processor starts at low speed. An instruction can switch it to high speed. A **CPU cycle** then takes a quarter of its original time. An instruction needs several such cycles. The video encoder has an independent choice of dot length. We write `D` for the number of master clocks in an ordinary dot.

![Twenty-four master clock intervals compared with high and low CPU cycles, three video dot lengths and the sound clock](figures/clocks.svg)

*Figure 2.1. Equal distances are equal times. Each rectangle is one period. The left edges are aligned for comparison. Power-on does not guarantee this alignment.*

| Event | Master clocks per period | Nominal rate |
|---|---:|---:|
| High-speed CPU cycle | 3 | 7.15909 MHz |
| Low-speed CPU cycle | 12 | 1.78977 MHz |
| Dot, D = 4 | 4 | 5.36932 MHz |
| Dot, D = 3 | 3 | 7.15909 MHz |
| Dot, D = 2 | 2 | 10.73864 MHz |
| Sound generator time step | 6 | 3.57955 MHz |
| Timer count during steady running | 3,072 | 6,991.30 Hz |
| Horizontal scan | 1,365 | 15,734.26 Hz |

One line lasts about 63.556 µs. At high speed exactly 455 CPU cycles fit. At low speed the answer is 113 cycles and nine master clocks. After four lines the extra clocks add up to three whole low-speed cycles. A loop that takes exactly one line at high speed needs a different plan at low speed.

Even at high speed, knowing the length of a line leaves one question open. Which of the first three master clocks starts a particular CPU cycle? The two dividers can start in different **phases**. The phase repeats on each steady line at high speed. A write aimed at the last possible instant can therefore work for every line of a picture and miss the same deadline after a power cycle.

For 262 lines, the interval between scans of the same point is `262 × 1,365 = 357,630` master clocks, about 16.652 ms. For 263 it is 358,995 clocks, about 16.715 ms. The two rates are about 60.054 and 59.826 frames per second. A sound timed by the CPU timer and a sound timed by counting pictures will drift apart if we treat both display settings as exactly 60 Hz.

## The address before and after translation

A dollar sign introduces a hexadecimal number. The **logical address** is the 16-bit number an instruction uses. The processor divides this space into eight **pages** of 8 KiB. Each has a memory page register, or **MPR**, containing an eight-bit **bank** number. A bank is an 8 KiB region of the larger, physical address space.

The top three logical bits select the MPR. Its eight bits replace those three bits. The lower 13 bits pass through unchanged. The resulting 21-bit **physical address** can select a byte anywhere in 2 MiB. Translation is part of the access. The CPU does not have to read a table from RAM first.

```text
page     = logical >> 13
offset   = logical & $1FFF
physical = (MPR[page] << 13) | offset
```

![Logical address $6345 selects page 3. The value $2A stored there joins offset $0345 to make physical address $054345](figures/address.svg)

*Figure 2.2. The same 13 wires carry the offset on both sides of the translation. A different value in MPR3 moves the whole page.*

For example, `$6345` lies `$0345` bytes into page 3. With `$2A` in MPR3 the address becomes `$2A × $2000 + $0345 = $054345`. We will also write this as `$2A:$0345`, with the bank first. Changing MPR3 to `$F8` moves the same read to `$1F0345` in work RAM. The bytes in the original bank stay where they were.

Here is a possible map for a card program. The CPU's short forms of address, called **zero page** or **direct page**, select `$2000–$20FF`. Its stack uses `$2100–$21FF`. Both therefore need writable storage behind page 1.

| Logical addresses | Register | Example bank | Use |
|---|---|---|---|
| `$0000–$1FFF` | MPR0 | `$FF` | Hardware registers |
| `$2000–$3FFF` | MPR1 | `$F8` | Direct page, stack and work space |
| `$4000–$5FFF` | MPR2 | `$01` | Tile drawings |
| `$6000–$7FFF` | MPR3 | `$2A` | Map data |
| `$8000–$9FFF` | MPR4 | `$03` | Sprite drawings |
| `$A000–$BFFF` | MPR5 | `$04` | Sound data |
| `$C000–$DFFF` | MPR6 | `$05` | A replaceable section of code |
| `$E000–$FFFF` | MPR7 | `$00` | Startup, common routines and vectors |

A **vector** is a stored address at which execution should begin for a particular event. At reset MPR7 selects bank `$00`. The CPU reads logical `$FFFE` and `$FFFF`, which reach physical `$001FFE` and `$001FFF`. The first byte supplies the low eight bits. If the bytes are `$20` and `$E0`, execution begins at `$E020`, only 32 bytes into bank zero. A reset vector pointing outside the top page would depend on another page already having the right mapping.

Startup code establishes the other mappings it needs. It loads a bank number into the eight-bit working register called the **accumulator** (A). The instruction `TAM` copies A to the MPRs selected by a mask. Bit 0 selects MPR0, bit 7 selects MPR7. For example, a mask of `$08` changes MPR3. The reverse instruction, `TMA`, reads a register into A. Select just one bit when reading. With more than one bit a write broadcasts the same bank to several pages. A write with no bits selected changes none of them.

Remember which page contains the next instruction. If the processor changes that page, its next fetch already uses the new bank. Likewise a handler needs its vector in whichever bank is mapped at the top when the request is accepted. Keeping common code in the top page and changing a lower page avoids both traps.

## What responds on the board?

The address decoder selects a device from the physical address. On the board, an active chip-select line tells that device to respond. This table combines several configurations. Optional rows can replace part of the space in an earlier row.

| Banks | Physical bytes | Usual selection |
|---|---|---|
| `$00–$7F` | `$000000–$0FFFFF` | Card space, including system firmware on disc machines |
| `$40–$43` | `$080000–$087FFF` | One data port per bank on the Arcade Card |
| `$68–$7F` | `$0D0000–$0FFFFF` | Additional 192 KiB of program RAM in a Super CD system |
| `$80–$87` | `$100000–$10FFFF` | 64 KiB of disc program RAM |
| `$88–$F6` | `$110000–$1EDFFF` | No standard base-console RAM |
| `$F7` | `$1EE000–$1EFFFF` | Retained memory on equipped systems, 2 KiB at offsets `$0000–$07FF` on the usual CD unit |
| `$F8–$FB` | `$1F0000–$1F7FFF` | Work RAM |
| `$FC–$FE` | `$1F8000–$1FDFFF` | No standard base-console RAM |
| `$FF` | `$1FE000–$1FFFFF` | Hardware page |

On the PC Engine and TurboGrafx-16, all four work banks select the same 8 KiB. Writing `$51` to `$F8:$0345` and `$A2` to `$F9:$0345` leaves `$A2` visible through both. The SuperGrafx has enough address lines connected to the RAM for four independent banks. There the first byte still reads `$51`. This is an example of **mirroring**. Two physical addresses can reach the same cell even after the processor has translated them correctly.

A board also need not respond to every address. An undriven bus can depend on pull-ups and the previous electrical state. A read of all ones on a vacant connector is weak evidence for stored data. A different effect occurs inside the CPU, where a digital latch deliberately retains a byte.

## The hardware page

The next table uses offsets within bank `$FF`. With the example map they are also the logical addresses. If MPR3 held `$FF` instead, the sound register at offset `$0800` would be at logical `$6800`. Throughout the book, hardware register numbers are offsets unless a different address space is specified.

| Offset | Circuit | How much of the address matters |
|---|---|---|
| `$0000–$03FF` | Display controller | Four ports repeat. On SuperGrafx the low five bits distinguish the two display controllers and the priority controller. |
| `$0400–$07FF` | Color encoder | Eight positions repeat. |
| `$0800–$0BFF` | Sound generator | Ten controls at `$0800–$0809`. Use these addresses for programming. |
| `$0C00–$0FFF` | Timer | Even and odd addresses select two functions. |
| `$1000–$13FF` | Parallel input and output | Reads sample inputs. Writes drive outputs. |
| `$1400–$17FF` | Interrupt controller | A group of four repeats. Offsets 2 and 3 select the mask and request registers. |
| `$1800–$1BFF` | Disc interface and extensions | Decoding depends on the fitted hardware. |
| `$1C00–$1FFF` | Expansion space | No ordinary base-console register here. |

The CPU has a one-byte **I/O buffer** for `$0800–$17FF`. An ordinary write anywhere in this range replaces the buffer, even at `$1400` where there is no writable control. A read of a write-only sound register or `$1400–$1401` returns the buffer. A read of the input port replaces all eight bits. The timer supplies seven bits and the interrupt registers three. The rest come from the buffer. The resulting byte becomes the new buffered value.

Try the following sequence with the interrupt mask already set to six and a stopped timer showing six.

| Access | Value read | Buffer afterward |
|---|---|---|
| Write `$A0` to `$1400` | — | `$A0` |
| Read mask at `$1402` | `$A6` | `$A6` |
| Read a byte from the card | Card data | `$A6` |
| Read timer at `$0C00` | `$86` | `$86` |
| Read sound control at `$0804` | `$86` | `$86` |

The last read tells us nothing about the sound setting. Keep a working copy in RAM for controls whose previous value matters. The video ports and disc interface have separate read rules. Neither refreshes this buffer. A CPU instruction that copies a whole block also has a special rule for internal port reads. We will see the difference between the value copied and the value buffered when we follow its bus cycles.

---

[← Inside the PC Engine](01-architecture.md) · [Guide contents](README.md) · [Programming the HuC6280 →](03-processor.md)
