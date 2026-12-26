# 3. Programming the HuC6280

The boat in the harbor moves three pixels to the right on the map. In one frame its horizontal position is 254. In the next it is 257. A byte holds the first number easily. How does the machine remember the other 256 pixels when the byte rolls over to 1?

The HuC6280 keeps track of the rollover in a single bit until it gets to the next byte. To see how, put the position in two consecutive bytes of work RAM, with the low byte first. The following program adds three to the pair. Assume the usual mapping of work RAM at `$2000` and binary arithmetic.

```asm
    CLC
    LDA $40
    ADC #$03
    STA $40
    LDA $41
    ADC #$00
    STA $41
```

Each line names an operation. The short name on the left is its **mnemonic**. The expression on the right, if present, tells the processor what to work on. In this chapter `#$03` means the number three, and `$40` names a byte in the short addressing range at `$2040`. The number sign matters.

`LDA` loads the **accumulator**, a byte of storage inside the processor. `ADC` adds a value and a bit called the **carry**. `STA` stores the accumulator. The first line clears the carry to start a fresh sum. From then on the two additions are linked.

| After | Accumulator | Carry | RAM at `$2041` and `$2040`, high byte first |
|---|---|---:|---|
| `CLC` | Previous value | 0 | `00 FE` |
| `LDA $40` | `$FE` | 0 | `00 FE` |
| `ADC #$03` | `$01` | 1 | `00 FE` |
| `STA $40` | `$01` | 1 | `00 01` |
| `LDA $41` | `$00` | 1 | `00 01` |
| `ADC #$00` | `$01` | 0 | `00 01` |
| `STA $41` | `$01` | 0 | `01 01` |

The addition of zero did real work. It took in the carry from `$FE + $03`, which survived both a store and a load. The final position is `$0101`. There was also a brief interval in which the position in RAM was `$0001`. A routine that interrupts the program to put objects on the screen could see that intermediate value. We will return to that problem in [Chapter 5](05-interrupts.md).

## The working registers

A **register** is a small storage location inside the processor that an instruction can use directly. The HuC6280 belongs to the 6502 family. It retains the working registers of the 65C02 and adds instructions for such jobs as changing the memory map and moving whole blocks of data.

| Register | Bits | Use |
|---|---:|---|
| A | 8 | Accumulator for data, arithmetic and logic |
| X, Y | 8 each | Indexes for selecting entries in memory, also useful as counters |
| S | 8 | Stack pointer, the position for the next push |
| P | 8 | Processor status, a collection of individual bits called flags |
| PC | 16 | Program counter, the logical address from which to fetch the next instruction byte |

The eight memory page registers (MPRs) described in Chapter 2 translate the addresses these instructions form. The processor also remembers its speed. Neither the speed nor the map is part of P.

The operation and its way of finding data are encoded together in one byte, the **opcode**. Extra bytes give the value, address or displacement the opcode requires. An assembler translates mnemonic instructions into those bytes. For example, the middle of the program looks like this in memory.

```text
logical address     $E100     $E101     $E102     $E103     $E104     $E105
byte                  A5        40        69        03        85        40
                     └── LDA $40 ──┘     └── ADC #$03 ─┘     └── STA $40 ──┘
```

*Figure 3.1. Three instructions occupying six consecutive bytes. PC advances over each opcode and its operand. The read and write at `$2040` use a separate address.*

With PC at `$E100`, the CPU fetches `$A5`, fetches `$40`, and reads the byte at `$2040` into A. PC now points to `$E102`. The `$69` there asks for an immediate addition, so the byte at `$E103` already supplies the value. PC advances to `$E104`. [Appendix A](appendix-opcodes.md) gives the length and timing of each encoding.

## Finding a byte

The address that finally selects a byte of data is its **effective address**. Sometimes the address is in the instruction. Sometimes the CPU must add an index, read an address from memory, or do both.

