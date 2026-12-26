# 14. Talking to the disc drive

With the hardware page mapped at zero, `LDA $1801` can read a byte from the disc interface. Executing the same instruction a second time can give the same byte, even with a thousand more waiting behind it. The drive needs a separate signal to tell it the first byte arrived safely. Once we follow that signal we can see how the CPU can also send commands, check their results and leave a piece of music playing on its own.

## Two ends of a bus

The connection uses a small set of signals from the Small Computer System Interface (SCSI). The console initiates a command and the drive is its target. They share eight data lines. The drive indicates which end should put a byte on those lines and what the byte means. The combination is called a **phase**.

The interface makes the signals available as bits in the hardware page. We will follow a Japanese Duo. Its drive timings illustrate how much the different waits can vary. Read and write functions at one address can be quite different. An empty cell below means that no operation in this chapter depends on that direction.

| Offset | Read | Write |
|---|---|---|
| `$1800` | Bus signals | Select the drive |
| `$1801` | Bus data, no acknowledgment | Put a byte on the bus |
| `$1802` | Interrupt enables | Interrupt enables and acknowledgment (ACK) |
| `$1803` | Interrupt sources and audio channel. Closes backup RAM | |
| `$1804` | | Drive reset on bit 1 |
| `$1805` | Disc audio sample, low byte | Request a fresh sample |
| `$1806` | Disc audio sample, high byte | |
| `$1807` | Subcode, clears the subcode request | Backup RAM gate on bit 7 |
| `$1808` | Incoming data with automatic ACK | Voice address, low byte |
| `$1809` | | Voice address, high byte |
| `$180A` | Voice RAM read latch | Write voice RAM |
| `$180B` | Transfer control | Transfer disc data to voice RAM |
| `$180C` | Voice playback and access state | |
| `$180D` | | Voice memory and playback control |
| `$180E` | | Voice sample rate |
| `$180F` | | Audio fade and special address mode |

Use these sixteen offsets directly. On a Duo the following group beginning at `$1810` does not repeat the register set. [Chapter 15](15-disc-audio.md) follows the sample and voice circuits in detail.

### Reading the phase

Read `$1800` and mask the result with `$F8` to keep the five bus signals. A set bit means the signal is asserted, regardless of the voltage used on the cable.

| Bit | Signal | Meaning when set |
|---:|---|---|
| 7 | BSY | The drive holds the bus |
| 6 | REQ | The drive requests a transfer of one byte |
| 5 | MSG | The byte is a message |
| 4 | C/D | Control information, including a command, status or message |
| 3 | I/O | The byte travels from the drive to the console |

As an example, `$C8` has BSY, REQ and I/O set. The drive has a byte for the CPU. C/D and MSG are clear, so this is an ordinary data byte. A slightly different value, `$D8`, tells the CPU to collect a status byte instead.

| Phase | REQ clear | REQ set | What the CPU does when requested |
|---|---|---|---|
| Bus free | `$00` | | Can start a selection |
| Drive working | `$80` | | Wait for a phase with a request |
| Command | `$90` | `$D0` | Supply one command byte |
| Data in | `$88` | `$C8` | Accept one reply or sector byte |
| Status | `$98` | `$D8` | Accept the result code |
| Message in | `$B8` | `$F8` | Accept the closing message |

The phase can become visible well before the first byte is ready. With `$88` on the bus, `$1801` may still contain part of the previous reply.

## One byte, four changes of signal

While REQ is set the CPU either reads `$1801` or writes the byte requested there. Then it sets bit 7 of `$1802`. This is the **acknowledgment**. The drive drops REQ, telling the CPU it has seen ACK. Only then does the CPU clear ACK. Both signals have now returned to their starting state.

![The drive raises REQ and offers a data byte. The CPU reads it before raising ACK. REQ falls first and ACK follows.](figures/disc-bus.svg)

*Figure 14.1. A manual handshake. For an incoming byte the drive has already placed the value on the data lines at 1. For an outgoing byte the CPU supplies it between 1 and 2. The intervals can have different lengths.*

