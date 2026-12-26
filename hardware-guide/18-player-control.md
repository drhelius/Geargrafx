# 18. Cueing a picture and mixing the scene

The game needs to jump to picture 12,345, keep the old scene visible during the move and bring the new view up behind the boat. These are three operations. A circuit in the player called the **PD6103A** gives the pack a way to ask for them and to read back what has happened.

## Finding the player

During an LD-ROM² startup the pack supplies 512 KiB of firmware in banks `$00–$3F`. Banks `$80–$87` hold the familiar 64 KiB of disc RAM and the start of bank `$F7` gives access to the 2 KiB save store. A further 192 KiB of static RAM in `$68–$7F` completes the Super CD memory arrangement.

Reads of `$18C0–$18C3` give the sequence `$00 $AA $55 $03`. The last byte, `$03`, represents three 64 KiB blocks. To enable the extra RAM write `$AA` followed by `$55` to the **same address**, `$18C0`. The enable latches. Reading the identification sequence alone does not open the RAM.

The disc command and data ports still start at `$1800`. Some auxiliary functions differ. In particular, use the player reports below for LD position instead of assuming that the Duo subcode read at `$1807` works here. Further up the hardware page are two groups of 32 registers. The names *input* and *output* refer to the player. The CPU writes a request into the player's input group and reads a report from its output group.

| Name used here | CPU offset | Direction and purpose |
|---|---|---|
| `I00–I1F` | `$1920–$193F` | Inputs to the player. Read back the programmed settings here. |
| `O00–O1F` | `$1940–$195F` | Outputs from the player. Read current state, position and result here. |

The suffix is hexadecimal. `I0A` is `$192A` and `O1A` is `$195A`. Keep the two sets distinct. A value read back from `I02` can describe a request still waiting for the mechanism.

## Getting one consistent answer

Consider a time read that starts at 12 minutes, 59 seconds. The seconds roll over between the two reads. We get 12 minutes, 00 seconds, a minute early. The player can **freeze** the output group to give the CPU a consistent set of bytes. It can also defer a group of incoming settings until they are complete. Both controls are in `I00`.

| Bit | Effect |
|---:|---|
| 7 | One lets ordinary input changes through. Zero stages them. Returning to one applies the group. |
| 6 | One holds a snapshot of the outputs. Zero lets them update again. |
| 0 | A change of level can retrigger an armed search or step. Keep the old level when only changing the freeze controls. |

For a live control value of `$80`, write `$C0`, read the desired outputs, then restore `$80`. For a live value of `$81`, use `$C1` and `$81`. The drive can keep moving throughout. An output frozen during a search will continue to show a search, however many times the CPU reads it. Release the snapshot before polling for progress.

For a grouped write starting at `$80`, write `$00`, set up the target and mode, then return to `$80` or toggle to `$81` if a trigger is wanted. An input read during staging can show the pending byte. The mixer controls from `I19` through `I1F` can still act immediately. Stage transport settings separately from a visible fade.

## Asking for movement

The low nibble of `I02` requests a **mechanical state**. Its meaning is easiest to see during startup.

| Request | Action |
|---:|---|
| 1 | Open the tray and release the medium. |
| 2 | Close the tray. |
| 3 | Stop. |
| 4 | Prepare the medium and cue the beginning. |
| 5 | Enter playback operation, including its paused state. |

Bit 4 requests pause. Bit 5 enables a target search. Thus `$05` requests play, `$15` requests paused playback and `$25` requests playback with search enabled. Codes 0 and 7 can leave an operating mechanism in its current state while pause changes. Use explicit state requests for the startup sequence.

Read `O06` for the mechanical report. Bits 3–0 give the state, bit 4 indicates pause, bit 5 indicates a search and bit 7 indicates busy. After a request, follow the transition until the player reports the wanted state with busy and search clear. Check the medium and error fields too. A missing side will never become ready by waiting longer. Give each wait a timeout and allow the user to return to the disc screen.

The mechanics can stay in state 5 while the manner of playback changes. `I03` chooses the **playback mode** in its high nibble, reverse direction in bit 3 where supported, and a speed or step code in bits 2–0. `O07` reports the effective selection.

| Mode | What happens to the picture |
|---:|---|
| 0 | Normal forward play |
| 1 | Frame skip. The picture can change less often while the recording continues. |
| 2 | Still, step or slow motion. Code 0 holds and code 1 allows a single step. Larger codes extend the dwell. Sound is suppressed during stepping. |
| 3 | Fast travel or search. The higher search settings show short forward passages separated by jumps in the requested direction. |

A reverse search can therefore show a wave breaking forward several times, each glimpse from an earlier part of the recording. The speed code alone cannot predict exactly when a distant picture will be stable.

## Giving the target a unit

