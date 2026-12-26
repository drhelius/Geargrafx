# 15. Music from the disc and voices from RAM

A shopkeeper speaks over the music in the square. A bell rings when the door opens. The music, voice and bell can all start at different times, yet the machine has only one optical pickup. The trick is to move the speech into memory before the conversation begins.

Three sound paths meet at the mixer. The console's programmable sound generator (PSG) can make the bell. Stereo samples come straight from a music track. A separate circuit turns a compressed recording in its own RAM into the shopkeeper's voice. Each path keeps its own time.

## A sector of music

Compact disc digital audio (CD-DA) represents each channel by 44,100 signed 16-bit samples per second. Together the channels use `44,100 × 2 × 2 = 176,400` bytes per second. Divide by 75 and the answer is the full 2,352 bytes of a sector. A sector contains 588 pairs of left and right samples.

The drive corrects the recorded stream, supplies the channels in time order and feeds a digital-to-analog converter (DAC) and filter. The CPU never has to move those 176,400 bytes each second. It sends a start and an end position using the [commands in Chapter 14](14-disc-bus.md). A data read uses the same pickup. Starting a READ during a song cuts off the disc music, typically within 1.1–1.6 ms of the last command byte on a Duo. A voice already in RAM can keep playing.

### Starting on a cue

A program can seek with `$D8` in pause mode while it draws a title. The drive reports success when it has reached an approach to the selected sector. It may do so about 17–20 ms after reading a valid position roughly 6–14 sectors before the start. The drive then repeats a small part of the spiral. Sending `$D9` releases the cue.

Imagine a disc turning once every 145 ms near the start. Five sectors take about 66.7 ms. If the last command byte arrives while the pickup still has that much approach left, the sound can begin on the current turn. If the drive has already decided to jump back, the program may have to wait another turn. The boundary varies. A command arriving 57 ms before its target can catch that turn while another arriving 60 ms ahead can miss it.

The important instant for a picture is the first sound. The early status of mode 3 only confirms that the drive has accepted the end command. On a Duo the gap from the last command byte to the start of sound can range from a few tens of milliseconds to over 200 ms at the same place, with longer delays possible. Sometimes the output opens one or more whole sectors late. In that case the music is already partway through the passage.

Repetition also takes mechanical time. Near a 145 ms turn, a 30-sector passage lasting 400 ms can take five turns from one start to the next. That leaves about `5 × 145 − 400 = 325` ms of silence. A different radius can change the number of turns. For a short sound that must repeat smoothly, the console's waveform channels avoid this return trip.

### Looking at one channel

The CPU can sample the disc music, for example to draw two level meters. A latch holds one signed value and its channel until the next request.

1. Write any value to `$1805`.
2. Allow time for the latch to update. On a Japanese Duo this can take about 44 high-speed CPU cycles, or 6.1 µs.
3. Read the low byte from `$1805` and the high byte from `$1806`. Combine them as a signed 16-bit number.
4. Read bit 1 of `$1803`. One indicates left and zero indicates right. This read also closes backup RAM.

The timing fits an 88.2 kHz clock whose two edges select alternate channels. A complete period takes about 81.2 high-speed cycles. The next edge can be almost 40.6 cycles away, with a small additional delay before the CPU can rely on the result. A very early read can return the previous value. The channel changes with the sample, then both stay put. Two requests at arbitrary times can capture the same channel.

The values fit a digital filter that produces two output samples per input sample on each channel. A steady level of 2,048 on the recording can give roughly 1,840 at the latch. A program can follow peaks or detect silence this way. Recovering exact sector bytes from the latch would fail even with perfect timing. The latch samples the disc path alone, so the shopkeeper and bell do not move these meters.

## Fitting speech into 64 KiB

At the rate used by CD audio, 64 KiB holds only 0.37 seconds of stereo sound. Speech can use one channel and a lower sample rate. There is a further saving if each number says how far to move from the preceding level.

The voice decoder uses **adaptive differential pulse-code modulation** (ADPCM). Each four-bit group, or nibble, describes a change. The decoder remembers an estimated waveform level and a step size. Small changes over several samples reduce the step. A large change increases it so that the next sample can move farther. One byte carries two changes, high nibble first.

The Duo uses an MSM5205 decoder. The interface supplies the codes, timing and memory control. The decoder builds a 12-bit level and converts the changing level to an analog signal. The following arithmetic illustrates the steps of the four-bit format.

- The high bit of the code selects subtraction when set and addition when clear.
- The other three bits form a magnitude `m` from 0 to 7. Start the change at one eighth of the current step. Bits 0, 1 and 2 add one quarter, one half and one whole step respectively. Discard the fractional part of each term separately.
- Apply the change to the level, then adjust the step index using the table. Keep the index between 0 and 48. A useful way to generate the step table is to take the integer part of `16 × 1.1^index`.

