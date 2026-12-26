# 5. The timer and interrupts

The CPU is moving the boat. At the same time the bell on the buoy needs its next volume change and the video controller reaches the row where the water begins. Which job runs first? Can either job see the boat halfway through a move?

The machine separates the arrival of an event from the decision to act on it. A circuit can raise a **request** and hold it while the CPU is busy. When the CPU accepts the request, it finishes the current instruction and saves enough information to resume the program. It then starts a routine called an **interrupt handler**. The handler must tell the circuit that it has dealt with the event. That last step is the **acknowledgment**.

## From a request to an address

Three requests share the CPU's interrupt controls. Each has a bit in two registers and a **vector**, a pair of bytes giving the logical address of its handler, low byte first. Register addresses here assume MPR0 contains `$FF`.

| Priority among maskable requests | Source | Bit in `$1402` and `$1403` | Vector | How to acknowledge |
|---:|---|---:|---|---|
| 1 | Timer inside the HuC6280 | 2 | `$FFFA–$FFFB` | Write any byte to `$1403` |
| 2 | IRQ1 from the display controller | 1 | `$FFF8–$FFF9` | Read the status of the requesting VDC |
| 3 | IRQ2 from external hardware, including the CD interface | 0 | `$FFF6–$FFF7` | Service the particular device that raised the request |

Read `$1403` to see the current requests. A one means a source is asking for service. The **mask** at `$1402` has the opposite sense. A one prevents that source from interrupting the CPU. Reading either register gives the three bits in positions 0–2. The upper five come from the I/O buffer. These four addresses, including the buffer reads at `$1400` and `$1401`, repeat every four bytes through `$17FF`.

For example, write `$05` to `$1402` to allow IRQ1 alone. If a later read of `$1403` gives `$A6`, its low three bits are `$06`. Both IRQ1 and the timer are requesting service. The timer must wait. Clearing bit 2 of the mask makes it eligible again if it is still requesting service.

A second control, the I flag in P, can hold off all three together. `SEI` sets I to block them. `CLI` clears I. A useful way to work out the choice at the moment of the decision is

```text
eligible = requests AND (complement of mask) AND $07
if I is set, eligible = 0
if eligible is nonzero, choose its highest set bit
```

Priority resolves a tie at that decision. A timer request that comes during an IRQ1 handler has to wait while I is set. Masking a source leaves its request visible at `$1403`. Reading `$1403` leaves all three requests alone. A write there acknowledges only the timer.

The chip also provides a nonmaskable interrupt input, **NMI**, with vector `$FFFC–$FFFD`. It is outside these three controls and has no ordinary console device assigned to it. Reset uses `$FFFE–$FFFF`. The instruction `BRK` shares the IRQ2 vector and can enter its handler even with I set. All these vector fetches use the current MPR7 mapping, with bank zero selected there at reset.

### Recognizing a display request

A display controller can request service for six reasons. With a single VDC, read `$0000` once and keep a copy of the value. On SuperGrafx the two VDCs share IRQ1. The program can read their separate status ports at `$0000` and `$0010`.

| Status bit | Cause |
|---:|---|
| 0 | An opaque pixel of sprite 0 coincided with one from another sprite |
| 1 | More sprite data than the VDC can fetch for the row |
| 2 | The line counter reached the row selected for a raster interrupt |
| 3 | The copy into the internal sprite attribute table finished |
| 4 | A transfer within VRAM finished |
| 5 | Vertical blank began |

The display controller has local enables for these events. Normally the enable has to be present when the event occurs. Once an event has set a flag, turning off its enable leaves that flag set. Reading the status clears **all six event flags together**. Bit 6 reports a busy CPU access to VRAM and survives the read. A new event can set a flag again, and the signal at the end of a sprite table copy can last long enough for its flag to reappear.

A value of `$24` reports both the raster comparison and vertical blank. A second status read to look for vertical blank would miss that information. Inspect both bits in the saved copy. On a two-controller board service both sources if both are asking. Leaving either signal active can cause another interrupt immediately on return.

## Making time with a counter

The timer can pace the buoy's bell without tying it to the number of pictures per second. It contains a **divider** that counts 1,024 ticks, each three master clocks long. One complete count of the divider advances a seven-bit down counter by one step. The CPU can read the counter and choose the value to load at the start of each period.

| Register | Read | Write |
|---|---|---|
| `$0C00` | Current counter in bits 0–6 | Next reload value in bits 0–6 |
| `$0C01` | Same counter | Bit 0 set to 1 starts counting, 0 stops it |

The pair repeats every two bytes through `$0FFF`. Bit 7 on a read comes from the I/O buffer. A read of the odd address cannot tell you whether the timer is running. Keep that information in the program if needed.