### Short and full addresses

A one-byte address selects one of 256 bytes at `$2000–$20FF`. This is the **zero page**, also called the direct page. The name comes from the 6502. On the HuC6280 the implicit high byte is `$20`. The next 256 bytes, at `$2100–$21FF`, hold the stack. Both ranges depend on MPR1.

A full **absolute** address takes two operand bytes. Like our position in RAM, it has the low byte first. This order is called **little endian**. Here are three ways to load A.

| Bytes in the program | Instruction | What A receives |
|---|---|---|
| `A9 40` | `LDA #$40` | The constant `$40` |
| `A5 40` | `LDA $40` | The byte at `$2040` |
| `AD 40 00` | `LDA $0040` | The byte at `$0040` |

The number of digits distinguishes the two address sizes in our examples. Assemblers have their own ways to force a particular encoding. Check the first byte if the choice matters. For example, with the hardware page in MPR0, `AD 00 00` reads a video status register and `A5 00` reads work RAM.

### Indexing

Imagine a row of 32 object positions. With their low bytes starting at `$2040` and their high bytes at `$2060`, X can select the same object in both arrays. For X = 5, `LDA $40,X` reads `$2045` and `LDA $60,X` reads `$2065`. The index counts bytes. There is no automatic scaling for larger entries.

The address size determines where a carry goes.

| Instruction | Index | Calculation | Data address |
|---|---|---|---|
| `LDA $FE,X` | X = 3 | Keep the low eight bits of `$FE` + 3, then supply `$20` as the high byte | `$2001` |
| `LDA $20FE,X` | X = 3 | Add 3 to the full `$20FE` | `$2101` |
| `LDA $5FFF,Y` | Y = 1 | Add 1 before selecting the MPR | `$6000` |
| `LDA $FFFF,X` | X = 1 | Keep the low 16 bits | `$0000` |

These address calculations leave the arithmetic carry flag alone. In the third example the CPU reads through MPR3. There is no intermediate data read through MPR2.

### Indirection

A pair of bytes holding the address of some other data is a **pointer**. The CPU can read the pointer, then use its contents as the address for another read or write. Parentheses mark this extra lookup. Some assemblers use square brackets.

Suppose `$20FF` contains `$FE` and `$2000` contains `$5F`. A pointer starting at the last byte of the zero page gets its high byte from the first byte of that same page. Its value is `$5FFE`.

![A pointer straddles the ends of the zero page. Adding three to the pointer value selects the byte at $6001 through MPR3.](figures/cpu-indirect.svg)

*Figure 3.2. The two address calculations in `LDA ($FF),Y` have different widths. The second pointer byte wraps within 256 bytes. The data address can cross an entire 8 KiB mapping boundary.*

| Form | Order of operations | Example |
|---|---|---|
| `LDA ($FF)` | Read a pointer, then the data | Reads `$5FFE` |
| `LDA ($FC,X)` | Add X to the short operand, then read a pointer and its data | With X = 3 the pointer starts at `$20FF` and the data is at `$5FFE` |
| `LDA ($FF),Y` | Read a pointer, then add Y to its value and read the data | With Y = 3 the data is at `$6001` |

The form with X inside the parentheses selects a pointer from a table. Advance X by two to select its neighbor. The form with Y outside the parentheses lets a program walk along the selected string or row of pixels a byte at a time.

`JMP ($40FF)` also uses a pointer. Here the instruction gives the full pointer address, so the high byte comes from `$4100`. In `JMP ($4000,X)` the CPU adds X to the full address before looking up the destination. A table of two-byte routine addresses thus accepts X values 0, 2, 4 and so on.

## Reading the status byte

Some operations produce more information than fits in their destination. A result can be zero, a subtraction can borrow and a signed sum can be too large. The processor keeps these conditions in P, along with controls for subsequent instructions.

