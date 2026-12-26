# 13. From a compact disc to a running program

The player crosses a bridge into a new town. The street map occupies 32 KiB and the drawings of the townspeople another 24 KiB. On a HuCard the CPU might find them by changing a bank number. On a compact disc there could be several minutes of recorded sound between the old map and the new one. How does the console get from one scene to the next without keeping the player waiting?

The machine has two ways to save time. It can request a long run of neighboring blocks, called **sectors**, in one operation. It can also keep material in RAM for the next scene. The Super CD system gave games four times as much room to do this.

## What the drive adds

The original **CD-ROM²** system puts the console and the drive together on an Interface Unit. The console reaches the interface through its rear expansion connector. The drive has its own controller, motors and optical pickup. A System Card in the HuCard slot supplies the startup program and a library of subroutines in ROM. In North America the corresponding add-on is the TurboGrafx-CD.

The interface gives the CPU ordinary read/write memory for programs from disc. It also provides a small memory for saved games, a separate store for recorded voices and a way to send commands to the drive. The CPU can use these circuits directly. Even code running from a HuCard can operate the drive when the hardware is present.

![A drive sends data through the interface to the CPU or directly to voice RAM. Stereo sound, decoded speech and the PSG feed one mixer.](figures/disc-paths.svg)

*Figure 13.1. Three paths out of the drive. The CPU copies program bytes through the interface. A transfer circuit can fill voice RAM directly. A music track can reach the mixer without going through either RAM.*

The **Super System Card** upgrades the original installation. It contains version 3.0 of the system software and 192 KiB of extra program RAM. The **Super CD-ROM²** add-on packages the corresponding facilities with the drive. A **Duo** puts the console in the same case as well. A Duo can start a disc with an empty card slot.

| Installation | Where the system software comes from | Program RAM added to the console |
|---|---|---:|
| Original drive and Interface Unit with a 1.x or 2.x System Card | Removable card | 64 KiB |
| Same units with a Super System Card | Removable card | 256 KiB |
| Super CD-ROM² add-on | Inside the add-on | 256 KiB |
| PC Engine Duo, Duo-R, Duo-RX or TurboDuo | Inside the console | 256 KiB |

All four arrangements have a further 64 KiB for compressed sound and normally 2 KiB for saves. The console retains its own work RAM and video memory. The [Arcade Card](16-arcade-card.md) supplies a further 2 MiB through a different kind of connection. Neither the Super upgrade nor the Arcade Card changes the nominal speed of the disc.

## Where the CPU finds the memory

The physical bank numbers below each cover 8 KiB. A range of banks can hold more than the CPU can address at once. The program brings the banks it needs into the eight logical pages with the memory page registers (MPRs) described in [Chapter 2](02-memory.md).

| Physical bank | Use in a CD system |
|---|---|
| `$00–$1F` | System ROM area, 256 KiB on the Duo |
| `$40–$43` | Four data ports when an Arcade Card is fitted |
| `$68–$7F` | Extra 24 banks of program RAM on a Super system |
| `$80–$87` | Eight banks of program RAM common to both generations |
| `$F7` | Backup RAM at offsets `$0000–$07FF` |
| `$F8` | The console's first 8 KiB of work RAM |
| `$FF` | Hardware registers, including the CD interface at offsets `$1800–$180F` |

With `$FF` in MPR0, the offset of a hardware register is also its CPU address. Bit 7 of the controller port at `$1000` reads zero with the CD interface present. That says nothing about a disc being in the drive. A Japanese Duo also returns `00 AA 55 03` at `$18C0–$18C3`. This signature identifies Super hardware. It can be present before any writes to those addresses. During a disc program, writing the signature bytes back is unnecessary for normal access to RAM.

On that Duo the entire run from `$68` to `$87` holds distinct bytes. A load or store there takes the same time as one in the console's own work RAM. The 64 KiB section begins at physical address `$100000`, so the 192 KiB expansion actually precedes it in address order. Code written for the smaller system can keep using its original bank numbers. A new program can keep frequently used graphics below bank `$80` while it replaces the contents of the old banks.

