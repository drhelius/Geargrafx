# 8. Sprites and the cost of a crowded row

Move the sailboat one pixel to the right. The VDC must show a strip of water where the stern was and hide a strip at the bow. It can do both without changing a single tile. It keeps the position of the boat separately and decides at each pixel whether to show the boat or the water.

A **sprite** is a drawing with its own position and display options. The position is relative to the picture. Scrolling the map leaves the boat in place. If it should move with the harbor, the program must adjust its coordinates too.

## A list and its working copy

The VDC holds 64 descriptions in an internal **sprite attribute table** (SAT). Each description takes four 16-bit words. The 256 words occupy 512 bytes. The CPU builds a matching list in VRAM and asks the VDC to copy it into its internal table. This operation is often called a **SATB transfer**, for sprite attribute table buffer.

```text
work RAM           video RAM                     inside the VDC
new positions -->  list of 64 descriptions  -->  working table
                                                       |
                   pattern drawings  <--- row address -+
                          |
                          +------------- plane data --> sprite pixels
```

Only the descriptions are copied. The drawings stay in VRAM. Once the transfer finishes, changing a coordinate in VRAM has no effect until another transfer. Changing a drawing can affect the very next row that still needs to fetch it.

If the list begins at word `$7F00`, entry `i` occupies `$7F00 + 4i` through `$7F03 + 4i`. Entry 63 ends at `$7FFF`. Here are the fields within an entry. Set unused bits to zero.

| Word | Bits | Meaning |
|---:|---|---|
| 0 | 0–9 | Top coordinate plus 64 |
| 1 | 0–9 | Left coordinate plus 32 |
| 2 | 0 | Plane pair in sprite mode 1 |
| 2 | 1–10 | Pattern number, in units of 64 words |
| 3 | 0–3 | Sprite palette group |
| 3 | 7 | SPBG, one puts the sprite in front of opaque background pixels |
| 3 | 8 | CGX, zero selects 16 pixels across and one selects 32 |
| 3 | 11 | Reverse horizontally |
| 3 | 12–13 | CGY, 0 selects 16 pixels high, 1 selects 32, 2 or 3 selects 64 |
| 3 | 15 | Reverse vertically |

The offsets allow the boat to enter from the left or top one pixel at a time. A stored horizontal coordinate of 31 places its left edge at −1. A 16-pixel boat there shows columns 1 through 15 of its drawing. A stored vertical coordinate of zero puts even a 64-pixel sprite completely above row 0. This is a useful way to retire an entry.

Put a 16 by 16 boat at (48, 80), starting at VRAM word `$4000`. Give it sprite palette group 3 and place it in front of the water. In order, the four words are as follows.

```text
$0090     80 + 64
$0050     48 + 32
$0200     ($4000 / 64) × 2
$0083     $0080 + 3
```

The pattern number here is `$100`. It moves left by one bit in the stored word to make room for the plane selector. Although the field has ten bits, the 32,768 installed VRAM words hold only 512 cells of 64 words each. Keep the entire drawing in range.

## From a pattern number to a pixel

A **cell** holds a 16 by 16 drawing. A row is wide enough that each plane needs a full 16-bit word. Four consecutive blocks of sixteen words store the four planes.

| Word relative to the start of the cell | Contents |
|---|---|
| `r` | Plane 0 of row r |
| `16 + r` | Plane 1 |
| `32 + r` | Plane 2 |
| `48 + r` | Plane 3 |

Bit 15 is at the left. For the boat, screen pixel (51, 85) is column 3 of row 5. Take bit 12 of words `$4005`, `$4015`, `$4025` and `$4035`. If the four bits are 1, 0, 0, 1 the color number is 9. The palette index becomes `$100 + 3 × 16 + 9 = $139`. Set entry `$139` in the VCE to `$038` to give that part of the sail full red.

![An enlarged sail with column 3 of row 5 highlighted. Bit 12 from four words makes color 9.](figures/sprite.svg)

*Figure 8.1. The four words are sixteen word addresses apart. The selected drawing is the same one we saw in Chapter 1.*

A zero color number leaves the water visible through that part of the drawing. Making entry `$139` the same blue as the water might look identical there, but the pixel would still be opaque and could collide with another sprite.

### A large sprite

One sprite can cover up to two columns and four rows of cells. Each cell below another is 128 words farther into VRAM, even in a sprite just one cell wide. For a drawing based at `$4000` the layout is as follows.

```text
                 column 0      column 1
rows  0–15        $4000         $4040
rows 16–31        $4080         $40C0
rows 32–47        $4100         $4140
rows 48–63        $4180         $41C0
```

A 16 by 64 sprite starting in the first column uses the four addresses down the left. The other column can hold a second narrow drawing. The reason is in the address wiring. The VDC substitutes the cell coordinates into the low bits of the pattern number.

- A width of 32 replaces pattern bit 0 with the column.
- A height of 32 replaces pattern bit 1 with the cell row.
- A height of 64 replaces pattern bits 1 and 2 with the two bits of the cell row.

Clear those bits in the base pattern number before calculating an address. For example, `$107` and `$100` select the same base for a 32 by 64 drawing. With a 16 by 64 drawing, `$107` selects the right column starting at `$4040`.

Reversal applies to the whole rectangle. For a 32 by 64 sprite with both reversals set, local position (3, 5) reads drawing position `(31 − 3, 63 − 5) = (28, 58)`. That selects the bottom right cell, row 10 within it and column 12. Plane 0 comes from bit 3 of word `$41CA`. Reversing just the bits of each word would leave the cells in the wrong order.

## Choosing the sprites for a row

The table can hold 64 sprites, yet some can disappear when several boats line up. To understand why, follow the last part of the preceding line. As in [Chapter 6](06-raster.md), L and E mark the beginning and end of display work and K and P are the control and pixel edges.