| Bit | Name | Meaning when set |
|---:|---|---|
| 7 | N, negative | For an ordinary data result, bit 7 is one |
| 6 | V, overflow | A binary signed addition or subtraction went outside the signed byte range |
| 5 | T, transfer | Redirect the very next instruction to a zero-page byte if it is `ADC`, `AND`, `EOR` or `ORA` |
| 4 | B, break | Marks a status byte saved by `PHP` or `BRK` on the stack |
| 3 | D, decimal | Selects decimal correction for addition and subtraction |
| 2 | I, interrupt disable | Blocks maskable interrupts |
| 1 | Z, zero | The result was zero, or a bit operation met its zero condition |
| 0 | C, carry | A carry came out of addition, a subtraction needed no borrow, or a shift moved out a one |

Bit 4 identifies how a saved copy of P was made. There is no branch on a live B flag. T normally lasts for one instruction. `SET` sets it, and `PLP` and `RTI` can restore it from the stack. The other instructions consume or discard it. Statements below about preserving flags allow for this automatic handling of T.

### Moving values and counting

A load sets N and Z from the byte it brings in. A store leaves them alone. A program can therefore branch on a value after storing it.

| Instructions | Effect | Flags written |
|---|---|---|
| `LDA`, `LDX`, `LDY` | Load A, X or Y | N, Z |
| `STA`, `STX`, `STY`, `STZ` | Write A, X, Y or zero | None |
| `TAX`, `TAY`, `TXA`, `TYA` | Copy the first named register to the second | N, Z |
| `TSX`, `TXS` | Copy S to X, or X to S | N and Z for `TSX` only |
| `SAX`, `SAY`, `SXY` | Exchange the named pair | None |
| `CLA`, `CLX`, `CLY` | Put zero in the named register | None |
| `INC`, `DEC` | Add or subtract one in A or memory | N, Z |
| `INX`, `INY`, `DEX`, `DEY` | Add or subtract one in an index register | N, Z |

For example, `LDA #$FF` followed by `CLA` leaves A = 0, N = 1 and Z = 0. Use `LDA #$00` when the flags should describe the new zero. Likewise, `INX` takes `$FF` to `$00` and sets Z while preserving C. That makes X a useful loop counter in the middle of a long addition.

## Arithmetic in one byte

The bit pattern `$FE` can mean 254 or −2. In **two's complement** the top bit has weight −128 and the other seven bits keep their usual positive weights. The signed range is −128 through +127. The same adder serves both interpretations. The choice of flag determines which range we are checking.

With D clear and an operand M, the CPU keeps the low byte of these expressions.

```text
ADC     A + M + C
SBC     A − M − (1 − C)
```

Start an addition with `CLC` and a subtraction with `SEC`. A subtraction adds the complemented operand and C. If C comes out set, the subtraction needed no borrow. Pass C on to the next byte exactly as for addition.

| Operation | Byte result | C | V | N | Z |
|---|---|---:|---:|---:|---:|
| `$7F` + `$01`, carry in 0 | `$80` | 0 | 1 | 1 | 0 |
| `$FF` + `$01`, carry in 0 | `$00` | 1 | 0 | 0 | 1 |
| `$80` − `$01`, carry in 1 | `$7F` | 1 | 1 | 0 | 0 |
| `$00` − `$01`, carry in 1 | `$FF` | 0 | 0 | 1 | 0 |

In the first row, 128 fits as an unsigned byte. For signed numbers the result has gone from +127 to a bit pattern that reads as −128. That change sets V. Addition sets V if the inputs have the same sign and the result has the opposite sign. Subtraction sets V if the inputs have opposite signs and the result has a different sign from the first input. `CLV` clears V.

A two-byte subtraction of `$0001` from `$0100` illustrates the borrow. With C initially set, the low byte gives `$FF` and clears C. The high byte computes `$01 − $00 − 1`, giving `$00` and setting C. The full answer is `$00FF`. Z is now set because the **last byte** was zero. To check the entire result, load one byte and combine it with the other using `ORA`.

