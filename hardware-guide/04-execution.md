# 4. When a byte moves

A program changes the horizontal scroll just before the display controller starts a new row. The instruction fits in the time left. Does the new value reach the controller in time?

We need three pieces of information. How many cycles does the instruction take? Which cycle carries the data? At what point in that cycle does the receiving circuit take the byte? These questions have different answers even for a read and a write at the same address.

## Counting cycles

During a read the CPU presents an address, selects a device and takes in a byte. During a write it drives the byte out. The address and the read or write indication tell the selected circuit how to respond. One such exchange is a **bus access**. Instruction bytes also have to come across the bus. Other cycles allow time for such work as forming an address or changing a value.

Start with ordinary memory for the program, the stack and the data. Count the opcode fetch as cycle 1. The instructions below show where the useful data moves. A cycle omitted from the access column may still have activity on the bus.

| Instruction | Total CPU cycles | Data access |
|---|---:|---|
| `LDA #$12` | 2 | Read immediate byte in 2 |
| `LDA $40`, `LDA $40,X` | 4 | Read in 4 |
| `LDA $3040`, `LDA $3040,X` | 5 | Read in 5 |
| `STA $3040`, `STA $3040,Y` | 5 | Write in 5 |
| `LDA ($40)`, `LDA ($40,X)`, `LDA ($40),Y` | 7 | Read the data in 7 after fetching the pointer |
| `STA ($40)`, `STA ($40,X)`, `STA ($40),Y` | 7 | Write the data in 7 |
| `INC $40` | 6 | Read in 4, write in 6 |
| `INC $3040`, `INC $3040,X`, `TSB $3040` | 7 | Read in 5, write in 7 |
| `TST #$08,$3040`, with or without X | 8 | Read the data in 7 |

An absolute load needs one byte of opcode and two bytes of address before its data read. The absolute indexed form takes just as long, even if adding X or Y changes the high byte. `LDX`, `CMP`, `BIT`, `ADC` and `SBC` also read an absolute operand in cycle 5.

`INC` is a **read-modify-write** instruction. Even a single increment of a device register involves both directions of transfer. If the device offers status on a read and a control on a write, an increment reads the status and writes the incremented value to the control. This rarely achieves the intended result. Keep a copy of the control in RAM, change that copy and write the new value to the device.

### What the address adder can touch

Consider `LDA $0706,X` with X = `$FF` and the hardware page in MPR0. The low bytes add to `$105`. Ignoring the carry for a moment would give `$0705`, a mirror of the palette data port. A read there would advance the palette address. On the HuC6280, only the complete address `$0805` reaches the device as a data read. The palette address stays where it was.

The same applies to the addition in `LDA ($40),Y`. An indexed store such as `STA $0000,X` with X zero can select a display register safely. There is no preliminary read of the target to clear pending display events.

### Work after the read

Decimal `ADC` and `SBC` take one extra cycle. Using T with `ADC`, `AND`, `ORA` or `EOR` adds three cycles to work on the byte selected by X. These additions come after the normal operand read.

Take `SET` followed by `ADC $3040` with D clear. The prefix takes two cycles. The addition reads `$3040` in its fifth cycle, seven cycles from the start of the pair. It finishes three cycles later. If D were set, the read would still be in the same place and the pair would take eleven cycles. This distinction matters when the operand is a changing counter.

For the position update in [Chapter 3](03-processor.md), the costs in order are `2 + 4 + 2 + 4 + 4 + 2 + 4 = 22` cycles. The low byte changes in cycle 12 and the high byte in cycle 22. In uninterrupted high-speed code those writes are 30 master clocks apart.

### The cost of going around again

An ordinary conditional branch takes two cycles when it falls through and four when taken. Crossing into another 256-byte range on the way adds nothing. `BRA` takes four. A branch on a zero-page bit takes six or eight, including the read of that byte.

With X initialized to four, the `DEX`, `BNE` loop in Chapter 3 makes three complete trips back and falls through on the fourth.

