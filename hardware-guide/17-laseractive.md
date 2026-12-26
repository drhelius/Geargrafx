# 17. Inside the LaserActive

Imagine filming a trip into a real harbor. The water flashes in the sun, the camera turns and the shore fills the screen. Our little red boat still moves when we press Right. How can 64 KiB of video RAM hold the changing reflections?

The reflections come straight from the disc. The controller moves a sprite over a television picture that the console never has to store. The interesting engineering problem is keeping the two pictures in the same place at the same time.

## A player and a plug-in console

The **LaserActive CLD-A100** accepts a module called a control pack, or PAC. The **PAC-N1** is the Japanese PC Engine version. The **PAC-N10** is its North American TurboGrafx counterpart. The **PCE-LP1** is another Japanese version of the PC Engine pack. The card socket and controller connection belong to the pack. The tray, optical pickup, disc motors and the circuits for recovering a LaserDisc signal belong to the player.

There are other packs. The PAC-S1 and PAC-S10 contain a different game system for Mega LD. A karaoke pack provides microphone and performance controls. A computer interface pack gives an external computer a serial control path. Changing packs changes the host that talks to the player. The CPU addresses and the four picture controls in these chapters are those of the PC Engine family packs.

With a HuCard, the pack can generate a complete game picture. With a compact disc, it has the facilities of a Super CD system. An **LD-ROM²** title adds a third possibility. It can read program sectors and use the recorded video and sound that accompany them on the same side of a LaserDisc.

![One pickup feeds analog video, analog audio and a digital decoder. The pack exchanges commands with the player and sends its own picture and sound to the mixers.](figures/player.svg)

*Figure 17.1. Signal paths during LD-ROM² operation. A seek moves the common pickup. The console can keep drawing while the drive is finding its new place.*

## Three signals on one spiral

The pickup illuminates a small area of the rotating disc. The transitions between pits and lands modulate the light returning to the detector. On a LaserDisc, the timing of those transitions carries a composite **radio-frequency signal** (RF). Several frequency bands share it. A useful way to follow a read is to split the signal into three paths.

1. The video path recovers a frequency-modulated television signal. Changes in instantaneous frequency represent the waveform, including picture, blanking and sync. Demodulation gives a composite video signal with brightness and color information.
2. Two narrower frequency-modulated carriers can carry the analog sound channels. On an NTSC disc they lie near 2.3 and 2.8 MHz. They can carry speech while the digital path carries data.
3. A lower band can carry a CD-format digital stream. Its decoder recovers the channel clock, frames, error-corrected symbols and subcode. The result can be stereo digital audio or sectors of data.

The digital path has the same useful arithmetic as a single-speed CD. At 75 sectors per second a data run with 2,048 user bytes per sector can deliver 153,600 bytes per second. A minute of uninterrupted data has room for 9,216,000 user bytes. The separately recorded video does not have to fit in those bytes. Digital music does compete with data for that stream.

The optics must follow the spiral closely enough for all three paths. A **focus servo** moves the objective lens to keep the surface in focus. A **tracking servo** keeps the spot on the recorded path. A coarser carriage moves the assembly over long distances. The **spindle servo** controls rotation. The fine tracking actuator can cross nearby tracks much faster than the carriage can travel from one end of a side to the other.

A rapid search temporarily breaks the timing of the arriving signal. First the mechanism moves. Then the circuits recover tracking, lock to the signal and establish where they have landed. A command accepted by the player is only the first of those events. The pack can show a title, a countdown or a retained image while it waits.

## Counting television lines

The player uses the NTSC television time base. A complete interlaced picture has 525 lines in two **fields**. One field supplies alternate lines, the next supplies the intervening ones. The half-line offset makes the two sets interleave. A moving object can occupy different positions in the two fields of a single frame.

| Interval | Nominal duration | Rate |
|---|---:|---:|
| One television line | 63.556 µs | About 15,734.26 Hz |
| One field, 262½ lines | 16.6833 ms | `60,000 / 1,001` Hz |
| One video frame, two fields | 33.3667 ms | `30,000 / 1,001` Hz |
| One digital sector | 13.3333 ms | 75 Hz |

The standalone console uses the same nominal line time. Its common noninterlaced scans take 262 or 263 whole lines. Two scans of 262 lines would fall one line short of the player's 525. Two scans of 263 would run one line long. This is why a match in horizontal frequency alone cannot keep an overlay steady. The mixer needs a common line reference and a known relation between the two vertical scans.