| Magnitude | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Change to step index | −1 | −1 | −1 | −1 | +2 | +4 | +6 | +8 |

Start at level zero and index zero with the byte `$4B`. The first step is 16. Code `$4` adds `2 + 16 = 18` to the level and raises the index to 2. The new step is 19. Code `$B` has the minus sign and magnitude 3. It subtracts `2 + 4 + 9 = 15`, leaving level 3 and index 1. Starting at the second nibble with a fresh decoder would give a different answer. A recording that will be entered at several points needs to allow for this history.

Even code zero adds a small positive change. Filling unused RAM with zero bytes does not encode a steady zero waveform.

## The memory runs on its own clock

From the CPU's point of view the store contains 65,536 bytes. The controller handles each byte in two parts. It keeps a read pointer, a write pointer and a count of the amount left to play. The read pointer also serves the decoder. A pointer can select the upper or lower half of any byte, so following it needs **17 bits**.

An operation in the CPU finishes before the corresponding operation in this RAM. The memory has regular access opportunities called **slots**, timed from the sound circuit's own oscillator. On one Duo a slot takes about 12.43 high-speed CPU cycles, or 1.74 µs, whether sound is playing or stopped. The oscillator can vary between machines. The following register offsets assume bank `$FF` in the first CPU page.

| Register | Function |
|---|---|
| `$1808`, `$1809` | Write the low and high bytes of a shared 16-bit latch |
| `$180A` | Read the previous result and request another byte, or write a new byte |
| `$180B` | Control transfers from the disc |
| `$180C` | Read status |
| `$180D` | Control the pointers, length and playback |
| `$180E` | Select the rate with the low four bits |
| `$180F` | Control fading and a special pointer mode |

The word in the latch can become an address or a length. Writing the two halves alone usually leaves the running pointers untouched. Remember that reading `$1808` can accept a data byte from the disc. Keep a copy of the value supplied to the latch if it will be needed again.

| Bit | Read `$180C` | Write `$180D` |
|---:|---|---|
| 0 | End flag | Hold write pointer |
| 1 | | Select write address reload |
| 2 | Write pending | Hold read pointer |
| 3 | Playback active | Select read address reload |
| 4 | | Hold length at the latched byte count |
| 5 | | Request playback |
| 6 | | Stop when the end flag is set |
| 7 | Read pending | Reset the voice circuit |

### Writing a recording

With playback and disc transfer stopped, wait for the pending bits to clear. To put the next byte at `$1234`, write `$34` to `$1808` and `$12` to `$1809`. Then write `$03`, `$02`, `$00` in order to `$180D`. The first value holds the write pointer. The second releases it with address reload selected. The third lets it advance normally.

Write the first byte to `$180A`. Bit 2 of `$180C` remains set during the operation, roughly 8–21 high-speed cycles on this machine. Wait for it to clear before writing the next byte. With normal advancement the second byte goes to `$1235`.

**Overlapping writes can block the write circuit.** Either byte may be lost, and in some cases bit 2 stays set until power is removed. Resetting the voice circuit or the drive may fail to clear it. A transfer routine should give up after a timeout and stop issuing writes if the pending flag stays high.

### Reading it back

The CPU reads a latch at `$180A`. The read instruction returns what is there now and starts the next fetch. Bit 7 of `$180C` stays set for about 16–30 high-speed cycles. Wait for it to clear before making another access.

Take an example with `$A5` at the chosen address and `$34` after it. Assume the old pointer is looking at a zero nibble. Load the address, then use the following sequence. Each row allows the memory operation to finish before proceeding.

| Action | CPU receives | What the read latch will contain |
|---|---|---|
| Set control to `$08`, read `$180A` | Previous result | `$0A` from the old place and the chosen address |
| Set control to `$00`, read `$180A` | `$0A` | `$A5` |
| Read `$180A` again | `$A5` | `$34` |
| Read `$180A` again | `$34` | The byte after it |

Why discard two results? The first read begins at the old pointer. With control `$08` the pointer reloads **after** each nibble. The second half of that fetch therefore takes the high nibble of `$A5`, and the pointer returns to that same high nibble. The second read starts the first complete byte at the desired address. The third collects it.

Within a single fetch the two halves also become visible at different times.

| Event after a CPU read | Earliest time in high-speed cycles |
|---|---:|
| New high nibble visible, first change to length and flags | About 3 |
| New low nibble visible | About 15.4 |
| Pending flag clears | About 16.9 |
| Another read can start | About 17.5 |

The time to the next slot can add up to about 12.4 cycles to each entry. With `$50` in the latch and `$61` coming in, a premature read can return `$50`, `$60` or `$61`. Even a complete `$61` can appear before the circuit is ready to start another fetch. Polling the pending bit leaves time for the following instruction to reach the register.