| Part | Cycles |
|---|---:|
| `LDX #$04` | 2 |
| Four decrements | 8 |
| Three branches back | 12 |
| Final branch falling through | 2 |
| Total up to the following instruction | 24 |

For n iterations, the two cycles spent loading X exactly replace the two saved by the last branch. The result is `6 × n` cycles including initialization. The first instruction after the loop starts 72 master clocks later at high speed, or 288 later at low speed. Interrupt service would lengthen either interval.

## Changing speed within an instruction

The processor selects a cycle of three master clocks with `CSH` and twelve with `CSL`. Each instruction has three cycles. The first two use the old speed and the third uses the new one. The video timing, sound clock and timer divider keep running at their own rates.

| Starting speed | Instruction | Master clocks in the three cycles | Total |
|---|---|---|---:|
| Low | `CSH` | 12 + 12 + 3 | 27 |
| High | `CSH` | 3 + 3 + 3 | 9 |
| High | `CSL` | 3 + 3 + 12 | 18 |
| Low | `CSL` | 12 + 12 + 12 | 36 |

Starting at high speed, `CSL`, `NOP`, `CSH` takes `18 + 24 + 27 = 69` master clocks. The two switching instructions alone take 45. A five-cycle memory load in place of the `NOP` makes the sequence last 105 master clocks. A load of the display status takes it to 117. The extra twelve clocks pay for one slow video access.

## Changing the memory map

The timing of a bank switch matters even when no peripheral is involved. Suppose the code is in the top page at `$E000` and a table starts in bank `$2A`. To read its first byte, we can borrow the page at `$6000`, then restore the original mapping.

```asm
    TMA #$08
    PHA
    LDA #$2A
    TAM #$08
    LDX $6000
    PLA
    TAM #$08
```

The mask `$08` selects MPR3. The four-cycle `TMA` reads its current bank number into A. Each five-cycle `TAM` copies A to MPR3. Neither changes N or Z. The load into X immediately after the first `TAM` reads from physical address `$054000`. The two stack accesses use MPR1, which stays in place. The code itself keeps coming through MPR7.

The whole sequence costs `4 + 3 + 2 + 5 + 5 + 4 + 5 = 28` cycles with ordinary memory. It leaves the table byte in X and the original bank number in A. The final N and Z describe the byte pulled by `PLA`. An interrupt between the two writes would find the temporary mapping in effect.

## A cycle for the video circuits

An access to offsets `$0000–$07FF` in hardware bank `$FF` takes one extra CPU cycle. This covers the video display controller (VDC), the video color encoder (VCE) and, on SuperGrafx, the second VDC and the video priority controller (VPC). The extra cycle lasts three or twelve master clocks according to the current CPU speed. Addresses in the tables below assume MPR0 selects bank `$FF`.

| Instruction | Base cycles | Extra cycles | Total before any further wait |
|---|---:|---:|---:|
| `LDA $1403`, interrupt requests | 5 | 0 | 5 |
| `LDA $0000`, VDC status | 5 | 1 | 6 |
| `STA $0404`, color data | 5 | 1 | 6 |
| `TST #$20,$0000`, inspect VDC status | 8 | 1 | 9 |
| `INC $0406`, read and write an unused VCE offset | 7 | 2 | 9 |

The extra time depends on the device selected after address translation. A load from `$0000` can take five cycles if MPR0 maps ordinary RAM there. A load through a different page that reaches the video hardware still takes six.

### Three instructions with their own destination

A very common operation is to select a VDC register and give it a 16-bit value. The CPU can do it from six bytes of program without loading A.

```asm
    ST0 #$00
    ST1 #$34
    ST2 #$12
```

`ST0` writes to the register selector at hardware offset `$0000`. Here it selects register 0, the video RAM write address. `ST1` writes the low data byte at `$0002` and `ST2` the high data byte at `$0003`. The next video RAM write will use word address `$1234`. Each instruction takes four cycles plus the video cycle, giving fifteen cycles for the sequence before further waits.

These opcodes have a direct path to the display controller. They work even with RAM in MPR0. On SuperGrafx the priority controller (VPC) selects which VDC receives them. A normal store to a mapped port still follows its address. In either case the register selector retains its setting. If an interrupt routine changes the selection between `ST0` and `ST1`, the data can land in the wrong register.