At `K(E + 16)` the VDC advances its picture row counter. At `K(E + 17)` it selects the sprites for that new row. It considers entries in order from 0 to 63. After subtracting 64 from the stored vertical coordinate, the condition for inclusion is

```text
top ≤ upcoming row < top + sprite height
```

A sprite beyond the right edge still qualifies. So does one with an entirely transparent pattern. The VDC can decide the vertical range from the table alone. It has yet to read the words that tell it which pixels are transparent.

Starting at the end of the background reservation, `P(E + 18)`, the VDC can use VRAM to read the selected cell rows. These reads can continue through horizontal sync. Meanwhile the circuit that sends pixels to the VCE is still finishing the old row. In the 256-pixel example the new selection occurs at clock 1230. At clock 1232, pixel 242 of the old row leaves the VDC. Fourteen pixels of that row, counting pixel 242, still have to appear after selection.

### How many cells can the VDC fetch?

There is space for **sixteen cell rows** at a time. A narrow sprite uses one place, a wide one two. The height affects how many picture rows encounter the sprite. Its width determines how many places it needs each time.

There must also be enough memory time. Count the dots in complete characters, 336, 448 or 680 at D = 4, 3 or 2. Call this count `A`. The background reserves the picture width plus sixteen dots. Let `F` be the remaining dots and `t` the time to fetch one row of a cell.

```text
F = max(0, A − picture width − 16)
cell limit = min(16, floor(F / t))
```

Here `floor` discards any fractional part. The sprite access mode SM in MWR bits 2–3 supplies `t`.

| SM | Active dots per cell row | Planes used |
|---:|---:|---|
| 0 | 4 | All four |
| 1 | 4 | Word 2 bit 0 clear selects planes 0 and 1, set selects 2 and 3 |
| 2 | 8 | All four |
| 3 | 16 | All four |

In mode 1 two drawings can share a cell by using separate pairs of planes. The pair selector applies to each sprite. A pixel with a bit set only in plane 2 disappears when the low pair is selected and becomes opaque with the high pair. The exact color weights of the upper pair in this sprite mode are less certain than their effect on transparency.

| Width | D | Free active dots F | Cells in SM 0 or 1 | SM 2 | SM 3 |
|---:|---:|---:|---:|---:|---:|
| 240 | 4 | 80 | 16 | 10 | 5 |
| 256 | 4 | 64 | 16 | 8 | 4 |
| 272 | 4 | 48 | 12 | 6 | 3 |
| 352 | 3 | 80 | 16 | 10 | 5 |
| 512 | 2 | 152 | 16 | 16 | 9 |

At 256 pixels with SM = 0 the two limits coincide. Add sixteen background pixels with the same clock and four cell fetches disappear. Doubling the width to 512 while doubling the dot rate gives enough time to reach the storage limit again. The table assumes a steady clock and one regular display interval per line.

If more cells qualify than will fit, lower entry numbers take the available places. This is **overflow**. At the 16-cell limit, fifteen narrow sprites followed by an unflipped wide one leave just its left half visible. Avoid relying on which half survives a horizontal reversal at this boundary. Setting the overflow enable OC in CR makes the VDC report the excess at `K(L + 9)` of the affected row, clock 174 in our example. Moving unused entries above the picture can recover places that moving them to the left would waste.

## Which pixel reaches the palette?

Suppose three drawings overlap at one point. Sprite 0 is a dark pier piling, sprite 1 is the boat and the background is a wall of stone. The piling has SPBG clear. The boat has SPBG set.

First the VDC chooses the lowest numbered sprite with a nonzero color at this point. Only that winner meets the background. If the background has color zero the sprite shows. Otherwise a set SPBG shows the sprite and a clear SPBG shows the background.

| Piling | Boat | Wall | Pixel sent |
|---|---|---|---|
| Opaque | Opaque | Opaque | Wall |
| Transparent | Opaque | Opaque | Boat |
| Opaque | Opaque | Transparent | Piling |
| Transparent | Transparent | Opaque | Wall |

In the first case the piling wins over the boat, then loses to the wall. The VDC has already discarded the boat. A program can use a low-numbered sprite this way to hide part of another drawing behind a wall.

## A collision has a horizontal position

The VDC can report contact between **sprite 0 and any other sprite on the same controller**. Both must supply an opaque pixel at the same point inside the picture. A transparent corner, a clipped pixel or a cell dropped by overflow cannot make contact. Background priority has no bearing on the comparison. Even the first case in the preceding table counts.

With sprites shown and collision reporting enabled by CC in CR, the first contact at column `x` sets the collision flag at `P(L + 31 + x)`. For 256 pixels this is clock `264 + 4x`. A contact at column 90 occurs at clock 624. Shift it three pixels to the right and it comes twelve master clocks later, four fast CPU cycles. This signal can tell a program when the VDC reached part of the picture.

Showing the sprites, enabling overflow and enabling collision have different deadlines. The VDC samples SB for the whole row at `K(L − 1)`. OC can change through `K(L + 9)`. The latest fast CPU write enabling a particular contact ends at `P(L + 31 + x) + ceil(D/2) − 2`, where `ceil` rounds up. For the contact at column 90 these three deadlines are 132, 174 and 624 respectively.

Reading status clears the collision flag. A later contact with a different sprite on the same row can set it again. A fast read that found the flag set also suppresses contacts through the end of that read. A read that found it clear leaves a new contact pending. The flag therefore records an occurrence, with no count or identity of the other sprite. A game that needs to know which boat hit the pier must still check its own positions.

---

[← Drawing and scrolling the background](07-background.md) · [Guide contents](README.md) · [Sharing video memory and timing an interrupt →](09-video-timing.md)