A transition from stopped to running loads the counter and begins a fresh interval. Writing a one again while running leaves the interval in progress. A new reload value waits for the next load, even if the timer is stopped. A write to the reload register alone does not change the counter a read will return.

With a reload value of 2 the counter spends a full unit at 2, another at 1 and another at 0. Trying to count down again from zero is an **underflow**. The timer reloads and raises its request. It keeps running while the request waits for acknowledgment.

```text
steady running, reload = 2

divider units     0             1             2             3             4
counter           |      2      |      1      |      0      |      2      |
request           ↑                                         ↑
                  └────────── 3 × 3,072 master clocks ──────┘
```

*Figure 5.1. From one reload to the next. The brief underflow state is too short to show on this scale.*

For reload R, the steady period is `(R + 1) × 3,072` master clocks. A divider unit lasts about 143.035 µs. It spans 1,024 fast CPU cycles or 256 slow ones. The CPU speed switch leaves the timer running at the same rate.

| Reload | Fast cycles per period | Approximate period | Approximate frequency |
|---:|---:|---:|---:|
| 0 | 1,024 | 143.035 µs | 6,991.3 Hz |
| 2 | 3,072 | 429.105 µs | 2,330.4 Hz |
| 6 | 7,168 | 1.001 ms | 998.8 Hz |
| 127 | 131,072 | 18.308 ms | 54.62 Hz |

A timer request is a single bit. Three periods without an acknowledgment still give only one pending request. Acknowledgment clears the bit and leaves the timing of the next period alone. A program that counts handler entries can therefore lose time during a long block transfer.

### Starting a millisecond counter

Suppose the program has set up the stack and timer vector. The timer is stopped, I is set and we want the timer to be the only source allowed to interrupt. We will use `$2042` to count visits to the handler.

```asm
    STZ $42
    LDA #$06
    STA $0C00
    STZ $1403
    LDA #$03
    STA $1402
    LDA #$01
    STA $0C01
    CLI
```

The first store clears the software count. The reload value 6 gives seven divider units, about one millisecond. The write to `$1403` removes any old request. Mask `$03` blocks the two external inputs. The last store starts the timer and `CLI` clears I. At this rate the byte in RAM wraps around in about 256 ms, so the program must take account of wraparound when measuring longer intervals.

### The first request

The time **between** requests is particularly simple. The time from a start write to the first request requires more care. The timer counts a continuously running clock. Starting the divider does not align that clock with the CPU. Its ticks have one of three phases relative to high-speed CPU cycle boundaries. The phase can differ at power-on and remains steady during a session.

Use the end of the start write as time zero. We can predict the first request with the following timing model.

1. The start takes effect two master clocks before time zero at high speed, four before it at low speed.
2. Take the first timer tick strictly after that instant. Call its time `t`. A tick exactly coincident with the write is too early.
3. Count `(R + 1) × 3,072` master clocks from `t`, then another six. The counter shows `$7F` as it goes below zero.
4. Three master clocks later the counter reloads and the request rises. Call this time `q`.

Thus `q = t + (R + 1) × 3,072 + 9`. The transient `$7F` is the result of subtracting one from zero in seven bits. With a reload of 127 it blends into the reloaded count.

| Relative phase | First tick t, fast start | q, fast start with R = 0 | First tick t, slow start | q, slow start with R = 0 |
|---|---:|---:|---:|---:|
| 0 | 1 | 3,082 | −2 | 3,079 |
| 1 | 0 | 3,081 | −3 | 3,078 |
| 2 | −1 | 3,080 | −1 | 3,080 |

The phase numbers label the three possible alignments. A negative time means that the first tick occurred before the access ended, after the write had reached the timer. Changing CPU speed can move the selected tick by three master clocks or leave it in place.

Take phase 0, R = 0 and high speed throughout. Count CPU cycles from the end of the start write. The following table compares what a read of either register would see if it finished on the stated boundary.

| End cycle | Master clock | Counter, bits 0–6 | Request, bit 2 of `$1403` |
|---:|---:|---|---:|
| 1,026 | 3,078 | `$00` | 0 |
| 1,027 | 3,081 | `$7F` | 0 |
| 1,028 | 3,084 | `$00` | 1 |

![A timer at zero shows $7F from clock 3079 to 3082. The timer request rises as the counter reloads.](figures/underflow.svg)

*Figure 5.2. The three pairs at the bottom give the count and request bit on successive fast CPU boundaries. Each pair describes possible observations in separate runs.*

Underflow begins at 3,079. The request starts at 3,082. In phases 1 and 2, the first read to see the request can finish in cycle 1,027. The `$7F` then appears in cycle 1,026. These few clocks of startup timing occur once. They do not accumulate on every period.

### Two writes near the same boundary

A reload write must reach the timer **before** `q` to affect the period about to start. An acknowledgment can clear a request **at** `q` or later. These rules lead to different results even for writes that end in the same CPU cycle.