Suppose the interrupt enables are `$50`. The two writes to `$1802` are `$D0` and `$50`. Writing `$80` and then zero would also acknowledge the byte, but would disable those interrupts. The code controlling ACK needs to share one copy of the enable bits with any interrupt routine that changes them.

For an incoming **data** byte the interface can perform the handshake itself. When the phase reads `$C8` and ACK is clear, read `$1808` once. The result is the byte and the interface pulses ACK. Reading it just to inspect the bus can consume a byte. Use `$1801` for inspection and the manual handshake for commands, status and messages. A write to `$1808` goes to an entirely different circuit.

## A complete exchange

Begin with ACK clear and the bus free. Write `$81` to `$1801` to put the selection pattern on the bus, then write any value to `$1800`. Wait for BSY and a request. During command phase send one byte per handshake, starting with the operation code. The byte count follows from the operation. Check the phase each time because the drive can reject a command early.

For a simple example, ask for the first and last track numbers on a disc with eleven tracks. The numbers in this exchange are hexadecimal. Each row lists the bus value **with** REQ asserted and the bytes transferred in successive handshakes.

| `$1800 & $F8` | Direction | Bytes | Meaning |
|---|---|---|---|
| `$D0` | To drive | `DE 00 00 00 00 00 00 00 00 00` | Read the track range |
| `$C8` | From drive | `01 11 00 00` | Tracks 1 through 11 |
| `$D8` | From drive | `00` | Good status |
| `$F8` | From drive | `00` | Command complete |

Wait for BSY to clear after the last ACK. There were sixteen handshakes. The four reply bytes account for only a quarter of them. A command that returns no data still normally ends with status and a message.

A status of `$02` means **check condition**. Complete the message handshake, release the bus and ask for details with REQUEST SENSE. A zero message after an error simply ends the exchange.

### How long to wait

The following intervals illustrate the range of times on a Japanese Duo. They refer to different pairs of events. A command can have a long mechanical delay in addition to the time taken by the bus itself.

| Start | Finish | Typical interval on this drive |
|---|---|---:|
| Selection with disc ready | BSY asserted | 5.0–5.2 ms or 9.6–9.9 ms |
| Selection while drive still starting | BSY asserted | 1.3–2.9 ms |
| ACK asserted for status or message | REQ released | 1–3 µs |
| Last byte of TEST UNIT READY | Status request | 203–208 µs |
| Last data byte of READ | Status request | 710–1,008 µs |
| ACK released for status | Message request | 53–66 µs |
| ACK released for message | Bus free | Usually 76–89 µs, sometimes over 250 µs |

Even 1 µs is about seven high-speed CPU cycles. A pair of successive stores cannot replace the check for REQ going low. Wait on the signals and provide a way out if the drive fails to answer. Use different time limits for a handshake, a seek and the initial spin-up.

Bit 1 of `$1804` holds the drive in reset while set. After release the bus can be free and the drive able to accept commands well before the disc is ready. For example, a Duo can take about six seconds to report ready with a disc and about fourteen to decide that an empty drive has no disc. Repeated resets during this interval can keep starting the process again.

## Finding a disc and reading it

The short commands have six bytes. The remaining commands in this chapter have ten. Byte numbers start at zero and the examples fill unused fields with zero.

| Operation | Command bytes | Normal data reply |
|---|---|---|
| TEST UNIT READY | `00 00 00 00 00 00` | None. Check status |
| REQUEST SENSE | `03 00 00 00 0A 00` | Ten bytes explaining the condition |
| READ | `08 HH MM LL NN 00` | One or more 2,048-byte sectors |
| Read contents | `DE mm tt 00 00 00 00 00 00 00` | Four bytes selected by mode |

The six-byte REQUEST SENSE command above asks for ten reply bytes. A typical reply has the form `70 00 KK 00 00 00 00 02 00 CC`. The key `KK` classifies the problem. The final code `CC` gives the detail.

| Key | Code | Meaning |
|---|---|---|
| `00` | `00` | No error |
| `02` | `04` | Drive still getting ready |
| `02` | `0B` | No disc |
| `05` | `21` | Requested track outside the directory |
| `05` | `2C` | Command invalid in the current state |

