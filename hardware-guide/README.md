# PC Engine Hardware Guide

**[Start with Chapter 1](01-architecture.md)** · [Instructions](appendix-opcodes.md) · [Registers and signals](appendix-registers.md) · [Clock tables](appendix-timing.md)

A red sail passes in front of a lighthouse. Hold Right and the boat moves. How many bytes have to change? Which circuit puts the lighthouse back when the boat has gone? How long does it take a closed switch in the controller to change the light on the screen?

![A PC Engine, controller and HuCard beside a television showing a sailboat in a harbor](figures/cover.svg)

*The harbor will serve as our example. By the last chapter we will be able to predict the master clock at which one red pixel appears.*

Begin with the original PC Engine and its North American counterpart, the TurboGrafx-16. Then follow the extra display hardware in the SuperGrafx, the compact disc systems and the game and video circuits of the LaserActive. Each part starts with an action we can see or hear and works inward to the registers and signals that make it happen.

## Part I. The machine and the processor

| Chapter | What you will learn |
|---|---|
| [1. Inside the PC Engine](01-architecture.md) | Follow the separate paths from a card and a controller to the screen and speakers. Compare the machines in the family. |
| [2. Clocks, addresses and the first read](02-memory.md) | Count the time available on a line, find the reset vector and follow an address from a program to the board. |
| [3. Programming the HuC6280](03-processor.md) | Move a position past 255, follow a pointer across a page and see how a subroutine returns. |
| [4. When a byte moves](04-execution.md) | Locate a read or a write inside an instruction, switch speeds and move a block through a pair of video ports. |
| [5. The timer and interrupts](05-interrupts.md) | Start a periodic counter, resolve simultaneous requests and find the instant at which the CPU decides to respond. |

## Part II. Making a picture

| Chapter | What you will learn |
|---|---|
| [6. From a clock to a picture](06-raster.md) | Build a line and a frame, choose their geometry and follow a pixel through the color encoder. |
| [7. Drawing and scrolling the background](07-background.md) | Store one wave crest, repeat it across the water and change the view while the screen is being drawn. |
| [8. Sprites and the cost of a crowded row](08-sprites.md) | Place the boat, turn its drawing around and predict which objects fit on a line. |
| [9. Sharing video memory and timing an interrupt](09-video-timing.md) | Calculate a processor stall, budget a memory copy and find the last moment to change a row. |
| [10. Two displays in the SuperGrafx](10-supergrafx.md) | Combine two pictures through one palette and cut a moving opening in a fence. |

## Part III. Sound and controls

| Chapter | What you will learn |
|---|---|
| [11. Six voices inside the processor](11-sound.md) | Tune a table of samples, shape a bell, generate surf and let one voice control another. |
| [12. Reading the controller socket](12-controllers.md) | Scan several pads, read a mouse, transfer saved data and follow the two wires of a handheld link. |

## Part IV. Compact discs and extra memory

| Chapter | What you will learn |
|---|---|
| [13. From a compact disc to a running program](13-cd-system.md) | Follow the recording to a sector, start a program on the original and Super CD systems and save a game on a Duo. |
| [14. Talking to the disc drive](14-disc-bus.md) | Exchange command bytes, meet the deadline for a sector and recover the current position from the recording. |
| [15. Music from the disc and voices from RAM](15-disc-audio.md) | Follow recorded sound through two different paths and find out why a voice can outlast its end signal. |
| [16. The Arcade Card](16-arcade-card.md) | Address two more megabytes through four ports, move a drawing and rotate a 32-bit value. |

## Part V. The LaserActive

| Chapter | What you will learn |
|---|---|
| [17. Inside the LaserActive](17-laseractive.md) | Separate the picture, sound and data on one spiral. Convert elapsed television pictures into digital sector intervals. |
| [18. Cueing a picture and mixing the scene](18-player-control.md) | Use the PC Engine or TurboGrafx control pack to find a scene, hold a field and place game graphics over recorded video. |

## Part VI. Putting the circuits together

| Chapter | What you will learn |
|---|---|
| [19. Following the signals on the board](19-board.md) | Read the card and expansion contacts, follow the analog outputs and trace a byte through the chips of a Duo. |
| [20. One press of Right](20-frame.md) | Start at reset, build the harbor and count the clocks from the controller read to one point on the moving sail. |

## Reference

| Appendix | Contents |
|---|---|
| [A. HuC6280 opcode reference](appendix-opcodes.md) | All 256 byte values with operands, lengths, cycle counts and flag effects |
| [B. Register and signal index](appendix-registers.md) | Addresses, read and write functions, side effects and links to the circuits |
| [C. Clock tables](appendix-timing.md) | Three display geometries, event times, write deadlines and a calculation across horizontal sync |

## Reading the numbers

A dollar sign marks hexadecimal. Bit 0 has the lowest weight. A KiB is 1,024 bytes. Times in master clocks count from the stated reference edge. A CPU cycle, a displayed dot and a master clock have different durations.

The detailed video schedules describe the timing visible to a program on a CoreGrafx and a SuperGrafx with the stated settings. The disc chapters use a Japanese Duo for the detailed drive examples. The tables describe observable results. Different internal circuits can produce those same results. Where timing varies with the mechanism, board revision or starting phase, the text gives the conditions or a range. Where an edge is uncertain, it gives a margin for programming.