For the phase 0 example, a high-speed write of 20 to `$0C00` ending at cycle 1,027 acts at clock `3,081 − 2 = 3,079`. It changes the next period to 21 units. If it ends in cycle 1,028 it acts at 3,082. That is too late, so the timer runs another one-unit period before using 20. The last acceptable high-speed ending cycle for this reload is 1,027 in all three phases with a high-speed start and R = 0.

A high-speed acknowledgment at `$1403` ending in cycle 1,028 acts at 3,082 on PC Engine and at 3,081 on SuperGrafx. The PC Engine clears the request. The SuperGrafx write arrives a clock too early in phase 0. Ending in cycle 1,029 or later covers both machines and all three phases for this first request. At low speed both machines apply the acknowledgment four clocks before the end of the write.

### Stopping can advance the counter

Writing zero to bit 0 of `$0C01` stops counting. A stop during the first half of a divider unit leaves the count alone. During the second half it can produce one final decrement. One way to picture this behavior is a divider whose top bit falls when the count wraps. Clearing the divider in the second half would produce the same falling edge. This explains the observed boundary without requiring a particular internal circuit.

For a high-speed start and stop with reload 5, a stop ending after 512 CPU cycles leaves 5. One ending after 513 leaves 4. A stop after 1,537 leaves 3. If the count is already zero, that last decrement can produce a request, even with the timer now stopped.

| Reload | First high-speed stop ending cycle that can cause the first request |
|---:|---:|
| 0 | 513 |
| 1 | 1,537 |
| 3 | 3,585 |

The final step takes time to reach the interrupt logic. With reload zero and a stop around 700 fast cycles after the start, two high-speed `NOP` instructions can run before the handler, or one at low speed. Near the natural underflow there can be less delay. A program turning the timer off for good can mask the source first, allow time for any last request and then acknowledge it. Stopping alone leaves any pending request intact.

## Entering and leaving the handler

Suppose an instruction has just finished, the next address is `$E123` and S is `$FF`. The timer request has won. The CPU takes eight cycles to enter the handler, with the usual stack and vector memory. This is 24 master clocks at high speed or 96 at low speed. The time already spent finishing the interrupted instruction is separate.

The CPU pushes the high byte of PC, the low byte, then P with B clear. Suppose only D and C were set. The stack now looks like this.

| Address | Byte | Meaning |
|---|---|---|
| `$21FF` | `$E1` | High byte of the next instruction address |
| `$21FE` | `$23` | Low byte |
| `$21FD` | `$09` | Saved status, including decimal mode and carry |
| `$21FC` | — | Available for the next push |

The processor sets I and clears D and T for the handler. C survives, so in this example the live flags have I and C set. The two bytes at `$FFFA` and `$FFFB` supply the handler address. If they contain `$80` and `$E6`, execution begins at `$E680`.

A, X, Y, the speed and the MPRs still have their previous values. The interrupt hardware saves none of them on the stack. A handler that changes them must arrange to leave the right state for the interrupted program. In particular the correct stack page must still be mapped when it returns.

Here is the timer handler for the millisecond counter. It increments the zero-page byte at `$2042` without using A, X or Y.

```asm
    STZ $1403
    INC $42
    RTI
```

The first instruction acknowledges the timer. The increment updates N and Z. The seven-cycle `RTI` pulls P, then the low and high bytes of PC. It resumes exactly at `$E123`, with D and C restored and S back at `$FF`. It adds nothing to the address. With normal memory the entire service, including entry, costs `8 + 5 + 6 + 7 = 26` CPU cycles.

If the interrupted program had just executed `SET`, the saved T bit lets `RTI` restore the pending operation. The handler must also preserve X if it uses that register. X will select the zero-page byte when the interrupted instruction finally runs.

### Calling the same vector from software

`BRK` occupies an opcode and a padding byte. A `BRK` at `$E300` saves `$E302` and sets B in the stacked copy of P. With D and C set and I clear the status byte is `$19`. A hardware IRQ2 under the same conditions would save `$09`. Both paths use `$FFF6–$FFF7`.

A shared handler can use `TSX` on entry, before any more pushes, to find the saved status. With S = `$FC`, `LDA $2101,X` reads `$21FD`. Bit 4 distinguishes the two paths. This simple address calculation assumes the stack has room and has not wrapped. The routine must preserve any working registers needed on return.

## The instant of the decision

For a request to interrupt after an instruction, it must be present in time for that instruction's decision. A request at the decision clock qualifies. One clock later, the CPU can execute another entire instruction before service.

For ordinary code use the boundary at the end of the instruction. Move back one third of a CPU cycle, one master clock at high speed or four at low speed. This gives the decision clock. There is one important adjustment for a video access occupying the last cycle. First remove the extra cycle and any waits belonging to **that final access**. The decision has already been made when those delays occur.

