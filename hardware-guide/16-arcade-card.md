# 16. The Arcade Card

Suppose a fighter has 160 poses. Each pose needs 4 KiB of patterns. That is 640 KiB for one fighter. The opponent needs another set, and both must be able to change pose at a moment's notice. Even a Super CD system has only 256 KiB of disc program RAM. Seeking to a new pose after the player presses a button would take far too long.

The **Arcade Card** adds 2 MiB of dynamic RAM. The game can load both sets before the fight. During play it copies just the patterns needed next into video RAM. The video controller still fetches sprites from its own memory. The extra store shortens the wait for new material without changing the number of sprites the controller can draw on a line.

## Two cards for two installations

The **Arcade Card Duo** relies on the system software and 256 KiB of program RAM already present in a Duo or a Super CD-ROM² system. The **Arcade Card Pro** also supplies the Super System Card facilities, including the 192 KiB needed to bring an original CD-ROM² installation up to 256 KiB. Both provide the same 2 MiB store described here.

A program can look for `00 00 10 51` at hardware offsets `$1AFC–$1AFF`. The last two bytes identify the card version and hardware. This lets a game that can also run without the card choose how much to keep in memory. The signature of a Super system at `$18C0` alone says nothing about the presence of the extra 2 MiB.

At the full rate of the drive, filling the card would take `2,097,152 / 153,600` seconds, about 13.65 seconds even without any seeks. The fighters alone need 640 sectors, about 8.53 seconds of disc time. A program can instead load one pair of fighters during the introduction to a match and keep common background material across matches.

## Four places to keep an address

The HuC6280 already has a 2 MiB physical address space. Filling it with the new memory would leave no room for the original machine. Instead the card offers four **ports**. Each remembers an address and how to change it. Accessing a port moves one byte between the CPU and the selected location in the card.

![Four ports with data register and bank addresses. In the example, ports 0 and 3 both select byte $020000.](figures/disc-card.svg)

*Figure 16.1. The bank and either data register in a row reach the same port. Here ports 0 and 3 address the same byte. The spacing in RAM is schematic.*

Port 0 might supply the first fighter, port 1 the opponent and port 2 the background. Port 3 is free to receive new data. Switching between them needs no saving and restoring of addresses. If two ports select the same address, a write through one changes what the other can read.

With the hardware page in MPR0, the port register blocks start at `$1A00`, `$1A10`, `$1A20` and `$1A30`. Add the offset in the next table to the beginning of the chosen block. The multibyte registers hold their least significant byte at the lowest address.

| Offset | Register | What an access does |
|---|---|---|
| `$0`, `$1` | Data | Read or write one byte through this port. Both addresses have the same function |
| `$2–$4` | Base | Read or write the three bytes of a 24-bit starting address |
| `$5–$6` | Offset | Read or write a 16-bit displacement. A write can also update the base |
| `$7–$8` | Increment | Read or write a 16-bit step |
| `$9` | Control | Read or write bits 0–6. Bit 7 reads zero |
| `$A` | Add trigger | A write can add the offset to the base. The byte value is ignored |
| `$B–$F` | Unused | Read as `$FF` |

The data addresses at offsets zero and one are convenient for block instructions that alternate between two addresses. They both select individual bytes. An alternating transfer with no change of card address would keep accessing the same byte.

There is also a whole physical bank for the data of each port. If MPR2 contains `$40`, any address from `$4000` through `$5FFF` reaches port 0. The low thirteen CPU address bits make no difference to the choice of byte inside the card. They can still be useful, since a block instruction can increase its CPU address through this whole range without touching the port's control registers.

Use the four register blocks at the listed addresses. For example, `$1A42`, `$1A72`, `$1A82` and `$1AC2` read as `$FF` on an Arcade Card Duo. Writes there do not change the low base bytes of the four ports.

## How a port chooses a byte

First form an address from the base and, optionally, the offset. Use the low 21 bits of that sum to reach RAM. Transfer the byte. **After the transfer**, optionally add the increment to one register. The address calculation and the choice of register to update are independent.

| Control bit | Mask | When clear | When set |
|---:|---|---|---|
| 0 | `$01` | Keep both registers after a data access | Add the increment after each data access |
| 1 | `$02` | Address from base | Address from base plus offset |
| 2 | `$04` | Unsigned increment | Signed increment when added to the base |
| 3 | `$08` | Unsigned offset | Signed offset for address calculation and addition to base |
| 4 | `$10` | Increment the offset | Increment the base |
| 5–6 | `$60` | No addition on a register write | Select one of three triggers for adding the offset to the base |

