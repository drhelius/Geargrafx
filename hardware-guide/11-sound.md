# 11. Six voices inside the processor

Listen to the bell on a buoy. Each strike has a pitch, a bright attack and a long decay. The PC Engine can hold the shape of one vibration in just 32 small numbers. The program can then leave the sound running while it draws the water. It will have to come back to make the bell grow quieter.

## One turn through the table

The programmable sound generator in the HuC6280 has six voices. We number them 0 to 5, in the order used to select them. Each has a table of 32 five-bit samples, a position in the table and a period counter. The position wraps from 31 to 0. A digital-to-analog converter (DAC) turns each sample into a level. The output holds that level until the next sample takes its place.

The sound clock advances once every six master clocks. A positive **period** `F` tells the counter how many sound clocks to allow per sample. If the table contains one complete vibration, the resulting frequency is

```text
sample interval = 6 × F / 21,477,270 seconds
wave frequency  = 21,477,270 / (6 × F × 32) Hz
```

For a tone near 440 Hz, divide 3,579,545 by `32 × 440`. The nearest integer is 254. Each sample lasts 1,524 master clocks and one turn takes 48,768, about 2.271 ms. The output frequency is approximately 440.397 Hz. Repeating the same 16 numbers twice in the table doubles the pitch. The address counter still takes exactly the same time to go around.

![A 32-step rising and falling wave, followed by its first few samples on the next turn. Each step lasts 254 sound clocks.](figures/wave.svg)

*Figure 11.1. Sample 31 gives way to sample 0 without an extra interval. The vertical scale shows digital codes, before level control and the analog output stage.*

A larger divider gives a lower pitch. It also gives more choices of pitch within a musical interval. For example, changing 254 to 255 lowers the frequency by about 0.39 percent. Changing 16 to 17 lowers it by nearly 5.9 percent. Keep `F` between 1 and 4,095. Zero has no specified musical use. A 12-bit counter that counts through zero can give a period of 4,096, so zero is a poor way to silence a voice.

## Loading the first sound

The CPU writes one set of ports. A **channel selector** directs most of them to one of the six voices. A write to the selector stays in force until the next one. An interrupt handler that changes it partway through a waveform upload can leave two voices with half a table each.

There are two ways to supply a sample. In **waveform mode** the table supplies it. In **direct D/A mode** (DDA) a write supplies it and holds the table address at zero. An enable bit controls whether the channel plays. Together the two controls give four useful states.

| Enable, bit 7 | DDA, bit 6 | Use of the sample port |
|---:|---:|---|
| 0 | 0 | Store five bits at the current table position and advance one place. |
| 0 | 1 | Hold the table position at zero with the voice off. |
| 1 | 0 | Play the table. The period counter controls the position. A live write can disturb the sample at the current position. |
| 1 | 1 | Output the direct value until the next update. |

The low five bits of the same control set the voice level. Bit 5 is unused. Two more controls split the signal between left and right, one for this voice and one shared by all six. In both, the upper nibble controls the left side.

| Port | Who uses it | Bits and action |
|---|---|---|
| `$0800` | All | 2–0 choose the voice. Use 0 through 5. |
| `$0801` | All | 7–4 and 3–0 set the main stereo levels. |
| `$0802` | Selected voice | Low eight bits of the period. |
| `$0803` | Selected voice | 3–0 supply the high four bits of the period. |
| `$0804` | Selected voice | 7 enables, 6 selects direct output, 4–0 set the level. |
| `$0805` | Selected voice | 7–4 and 3–0 set its stereo levels. |
| `$0806` | Selected voice | 4–0 supply one sample. |

Here is a complete first turn for voice 2. Start with the other voices off. A triangle gives a gentler tone than a sudden jump from the lowest code to the highest.

1. Write `$FF` to `$0801` and `$02` to `$0800`.
2. Write `$40` and then `$00` to `$0804`. The first write returns the address to zero. The second allows the CPU to fill the table.
3. Send the following 32 bytes, in order, to `$0806`. The values in this listing are decimal.

```text
 0   2   4   6   8  10  12  14  16  18  20  22  24  26  28  30
31  29  27  25  23  21  19  17  15  13  11   9   7   5   3   1
```

4. Write `$FE` to `$0802` and `$00` to `$0803` for period 254. Write `$FF` to `$0805`.
5. Write `$9F` to `$0804`. The voice now repeats at full level. To reduce the level by two steps while it plays, write `$9D`.

A 33rd sample in step 3 would replace the first. Turning off an ordinary playing voice leaves uncertainty about which position it reached. The two writes in step 2 make the next upload independent of that position. The ports are write-only. Keep a copy of the selector and control bytes when sharing them between routines.

## Shaping the level

Each step down in the five-bit control costs roughly 1.5 dB. A step in a four-bit stereo control usually costs about 3 dB. The losses add independently for the left and right sides. A useful way to calculate them is to expand each stereo nibble to this five-bit scale.

```text
nibble         0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F
level          0  3  5  7  9 11 13 15 16 19 21 23 25 27 29 31
```