## What happens at startup

At reset the CPU can already fetch from bank `$00` through the page at `$E000–$FFFF`. The System Card supplies the reset vector and the code it points to. The drive needs time to spin up, focus the laser and read the disc's list of tracks. The firmware can display a start screen and handle the controller in the meantime.

A typical game disc begins with an audio track and has a data track next. The track sizes can vary. The drive's **table of contents** (TOC) tells the firmware where each begins and which ones contain data. The first two sectors of the game's data track each supply 2,048 bytes. Together they hold the initial program loader (IPL) and its information block. The loader runs in work RAM. It can ask the firmware to read more sectors into program RAM, arrange the pages and enter the game.

The following fields belong to the usual loader format. A disc can supply further loading code of its own. The offsets are from the start of the **second** data sector, which normally appears at `$3000` in work RAM.

| Offset | Meaning for a normal program load |
|---|---|
| `$00–$02` | First program sector relative to the data track, most significant byte first |
| `$03` | Number of program sectors to load |
| `$04–$05` | CPU load address, low byte first |
| `$06–$07` | CPU entry address, low byte first |
| `$08–$0C` | Initial bank selections for MPR2 through MPR6, relative to bank `$80` |
| `$0D` | Opening mode, zero for a simple load |

Consider the following fourteen bytes.

```text
  00 00 02    08    00 40   00 41    00 01 02 03 04    00
  sector    count   load    entry      five pages      mode
```

The program begins two sectors into the data track. The loader reads eight sectors, or 16 KiB, into `$4000–$7FFF`. MPR2 and MPR3 expose banks `$80` and `$81` there. The first instruction at `$4100` comes from offset `$0100` of bank `$80`. The program might use the preceding 256 bytes for tables. It must initialize any variables it expects to start at zero. Unused banks can still contain the values left by startup.

A zero count has a special meaning in this loader. It skips the program read and adds the entry field to `$3000`, allowing code already in the second sector to run. For example, an entry field of `$0040` gives `$3040`.

The usual arrangement leaves hardware in MPR0, work RAM in MPR1 and the System Card's first bank in MPR7. This keeps the firmware jump table at `$E000` available. For example, the sector read routine is reached through `$E009`. Its software interface can take a sector number relative to the data track. The [drive command](14-disc-bus.md) underneath it needs a number relative to the disc.

## Positions on the spiral

A recorded track is a stretch of a single spiral winding outwards. One sector passes the pickup in 1/75 of a second at normal speed. The drive uses both a linear count and a clock-like notation to locate it.

- The **logical block address** (LBA) counts sectors from zero at the normal start of the first track.
- **Absolute time** gives minutes, seconds and frames (MSF). A frame here lasts one sector. LBA 0 corresponds to `00:02:00`.
- **Track time** starts at zero at index 01 of each track. An optional interval before that point, the pregap, has index 00. Its track time counts down as absolute time advances.

For absolute time `M:S:F`, first calculate `75 × (60 × M + S) + F`, then subtract 150 to obtain the LBA. A track starting at `00:49:65` begins at LBA 3,590. The eight sectors of the example above are therefore LBAs 3,592 through 3,599. The 150-sector adjustment applies once when converting the track start. Adding a distance of two sectors needs no further adjustment.

The lead-in before the tracks carries the TOC repeatedly. The lead-out marks the region beyond the final track. A separate stream called **subcode** carries that directory and the changing position along the spiral. This lets the drive find its way even in a stretch of recorded silence.

## From reflected light to bytes

A laser spot follows a line of shallow pits and the flat regions between them, called lands. Reflected light falls on a set of photodetectors. Differences between detector outputs help the focus and tracking circuits keep the spot on the recording. The fast changes in the combined signal carry the recorded pattern. A change between pit and land marks a transition. The **distance between transitions** carries information.

The reader recovers a clock from these transitions. If they came too close together the optics could have trouble separating them. A long stretch without a transition would leave the clock without a reference. **Eight-to-fourteen modulation** (EFM) represents each eight-bit symbol by fourteen channel bits. Three joining bits between symbols help keep successive transitions between 3 and 11 channel clock intervals apart.