### Comparing two numbers

`CMP`, `CPX` and `CPY` calculate a binary difference between A, X or Y and the operand. They ignore the incoming carry, keep the register intact and update N, Z and C. Equal numbers give Z = 1. For unsigned numbers C = 1 means greater than or equal, so C = 0 means less than.

For signed values, comparing `$80` with `$01` produces `$7F` and clears N even though −128 is smaller than +1. A compare leaves V alone. One solution is a binary `SEC`, `SBC` sequence when A is expendable. The mathematical difference is negative when N and V differ. Another solution is to flip bit 7 in both values before an unsigned comparison. That moves the order −128 through +127 into the range 0 through 255.

### Counting decimal digits

A score display can store two decimal digits in each byte. This is **packed binary-coded decimal** (BCD). The four bits in each half of a byte encode one digit from 0 to 9. Thus `$58` represents fifty-eight.

`SED` selects decimal arithmetic. With `$58` in A, `$46` as the operand and C set, the units give 8 + 6 + 1 = 15. Keep 5 and carry one ten. The tens give 5 + 4 + 1 = 10. Keep 0 and carry one hundred. The CPU returns `$05` and C = 1. At the bit level, adding six to a four-bit sum above nine skips the six unused digit codes and produces the carry into the next digit.

Decimal `SBC` uses the same convention for borrowing as binary subtraction. With C set, `$10` minus `$20` produces `$90` with C clear. N and Z describe the corrected byte. V retains its previous value. Use valid digits in both operands. `INC`, `DEC` and the comparisons continue to operate in binary. `CLD` returns the adder to binary mode.

## Working with individual bits

A **mask** is a value whose ones pick out particular bit positions. With A = `$A5`, the mask `$0F` selects the bottom four bits. `AND #$0F` leaves `$05`, `ORA #$0F` gives `$AF` and `EOR #$0F` gives `$AA` when each starts from the same `$A5`. The three operations keep, set or toggle the selected bits respectively. They set N and Z from the result.

To inspect bits without losing A, use one of the following instructions. Let M be the original byte read, and K the immediate mask.

| Instruction | Byte written to memory | Z is set when |
|---|---|---|
| `BIT` | None | No bit is set in both A and M |
| `TST #K,address` | None | No bit is set in both K and M |
| `TSB` | M OR A | The new byte is zero |
| `TRB` | M AND the complement of A | The new byte is zero |

All four copy bits 7 and 6 of the original operand M into N and V. For `BIT #$40` the operand itself is `$40`. For `TST #$3F,$40` with `$C0` at `$2040`, N, V and Z all become one. The two high bits are set, and all six selected bits are clear. With `$C0` in A, `TRB $40` would leave the same three flags set. This time Z describes the zero written to `$2040`, while N and V still describe the original `$C0`.

`SMB3 $40` sets bit 3 in `$2040` and `RMB3 $40` clears it. Each bit number from 0 through 7 has its own opcode. The CPU reads the byte, changes the bit and writes the byte back. The arithmetic flags survive. `BBS3` and `BBR3` branch on the bit being set or clear without writing the byte or changing those flags.

### Shifts and rotates

Moving a bit out of a byte places it in C. A shift fills the vacancy with zero. A rotate takes the old C into that vacancy.

```text
ASL     C  ←  [7 6 5 4 3 2 1 0]  ←  0
ROL     C  ←  [7 6 5 4 3 2 1 0]  ←  old C

LSR     0  →  [7 6 5 4 3 2 1 0]  →  C
ROR old C  →  [7 6 5 4 3 2 1 0]  →  C
```

*Figure 3.3. The processor shifts A or a byte in memory. All four instructions update N and Z from the new byte.*