Subtract each of the three levels from 31. Add those losses and limit the sum to 31. The last step mutes the output. For smaller losses an estimate of the voltage ratio is `10^(−1.5 × loss / 20)`. For example, set the main balance to `$FF`, channel balance to `$FD` and channel level to 29. The left loses two steps and the right six. Their amplitudes are about 71 and 35 percent of full scale. These numbers describe steady levels. They cannot locate a change of analog gain within a CPU write cycle.

To make a bell, start a second voice with a higher pitch and lower its level quickly. Reduce the first voice by one step every two frames. Thirty steps take about a second. This change of volume over time is the **envelope**. There is no separate per-voice envelope program inside the generator.

The original HuC6280 can produce a click when a level changes abruptly. A waveform with an average above the converter's resting level introduces a voltage step when switched on. The coupling capacitors pass the sudden change and then settle. The HuC6280A, found in the SuperGrafx and some CoreGrafx units, centers the output differently and substantially reduces this effect. A discontinuity between two actual samples can still click.

## Supplying samples one at a time

With `$DF` in the voice control, the direct path is enabled at full level. Each write to `$0806` replaces the held sample. There is no queue. If service comes late the old sample lasts longer. If two writes follow one another too closely the first sample is shortened.

At timer reload zero a steady interrupt every 3,072 master clocks gives about 6,991 samples per second. That leaves 1,024 fast CPU cycles or 256 slow ones per sample, including the cost of the handler. A 256-byte transfer within RAM takes `17 + 6 × 256 = 1,553` fast cycles. That alone exceeds this interval. A missed update cannot be repaired by sending two samples immediately afterward. One way to avoid the gap is to do the long transfer before starting the sound. Another is to break it into pieces short enough for the handler to run between them.

## Surf and wind

Voices 4 and 5 have a second source called **noise**. Each can replace its repeating waveform with a stream of two-level samples. Bit 7 of `$0807` selects noise for the chosen voice. Bits 4–0 give a speed code `N`. Clear bit 7 to return to the wave. The stereo and level controls work in either case.

The generator shifts a pattern of bits, feeding a combination of old bits back into one end. The output takes one bit at the other end. This is a linear feedback shift register. The bit may repeat several times in succession, so the rate of shifts is different from the rate of audible transitions.

For `N = 0–30`, allow `64 × (31 − N)` sound clocks between shifts. Code 0 gives about 1,804 shifts per second. Code 30 gives about 55,930. The endpoint 31 needs separate treatment. A useful timing approximation there is 32 sound clocks per shift. Do not divide by zero in the ordinary expression.

A working sequence model uses 18 bits. Number the low bit 0, take it as the output, shift right and insert the exclusive OR of old bits 0, 1, 11, 12 and 17 at bit 17. Start with a nonzero state. This describes the kind of sequence to expect. Neither a particular initial seed nor a repeatable first sample on enabling noise is a safe synchronization signal. For a predictable return from surf to a pitched note, reset the waveform position explicitly.

## Letting one voice tune another

Suppose the bell should waver slowly. We can make voice 1 advance through a slow waveform and let its current sample alter the period of voice 0. Voice 1 is then a **low-frequency oscillator** (LFO). This connection is fixed. Voice 3 cannot be substituted for voice 1 by changing the channel selector.

Two global ports control the connection. In `$0808` an eight-bit factor multiplies the period of voice 1. Choose a nonzero value to give an explicit factor. In `$0809` bit 7 resets the modulating waveform to its start. Holding it high keeps the modulator at sample 0. That sample can still shift the base period. Clear it to run. Bits 1–0 select the depth.

| Bits 1–0 | Change to the period of voice 0 |
|---|---|
| `00` | Disconnect modulation |
| `01` | Add `sample − 16` |
| `10` | Add `4 × (sample − 16)` |
| `11` | Add `16 × (sample − 16)` |

Enable both voices in waveform mode. To hear only voice 0, leave voice 1 enabled with its level at zero. The modulator can otherwise be audible. Program the factor and depth, then pulse bit 7 high and low with the depth preserved. The sample is unsigned in memory, but `$10` is neutral here. Low samples shorten the period and raise the pitch. High samples lower it.

![The period and global rate factor control voice 1. Its waveform supplies a signed change to the period of voice 0.](figures/lfo.svg)

*Figure 11.2. All step times are in sound clocks. The factor at the left controls how often the pitch changes. Depth at the right controls how far it moves.*

Take voice 1 at period 224 with a factor of 100. Its table repeats at `3,579,545 / (32 × 224 × 100)`, just under 5 Hz. Fill it with a smooth rise and fall between 14 and 18. At depth 1 a base period of 254 now ranges from 252 to 256, or about 444 to 437 Hz. Keep the sum within the useful 12-bit range. At an edge, a small change that wraps the counter can produce a very large change of pitch.

---

[← Two displays in the SuperGrafx](10-supergrafx.md) · [Guide contents](README.md) · [Reading the controller socket →](12-controllers.md)
