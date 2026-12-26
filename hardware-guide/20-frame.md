# 20. One press of Right

The lighthouse stands still. The sail is about to move one pixel to the right. We can now follow the entire change, from the first instruction on the card to the moment the red of the sail reaches the video output.

We will use a single-controller PC Engine at high speed, an ordinary two-button pad and a 263-line frame. The first example moves the boat by one pixel for each scan that finds Right down. At the end we will put the slower drift back in.

## From the reset vector to a stack

Place the startup code at `$E020` and put `20 E0` at offsets `$1FFE` and `$1FFF` of bank zero. The machine starts at low speed. The vector brings the program to these instructions.

```asm
    SEI
    CSH
    CLD
    LDA #$FF
    TAM #$01
    LDA #$F8
    TAM #$02
    LDX #$FF
    TXS
```

The first instruction keeps maskable interrupts out. The speed change spends two cycles at the old rate and one at the new rate. From the first opcode fetch through the end of `TXS`, the count is `2 × 12 + 27 + (2 + 2 + 5 + 2 + 5 + 2 + 2) × 3 = 111` master clocks. The time before that first fetch is outside the count.

Page 0 now reaches the hardware, page 1 reaches work RAM and the next push will go to `$21FF`. Clear the RAM variables before using them. Map the banks containing the harbor and boat into pages 2 through 4. Set the interrupt mask to `$07`, stop the timer and clear any timer request. Include the handler vectors in the card ROM mapped at the top even if the first version will poll the display.

## Preparing the picture while it is dark

First keep background and sprites off. Set the border color, entry `$100`, to black. Program the color encoder at `$0400` with `$04`. This gives D = 4 and FL = 1. Put the following words into the VDC through its selector and two data ports.

| Register | Word | Purpose |
|---|---|---|
| CR `$05` | `$0008` | Keep the layers off, enable the vertical blank flag, use a unit address step |
| BXR and BYR `$07–$08` | `$0000` each | Put the top left of the map at the top left of the picture |
| MWR `$09` | `$0010` | 64 by 32 tiles, VM = SM = 0 |
| HSR, HDR `$0A–$0B` | `$0202`, `$031F` | 256 pixels with display work beginning at dot 34 |
| VSR, VDR, VCR `$0C–$0E` | `$1702`, `$00DF`, `$000C` | 224 rows with the first on line 25 |
| DCR `$0F` | `$0000` | Leave repeated sprite loads off during preparation |

Allow a full vertical sequence with both layers disabled so the VDC can enter burst mode. Use the VRAM layout from [Chapter 7](07-background.md). Fill the 2,048 map words at `$0000`, then load the tile patterns they name. Include the crest at `$0A00`. Load the boat's 64 words at `$4000`. A convenient source for a complete drawing is 128 bytes in the correct plane order. With MAWR set to `$4000`, VWR selected and the drawing mapped at logical `$8000`, `TIA $8000,$0002,$0080` supplies them in at least `17 + 7 × 128 = 913` fast CPU cycles.

Initialize all the palette entries the view can use, including the border and backdrop. To set the red in the sail, send `$39` and `$01` to `$0402` and `$0403`, then `$38` and `$00` to `$0404` and `$0405`. The entry is `$139`, the color is `$038` and the next address is `$13A`.

Put `$0090 $0050 $0200 $0083` at word `$7F00` and clear the other 63 entries. This places the boat at (48, 80). Keep the biased X coordinate `$50` at zero-page offset `$40`, logical address `$2040`. Its high byte is zero throughout the one-step example.

Let the frame geometry and memory settings settle. With DCR still zero, clear old status and poll for a fresh blank flag. Then write `$7F00` to DVSSR and set DCR to `$0011` for automatic loading and the completion flag. This leaves nearly a frame before the following blank. Keep CPU interrupts disabled and poll VDC status until the new load finishes on line 252 of that following blank. Account for all six flags on each read. Set CR to `$00C8` well before the layer decision on line 262. The next normal picture can use the completed list. Long transfers need not fit into the very first blank after reset.

## The switch closes

Now take a later frame, with the original boat already visible. The program checks the single pad once per frame. It has written `$01` to `$1000` to select the direction switches and allowed the signals to settle. Suppose the first instruction below begins at clock 0 of physical line 120. This is one of the three possible fast CPU phases. We time from that instruction, since the user's finger need not move on a clock boundary.

The VDC has no pending CPU access. No other code changes its register selection and no interrupt intervenes. The store to `$0002` uses absolute addressing. The short operand `$40` refers to work RAM.

```asm
    LDA $1000
    AND #$02
    BNE finished
    INC $40
    ST0 #$00
    ST1 #$01
    ST2 #$7F
    ST0 #$02
    LDA $40
    STA $0002
    ST2 #$00
finished:
```

Right pulls bit 1 low, so the branch falls through. The increment changes `$50` to `$51`. The first three video instructions select the word holding the horizontal coordinate. The next selects the data register. The final two stores deliver `$0051`.