### The directory

In `$DE`, byte 1 selects the answer. Track numbers and the three fields of a time use **binary-coded decimal** (BCD). Each hexadecimal digit stands for one decimal digit, so `$11` means eleven. Convert each field to an integer before doing the arithmetic in [Chapter 13](13-cd-system.md).

| Byte 1 | Byte 2 | Four data bytes |
|---|---|---|
| `$00` | Zero | First track, last track, zero, zero |
| `$01` | Zero | Absolute minute, second and frame of lead-out, then zero |
| `$02` | Track in BCD | Absolute minute, second and frame of index 01, then type |

The type is `$04` for data and `$00` for audio. An audio track with pre-emphasis also gives zero here. Read the position to find that flag. Use mode 1 for lead-out. Asking for an absent track with mode 2 can go straight to status `$02` without any data, including an attempt to use `$AA` as a track number.

### Building a READ

The address in READ is a **binary** LBA. Bits 4–0 of byte 1 hold bits 20–16 of the address. Bytes 2 and 3 hold the middle and low bytes. Byte 4 gives a count from 1 to 255. Zero encodes 256 sectors, a transfer of 512 KiB.

Take the data track that starts at `00:49:65`. The directory answer for it is `00 49 65 04`. To fetch the program from the previous chapter, add two sectors to LBA 3,590. The result, 3,592, is `$000E08`. Send `08 00 0E 08 08 00`. The reply consists of eight sectors followed by **one** status and message exchange.

The drive carries across the low sixteen bits. For example `08 00 FF FF 02 00` returns LBAs 65,535 and 65,536. A program that divides the read into two commands must carry into byte 1 itself.

## Keeping up with the pickup

Immediately after a READ command the drive can hold BSY alone, `$80`, while it seeks. It can then show data in, `$88`, for another 130–196 ms before the first request. The transition to `$C8` is the event to time. At this point the pickup can be roughly two sectors beyond the beginning of the requested sector. The reader needs time to collect and correct the data before releasing it.

For a continuous read the first requests of successive sectors are normally 13.333 ms apart. At 7.15909 MHz this gives about 95,455 cycles per sector, or 46.6 cycles per byte. That looks like a comfortable margin for a 42-cycle loop. There is a second constraint.

```text
 time from first REQ       0                      12.0   13.33 ms
                           │                        │       │
 sector N                  ├──── take 2,048 bytes ──┤       │
 drive                     │                   needs room   │
 sector N + 1              │                                ├────►
```

*Figure 14.2. Approximate service interval on a Duo. The reader can need room for the following sector well before that sector's first request.*

A loop taking 41 cycles per byte uses `2,048 × 41 = 83,968` cycles, about 11.73 ms. At 42 cycles it takes 86,016 cycles, about 12.02 ms. On this drive the first loop kept up and the second missed the next sector. An interrupt handler that takes 1 ms can easily use up the margin of the faster loop.

The position of a delay matters as much as its length. Inserting a 1.96 ms pause before byte 1,540 can make the next sector late. Moving that pause to just before one of the final two bytes can still give an on-time sector, even when the last byte leaves at 13.1 ms. The precise point at which the drive checks progress remains uncertain. Aim to finish well inside 12 ms and allow for the time spent entering the loop.

A missed sector has to come around again. Near LBA 4,102 one turn takes about 133 ms. A common delay is two extra turns, giving about `13.33 + 2 × 133 = 279.33` ms between first requests. Three or four extra turns are possible. The bytes still arrive in order, and the next timely transfer restores the 13.333 ms rhythm. Missing each of 31 boundaries in a 32-sector read at this radius can add more than eight seconds.

## Interrupts and the other stream of bytes

Five sources share the CPU's IRQ2 input. Each has a flag in `$1803` and an enable at the same bit in `$1802`. A one here **enables** the source. At the CPU, a one in bit 0 of `$1402` **masks** IRQ2. The processor's interrupt disable flag also has to allow entry.