### How each pointer moves

Two bits govern each pointer. Use bits 0 and 1 for the writer and bits 2 and 3 for the reader. The first of each pair is hold and the second is reload.

| Hold | Reload | Action after each nibble |
|---:|---:|---|
| 1 | Either | Keep the current position |
| 0 | 1 | Select the high nibble at the latched address |
| 0 | 0 | Advance by one nibble, wrapping after the low nibble of `$FFFF` |

There is an extra action when hold changes from one to zero. This is where the two pointers differ.

- The write pointer uses the **new** reload bit. If set, it takes the latched address. Otherwise it advances one nibble.
- The read pointer first takes the latched address if the **old** reload bit was set. It then advances one nibble if the **new** reload bit is clear.

For example, writing `$0C`, `$08`, `$00` with no intervening access positions the reader at the high nibble for playback. Going straight from `$0C` to zero instead selects the low nibble. Merely pulsing `$08` and returning to zero has no effect without a fetch. A stop in the middle of a byte can likewise leave the next read straddling two bytes.

Bit 7 of the fader register `$180F` changes the address sequence. With this bit set, each hexadecimal digit increments independently as the pointer moves to the next nibble. From `$0000` the reads visit the high half of `$0000`, low half of `$1111`, high half of `$2222` and so on. From `$0001` the sequence reaches `$FFF0` without carrying into the neighboring digit. Keep this bit clear for ordinary sound. Its interaction with the length counter is uncertain.

## How much is left to play?

A byte written by the CPU or transferred from disc adds to the length. A CPU read consumes length just as playback does. A useful model is an 18-bit count of nibbles. It wraps at `$40000`, twice the number of nibbles in RAM. The counter alone cannot prevent a writer from catching up with the reader.

Load a length of N bytes by writing N to the address latch and setting bit 4 of `$180D`. While that bit stays high the count follows twice the latched value. Loading clears the end flag. Release bit 4 to let the count run. Set the length last when preparing a recording, after any reads used to set up a pointer.

For each nibble read, played or written, the following order explains the flags.

1. Set the half flag if the count **before** the operation is below `$10000` nibbles, or 32 KiB. Otherwise clear it. This comparison still runs while bit 4 holds the length.
2. If the length is held, finish here. Otherwise set the end flag if the old count is zero.
3. A write adds one. A read or a playback step subtracts one only if the end flag was clear on entry to this operation.

The half flag is bit 2 of `$1803`. Its threshold is half the capacity of RAM, regardless of the initial recording length. Loading a new length leaves the old half flag until the next nibble. The end flag appears in bit 3 of `$1803` and bit 0 of `$180C`. Reset through bit 7 of `$180D` clears both flags. Initialize the pointers and length explicitly after reset.

Start a CPU read with a length of `$8000` bytes. The count is `$10000`, so the first comparison clears half. The next count is `$FFFF`. The second comparison sets half, leaving it set at the end of the byte.

Now start with zero and both flags clear. The first nibble sets half and end. Since end was clear on entry, the count decreases from zero to `$3FFFF`. The second comparison clears half. End stays set and prevents further subtraction. An IRQ2 for end can therefore reach the CPU while the read is still pending. A write starting at zero also sets end, but increments the count and leaves half set. To start playback with a known amount of data, reload the length.

## Counting the sample periods

The low nibble of `$180E` selects a rate R. A sample takes `18 × (16 − R)` memory slots. With a nominal slot rate of 576 kHz the sample rate is `32,000 / (16 − R)` Hz.

| R | Slots per sample | Approximate rate | Time for 65,536 bytes of codes |
|---|---:|---:|---:|
| `$0` | 288 | 2 kHz | 65.536 s |
| `$8` | 144 | 4 kHz | 32.768 s |
| `$C` | 72 | 8 kHz | 16.384 s |
| `$E` | 36 | 16 kHz | 8.192 s |
| `$F` | 18 | 32 kHz | 4.096 s |

These are storage durations. The length latch itself is sixteen bits wide, so loading zero gives a zero count. Streaming writes can raise a running length beyond `$FFFF` bytes.

### Playing a short phrase

Suppose voice RAM already contains 4,096 bytes of speech starting at `$1234`. At 8 kHz the two samples per byte give about 1.024 seconds. With the circuit stopped and no memory access pending, the following writes prepare the phrase.

| Register | Successive values | Purpose |
|---|---|---|
| `$1808`, then `$1809` | `$34`, `$12` | Put the start address in the latch |
| `$180D` | `$0C`, `$08`, `$00` | Set the reader to the first high nibble |
| `$1808`, then `$1809` | `$00`, `$10` | Replace the latch with the length `$1000` |
| `$180D` | `$10`, `$00` | Load and release the count |
| `$180E` | `$0C` | Choose about 8 kHz |
| `$180D` | `$60` | Start and request an automatic stop |