| Part of the path | Fast cycles | End clock on line 120 |
|---|---:|---:|
| Read the port | 5 | 15 |
| Keep bit 1 and fall through | 2 + 2 | 27 |
| Increment zero-page byte | 6 | 45 |
| Select MAWR and write `$7F01` | 15 | 90 |
| Select VWR | 5 | 105 |
| Load the position | 4 | 117 |
| Store the low byte, including the video cycle | 6 | 135 |
| Send the high byte with `ST2` | 5 | 150 |

The CPU has spent 50 cycles. The last access leaves a word request at `z = 150`. With no press the branch would have taken four cycles and the path would have ended at clock 33. For a longer move the high byte needs attention well before the right edge. Advancing from x = 223 to x = 224 changes the biased coordinate from `$00FF` to `$0100`.

## When the three copies agree

Dot 36 has a slot deadline of `4 + 4 × 36 − 3 = 145`, already past. Dot 38 has phase 4 and a deadline of 153. VM = 0 admits the request there. No sprite reservation reaches this part of the row. The three active dots of write time end at `P(41) = 168`. At that point work RAM and video RAM agree. The internal sprite table still holds `$0050`, which puts the left edge at x = 48.

![Four sprite words with X highlighted. VRAM word $7F01 reaches the internal sprite table as 81, placing the left edge at 49.](figures/position.svg)

*Figure 20.1. The CPU has changed one of the 256 words in the list. The next load copies all 256.*

Assume the program has acknowledged the previous load and blank flags. At line 249, clock 140, DSR requests the recurring sprite load. Clock 145 is the last available slot deadline for the list. Our write finished nearly 129 lines earlier. At 164 the blank flag rises, at 172 the controller samples `$7F00`, and on line 252 at clock 230 the sprite transfer reports completion. The working table now holds the new position. No CPU instruction has had to redraw the exposed water.

Consider the opposite schedule. Suppose we set DCR to `$0010` to keep automatic loads but disable their completion interrupt. We clear the old flags, allow IRQ1 with mask `$05` and execute `CLI`. We wait for the vertical blank interrupt at 164, then write the same word. Even an imaginary handler taking zero cycles to start would arrive nineteen master clocks after the deadline at 145. The update misses that load. Its first appearance moves one frame later by 358,995 clocks, about 16.715 ms. Making the handler a little faster cannot recover that frame.

## Following one red sample into the next picture

Follow column 3, row 5 of the boat, the red sample in [Chapter 8](08-sprites.md). The left edge has moved to 49. The chosen point is now (52, 85). Picture row 85 appears on physical line `25 + 85 = 110` of the next frame.

Late on line 109 the VDC selects the boat and fetches row 5 from words `$4005`, `$4015`, `$4025` and `$4035`. Bit 12 in those words supplies 1, 0, 0 and 1. The resulting color number 9 belongs to sprite group 3. Entry zero in the sprite list has priority over later sprites and the foreground bit puts this opaque pixel over the water.

Pixel 52 uses dot `65 + 52 = 117`. The VDC emits index `$139` at `P(117) = 472`. The palette access begins at 474. With no conflicting CPU access, the encoder supplies red at clock 484, apart from the common analog output delay.

![The CPU updates the list on line 120, the sprite controller loads it during blank, and the next frame shows the chosen point on line 110.](figures/frame.svg)

*Figure 20.2. The time scale crosses line zero. The long wait between writing the list and seeing the chosen point is a consequence of the scan order.*

The interval from the beginning of our input instruction to that color is

```text
(263 − 120 + 110) × 1,365 + 484 = 345,829 master clocks
345,829 / 21,477,270             ≈ 16.102 ms
```

This is the delay to one particular output sample under the stated schedule. The switch can close just after the program reads it. That adds almost a whole input polling interval. The screen can add its own delay. Also, a solid part of the sail may already have been red at that point. To measure motion with a light sensor, choose a contrasting edge that actually changes from water to sail.

## Back to the harbor

Replace the single increment with a two-byte position. The low byte holds fractions and the high byte holds whole pixels. Add `$0040` per frame to advance at a quarter of a pixel per frame. Starting at `$3000`, the sequence is `$3040`, `$3080`, `$30C0`, `$3100`. Only the fourth sum changes the integer coordinate. Add 32 when building the sprite word. After release, reduce the speed toward zero at each update. The boat drifts to a stop even though the pad has already reported an open switch.

On a SuperGrafx the same sprite can move behind a fence in the other controller. On a Duo the program can load the next harbor into disc RAM while the old tiles stay in VRAM. On a LaserActive the water can be a recording. In every case the useful question is the same. Which copy of the position will the circuit read when it prepares this particular line?

---

[← Following the signals on the board](19-board.md) · [Guide contents](README.md) · [HuC6280 opcode reference →](appendix-opcodes.md)