| Bit | Mask | Source | How to service it |
|---:|---|---|---|
| 2 | `$04` | Voice length below the half threshold | Refill the buffer or mask the source while the flag remains set |
| 3 | `$08` | Voice end | Load a new length or reset the voice circuit |
| 4 | `$10` | New subcode symbol | Read `$1807` |
| 5 | `$20` | Drive status or message | Check the phase and handshake the byte |
| 6 | `$40` | Drive data | Check the phase and take the data |

The interface asserts IRQ2 while `enables AND flags AND $7C` is nonzero. The flags remain visible even for disabled sources. Bit 1 of `$1803` identifies an audio channel and bit 7 of `$1802` drives ACK. Neither belongs in the interrupt calculation.

With the enable mask at `$18`, both a voice end and a new subcode byte can be pending. Reading `$1807` removes the subcode request. IRQ2 remains asserted until the program deals with voice end too. Reading `$1803` leaves both flags alone but closes backup RAM. For drive transfers the exact behavior of bits 5 and 6 between handshakes is less certain. Use the phase and REQ at `$1800` to decide when to move each byte.

### Assembling a position from subcode

While following the recording, the drive supplies about 7,350 subcode symbols per second. That is one every 136.05 µs or 974 high-speed CPU cycles. The register holds one symbol. A second read before the next arrival returns the same value. An unread value is replaced when the next one arrives.

The Duo presents two synchronization marks as `$1F` and `$FD`. Each of the next 96 bytes carries one bit from each of eight channels P through W. Take bit 6 of each byte for channel Q. Pack the first bit into bit 7 of the first output byte, the second into bit 6 and so on. The result is twelve bytes.

| Q byte | Ordinary position record |
|---|---|
| 0 | High nibble for control, low nibble 1 for position |
| 1–2 | BCD track and index |
| 3–5 | Minute, second and frame within the track |
| 6 | Zero |
| 7–9 | Absolute minute, second and frame |
| 10–11 | Inverted CRC, high byte first |

For the CRC start a 16-bit register at zero. Feed bytes 0–9 most significant bit first. For each bit take its exclusive OR with the old top bit, shift the register left by one and keep sixteen bits. If the exclusive OR was one, apply exclusive OR with `$1021` to the register. Complement the final sixteen bits and compare with bytes 10 and 11. The two synchronization marks alone give no assurance that the position is valid.

During a seek, the spacing of the marks can vary and many records can fail this check. Even a good record can describe something else. Low nibble 2 carries a catalog number and 3 identifies a recording. In the lead-in, track zero indicates a directory record. For most programs the drive's own position command is much easier to use.

## Four commands for music

The audio commands have ten bytes each. A program can choose where to begin, set an end and ask what the pickup is doing while the sound plays. The drive can keep a command open until the music ends, so the choice of command also determines when the bus becomes available.

### Set the start with `$D8`

Byte 1 selects the action. Zero moves to a cue point and waits there in pause. One moves there and plays. Both `$D8` and `$D9` accept the same position formats.

| Byte 9 | Position field | Example for a start command with pause |
|---|---|---|
| `$00` | Bytes 3–5, binary LBA, high byte first | `D8 00 00 00 60 F1 00 00 00 00` |
| `$40` | Bytes 2–4, absolute BCD minute, second and frame | `D8 00 05 32 67 00 00 00 00 40` |
| `$80` | Byte 2, BCD track number | `D8 00 05 00 00 00 00 00 00 80` |

These three commands reach the same place if track 5 begins at `05:32:67`. That is `332 × 75 + 67 − 150 = 24,817` sectors, or `$0060F1`. A track number selects index 01. A time or LBA can also place the start inside recorded pregap material.

In the pause form, BSY can remain asserted throughout the seek. The status typically follows a valid position reading several sectors before the requested start. This gives the mechanism room to approach the first sound. Once the drive reports success, finish the message handshake before issuing the next command.

### Set the end with `$D9`

Byte 1 now describes how to finish. Modes 1 through 3 also start playback from the pause prepared by `$D8`.