`I06` specifies how to read the next five bytes. The two low bits choose the target type. Bit 2 selects the address format. Bit 7 requests repetition at a programmed stop. The numeric fields use packed decimal, with two digits per byte. We abbreviate LaserDisc to LD in the tables. For example, decimal 45 goes in a byte as `$45`.

| Low three bits | Meaning | `I07` | `I08` | `I09` | `I0A` | `I0B` |
|---|---|---|---|---|---|---|
| `000` | No new seek target | — | — | — | — | — |
| `001` | Track and relative digital time | Track | 0 | Minute | Second | Sector |
| `101` | Digital track on LD, without a relative offset | Track | 0 | 0 | 0 | 0 |
| `010` | Absolute digital time | 0 | 0 | Minute | Second | Sector |
| `110` on CAV | Video picture number | 0 | High digits | Middle digits | Low digits | 0 |
| `110` on CLV | Video time | 0 | Hour | Minute | Second | Picture |
| `011` or `111` | Program a stop | Chapter or control | High digits or hour | Middle digits or minute | Low digits or second | Picture or sector as appropriate |

For a digital address count sectors from 0 to 74 within each second. For a video time count picture labels from 0 to 29. A CAV picture number starts at 1. A digital track number and a chapter code in the recorded video are separate identifiers. On a compact disc use the digital addresses. The player cannot find a CAV picture on it.

### A search for picture 12,345

Suppose a CAV side is already in playback state 5, input updates are live, `I00` holds `$80` and a normal forward picture is wanted. A safe way to avoid transient partial addresses is to stage the whole request.

| CPU address | Byte | Reason |
|---|---|---|
| `$1920` | `$00` | Defer ordinary inputs, keeping the trigger low |
| `$1922` | `$25` | Request playback and enable search |
| `$1923` | `$00` | Use normal speed |
| `$1926` | `$06` | Choose a video address |
| `$1927–$192B` | `$00 $01 $23 $45 $00` | Place 01, 23 and 45 in the three picture fields |
| `$1920` | `$81` | Release the group and change the trigger |

Read `$1946` for activity and `$1949` for the operation result. When the search completes, take a fresh snapshot and examine `$1956–$1958`. The picture advances during normal play, so a late snapshot can already show a later number. A paused search uses `$35` at `$1922`. Holding a visible image during the operation is a separate choice.

### A stop and a return

The player keeps a start target separately from a **stop point**. Once the start is established, use target type 3 to supply the stop, for example `$01 $24 $45` in `I08–I0A` for CAV picture 12,445. That gives about 3.337 seconds of travel from 12,345. Stage `$03` in `I06` for a single stop or `$83` to return to the saved start. Put zero in `I07` and `I0B`. Keep the trigger bit in `I00` unchanged when releasing this group. Toggling it can send the player back to the start immediately. Writing `$FF` as the chapter field in stop mode cancels the programmed endpoint.

The stop report reads in a different order from the request. `O1A` holds the chapter field, then `O1B–O1E` run from the final fractional field back to the high field. For the CAV stop above, these last four bytes are `$00 $45 $24 $01`. A completed one-shot stop can leave `O1F` clear and the target fields at `$FF`. A zero chapter field can report as `$FF` in `O1A`. A canceled target can have all fields at `$FF` with `O1F` still set to 1. Read state and result together.

## The report bytes

`I05` selects which digital track to ask about. A packed track number requests its start. Select `$00` for the current position, `$A0` for the range of tracks or `$A1` for the lead-out address. The response is in `O10–O14`. A track query leaves the pickup where it is.

| Output | How to interpret it |
|---|---|
| `O00–O01` | Interface status. Bit 0 of `O00` reflects the trigger level. |
| `O02` | Medium indication. Typical settled values include `$10` for empty, `$20` for CD, `$C5` for CAV and `$C6` for CLV. An LD can first report `$80` before identification. |
| `O03` | Side in bits 7–6, with 1 and 2 for the two LD sides. Bit 3 indicates loaded media in the prepared state. |
| `O04` | Source and track indication. In normal play the low nibble can distinguish audio (`$C`) from data (`$E`). |
| `O05` | Player key report. `$7F` is idle. The game pad still uses `$1000`. |
| `O06–O07` | Mechanical state and playback mode |
| `O08` | Readiness indications. Bit 6 signals identified media, bit 7 LD playback readiness and bit 0 a prepared medium. |
| `O09` | Operation conditions in bits 4, 1 and 0. Check these together with the preceding request. Invalid targets, missing media and reaching a stop give different combinations. |
| `O0A–O0F` | Echo of `I06–I0B`. These are target fields, separate from the current position. |
| `O10–O11` | Track selector and track control information. The upper nibble of the latter carries the digital control flags. |
| `O12–O14` | Selected time as minute, second, sector. A range query gives first track, last track, zero. |
| `O15` | Current track in packed decimal during play |
| `O16–O19` | CAV high, middle and low picture digits followed by a spare byte. CLV hour, minute, second and picture. For CD the last three bytes give track-relative time. |
| `O1A–O1F` | Stored stop fields and stop status |