### Waiting for video RAM

The VDC has to share video RAM (VRAM) among the display, sprite fetches, internal copies and CPU requests. A write to the high data port with the VRAM write register selected asks the VDC to store a whole word. The processor can move on while that word waits for a slot. A following access that needs the busy circuit can then hold the CPU.

This **wait** is additional to the fixed video cycle. It lasts a whole number of CPU cycles, so a slow CPU can resume only in steps of twelve master clocks. A wait measured at high speed need not last four times as long at low speed. The VDC can finish more work before the slow CPU even asks for its next access.

## The last clock of an access

Let `z` be the boundary at which an access finishes, including its extra cycle and any waits. If an instruction ends with that access, the next instruction can start at `z`. Each access in a read-modify-write instruction has its own `z`. Times below are in master clocks. The offsets describe the timing visible to software, which can differ between registers even on the same chip.

| Event | High speed | Low speed |
|---|---|---|
| VDC or VPC accepts a register write | `z − 1` | `z − 4` |
| VDC status flags sampled on read | `z − 4` | `z − 19` |
| VCE control write, then change to the dot clock | `z − 5`, then `z − 1` | — |
| Read of interrupt requests at `$1403` | `z` | `z` |
| Timer reload or start/stop write | `z − 2` | `z − 4` |
| Timer acknowledgment at `$1403` on PC Engine | `z − 2` | `z − 4` |
| Same acknowledgment on SuperGrafx | `z − 3` | `z − 4` |

The dash leaves the low-speed VCE control timing unspecified. The status row applies specifically to the VDC flags. Data read from VRAM travels through a separate buffer.

```text
high speed, absolute access to the VDC starting at clock 0

cycle         1       2       3       4       5       extra
boundary  0       3       6       9       12      15      18
          |-------|-------|-------|-------|-------|-------|
                                               ^       ^  |
LDA status                                    14       |  |
STA register                                          17  |
end of either access                                      z
```

*Figure 4.1. Two alternative instructions with the same duration. The read samples the flags before the extra cycle. The write takes effect inside it.*

Now start `ST1` at master clock 100 at high speed. Five cycles give `z = 115`. The VDC accepts the byte at 114. Four additional wait cycles move `z` to 127 and the register write to 126.

The display controller copies some settings into internal storage at a particular point in a scanline. A value held this way is said to be **latched**. A write that misses the latch may have to wait a whole line to affect the picture. A **deadline** quoted as a value of `z` already accounts for the time from the write to the latch. Compare the end of the access directly with such a deadline.

Suppose the last acceptable high-speed `z` for a scroll write is 138. With no waits, `ST1` can start at 123 and just make it. If this CPU's cycles start at 1, 4, 7 and so on, the last available start is 121. Starting at 124 gives `z = 139` and misses the change. A one-clock difference in phase can decide which row moves.

## Copying a block

To send a row of colors to the VCE, the processor has to read consecutive bytes but write to just two addresses, low and high, over and over. Another job, copying bytes within RAM, needs both addresses to advance. The HuC6280 provides five instructions for these patterns. Each has three 16-bit operands in the order source, destination and byte count.

| Operation | Source addresses, starting at s | Destination addresses, starting at d |
|---|---|---|
| `TII` | s, s+1, s+2, s+3 | d, d+1, d+2, d+3 |
| `TDD` | s, s−1, s−2, s−3 | d, d−1, d−2, d−3 |
| `TIN` | s, s+1, s+2, s+3 | d, d, d, d |
| `TIA` | s, s+1, s+2, s+3 | d, d+1, d, d+1 |
| `TAI` | s, s+1, s, s+1 | d, d+1, d+2, d+3 |

Read the last two letters as the movements of the two addresses. I increments, D decrements, N holds still and A alternates. The second address of an alternating pair is always the first plus one, even when the first is odd.