The small repeating unit at this level is called a channel frame. It has a synchronization pattern 24 channel bits long, three joining bits and 33 symbols with their joining bits. That makes `24 + 3 + 33 × 17 = 588` channel bits. One symbol is for subcode or its synchronization. The remaining 32 carry information and error correction.

```text
         588 channel bits                          7,350 times a second
                   │ recover timing, recognize sync, undo EFM
                   ▼
       1 subcode symbol + 32 coded bytes
               │                │ correct errors and undo interleaving
               ▼                ▼
      groups of 98          24 bytes per frame on average
               │                │
      96 useful symbols     98 × 24 = 2,352 main-channel bytes
      plus two marks        per sector or 588 stereo sample pairs
```

*Figure 13.2. The same word “frame” has two uses on a CD. There are 98 channel frames in the time of one MSF frame. The main and subcode streams have separate synchronization, so this is a rate calculation.*

The channel clock is `588 × 98 × 75 = 4,321,800` Hz. One small frame takes about 136 µs. A scratch a few millimeters long along the spiral could spoil many neighboring symbols. To cope with that the recording spreads related bytes over time, a process called **interleaving**.

Two stages of Reed–Solomon coding add check symbols. On the way back the first decoder corrects errors it can locate and marks doubtful bytes. Delays then put related bytes back together and spread a short burst of damage among many groups. The second decoder can use those marks when it corrects each group. This arrangement is called the cross-interleaved Reed–Solomon code (CIRC). Its eight check bytes per 24 information bytes are already accounted for when the drive recovers the 2,352 bytes.

## Why a program sector gives only 2,048 bytes

A music player can sometimes bridge a short gap with an estimate of the missing waveform. A guessed byte in a jump instruction could send the CPU anywhere. A Mode 1 data track spends another 304 bytes of each sector on identification and protection.

| Byte positions, decimal | Size | Purpose |
|---|---:|---|
| 0–11 | 12 | Synchronization, `00`, ten `FF` bytes and `00` |
| 12–15 | 4 | Absolute minute, second, frame and mode `01` |
| 16–2,063 | 2,048 | Program or other user data |
| 2,064–2,067 | 4 | Error detection code over bytes 0–2,063 |
| 2,068–2,075 | 8 | Zero bytes |
| 2,076–2,247 | 172 | P parity |
| 2,248–2,351 | 104 | Q parity |

A reversible scrambling pattern breaks up repeated values in the recorded sector after its synchronization field. The reader undoes it to recover the layout above. The four-byte error detection code is a cyclic redundancy check (CRC). It helps decide whether the result is usable. The P and Q parity bytes give two ways to group the data for correction. The P groups run through the data in one direction and the Q groups cross them diagonally. A byte that cannot be recovered in one group may be recoverable in the other. These letters also occur in subcode, which has its own independent channels.

The CPU receives the useful 2,048 bytes of each successful read. At 75 sectors per second the maximum sustained rate is 153,600 bytes per second, or 150 KiB/s. Four sectors fill a physical bank. Filling all eight original banks takes about 427 ms of disc time. Filling all 32 Super banks takes about 1.71 seconds, before any delays for finding the data.

## Waiting for a sector

The spindle motor slows down as the pickup moves outward. This keeps the speed of the recording past the spot nearly constant. At a radius of 28 mm and a surface speed of 1.21 m/s, one turn takes `2 × π × 0.028 / 1.21` seconds, about 145 ms. Nearly eleven sectors fit on that turn. At twice the radius, nearly twice as many fit.

To estimate the radius from the sector number, think of winding a narrow ribbon of width `p` around a circle of radius `r₀`. Here `p` is the spacing between successive turns. The area covered by the ribbon is its length times its width. The same area is the difference between two circles.

```text
length = (LBA + 150) × surface speed / 75
radius = √(r₀² + length × p / π)
period = 2 × π × radius / surface speed
```

With a starting radius of 25 mm at absolute zero, a pitch of 1.5 µm and a speed of 1.2115 m/s, the estimates are as follows. Use meters throughout the calculation.

