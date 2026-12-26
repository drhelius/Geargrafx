# 19. Following the signals on the board

A card can start a program, provide extra RAM, bring in an audio signal or raise an interrupt. A device at the back of the console can observe a read from that card and, at the same time, see what kind of pixel is on the screen. To understand why, follow the connections out of the three main chips.

We will use the layout of an early Japanese home console. The signal names describe electrical functions. A slash in front of a name means that the signal is asserted low. In the tables, left and right refer to the views specified for each connector.

## From the clock input to a read strobe

On the 80-pin HuC6280, pin 10 takes the oscillator signal. Pin 11 is `/RESET` and pin 12 is RDY. Pin 13, SX, provides an inverted system clock. Pin 14, HSM, is a level that identifies the high-speed setting. A card looking at HSM can tell whether a CPU cycle takes about 140 or 559 ns. It cannot count those cycles by counting edges of HSM.

The CPU presents the translated address on PA0 through PA20. Its **chip enables** identify three main destinations. A separate pair of strobes says which way a byte travels.

| CPU pin | Signal | Meaning when asserted |
|---:|---|---|
| 59 | `/CEK` | Address selects the HuC6260, `$1FE400–$1FE7FF` |
| 60 | `/CE7` | Address selects the display area, `$1FE000–$1FE3FF` |
| 61 | `/CER` | Address selects the work memory, `$1F0000–$1F7FFF` |
| 62 | `/RD` | The selected source may supply data. |
| 63 | `/WR` | The selected destination can take data from the CPU. |

Pin 64 carries PA20. It is low throughout the lower megabyte. A simple card can use that one bit to enable its ROM and use `/RD` to enable the output drivers. It must release those drivers when the CPU writes or addresses another device. More complicated cards decode additional bits.

Suppose MPR2 holds `$06` and the processor reads `$4123`. The physical address is `$00C123`. The card sees PA20 low and the read strobe. The program then stores the byte at `$2123` with MPR1 set to `$F8`. The physical address becomes `$1F0123`. Now PA20 is high and `/CER` and `/WR` select RAM. One set of data wires has served two devices in opposite directions.

During a slow peripheral access a low level on RDY can hold up the CPU. A high-speed wait extends the operation in units of three master clocks. The video clock continues. The request that missed dot 100 in [Chapter 9](09-video-timing.md) can take dot 102 while the following access waits. **SYNC** on the CPU identifies an opcode fetch. It has a different purpose from horizontal and vertical sync on the video board. The expansion connector carries `/RD` but leaves out CPU SYNC. From that strobe alone a device at the rear cannot distinguish an opcode from an operand in the same ROM.

## Reading the card edge

Look at the label face with the contact end to the right. Count from the top of that edge down, 1 through 38. The interrupted group of eight data contacts is particularly useful. Contact 18 is ground in both regions.

![The 38 contacts along the edge of a card and the reversed assignment of eight data contacts on the two machines](figures/card.svg)

*Figure 19.1. The detail at right retains the order of the contacts. Data bits cross in pairs. Ground keeps its place.*

| Contact | Connection | Contact | Connection |
|---:|---|---:|---|
| 1 | `/CD` card presence | 20 | D4 in Japan, D3 in North America |
| 2 | Mono audio into the console | 21 | D5 in Japan, D2 in North America |
| 3 | PA19 | 22 | D6 in Japan, D1 in North America |
| 4 | PA16 | 23 | D7 in Japan, D0 in North America |
| 5 | PA15 | 24 | PA20 |
| 6 | PA12 | 25 | PA10 |
| 7 | PA7 | 26 | `/RD` |
| 8 | PA6 | 27 | PA11 |
| 9 | PA5 | 28 | PA9 |
| 10 | PA4 | 29 | PA8 |
| 11 | PA3 | 30 | PA13 |
| 12 | PA2 | 31 | PA14 |
| 13 | PA1 | 32 | PA17 |
| 14 | PA0 | 33 | PA18 |
| 15 | D0 in Japan, D7 in North America | 34 | `/WR` |
| 16 | D1 in Japan, D6 in North America | 35 | HSM |
| 17 | D2 in Japan, D5 in North America | 36 | `/RESET` |
| 18 | Ground | 37 | `/IRQ2` |
| 19 | D3 in Japan, D4 in North America | 38 | +5 V |