For example, mask `O09` with `$13`. Typical results include `$11` for an invalid track, `$12` for play with no medium, `$03` at a programmed stop and `$01` at a recorded picture stop. An intentional stop can therefore look like an error to code that only checks for a nonzero byte.

Leave `I04` and `I10–I18` at their established values. A byte that can be written and read back need not have an identified playback function. Use the output group for reports and keep a copy of the input settings in RAM. Writes into the report group can temporarily obscure the player's answers.

## Holding and combining pictures

Bits 7–6 of `I01` select the relationship between the pack and the analog paths. Mode 0 passes the game picture by itself. A nonzero mode enables mixing. Modes 2 and 3 allow the two audio paths to be used together and provide field selection. Start with the pack picture visible before bringing in the disc.

The video controls at `I0C` affect the recorded picture.

| Bit | Use |
|---:|---|
| 7 | Ignore recorded picture-stop codes when set. A programmed endpoint remains a separate control. |
| 5 | Retain a captured picture in video memory. Release it to let fresh pictures through. |
| 2 | Suppress the recorded video. With hold clear this also allows an old capture to be discarded. |
| 3 or 1 | Request a selected field in the field-capable mixing modes. |
| 0 | Choose field parity when field selection is active. |

A pause by itself can blank the moving-video path. For a steady view, acquire a good picture before holding it. When a seek finishes, release hold only when the new picture is usable. Treat `I19` as a separate video key control whose detailed threshold behavior is unresolved. A **key** selects which picture to show according to a condition on the signal. The following operation uses the kind of pixel coming from the pack and needs no assumption about a black-level threshold.

The pack distinguishes a sprite, a solid background pixel, the background's empty color and the border or blanking class. Each has a separate **fader**, a control over how much of the pack signal reaches the mix. In each byte the upper six bits give a code from 0 to 63.

| Input | CPU address | Pixel class | Example |
|---|---|---|---|
| `I1A` | `$193A` | Sprite | `$FC` keeps the boat solid. |
| `I1B` | `$193B` | Background | `$80` makes the quay about half visible. |
| `I1C` | `$193C` | Backdrop | `$00` shows the disc in the gaps. |
| `I1D` | `$193D` | Border or blanking | `$00` lets the recorded picture extend beyond the game area. |

![A recorded harbor, a game picture with a boat and a quay, and an overlay with the boat solid and the quay partly transparent](figures/mix.svg)

*Figure 18.1. One region of the recorded scene remains visible through the quay. The sail and the gap beside it use different controls even if a palette setting makes them the same color.*

For a first estimate let `g = (control >> 2) / 63`. The mixed level is approximately `g × game + (1 − g) × disc`. At `$80`, a game level of 90 over a disc level of 30 gives about 60.5. This predicts which image dominates. It is not a calibration of the analog transfer curve. To reveal a new harbor behind the boat, leave the sprite fader high and reduce the other faders. The CPU never has to read a pixel of the recorded harbor.

## Listening to the two recordings

Mode 0 of `I01` leaves the analog recording out. In mode 1, bit 4 of `I0D` selects between digital sound when clear and analog sound when set. In modes 2 and 3 both can contribute. A sector of program data must stay out of the digital audio path.

- **Digital sound.** Bits 7–6 of `I0D` choose the level path. In a mixing mode, code 2 suppresses digital sound and 3 bypasses the digital level control. With level control active, `I0F` runs from `$00` to `$FF`, quiet to full. In nonzero mixing modes bits 1–0 of `I0D` give stereo, left to both, right to both or reduced stereo for codes 0 through 3.
- **Analog sound.** Bit 7 of `I0E` mutes the analog pair. Bits 1–0 select stereo, left to both, right to both or mute. Thus two languages recorded on separate analog channels can be selected without moving the pickup.
- **Analog level.** `I1F` gives attenuation, increasing toward silence. Bit 1 of `I1E` enables the operation. Bit 2 clear addresses both sides. With bit 2 set, bit 0 selects left at zero and right at one. Bit 3 requests a fade to mute instead of a fixed attenuation.

For both sides, `$02` in `I1E` applies the attenuation setting and `$0A` requests the fade. Selecting a side can apply the value already in `I1F`. Prepare that byte with the operation disabled when a transient change would be audible. Muting a second channel while the other is already muted can take effect immediately. The duration of an analog fade and the time needed to lock after a seek are poor clocks for game logic. Use the position report to place an event in the filmed sequence and the local timer to shape a sound made by the pack.

---

[← Inside the LaserActive](17-laseractive.md) · [Guide contents](README.md) · [Following the signals on the board →](19-board.md)