The sample divider runs even during silence. Starting, stopping, resetting or loading a length leaves the phase of that clock alone. A change of rate alters the time taken by the remaining part of the current period. For example, after nine of the eighteen divider steps, the last nine steps take place at the new rate. Even at a fixed rate, a CPU store requesting playback can fall anywhere between sample boundaries.

### Why the playing flag stays on after the end

At each boundary the circuit examines `$180D`. It can run with bit 5 set unless bit 6 and the end flag are both set. The first running period raises bit 3 of `$180C` without taking a sample from memory. Each successive running period consumes one nibble. An idle period breaks this sequence, so the next start has a fresh initial period. After two consecutive idle boundaries the playing bit clears halfway through the second idle period.

![Two bytes through the decoder. Four nibbles exhaust the count, the next sets end, and the playing flag falls two and a half periods later.](figures/disc-voice.svg)

*Figure 15.1. Playback from rest with length 2 and control `$60`. Time zero is the rise of the playing flag. The CPU's request came earlier.*

After the four nibbles of the two bytes, the count is zero. At period 5 the circuit takes one more nibble, sets end and advances the read pointer. Periods 6 and 7 take nothing. The playing flag clears at 7.5. At 8 kHz the end flag rises 625 µs after the playing flag and the playing flag falls at 937.5 µs. The general interval to end is `2N + 1` sample periods from the rise of the playing flag.

With control `$20` the decoder continues into the following memory after end. The half flag normally drops one period after end as the comparison sees the wrapped count. Setting bit 6 later still makes playback stop. A fresh length during playback replaces whatever remained. A new address on its own leaves the playing position unchanged. Playback shares the read pointer but leaves the CPU's previous byte in `$180A` intact.

## Moving a voice directly from disc

A recording in a data track can reach voice RAM without a load and store instruction for every byte. The **direct memory access** (DMA) circuit accepts a byte from the drive, performs its bus handshake and passes the byte to the same writer used by `$180A`.

Prepare the write pointer, issue a READ and wait for a data request at `$1800`. Then write one of the following values to `$180B`. Leave `$1808` alone while DMA owns the data phase.

| Value | Operation |
|---|---|
| `$00` | Disable DMA |
| `$01` | Take data through the end of this sector, then clear the bit |
| `$02` | Keep taking data across sector boundaries |

At two slots per byte a sector takes `2,048 × 2 = 4,096` slots, about 7.11 ms or 50,900 high-speed cycles. The drive produces another sector every 13.33 ms. The transfer fits comfortably inside the service interval from Chapter 14, and the voice can play at the same time.

With `$01` the bit takes about 163–189 high-speed cycles after the last byte to clear on a Duo. For another sector, wait for its request before arming again. Writing `$01` in the gap with no request can leave it cleared again within 0.14 ms. With `$02` the bit stays set even when the bus reaches status. Turn DMA off explicitly and finish the status and message handshakes with the CPU.

At 16 kHz the decoder consumes 8,000 bytes of codes each second. A 2,048-byte sector lasts 256 ms. During the 7.11 ms it takes to bring that sector in, about 114 nibbles go out. The count therefore grows by roughly 1,991 bytes. Half a buffer buys about 4.1 seconds to find the next stretch of speech. Leave room both for the seek and for the data that can arrive much faster than the decoder consumes it.

## Mixing and fading

The PSG supplies a left and right signal. Disc music has its own left and right outputs. The mono voice signal feeds both sides. Analog stages combine the sources, filter the result and drive the audio outputs. The PSG balance registers can move the bell to one side without moving the voice. The absolute levels and filtering depend on the audio circuit in the machine.

A **fader** reduces the level of one recorded source over time. Write a control value to `$180F`. Bit 3 starts a fade, bit 1 selects voice instead of disc music and bit 2 selects the shorter interval.

| Value | Effect |
|---|---|
| `$00` | Cancel fading |
| `$08` | Long fade of disc music |
| `$0A` | Long fade of the voice |
| `$0C` | Short fade of disc music |
| `$0E` | Short fade of the voice |

Allow roughly six seconds for a long fade and two and a half for a short one. These are nominal durations. The exact gain curve and time to silence are less certain than the digital sample counts. The disc position or the voice pointer can continue to advance as the sound fades. To move from the square to a quiet room, the program can fade the music, leave the last spoken words audible and then stop the drive's playback before loading the room.

---

[← Talking to the disc drive](14-disc-bus.md) · [Guide contents](README.md) · [The Arcade Card →](16-arcade-card.md)