Three different widths matter. The base keeps 24 bits, the offset keeps 16 and the physical RAM sees 21. When the port reaches the last byte in RAM, the base can keep increasing through addresses above `$1FFFFF`. Reading back the base reveals those upper bits.

Start with base `$1FFFFE`, increment `$0001` and control `$11`. Bit 0 enables stepping. Bit 4 directs the step to the base. Bit 1 is clear, so the offset is irrelevant.

| Access | Base before | RAM byte selected | Base after |
|---:|---|---|---|
| 1 | `$1FFFFE` | `$1FFFFE` | `$1FFFFF` |
| 2 | `$1FFFFF` | `$1FFFFF` | `$200000` |
| 3 | `$200000` | `$000000` | `$200001` |

With control `$01` instead, the same three accesses all select `$1FFFFE`. The offset still increases three times even though the address ignores it. Changing control to `$03` makes the accumulated offset visible on the next access.

### Moving backward

With the sign option clear a 16-bit value ranges from 0 to 65,535. With it set, bit 15 has weight −32,768 and the range is −32,768 to +32,767. The card extends the sign at each use.

For a base of `$000010` and offset `$8000`, control `$02` selects `$008010`. Control `$0A` interprets the same offset as −32,768. The sum in 24 bits is `$FF8010`. Keep the low 21 bits and the address becomes `$1F8010`.

Now leave the offset out of the address and choose a step of `$FFFF`. Starting at base `$030001`, three accesses with control `$11` add 65,535 three times, leaving `$05FFFE`. With control `$15` they subtract one three times, leaving `$02FFFE`. The distinction disappears when stepping the offset itself. Its sixteen bits give the same result for adding 65,535 and subtracting one.

## Adding once for each row

Automatic stepping works well within a row of a picture. At the end of the row a program may want to skip a larger distance. Bits 6 and 5 provide a second way to move. A selected register write adds the current offset to the base and stores the result in the base. This does not require a data transfer.

| Bits 6 and 5 | Value in control | What adds the offset |
|---|---|---|
| `00` | `$00` | No register write |
| `01` | `$20` | Write to offset low byte, register `$5` |
| `10` | `$40` | Write to offset high byte, register `$6` |
| `11` | `$60` | Write to register `$A` |

The selected write triggers the addition even if the byte keeps its old value. For a write to either offset byte the addition uses the new byte together with the other byte already in the register. A write to `$A` leaves both offset bytes untouched. Bit 3 determines the sign in all three modes. Bit 1 controls the ordinary data address only.

For example, set base `$001000` and offset `$1234`. With control `$20`, writing `$56` to register `$5` changes the offset to `$1256` and the base to `$002256`. Repeat the same write and the base becomes `$0034AC`. If bit 1 were also set, the next data access would add the offset again to form its address. To change both bytes without an intermediate addition, disable the trigger or arrange to write its selected byte last.

Consider a rectangle 16 bytes wide within a larger picture whose rows begin 64 bytes apart. Store the first byte's address in the base. Set increment to 1, offset to 48 and control to `$71`. The address uses the base alone. After 16 data reads the base has advanced 16 bytes. Write any value to register `$A`. The additional 48 takes the base to the first byte of the next row. Both step sizes remain available for the next row.

## Sending a pose to video RAM

Suppose the first fighter's patterns begin at card address `$020000`. Each pose occupies `$1000` bytes. With poses numbered from zero, pose 5 begins at `$025000`. The following sequence sets up port 0. The hardware page is already in MPR0. The code and stack must remain accessible while MPR2 is changed.

```asm
    STZ $1A09
    STZ $1A02
    LDA #$50
    STA $1A03
    LDA #$02
    STA $1A04
    LDA #$01
    STA $1A07
    STZ $1A08
    LDA #$11
    STA $1A09
    LDA #$40
    TAM #$04
```

The first store disables stepping and register triggers during setup. The base receives `00 50 02` and the increment receives `01 00`. The offset can keep its old value because control `$11` ignores it. The mask `$04` in the last instruction selects MPR2. Its value `$40` maps the bank of port 0.

Set the video controller's write address to the first destination word, select the VRAM write register and use a word increment of one. Assume the patterns have already been arranged low byte first in the order the controller expects.

