# 12. Reading the controller socket

Hold Right and button I. The controller has eight switches and only four lines to report them. At one instant the low nibble reads `$D`. A little later it is `$E`. Which button changed?

Neither. The console changed the question between reads.

## Two outputs and four inputs

The CPU's parallel port has separate output and input circuits. A write to `$1000` sets the output latch. The socket uses bit 0 for **select** (SEL) and bit 1 for **clear** (CLR). Reading `$1000` samples an input port. The eight input lines are K0 through K7. K0 to K3 carry the four switch results. On an ordinary pad a closed switch pulls its signal low. A multiplexer chooses one of two groups of four.

| CLR | SEL | K3 | K2 | K1 | K0 |
|---:|---:|---|---|---|---|
| 0 | 1 | Left | Down | Right | Up |
| 0 | 0 | Run | Select | II | I |
| 1 | Either | 0 | 0 | 0 | 0 |

The last row describes the ordinary pad with its multiplexer inhibited. Other devices use this interval to communicate. The button called Select is one of the inputs. The wire called SEL is an output from the console.

K4 and K5 read high on the standard console. K6 is high for the Japanese configuration and low for the North American one. K7 is high when the disc interface is absent. Its state tells us nothing about a disc being in the drive. With a Japanese card-only system, our two reads give `$FD` and `$FE`. Always mask the lower nibble before combining results.

The original home consoles have one controller socket. The Japanese connector is an eight-pin mini-DIN. The North American TurboGrafx-16 uses a larger DIN. Both need two control lines, four return lines, supply and ground. The TurboDuo returns to the small connector.

## A scan in slow motion

A **multitap** connects several pads to the one socket. It keeps a count of the selected outlet. The common five-place unit returns to the first outlet when CLR rises with SEL high. While CLR is low, a rising edge of SEL advances the selection. Starting in the middle of a scan can therefore give the steering commands of the next player.

![Six consecutive writes to the controller port. CLR pulses high, then each pair of SEL levels selects directions and buttons for one player.](figures/pad.svg)

*Figure 12.1. Sample in the flat part of each interval. The diagram shows the order of writes. A program can use different amounts of work between them.*

| Write to `$1000` | What changes | Read after settling |
|---|---|---|
| `$01` | Set SEL high with CLR low | Discard this selection |
| `$03` | Raise CLR, keeping SEL high | No pad data needed |
| `$01` | Release CLR | Directions of player 1 |
| `$00` | Lower SEL | Buttons of player 1 |
| `$01` | Raise SEL with CLR low | Directions of player 2 |
| `$00` | Lower SEL | Buttons of player 2 |

Continue the last pair for the remaining outlets. The same opening sequence works for a single pad. With a simple pad directly connected there is no outlet counter. The same switches will answer again.

The outputs take time to reach the tap and the selected signals take time to get back. A practical allowance after selecting a group is nine fast CPU cycles of intervening work, about 1.26 µs, before executing the read. This is a programming margin. Cable length and logic families affect the electrical delay. Five two-cycle instructions give ten cycles, or 30 master clocks. The four shifts needed to move the first nibble into position can occupy much of the second wait.

Call the direction read `d` and the button read `b`. Combine them as follows to put a one in every pressed position.

```text
raw     = ((d & $0F) << 4) | (b & $0F)
held    = raw XOR $FF
pressed = held AND (previous XOR $FF)
released = previous AND (held XOR $FF)
```

For Right and I, `raw = $DE` and `held = $21`. If Right alone was held at the previous scan, `previous = $20`. Only I has a new edge, so `pressed = $01`. A short press entirely between samples can disappear. A change between the two reads can also produce a pair that never existed at a single instant. The ordinary pad does not latch eight simultaneous switches for the CPU.

Auto-fire on a turbo pad alternates the reported contact while the button is held. A game sampling once per frame sees only the values at those instants. Differences between the pulse rate and the scan rate account for uneven runs of consecutive presses.

## Three buttons, six buttons and a mouse

A third physical button can simply duplicate an existing signal. On the Avenue Pad 3 a switch assigns III to Select or Run. Holding either physical contact keeps the shared input active. Software has no separate bit with which to tell them apart.

The six-button pad needs four new inputs. In six-button mode it alternates two reports across scans. One is the ordinary report. In the other, the direction nibble reads `$0`, the otherwise implausible combination of all four directions. The button nibble now gives III, IV, V and VI on bits 0 through 3. For example, `$A` means III and V are down.