![Two high-speed timelines. An ordinary load ending at 300 samples requests at 299. A video store ending at 300 samples at 296. Extra waits move the end of the store while the decision stays fixed.](figures/cpu-decision.svg)

*Figure 5.3. At high speed a request at 297 is early enough for the ordinary load. It misses the video store even though the two instructions end together.*

A high-speed `ST1` due to end at 417 has a decision at `417 − 3 − 1 = 413`. If it waits four more CPU cycles it finishes at 429. A request at 420 must wait through the following instruction as well. If that instruction is `INX`, X changes before the handler runs.

An earlier access counts in full. An `INC` of a video address takes nine cycles without further waits. Its read delay pushes the decision later, but the write delay comes after the decision. A `TST` of an absolute video address also takes nine cycles. It still has work left after its read, so its decision falls in the ninth cycle. A block transfer restores registers after the final data byte. All its video delays count before its single decision at the end.

### Which mask does the CPU use?

For an ordinary instruction the decision uses the I flag and mask from the start of that instruction. The status saved on entry reflects the state **after** it. Assume a timer request is already waiting, its mask bit is clear and I starts set.

```asm
    CLI
    SEI
    INX
```

During `CLI` the old I is one, so the CPU goes on to `SEI`. During `SEI` the old I is zero, so the request wins. The handler runs before `INX`, yet the saved status has I set. A `PLP` that changes I behaves like the corresponding `CLI` or `SEI`.

The same delay applies to a store changing the mask at `$1402`. Enabling a waiting source allows one more instruction to run. Masking a source can still allow an interrupt immediately after the store. Acknowledging a device is different because that action can remove the request itself.

`RTI` uses the I bit it has just restored. An outstanding request can therefore send the processor directly into a handler again before a single instruction of the main program runs. This is why a handler that leaves the display status unread can occupy the CPU indefinitely. `BRK` also applies its new I immediately. In the sequence `CLI`, `BRK` with a timer request waiting, the break handler starts first. Its return can go straight to timer service.

### A status read and an interrupt in the same instruction

Consider a program that polls the VDC status with `LDA $0000` while allowing raster interrupts. A request appears during the load. The load can both report the event and remove it. Can the interrupt handler still run?

| Speed | Status sampled | Existing request falls | CPU decision |
|---|---|---|---|
| High | `z − 4` | `z − 3` | `z − 4` |
| Low | `z − 19` | `z − 18` | `z − 16` |

At high speed the read and decision coincide. If the raster flag appears by that point, the load sees it and the CPU can accept the interrupt. The request then falls. The handler can find an empty status. At low speed the signal normally falls before the decision. A fresh request in the three clocks from `z − 18` through `z − 16` misses the read and still reaches the decision. In that case the handler finds the flag.

A read of `$1403` presents another possibility. It samples at `z`, after the CPU decision. A request can appear in the value read and still be too late to interrupt immediately. It is usually simpler to give one routine responsibility for a device's event flags and have it publish the result in RAM.

### An acknowledgment and a timer request in the same instruction

The timer has a short interval during which a new request can still reach the decision even when a write has removed the visible bit. For close timing, a useful model keeps a newly raised request visible to the decision for three master clocks starting at `q`. This applies only to the short overlap with acknowledgment. An unacknowledged request stays active.

Take a high-speed `STZ $1403` ending at 300. The decision is at 299. The acknowledgment reaches the timer at 298 on PC Engine and 297 on SuperGrafx. Assume the timer is eligible throughout and the request first rises during this instruction.

| Request rises at | PC Engine | SuperGrafx |
|---:|---|---|
| 296 | Cleared, no handler | Cleared, no handler |
| 297 | Handler runs, bit clear | Handler runs, bit clear |
| 298 | Handler runs, bit clear | Handler runs, bit set |
| 299 | Handler runs, bit set | Handler runs, bit set |

The table shows alternative alignments. The timer ticks three clocks apart in any one alignment. The result explains why looking at a request register in the handler cannot always tell us what the CPU saw at its decision.

## Giving the display a complete position

Return to the two stores that moved the boat from `$00FE` to `$0101`. Each byte store completes before an interrupt can enter. The pair still spans several instructions. A display handler could read `$0001` between the two stores.

One solution is to leave the working position private to the main program. Keep two copies for the display and a one-byte selector. Write both bytes of the next position to the unselected copy. Change the selector with one store when the copy is complete. A handler that reads the selector once sees either the whole old position or the whole new one. The main program is stopped while the handler reads it.

This arrangement solves the problem of sharing a number. The video controller still has to receive that number in time to draw the intended row. [Chapter 6](06-raster.md) follows the dot clock and the circuits that impose that deadline.

---

[← When a byte moves](04-execution.md) · [Guide contents](README.md) · [From a clock to a picture →](06-raster.md)
