# 1. Inside the PC Engine

A red sail moves past a lighthouse. Hold Right and the boat picks up speed. Release the button and the boat drifts a little farther. The lighthouse stays put. Underneath both, a row of white crests repeats all the way across the water.

How much information has to change to move the boat one step? Suppose the artwork is already in place. The program can do it by changing a single coordinate. We will follow that coordinate through the machine, first by looking at the parts on the board, then by counting the clock periods between them.

![A harbor scene, the boat isolated on a square grid, and the same harbor with the boat farther to the right](figures/harbor.svg)

*Figure 1.1. The boat fits in a square 16 pixels on a side. Only the colored parts cover the harbor. In the last picture the lighthouse is visible again.*

## From a card to a running program

The original PC Engine takes a thin card called a **HuCard**. Contacts at its leading edge connect the card to the address, data and control lines of the processor. A simple card contains read-only memory (ROM). The processor can fetch instructions from it as soon as the machine comes out of reset. There is no need to copy the program into the console first.

The central processing unit (CPU) is the **HuC6280**. It moves one byte at a time across its data bus. It also has a bank of output lines and a bank of input lines. Two outputs at the controller socket select which switches to examine. Four inputs report their state. The program asks for the directions, looks at the line for Right and decides how much to add to the speed.

The speed and position live in the machine's working memory, an area of random-access memory called **work RAM**. The original board has 8 KiB. We use KiB for 1,024 bytes and MiB for 1,048,576 bytes. The processor can keep much finer positions than the screen can show. With eight fractional bits, a speed of 64 units per picture moves the boat by one pixel every four pictures. Updating the position still costs time on all four.

## Building the harbor

Drawing every pixel from work RAM would be awkward. Even at four bits per pixel a picture 256 pixels wide and 224 rows high takes 28 KiB. The machine has another memory, 64 KiB of **video RAM** (VRAM), connected directly to the **HuC6270 video display controller** (VDC). This controller builds a line as it goes. It can reuse a drawing many times within that line.

The program divides the harbor into small squares called **tiles**. One tile holds eight rows of eight pixels. An array called the **background map** says which tile goes in each square of the scene. The white crest needs one drawing and many references to it. Moving the starting point in the map makes the whole view scroll.

The sailboat belongs to a second set of drawings. A **sprite** is a picture that the controller can place at its own coordinates. A list gives the position, drawing and display options for each sprite. The controller reads the list, finds the sprites that cross the line it is preparing and combines their pixels with the background. A transparent part of the sail lets the lighthouse show through. When the boat moves away, the lighthouse is still there in the map.

Each result is a nine-bit number. It selects one of 512 entries in a color table called the **palette**. A separate chip, the **HuC6260 video color encoder** (VCE), looks up this number. Each entry gives three bits of green, three of red and three of blue. Replacing just the entry that supplies red to the sail can turn it yellow everywhere that entry is used.

![The CPU bus connects a card, work RAM, display controller and color encoder. A separate video memory feeds the controller. Pixel numbers travel to the encoder and timing travels back.](figures/architecture.svg)

*Figure 1.2. The principal paths on a single-controller board. The lower memory bus carries 16 bits at once. The processor reaches it through ports on the display controller.*

The distinction between the two buses explains a common timing puzzle. The CPU can calculate a new position while the VDC reads tiles. When the CPU wants to put that position into VRAM, the VDC must find a free memory access for it. Even after the write succeeds, the display can still use an older copy of the position. It keeps its own list for preparing the lines. A separate transfer refreshes that list.

## Keeping time and making sound

On a television the picture is scanned from left to right, one line after another. A **dot** is the interval allotted to one pixel. The color encoder supplies the dot clock and the signals that mark the horizontal and vertical scans. The display controller follows those signals and returns pixel numbers to the encoder. Changing the dot clock can fit more of the drawing into the same time on a line.

A complete noninterlaced scan is a **frame**. During part of it the hardware sends no picture rows. This interval, **vertical blanking**, gives the program time to prepare a new view. A chip can raise an **interrupt request** (IRQ) to tell the processor that a particular event has occurred. The processor can then run a short routine, called a handler, and resume the interrupted work.

The HuC6280 includes a timer that can request service at regular intervals. It also contains a **programmable sound generator** (PSG). The program gives a voice a short sequence of sample values and sets the time between them. The generator repeats the sequence on its own. A buoy can keep ringing while the CPU calculates the motion of the boat. For the ringing to die away, the program must reduce the level over time.

A change of CPU speed leaves the scan rate and the pitch of the bell alone. To see why, we will trace the clocks in the next chapter.

## Which machine is on the bench?

The **TurboGrafx-16** is the North American counterpart of the PC Engine. The number in the name can be misleading when choosing a bus probe. Both machines have an eight-bit CPU data bus and a 16-bit path between the display controller and video RAM. Their card contacts carry the eight data bits in opposite orders. Their region inputs also differ. A program can check that input independently of the card wiring.

The same basic design appears in several packages. Three additions in particular change what a program can do.

- A second display controller supplies another background and another set of sprites. A **priority controller** chooses between the two completed pictures at each dot.
- A compact disc drive supplies blocks of program data and recorded sound. Extra RAM holds the data after it arrives. A **System Card** supplies the startup program and routines for working with the drive. Some machines have the equivalent circuits inside.
- A LaserDisc player supplies a moving television picture of its own. A plug-in **control pack** (PAC) contains the game hardware and connects it to the player. The two pictures can be combined.

| Machine or attachment | What changes at the board |
|---|---|
| PC Engine and TurboGrafx-16 | One display controller. The original home units deliver a television radio-frequency signal and expose a rear expansion bus. |
| CoreGrafx and CoreGrafx II | Direct composite video and stereo sound at an audio/video socket. The rear bus remains available. |
| Shuttle | A different enclosure and a reduced expansion connection. The standard rear-bus disc interface does not fit. |
| PC Engine GT and TurboExpress | A built-in controller, color liquid crystal display and a link connection in a handheld unit. |
| PC Engine LT | A folding screen and controls on a portable base with provision for expansion. |
| SuperGrafx | 32 KiB of work RAM, two independent 64 KiB video memories and a HuC6202 priority controller. |
| CD-ROM² and TurboGrafx-CD | A drive, interface, 64 KiB of program RAM, sound sample storage and retained save memory. |
| Super CD-ROM², Duo and TurboDuo | A total of 256 KiB of disc program RAM and the later system software. The Duo family combines the console and drive. |
| Arcade Card | A further 2 MiB of data memory reached through programmable ports. |
| LaserActive with the PC Engine or TurboGrafx pack | A card slot, Super CD facilities and control of the player's LaserDisc picture, sound and transport. The combined disc format is called LD-ROM². |

The additions are independent. A SuperGrafx can use a disc system. A Duo has just one display controller. The 2 MiB on an Arcade Card leaves the amount of video RAM unchanged. When tracing a program, first establish which circuit owns the information, then find the path by which it reaches the screen or the speaker.

---

[Guide contents](README.md) · [Clocks, addresses and the first read →](02-memory.md)