To double the original `$00FE` position, use `ASL $40` and `ROL $41`. The first instruction leaves `$FC` and sends a one into C. The second inserts it at the bottom of the high byte, giving `$01FC`. To halve an unsigned word, start at the high end with `LSR $41`, then use `ROR $40`. C now holds the remainder.

### A second place for the accumulator

Suppose A holds a color and the program needs to set a bit in an object's attributes without disturbing the color. With X = `$40`, A = `$80` and `$41` stored at `$2040`, execute the following sequence.

```asm
    SET
    ORA #$06
    ORA #$01
```

`SET` raises T. The first `ORA` takes its left operand from `$2040`, combines it with `$06` and writes `$47` to `$2040`. N and Z describe `$47`. A still holds `$80`. The second `ORA` acts on A and gives `$81`.

The four operations that use T are `ADC`, `AND`, `EOR` and `ORA`. The normal operand still comes from the addressing mode of the instruction. In `SET` followed by `ADC $3000,X`, X selects both the zero-page destination and the index into the array at `$3000`. `SBC` uses A. Even `NOP`, an instruction that normally just takes up time, clears T when placed between `SET` and an addition.

## Choosing the next instruction

A conditional **branch** examines a flag and either continues in sequence or adds a signed byte to PC. The starting point for the addition is the address just past the complete branch instruction. A displacement can reach from 128 bytes back to 127 bytes ahead of that point.

| Flag | Branch if clear | Branch if set |
|---|---|---|
| C | `BCC` | `BCS` |
| Z | `BNE` | `BEQ` |
| N | `BPL` | `BMI` |
| V | `BVC` | `BVS` |

`BRA` always branches. For `BBR` and `BBS` the zero-page address precedes the displacement, so the base is three bytes past the opcode. An absolute `JMP` can reach any logical address.

```text
$E200    A2 04       LDX #$04
$E202    CA          DEX
$E203    D0 FD       BNE $E202
$E205    EA          NOP
```

The displacement `$FD` means −3. At the branch, `$E205` minus three gives `$E202`. X goes through 3, 2, 1 and 0, so the branch is taken three times. Starting X at zero would run the loop 256 times. The first decrement would wrap to `$FF`.

## The stack and a return address

A subroutine needs a way to get back to its caller, even if it calls another subroutine. The **stack** does this by giving back the most recently saved byte first. With S = `$FF` a push writes `$21FF` and decreases S to `$FE`. A pull increases S first, then reads `$21FF`. Both operations wrap within the stack page. There is no warning before an overfull stack overwrites older entries.

`PHA`, `PHX`, `PHY` and `PHP` push A, X, Y and a copy of P respectively. `PLA`, `PLX` and `PLY` pull a value and set N and Z. `PLP` restores the status flags from the byte, ignoring B. A routine that saves A and then X must recover X before A.

Take `JSR $E800` at `$E300` with S = `$FF`. The three bytes of the call end at `$E302`. `JSR` pushes that address, high byte first, and loads `$E800` into PC. Suppose the routine now executes `PHA`.

| Address | Contents | Saved by |
|---|---|---|
| `$21FF` | `$E3` | `JSR`, high byte |
| `$21FE` | `$02` | `JSR`, low byte |
| `$21FD` | Old A | `PHA` |
| `$21FC` | Free for the next push | S is now `$FC` |

After `PLA`, `RTS` pulls the low and high bytes of `$E302`, adds one and resumes at `$E303`. The two-byte relative call `BSR` saves the address of its displacement byte and uses the same `RTS`. An interrupt saves a different kind of return address and an additional status byte. Its matching return is `RTI`.

The program at the beginning of the chapter takes 22 CPU cycles in binary mode with the short addresses shown. To find out how much of a scanline it occupies, we still need the speed and the kind of memory each access reaches. Those questions lead to [the timing of an instruction](04-execution.md).

---

[← Clocks, addresses and the first read](02-memory.md) · [Guide contents](README.md) · [When a byte moves →](04-execution.md)