The console pulls the presence line high. A card grounds it. This line appears as `/CARD` at the rear. This lets a disc system detect the card and choose a startup path. The mono input can feed sound into the console mix. A peripheral that needs service can assert the external interrupt on contact 37.

Read the pattern `10010110` in D7-to-D0 order on the matching machine. It means `$96`. Reversing the eight data lines gives `01101001`, or `$69`. This affects instruction bytes, operands and the reset vector alike. The software region check uses K6 on the HuC6280 and takes place only after the processor is executing meaningful instructions. Changing the data wiring leaves K6 alone.

## When the card does its own addressing

Three common arrangements illustrate why ROM size alone does not determine the contents of every bank.

- A 256 KiB ROM needs only 18 address bits within the chip. If the card ignores PA18 and PA19 for reads, the first 32 banks repeat four times.
- A 384 KiB arrangement can select a 256 KiB part in the lower half of the aperture and a 128 KiB part in the upper half. The first repeats twice in `$00–$3F`. The second repeats four times in `$40–$7F`. Bank `$52` then selects bank 2 of the smaller part.
- A 768 KiB arrangement can occupy the lower half with 512 KiB and repeat a further 256 KiB twice in the upper half. Card RAM is another possibility. On a card with 32 KiB of RAM decoded over `$40–$5F`, four distinct RAM banks can repeat eight times.

For a 20-megabit card, 2½ MiB of ROM must fit behind a 1 MiB aperture. A circuit on the card called a **mapper** keeps the first 512 KiB fixed and puts one of four 512 KiB blocks into the other half. Writes to bank zero at offsets `$1FF0–$1FF3` select blocks 0 to 3 by address. The data byte is immaterial. If the top CPU page still maps bank zero, the corresponding stores are at `$FFF0–$FFF3`.

| Selected block | ROM byte offsets visible in banks `$40–$7F` |
|---:|---|
| 0 | `$080000–$0FFFFF` |
| 1 | `$100000–$17FFFF` |
| 2 | `$180000–$1FFFFF` |
| 3 | `$200000–$27FFFF` |

Take a read at `$42:$0123` with block 2 selected. It reaches byte `$180000 + 2 × $2000 + $0123 = $184123` of the ROM. The CPU still puts `$084123` on the board. The card changes what answers that address. Code doing the selection can run from the fixed half while the other half changes under it.

## The expansion connector

The **EXT BUS** brings most of the CPU bus, part of the digital video path and several analog signals to the rear of the PC Engine and CoreGrafx. The electrical view below looks straight into the back of the console with the card slot away from the reader. Rotate the unit so that its video socket is above its power jack. The header now has 23 horizontal rows of three pins. Row numbers in this table count downward in that view.

| Row | Left | Center | Right |
|---:|---|---|---|
| 1 | Audio L | Audio C | Audio R |
| 2 | +5A | K7 | 0VAG |
| 3 | CESEL | HSM | /CARD |
| 4 | A18 | /WR | /CEK |
| 5 | A14 | /NMI | A17 |
| 6 | A9 | A8 | A13 |
| 7 | A10 | /RD | A11 |
| 8 | D6 | D7 | GND |
| 9 | DCK | D4 | D5 |
| 10 | /VSYNC | D2 | D3 |
| 11 | EXTPGW | /HSYNC | D1 |
| 12 | VD8 | A0 | D0 |
| 13 | VD7 | A2 | A1 |
| 14 | EXTPGW | VD6 | A3 |
| 15 | VD5 | A5 | A4 |
| 16 | VD4 | A7 | A6 |
| 17 | VD3 | A12 | GND |
| 18 | VD2 | A16 | A15 |
| 19 | VD1 | A20 | A19 |
| 20 | VD0 | RDY | GND |
| 21 | 0VAG | /IRQ2 | +5A |
| 22 | Composite video | /RESET | Composite sync |
| 23 | Red | Green | Blue |