```asm
    TIA $4000,$0002,$1000
```

The source goes from `$4000` to `$4FFF`, all inside the bank for port 0. The destination alternates between `$0002` and `$0003`, delivering 2,048 words. At the end the base is `$026000`, ready for pose 6. Restore the original MPR2 before code that depends on its previous mapping runs.

The card itself adds no fixed wait to an ordinary access at either CPU speed. A block transfer of 4,096 bytes between card and ordinary RAM takes `17 + 6 × 4,096 = 24,593` CPU cycles. A video port adds at least one cycle per byte, so this example needs at least `17 + 7 × 4,096 = 28,689` cycles. At high speed that is just over 4 ms or 63 scanlines. This already exceeds the 39 lines between the last row and the next picture in our example. Waiting for the video controller can make it longer.

The CPU cannot take a normal interrupt halfway through the instruction. A game can split the work into shorter blocks and leave the port pointing at the next byte. It can even begin each block at CPU address `$4000` again. The card remembers the progress in its base. An interrupt handler that needs the card can use another port.

## A write that comes too soon

There is a limit to how quickly the card can change direction. At high speed a single instruction can read a data port and attempt a write to a data port just two CPU cycles later. The read works. The write can be lost, including the increment it would have caused. This affects both the register addresses and their bank aliases.

Take the bytes `10 20 30` at `$012340` and following. Point port 0 there with control `$11` and increment one. Start each row afresh.

| Instructions | Speed | Bytes afterward | Base afterward |
|---|---|---|---|
| `INC $1A00` | High | `10 20 30` | `$012341` |
| `INC $1A00` | Low | `10 11 30` | `$012342` |
| `TII $1A00,$1A00,$0001` | High | `10 20 30` | `$012341` |
| Same `TII` | Low | `10 10 30` | `$012342` |
| `LDA $1A00` followed by `STA $1A00` | High | `10 10 30` | `$012342` |

At low speed the read in `INC` advances the base before the write. The CPU adds one to `$10` and writes `$11` to the **next** byte. At high speed the two cycles between the accesses last just six master clocks, about 279 ns. The separate load and store leave five high-speed cycles, about 698 ns, and both accesses work. To modify one particular byte, disable stepping and use separate instructions for the read and write.

The close pair also loses the write with `DEC`, `ASL`, `TSB` and `TRB`. Even a one-byte `TII` from port 0 data to port 1 data at high speed can leave the destination unchanged. Changing ports does not buy time. The exact limiting interval and the internal cause are uncertain.

A write to a **port configuration register** is a different case. A one-byte `TII` from `$1A00` to `$1A07` can set the low byte of the increment even at this short spacing. The read advances the base using the old step. The new one applies on the next access.

## A separate 32-bit shifter

An eight-bit CPU can shift a four-byte quantity by passing a carry from byte to byte. The card supplies a shared circuit that does the whole operation on a single write. It can also rotate, sending bits that leave one end back into the other.

| Offset | Function |
|---|---|
| `$1AE0–$1AE3` | Read or replace the four bytes of the value, low byte first |
| `$1AE4` | Write a shift count, or read the last shift count |
| `$1AE5` | Write a rotation count, or read the last rotation count |

Each data byte changes as soon as it is written. A count write acts on the current value and leaves the result ready to read. Only the low four bits of the count participate. Each count register remembers its own low four bits.

| Low nibble | Action |
|---|---|
| `$0` | Keep the value |
| `$1–$7` | Move left by 1 through 7 bits |
| `$8–$F` | Move right by 8 through 1 bits, respectively |

Thus `$FF` means right one. Ordinary shifts fill vacated bits with zeros, even for a right shift of a value with bit 31 set. Rotations preserve all 32 bits.

Load `F3 A5 C2 81` at `$1AE0–$1AE3`. The 32-bit value is `$81C2A5F3`. A write of `$08` to `$1AE4` shifts right by eight, giving `$0081C2A5`. Reload the original and write the same count to `$1AE5`. Rotation gives `$F381C2A5`. The low byte has moved to the top. A second rotation by eight would act on this new value. Like the port addresses, this register holds its place between CPU instructions.

---

[← Music from the disc and voices from RAM](15-disc-audio.md) · [Guide contents](README.md) · [Inside the LaserActive →](17-laseractive.md)