| LBA | Time per turn | Sectors per turn |
|---:|---:|---:|
| 0 | 129.8 ms | 9.7 |
| 4,102 | 133.0 ms | 10.0 |
| 20,000 | 144.9 ms | 10.9 |
| 100,000 | 193.9 ms | 14.5 |
| 300,000 | 281.2 ms | 21.1 |

The numbers vary with the recording. Finding a new position is called a **seek**. Even for a short seek, moving the spot to the right radius solves only half the problem. The desired sector still has to turn into view. A command given 5 ms later can catch the same sector on the same turn. If the pickup has just missed it, those 5 ms can cost an extra 145 ms.

A paused drive keeps tracking the spiral. To wait near a position it jumps back one turn at intervals. Near LBA 19,797 a Duo waiting to play audio can report positions 14, 13, 12 and so on down to 5 sectors short of the target, then return to 14 short. The nine intervals from 14 to 5 take 120 ms. With a 144.7 ms turn, about 24.7 ms remain for the return between those two position reports.

A longer seek may take several jumps, each followed by a fresh position reading. Over large distances the mechanism can make a rapid coarse move before it begins those steps. On one Japanese Duo a move of 300 sectors to an audio cue took 124–315 ms from the last command byte to status. A move of 2,500 sectors took 1.04–1.47 seconds, while 10,000 sectors took 0.58–1.11 seconds. The change in strategy appears around a few hundred turns on this drive. A fixed delay per sector would predict the wrong order.

For the town at the start of this chapter the best case is 28 consecutive sectors in about 373 ms. If the next town shares the same 24 KiB of drawings, keeping them in RAM saves twelve sectors each time. It may also save a whole seek.

## Saving a game

The disc can supply a town every time the game starts. It cannot remember which doors the player has unlocked. A backup supply keeps a small static RAM powered when the console is off. This is the **backup RAM** (BRAM). Retention depends on the condition and charge of the backup supply.

With `$F7` in MPR4 the usable window is `$8000–$87FF`. The remaining 6 KiB of that page do not provide three more copies. A gate protects the contents against stray writes.

1. Save the page mapping and arrange for no interrupt handler to read `$1803` during the access.
2. Map the bank and write `$80` to `$1807`. Bit 7 alone opens the gate.
3. Read or write the required bytes. Both CPU speeds work on the Duo.
4. Write zero to `$1807` to close the gate. Restore the mapping and interrupt state.

**Any read of `$1803` closes the gate.** That includes a read to find the cause of an unrelated CD interrupt. On a Duo, reading `$1807` returns subcode, so it cannot tell the program whether the gate is open.

When the gate is closed, writes have no effect. At low speed a read on the Duo gives `$FF`. At high speed an ordinary load can pick up the preceding value on the bus. For example, put bank `$F7` in MPR3 instead and execute `LDA $5FFF,X` with X equal to 1. The final address is `$6000`, yet the value can be `$5F`, the high byte before indexing. A block transfer can give different values again.

### How several games share 2 KiB

The normal save format is a software convention. The first 16 bytes form a volume header. Its first four characters are `HUBM`. Two little-endian words give the address just beyond the volume and the address of the next free entry, expressed as if the page begins at `$8000`. For an empty 2 KiB volume these addresses are `$8800` and `$8010`.

Each entry starts with a two-byte size including its header, a two-byte checksum and a twelve-byte name. The name commonly contains a two-byte identifier and ten characters padded with spaces. The sum of the name and payload bytes plus the checksum word should be zero in 16 bits. A size of zero marks the end of the entries.

A 32-byte save occupies 48 bytes. If it is the first entry, its header occupies `$8010–$801F`, its data `$8020–$803F` and the next size word begins at `$8040`. The free pointer must agree. A program that sees an unexpected header should first check the bank and the gate. Formatting the volume would discard the other games' saves.

---

[← Reading the controller socket](12-controllers.md) · [Guide contents](README.md) · [Talking to the disc drive →](14-disc-bus.md)