Here A0–A20 are the translated CPU address lines. D0–D7 form its byte bus. The same connector carries **VD0–VD8**, the nine-bit pixel number on its way to the palette. These are simultaneous signals on different pins. At a given dot a byte arriving from a disc and a sprite color going to the encoder can have entirely unrelated values.

DCK is the dot clock. A low level on CESEL can place the encoder's clock and sync outputs in a high-impedance state, leaving the timing lines available to an external source. The encoder can still receive pixel numbers. The CPU's `/NMI` and `/IRQ2` inputs are also available. A disc attachment pulls K7 low to signal its presence. This is the bit that the controller routine saw at `$1000`.

Audio L and R carry the console's two channels. Audio C is an input to the mix. GND is the digital return. The analog circuits have their own supply and return, labeled +5A and 0VAG. There is no dedicated digital +5 V contact. EXTPGW is an unregulated power input used with the barrel jack empty. These connections describe the board. They do not specify a power budget for an accessory.

The SuperGrafx has a rear bus but different case geometry. The RAU-30 adapter allows connection to the original CD interface. The Shuttle's smaller expansion connection and the link port on the GT serve different purposes. A similar-looking row of signals on another model needs its own connector orientation.

## From a palette word to the television

A nine-bit palette result gives the red, green and blue components. The encoder can supply analog component levels and also form a composite signal. The analog RGB lines at the expansion connector have a DC bias and require appropriate conditioning and buffering before a terminated video input. Composite sync carries timing. Composite video carries both timing and picture information.

To form a color television signal, the encoder needs a brightness component and two color differences. These are often called Y, U and V. The HuC6260 contains a conversion table with a 15-bit result indexed by the nine-bit color value. With the TEST1 input low, a palette read uses the stored color as an index into this table. TEST2 selects which part to return. The high part has seven data bits and a zero in bit 7. Under normal board wiring the CPU reads the palette itself.

The color differences modulate two phases of a subcarrier near 3.579545 MHz. A short burst of the subcarrier on the back porch of each ordinary line gives the receiver its phase reference. This is the **color burst**. The line contains `1,365 / 6 = 227.5` nominal subcarrier periods. With D = 4 a single dot lasts two thirds of a subcarrier cycle. A row of alternating colors only one dot wide can put energy into the same band as the color information. The way the receiver separates brightness and color then affects the edges. This is one reason the same palette and map can look different through composite and RGB paths.

An RF modulator puts the baseband television signal and sound onto a channel a tuner can receive. The original RF units use this path. The direct audio/video models make baseband signals available without tuning a channel. In the handhelds, a panel controller and the backlit liquid crystal display take the place of the external television. A sample on that fixed panel and a dot produced by the VCE have different meanings. There is no additional 512-pixel game mode selected by plugging in a different display.

The sound follows a parallel route. The two analog outputs of the HuC6280 can be mixed with the card input and, in a disc installation, the recorded music and decoded speech. A mono output combines channels that remain distinct at a stereo connection. Muting the left channel in a PSG register acts before that sum. It cannot mute a left-channel recording that enters at a later stage.

## A closer look at a Duo board

A Duo puts two machines on one board. One runs the game and has to meet every scanline deadline. The other closes the control loops around a spinning disc, reads the recording and reports back. They have separate processors and memories. The following component numbers describe the PWA-3285-A layout. The board position numbers can change on a Duo-R, Duo-RX or another revision.

### Two sides of the interface

An instruction that reads `$1808` starts on the HuC6280 side. Address buffers of the 74LS244 family carry CPU signals toward the disc interface. A 74LS245 transceiver carries data in either direction. A **transceiver** has an enable and a direction control, so the interface can put a byte back on the CPU bus during a read and let the CPU drive it during a write.

IC501, the **D91317GD**, is the custom interface circuit. It connects the program's register operations to the disc side, the voice memory and the signals that request CPU service. This division is important when measuring time. The end of the read on the CPU bus, the acknowledgment of the drive byte and the delivery of the next byte are three distinct events. The CPU can execute instructions between the first and the last.