| Mode | Audio behavior | Bus behavior |
|---|---|---|
| `$00` | Conventionally an immediate stop | Exact timing and state transitions on the Duo are uncertain |
| `$01` | Return to the start and repeat | Data request near each end, no ordinary completion while repeating |
| `$02` | Play through the end and stop | Status when the sound ends |
| `$03` | Play through the end and stop | Status promptly, about 0.6–0.7 ms after the command on a Duo |

Modes 2 and 3 **include the final sector**. For one second beginning at LBA 24,817 choose an end of 24,891, which is `$00613B`. Send `D9 03 00 00 61 3B 00 00 00 00` for early status. With `02` in byte 1 the audible interval is the same. The status can now trigger IRQ2 at the end if bit 5 is enabled. Time spent waiting for the first sector precedes that one second in both cases.

In repeat mode a request near each end has bus value `$C8`, data `$00` and interrupt flag `$40`. It can appear 2–5 ms before the last sound. The drive repeats whether the CPU accepts the byte or leaves it waiting. Another request can appear on the next pass. Waiting for the normal status phase would keep the program there indefinitely.

### Stop playback with `$DA`

Send `DA 00 00 00 00 00 00 00 00 00`. The operation is often called pause. It succeeds while playing. Its resulting state differs from a cue prepared with `$D8`. In particular, a fresh `$D9` in mode 3 can release a cue but fails after `$DA`. To resume at a known point, save the position and issue another start command.

A second `$DA`, one after natural completion, or one after READ gives a sequence error. Sending it during a prepared cue also gives an error, but the cue survives. A mode 3 end command can still start that cue.

### Read the position with `$DD`

Send `DD 00 00 00 00 00 00 00 00 00`. The ten data bytes combine the drive's state with selected fields from channel Q.

| Reply byte | Meaning |
|---|---|
| 0 | `$00` playing, `$01` settled after `$DA`, `$02` cued by `$D8`, `$03` stopped or in transition |
| 1 | Control and record type, commonly `$01` for audio, `$11` for audio with pre-emphasis, `$41` for data |
| 2–3 | Track and index |
| 4–6 | Track time in BCD |
| 7–9 | Absolute time in BCD |

For example, `00 01 05 01 00 00 10 05 33 02` means ordinary audio ten sectors into track 5 of the example disc. Absolute time advanced from 67 frames through 74 and then into the next second. Subtract the relative time to find the start. In index 00 the time counts down, so add the remaining interval instead. Indexes 02 and 03 continue counting from index 01.

A read immediately after `$DA` can give `$03`. On a Duo the transition to `$01` can take between about 10 and 40 ms. The change proceeds even if the CPU never asks for a position. A READ or the natural end of playback leaves `$03`. In a prepared pause the position can advance for several sectors then jump back, as the pickup follows the same turn again.

## When two commands overlap

A new selection can break into an unfinished command. The drive can release the bus after roughly 2–5 ms and request a new command. Any mechanical action already in progress has a separate lifetime.

- During a `$D8` seek the pickup can continue to the cue even after losing the bus. A position request may describe a point along the way. A READ replaces the seek.
- Between sectors of a READ, a new selection can bring up the old status and message instead of command phase. Complete those and select again.
- In the silent gap of a repeating `$D9`, taking the bus can leave one more complete pass before playback stops.
- The drive can still report status for a mode 2 end command when the music ends. A position inquiry leaves that pending completion in place. READ and `$DA` cancel it.

Imagine that the drive has offered the sixth byte of a position reply and the CPU has not yet acknowledged it. The bus reads `$C8` and the byte is `$02`, the seconds field. The old mode 2 playback ends. The bus now reads `$D8`, yet `$1801` still holds the same `$02`. After ACK the drive offers another status request, this time with the real status `$00`, then the message. The rest of the position reply never arrives. If the first position byte had yet to appear, the entire reply could disappear.

The simplest way to ask for frequent positions during music is to select mode 3 and finish its status and message immediately. The bus is then free and there is no second completion waiting to interrupt a later reply.

---

[← From a compact disc to a running program](13-cd-system.md) · [Guide contents](README.md) · [Music from the disc and voices from RAM →](15-disc-audio.md)