For example, the bytes `E3 00 30 04 04 20 00` mean `TIA $3000,$0404,$0020`. Set the VCE palette address first. The instruction sends 32 bytes, or sixteen colors, alternating between `$0404` and `$0405`. The VCE advances its own address when the high byte arrives. An odd byte count would leave the final pair incomplete.

### One instruction, many accesses

There are fourteen cycles of preparation, including pushing Y, A and X onto the stack and obtaining the three operands. Each byte takes six cycles in ordinary memory. Three more cycles recover X, A and Y, in that order. With no extra cycles the first read is in cycle 15 and the first write in cycle 17.

```text
                    first byte                second byte
cycle           15  16  17  18  19  20    21  22  23  24  25  26    27  28  29
                 R       W                 R       W                restore
```

*Figure 4.2. A two-byte copy in RAM. R marks the data read and W the data write. An extra cycle stretches the access that caused it and shifts everything after it.*

For n bytes the time in CPU cycles is

```text
14 + 6 × n + 3 + number of video accesses + additional waits
```

For the palette example the first read is in 15, and the first write, including its extra cycle, ends in 18. The next read is in 22. The final write ends in `18 + 31 × 7 = 235`. Three cycles of the final byte and the three restore cycles bring the total to 241. That makes 723 master clocks at high speed, just over half a scanline. If both endpoints were video ports, 32 bytes would take at least `17 + 8 × 32 = 273` cycles.

The CPU runs the entire instruction before taking a maskable interrupt. A 384-byte ordinary RAM transfer takes `17 + 6 × 384 = 2,321` cycles, more than five lines even at high speed. A program that needs to meet a deadline can divide the job into smaller instructions. Each extra block costs another seventeen cycles and supplies another opportunity to take an interrupt.

### When the source changes under the copy

The CPU reads one byte at a time. Suppose `$3000` through `$3004` contain `11 22 33 44 55`. The instruction `TII $3000,$3001,$0004` writes `$11` over `$22` before the second read. After four writes the five bytes are all `$11`. This is a useful way to fill RAM. Start again with the original five bytes. To move the first four bytes one place higher, begin at the far end with `TDD $3003,$3004,$0004`. The result is `11 11 22 33 44`.

Addresses wrap at 16 bits and go through the map on every access. Two logical ranges can overlap in physical RAM. A copy can even overwrite the three bytes that the transfer itself saved on the stack, changing the values it recovers. Leave the live stack outside the destination, allowing for mirrors.

The count runs down after each byte. Starting at zero therefore copies 65,536 bytes. At six cycles per byte plus seventeen this already costs 393,233 cycles, about 55 ms at high speed. Any incrementing address visits the entire logical space, including whichever devices the program has mapped.

### When the source is a port

A transfer from offsets `$0800–$17FF` of bank `$FF` writes **zero** for each source byte. The internal I/O buffer still receives the result of the port read described in Chapter 2. Suppose the interrupt mask is 6 and the buffer contains `$A0`. A one-byte `TII` from `$1402` to `$3000` puts `$00` in RAM. A subsequent ordinary read of `$1400` returns `$A6`. This special rule concerns the source. A block write to the sound generator, for example, supplies the actual data.

There is a fine distinction at the edge of a timer request. A read of `$1403` samples the timer bit for the instruction at `z`, but the I/O buffer can capture it one master clock later. If the request arrives at `z + 1`, A can contain a clear bit 2 and a subsequent read of `$1400` can show it set. This one-clock difference does not apply to the VDC request at the end of a sprite table transfer.

The video ports supply actual data to block reads. `TAI` can therefore take alternate low and high bytes from a prepared video read port. Other devices have their own limits. For example, the [Arcade Card](16-arcade-card.md) exposes extra RAM through ports that each hold an address. At high speed the two cycles between the read and write of a transferred byte are too short for a copy from one such port to another. The write can be lost. Two separate instructions give those ports more time.

We can now put the end of any one of these transfers on the same time scale as a display event. [Chapter 5](05-interrupts.md) follows the moment at which the CPU decides whether to leave the program and service a request.

---

[← Programming the HuC6280](03-processor.md) · [Guide contents](README.md) · [The timer and interrupts →](05-interrupts.md)