| Storage | Components on this board | How the capacity is obtained |
|---|---|---|
| Work RAM | LC3664 family | 8,192 addresses of eight bits |
| Video RAM | IC904 and IC905, M20256 | Two parts contribute to the 16-bit path, giving 32,768 words |
| Disc program RAM | IC513 and IC514, D43100 family | Two 128 KiB parts supply 256 KiB |
| Voice RAM | IC509 and IC510, M41464 | Two 64K by four-bit parts give 65,536 bytes |
| Save RAM | IC512, LC3517 family | 2,048 bytes with a separate retention supply |

A voice occupies two nibbles per byte because of its encoding. The two four-bit RAM packages explain how the board stores a byte. They do not determine the order in which the decoder consumes its two samples. That order comes from the interface.

### From the spot to a data byte

The pickup's photodiodes respond to several parts of the reflected spot. A sum of detector currents recovers changes along the track. Differences between detector groups indicate whether the spot is centered and focused. These small signals first need amplification.

![The pickup signal branches into servo feedback and a digital path. The digital processor supplies audio or a sector decoder, with a separate processor supervising the drive.](figures/duo.svg)

*Figure 19.2. The control path returns to the mechanism. The information path divides between audio and data. The drawing groups the individual feedback loops together.*

1. **IC101, CXA1081**, amplifies the pickup signals. The rapid variation in reflected light carries the recording. Slower error signals serve the positioning loops.
2. **IC102, CXA1082BQ**, processes servo signals. The **BA6290A** drivers at IC108 and IC109 supply the current needed by the mechanism. The objective can make small, quick corrections while the carriage follows the longer movement of the spiral.
3. **IC103, CXD1167Q**, is the digital signal processor. It recovers the coded stream and provides the digital sound and timing signals. The spindle loop has to keep the stream arriving at a usable rate as the pickup moves outward.
4. **IC105, D6378GF**, handles CD-ROM decoding. Its local bus connects to IC106, a D4364G RAM with thirteen address bits and eight data bits. These 8 KiB are local to the drive. The CPU cannot select this memory with an MPR.
5. **IC104**, an eight-bit controller in the 78C family, supervises the drive. The program running on this controller deals with mechanical operations while the HuC6280 continues the game.

Once the drive offers a corrected byte in the data-in phase, masking `$1800` with `$F8` gives `$C8`. With ACK clear, a read of `$1808` brings the byte through IC501 and the 74LS245 to the HuC6280. IC501 acknowledges the transfer, allowing the drive to offer the next byte.

Suppose the disc has just changed tracks. Focus can be good while the pickup is still over the wrong track. Tracking can be good before the digital stream has locked. Even with a valid audio stream, a data read still needs a sector with the right address and valid protection bytes. The waits in [Chapter 14](14-disc-bus.md) cover several physical operations.

### Sound and power

For a music track the digital audio path reaches a separate **LC7881M** converter at IC201. A recorded voice reaches the **MSM5205** at IC502 as four-bit codes. The board also has a 4053 analog switch at IC504 and RC4558 amplifier sections for signal conditioning and mixing. A 4053 contains three independently controlled two-way analog switches. It can select a signal without turning it into a CPU data byte. The headphone circuit has its own output stage.

There are two 7805 regulators on this board. IC303 supplies the console circuits, with distinct routing for analog and digital loads. IC302 supplies additional rails for the interface, memory and drive circuits. Switching currents in a memory or motor circuit can develop a small voltage across a shared return. Keeping these current paths apart reduces the amount that appears as an unwanted signal at an analog output.

The small save RAM has to retain data while these main rails are off. A charged storage capacitor can maintain a low standby current for a time. For a rough estimate with constant total current `I`, capacitance `C` and usable voltage drop `ΔV`, the interval is `C × ΔV / I`. Leakage contributes to I. An intact checksum at power-on and the length of time a machine can preserve that checksum without power are therefore different properties.

---

[← Cueing a picture and mixing the scene](18-player-control.md) · [Guide contents](README.md) · [One press of Right →](20-frame.md)