The player can hold picture information in **video memory**. Consider a flag blowing to the right. Repeating both fields of a stopped frame alternates between two slightly different flag positions. Repeating one field removes that motion at the cost of vertical detail. A held field can also cover the loss of a usable signal during a seek. The console can continue to animate the boat in front of it.

The same separation of fields permits stereoscopic material. Successive fields can contain the views for opposite eyes. The glasses adapter times liquid-crystal shutters so that each eye sees its assigned fields. Reversing the field assignment swaps the two views. A single-field still carries only one of them.

## Two ways of turning the disc

In **constant angular velocity** (CAV) recording, each revolution carries one complete video frame. At `30,000 / 1,001` frames per second the spindle turns at about 1,798.2 revolutions per minute. Corresponding points on successive pictures lie at nearly the same angle. Repeating one turn by moving the pickup back one track allows a still picture. Stepping to the next turn advances a frame. CAV positions can be given as picture numbers.

In **constant linear velocity** (CLV) recording, the player reduces its rotation rate as the pickup moves outward. A longer outer turn holds more recorded time. Practical long-play discs can change speed in zones. Consecutive frames need no longer start at the same angle. The usual address is a video time, and electronic picture storage is useful for stills.

![Two concentric recording diagrams. Frame boundaries align on CAV turns. More picture intervals fit around the outer CLV turn.](figures/turns.svg)

*Figure 17.2. The circles stand for successive turns of a continuous spiral. The marks indicate picture boundaries. The spacing is illustrative.*

In both formats part of the vertical blanking interval, **VBI**, can carry information for the player. A line can contain a biphase-coded word, with a timed transition within each bit cell. These words can identify a picture, chapter or time. A picture-stop word, `$82CFFF`, tells a player honoring the code to stop advancing at that picture. The viewer should never see the pulses as part of the harbor.

A recorded picture stop, a stop address set by the program and a request to hold the picture are three different events. The first is on the disc. The second compares the current position with a target. The third acts on the video path and can leave the disc running.

## Why two and a half sectors is close

The word *frame* has become ambiguous. In a CD time address it names one of 75 subdivisions of a second. In a video address it names one of about 30 pictures per second. Neither of these is the short channel frame used by the CD error-correction circuits.

For two intervals beginning at a common reference point, the exact nominal scale factor is

```text
digital sectors per video frame = 75 × 1,001 / 30,000 = 1,001 / 400
audio sample pairs per frame    = 44,100 × 1,001 / 30,000 = 1,471.47
```

![Eight picture intervals above twenty digital sector intervals. A second scale shows the last three sectors in a run of 400 pictures.](figures/fields.svg)

*Figure 17.3. Over 400 pictures exactly 1,001 digital sectors elapse at nominal speed. The starting points are aligned for the calculation.*

Take a CAV sequence starting at picture 1. Picture 401 starts 400 picture intervals later. Counting two and a half sectors per picture predicts 1,000 sectors. The correct elapsed count is 1,001. After 4,000 intervals that shortcut misses by ten sectors, a little over 133 ms.

For picture number `p`, a useful estimate of the nearest digital position relative to picture 1 is `round((p − 1) × 1,001 / 400)`. To turn this into a disc address we still need the digital address corresponding to picture 1. The start of recorded video, the start of a data track and the zero of the CD logical block count need not coincide. Use the actual track and picture indications for an edit point. A rate ratio alone cannot supply an origin.

## Planning a scene

Suppose a new view needs 48 KiB of data. At 2,048 bytes per sector the transfer occupies 24 sectors, or 320 ms of continuous reading. In that time about 9.59 pictures pass. The program can place the data beside those pictures on the spiral and read it while the video runs. Alternatively it can retain the old view, seek to a different area, read the data and seek back. The second plan has two mechanical waits in addition to the 320 ms.

This also explains a limit on branching stories. A choice between two adjacent scenes can be made quickly. A jump across the disc gives a less predictable pause. Changing sides requires the other side to be loaded. A well-timed scene leaves enough material in the pack to keep the controls responsive until the first usable field arrives.

---

[← The Arcade Card](16-arcade-card.md) · [Guide contents](README.md) · [Cueing a picture and mixing the scene →](18-player-control.md)