Make two complete passes, each starting with the CLR pulse. Classify them by the direction value. Avoid assuming that the first pass after an interruption will always be the ordinary one. On a tap, complete each pass for every player before the next pulse. Keep the two sets of button states separate until both have arrived. A device that can electrically assert all four directions can imitate the signature, so the selected controller mode still matters.

A mouse uses the same four input wires to report **displacement** since a previous sample. Four closely spaced scans collect the high and low nibbles of horizontal motion, then the high and low nibbles of vertical motion. Read each motion nibble with SEL high. SEL low still supplies the buttons. The motion nibbles are parts of signed bytes. Do not invert them as if they were four switch closures.

Allow time after the first selection for the mouse to capture its counts. About 190 fast cycles, roughly 27 µs, is a useful allowance on that first pass. Keep the four passes together and leave a longer interval before the next group. Within the group, keep SEL high for less than about 550 µs at a time and allow less than about 600 µs between CLR pulses. A long interruption in the middle risks starting a fresh sample.

For instance, the sequence `F, D, 0, 2` makes `$FD` and `$02`, or −3 and +2. The mouse convention gives positive horizontal counts to the left and positive vertical counts upward. Negating the two displacements for a screen with the origin at top left gives three pixels right and two up at unit sensitivity. Add these to the stored position and limit the result to the available screen.

## Sending saved data through the socket

The **Memory Base 128** is a 128 KiB store that communicates through the controller port. Here SEL carries one outgoing bit and a low-to-high transition of CLR clocks it into the device. For a zero, write `$00` then `$02`. For a one, write `$01` then `$03`. Bring CLR low before the next rising edge. The console reads the reply on the input lines. Allow at least four fast cycles of work between the rising edge and the read instruction.

The device watches for an opening pattern before taking over the return lines. The following transaction uses least significant bit first for each field.

| Field | Clocks | Information |
|---|---:|---|
| Start | 8 | `$A8`, sent as `0 0 0 1 0 1 0 1` |
| Identification | 2 | Drive a one to see bit 2 high in the reply and a zero to see it low. |
| Direction | 1 | One reads, zero writes. |
| Block | 10 | Number of the starting 128-byte block |
| Length | 20 | Count of data **bits** |
| Data | Length | On reads take bit 0 of each reply. On writes supply each new bit on SEL. |
| Tail | Extra empty pulses | Allow the device to release the port before normal pad scans resume. |

For a 16-byte read at byte `$0180`, the block field is 3 and the length is 128. Through the last data bit the exchange takes `8 + 2 + 1 + 10 + 20 + 128 = 169` rising edges. Finish with empty clocks. Allow four after a read or seven after a write as a margin. The exact minimum is uncertain. A 20-bit count cannot describe all 1,048,576 bits at once. Large copies need more than one command. A pad scan in the middle would insert clocks into the message, so both jobs must share a single schedule.

## Two handhelds on one cable

On the PC Engine GT and TurboExpress, the BU5782K controller circuit also serves a link jack. Two conductors, LINK1 and LINK2, share a ground. Each output can pull its conductor low or release it. A pull-up returns a released conductor high only if the other machine releases it too. This is an **open-drain** connection.

| SEL | CLR | Local LINK1 drive | Local LINK2 drive | K0 | K1 | K2 and K3 |
|---:|---:|---|---|---|---|---|
| 0 | 0 | Low | Low | I | II | Select, Run |
| 1 | 0 | Released | Low | Up | Right | Down, Left |
| 0 | 1 | Low | Released | LINK2 | LINK1 | Both low |
| 1 | 1 | Released | Released | LINK2 | LINK1 | Both low |

For a simple exchange, one unit writes `$03` so it can observe both conductors. The second writes `$02`. It releases LINK2 and pulls LINK1 down. The receiver sees `01` in its two low bits. When the second unit writes `$03` as well, both lines rise and the pair becomes `11`. Neither unit has to drive a wire high against the other.

A normal button scan pulls LINK2 low. The partner can see this as a signal. A link protocol therefore has to agree on when each unit reads its own controls, when to sample a bit and when to wait for a reply. The cable supplies neither a character length nor a baud rate. The instructions on the two CPUs supply the timing.

---

[← Six voices inside the processor](11-sound.md) · [Guide contents](README.md) · [From a compact disc to a running program →](13-cd-system.md)
