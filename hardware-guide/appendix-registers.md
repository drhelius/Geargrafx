# B. Register and signal index

A number on its own can be ambiguous. `$0002` as a CPU address usually reaches a data port. Register `$02` inside the display controller selects video memory. Word `$0002` inside video memory normally holds the third entry of the map. Start by identifying the address space.

## CPU hardware page

These are offsets in [physical bank `$FF`](02-memory.md#the-hardware-page). For a CPU page numbered `p` that contains this bank, add `p × $2000` to the offset. The tables list the primary addresses. Use the chapter links for aliases, write deadlines and details of readback.

| Offset | Read | Write | Details |
|---|---|---|---|
| `$0000` | Display status, clears event flags | Select VDC register | [Flags](09-video-timing.md#six-events-on-one-wire) |
| `$0002–$0003` | VRAM read buffer | Low and high data | [Data ports](07-background.md#reaching-the-controller-from-the-cpu) |
| `$0008–$0009` | Priority rules | Priority rules | [SuperGrafx only](10-supergrafx.md#choosing-one-of-two-pixels) |
| `$000A–$000D` | Window ends | Window ends | [SuperGrafx only](10-supergrafx.md#dividing-a-line-into-regions) |
| `$000E` | Immediate store target | Choose A or B | [SuperGrafx only](10-supergrafx.md#the-priority-controller-registers) |
| `$0010–$0013` | Second VDC | Second VDC | [SuperGrafx only](10-supergrafx.md#address-selection) |
| `$0400` | `$FF` | Dot clock, length and monochrome | [VCE controls](06-raster.md#a-line-has-a-fixed-duration) |
| `$0402–$0403` | `$FF` | Nine-bit palette address | [Color selection](06-raster.md#turning-an-index-into-a-color) |
| `$0404–$0405` | Data, `$0405` advances address | Data, `$0405` advances address | [Pipeline conflicts](06-raster.md#why-a-palette-write-can-stretch-a-pixel) |
| `$0800–$0801` | I/O buffer | Voice select and main balance | [Voice setup](11-sound.md#loading-the-first-sound) |
| `$0802–$0803` | I/O buffer | Voice period | [Pitch](11-sound.md#one-turn-through-the-table) |
| `$0804–$0805` | I/O buffer | Control, level and balance | [Attenuation](11-sound.md#shaping-the-level) |
| `$0806` | I/O buffer | Wave or direct sample | [Direct conversion](11-sound.md#supplying-samples-one-at-a-time) |
| `$0807` | I/O buffer | Noise on voices 4 and 5 | [Noise rate](11-sound.md#surf-and-wind) |
| `$0808–$0809` | I/O buffer | Modulation rate and depth | [LFO](11-sound.md#letting-one-voice-tune-another) |
| `$0C00–$0C01` | Seven-bit count | Reload, then run control | [Timer](05-interrupts.md#making-time-with-a-counter) |
| `$1000` | K inputs | O outputs | [Controllers](12-controllers.md#two-outputs-and-four-inputs) |
| `$1400–$1401` | I/O buffer | Replace buffer | [Unimplemented bits](02-memory.md#the-hardware-page) |
| `$1402` | Mask | Disable sources with ones | [Priority](05-interrupts.md#from-a-request-to-an-address) |
| `$1403` | Requests | Acknowledge timer | [Decision timing](05-interrupts.md#the-instant-of-the-decision) |

## Inside each display controller

The first column is a register selector. The next two columns give the most useful actions and their timing consequences. See the [complete selection table](07-background.md#reaching-the-controller-from-the-cpu).

| Selector | Name and action | What to watch |
|---|---|---|
| `$00` | MAWR, word destination | A prior CPU request can delay the address change. |
| `$01` | MARR, word source | Writing the high byte starts a [prefetch](07-background.md#reading-ahead). |
| `$02` | VWR or VRR, data | A high-byte transfer starts the next [memory operation](09-video-timing.md#the-cpu-leaves-a-request). |
| `$05` | CR, layers and interrupts | [Address increment](07-background.md#choosing-the-map-and-the-address-step) and [burst decision](09-video-timing.md#releasing-the-whole-memory) |
| `$06` | RCR, compare row | [Row zero compares as 64](09-video-timing.md#asking-for-a-particular-row). |
| `$07–$08` | BXR and BYR, scroll | [Writing either half of BYR requests a reload](07-background.md#moving-the-view). |
| `$09` | MWR, memory organization | [Map widths, access modes and plane selection](07-background.md#choosing-the-map-and-the-address-step) |
| `$0A–$0B` | HSR and HDR | [Horizontal geometry](06-raster.md#how-the-vdc-positions-a-row) |
| `$0C–$0E` | VSR, VDR and VCR | [Vertical geometry](06-raster.md#building-a-frame) |
| `$0F` | DCR, transfer control | [Automatic loads, copy directions and enables](09-video-timing.md#letting-the-vdc-move-words) |
| `$10–$12` | SOUR, DESR and LENR | [Writing the length high byte requests a copy](09-video-timing.md#a-copy-within-vram). |
| `$13` | DVSSR, source of the sprite list | [Load request and address sample](09-video-timing.md#loading-the-sprite-table) |

## Disc and expansion hardware

The offsets below return to the CPU hardware page. The equipment fitted to the machine determines which rows apply.

| Offset | Function | Details |
|---|---|---|
| `$1800–$1801` | Select, phase and data | [Drive bus](14-disc-bus.md#two-ends-of-a-bus) |
| `$1802–$1803` | ACK, IRQ enables and flags. Reading `$1803` closes backup RAM. | [Service order](14-disc-bus.md#interrupts-and-the-other-stream-of-bytes) |
| `$1804` | Drive reset | [Selection and response](14-disc-bus.md#a-complete-exchange) |
| `$1805–$1806` | Disc audio sample | [Sampling a channel](15-disc-audio.md#looking-at-one-channel) |
| `$1807` | Read subcode. Write bit 7 high to open backup RAM or low to close it. | [Q record](14-disc-bus.md#assembling-a-position-from-subcode) and [save RAM](13-cd-system.md#saving-a-game) |
| `$1808` | Read and acknowledge data | [Sector service time](14-disc-bus.md#keeping-up-with-the-pickup) |
| `$1808–$180A` | Write voice address or length, access voice RAM | [Read and write latches](15-disc-audio.md#the-memory-runs-on-its-own-clock) |
| `$180B` | Voice transfer control | [Direct transfer](15-disc-audio.md#moving-a-voice-directly-from-disc) |
| `$180C–$180D` | Voice status and control | [Length and playback](15-disc-audio.md#how-much-is-left-to-play) |
| `$180E–$180F` | Rate, fade and pointer mode | [Rate table](15-disc-audio.md#counting-the-sample-periods) and [fades](15-disc-audio.md#mixing-and-fading) |
| `$18C0–$18C3` | Extra RAM identification | [Duo](13-cd-system.md#where-the-cpu-finds-the-memory) and [PAC enable](18-player-control.md#finding-the-player) |
| `$1920–$193F` | Player inputs | [Transport](18-player-control.md#asking-for-movement), [video](18-player-control.md#holding-and-combining-pictures) and [sound](18-player-control.md#listening-to-the-two-recordings) |
| `$1940–$195F` | Player outputs | [Position and results](18-player-control.md#the-report-bytes) |
| `$1A00–$1A3F` | Four Arcade Card ports | [Address generation](16-arcade-card.md#four-places-to-keep-an-address) |
| `$1AE0–$1AE5` | Shift and rotation | [32-bit arithmetic](16-arcade-card.md#a-separate-32-bit-shifter) |
| `$1AFC–$1AFF` | Arcade Card identification | [Version bytes](16-arcade-card.md#two-cards-for-two-installations) |

## Find a signal

| If the signal is… | Follow it here |
|---|---|
| PA0–PA20, D0–D7, `/CER`, `/CE7`, `/CEK`, `/RD`, `/WR`, RDY, HSM or SX | [CPU bus](19-board.md#from-the-clock-input-to-a-read-strobe) and [cycle timing](04-execution.md#the-last-clock-of-an-access) |
| Card presence, reset, audio input or regional data order | [HuCard contacts](19-board.md#reading-the-card-edge) |
| VD0–VD8, DCK, CESEL, sync or analog video | [EXT BUS](19-board.md#the-expansion-connector) |
| SEL, CLR, K0–K7 or the two link conductors | [Pad scan](12-controllers.md#a-scan-in-slow-motion) and [handheld link](12-controllers.md#two-handhelds-on-one-cable) |
| IRQ1, IRQ2 or NMI | [Vectors](05-interrupts.md#from-a-request-to-an-address) and [entry sequence](05-interrupts.md#entering-and-leaving-the-handler) |
| BSY, REQ, ACK, MSG, C/D or I/O on the drive connection | [Bus phases](14-disc-bus.md#reading-the-phase) and [handshake](14-disc-bus.md#one-byte-four-changes-of-signal) |

---

[← HuC6280 opcode reference](appendix-opcodes.md) · [Guide contents](README.md) · [Clock tables →](appendix-timing.md)
