# A. HuC6280 opcode reference

Read the first byte as two hexadecimal digits. The first selects a table, the second a row. For example, `B1 FF` decodes as `LDA ($FF),Y`. It occupies two bytes, takes seven CPU cycles with ordinary memory and sets N and Z from the byte loaded. For the meaning of the instructions see [Chapter 3](03-processor.md). For the cycle in which the data moves see [Chapter 4](04-execution.md).

## Reading an operand

| Notation | Bytes after the opcode | Meaning |
|---|---:|---|
| Blank or `A` | 0 | Implied operation or accumulator |
| `#k` | 1 | Immediate value, including the MPR selection mask in `TAM` and `TMA` |
| `zp` | 1 | Zero-page offset from `$2000`. Indexing wraps within the zero page |
| `abs` | 2 | Absolute logical address, low byte first. Indexing wraps at 16 bits |
| `(zp)`, `(zp,X)`, `(zp),Y` | 1 | Pointer in the zero page. Add X before the lookup or Y after it |
| `(abs)`, `(abs,X)` | 2 | Full pointer address for a jump. Add X before the lookup if present |
| `rel` | 1 | Signed displacement from the end of the instruction |
| `zp,rel` | 2 | Zero-page offset followed by a displacement |
| `#k,zp`, `#k,abs` | 2 or 3 | Mask followed by address. The indexed forms add X to the address |
| `src,dst,len` | 6 | Source, destination and length, each low byte first. A zero length means 65,536 bytes |
| `pad` | 1 | Byte skipped on return from `BRK` |

`INC A` and `DEC A` also appear as `INA` and `DEA`. In `RMB`, `SMB`, `BBR` and `BBS`, the bit number forms part of the opcode. Use `$EA` for `NOP`. Entries marked reserved have no assigned mnemonic. Their one-byte, two-cycle counts describe the usual empty operation. Avoid relying on these encodings in a program.

## Reading the counts and flags

**Bytes** includes the opcode. **Cycles** counts CPU cycles. A pair such as 2 / 4 gives the fall-through and taken costs of a conditional branch, in that order. Crossing a 256-byte boundary adds no cycle. For a transfer, n is the actual number of bytes moved.

- Add one cycle for decimal `ADC` or `SBC`. V retains its previous value in decimal mode.
- Add three cycles to `ADC`, `AND`, `EOR` or `ORA` when T redirects the operation. Count the two cycles of `SET` separately.
- Add one cycle per data read or write in offsets `$0000–$07FF` of bank `$FF`, including both accesses of a read-modify-write operation. The five cycles printed for `ST0`, `ST1` and `ST2` **already include** their video access. Add any further wait for video RAM.
- Each cycle takes three master clocks at high speed or twelve at low speed. The third cycle of `CSH` or `CSL` uses the selected speed.

**Flags** lists the status bits the instruction writes. A dash means it leaves them alone, subject to the one-instruction lifetime of T. `P` means restore N, V, T, D, I, Z and C. B identifies the kind of status byte pushed. `BRK` saves P with B set, then enters the handler with I set and D and T clear. For `BIT`, `TST`, `TRB` and `TSB`, N and V come from the original operand. Z describes the masked bits for the first two and the byte written for the last two.

## `$00–$0F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$00` | `BRK pad` | 2 | 8 | DI |
| `$01` | `ORA (zp,X)` | 2 | 7 | NZ |
| `$02` | `SXY` | 1 | 3 | — |
| `$03` | `ST0 #k` | 2 | 5 | — |
| `$04` | `TSB zp` | 2 | 6 | NVZ |
| `$05` | `ORA zp` | 2 | 4 | NZ |
| `$06` | `ASL zp` | 2 | 6 | NZC |
| `$07` | `RMB0 zp` | 2 | 7 | — |
| `$08` | `PHP` | 1 | 3 | — |
| `$09` | `ORA #k` | 2 | 2 | NZ |
| `$0A` | `ASL A` | 1 | 2 | NZC |
| `$0B` | Reserved | 1 | 2 | — |
| `$0C` | `TSB abs` | 3 | 7 | NVZ |
| `$0D` | `ORA abs` | 3 | 5 | NZ |
| `$0E` | `ASL abs` | 3 | 7 | NZC |
| `$0F` | `BBR0 zp,rel` | 3 | 6 / 8 | — |

## `$10–$1F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$10` | `BPL rel` | 2 | 2 / 4 | — |
| `$11` | `ORA (zp),Y` | 2 | 7 | NZ |
| `$12` | `ORA (zp)` | 2 | 7 | NZ |
| `$13` | `ST1 #k` | 2 | 5 | — |
| `$14` | `TRB zp` | 2 | 6 | NVZ |
| `$15` | `ORA zp,X` | 2 | 4 | NZ |
| `$16` | `ASL zp,X` | 2 | 6 | NZC |
| `$17` | `RMB1 zp` | 2 | 7 | — |
| `$18` | `CLC` | 1 | 2 | C |
| `$19` | `ORA abs,Y` | 3 | 5 | NZ |
| `$1A` | `INC A` | 1 | 2 | NZ |
| `$1B` | Reserved | 1 | 2 | — |
| `$1C` | `TRB abs` | 3 | 7 | NVZ |
| `$1D` | `ORA abs,X` | 3 | 5 | NZ |
| `$1E` | `ASL abs,X` | 3 | 7 | NZC |
| `$1F` | `BBR1 zp,rel` | 3 | 6 / 8 | — |

## `$20–$2F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$20` | `JSR abs` | 3 | 7 | — |
| `$21` | `AND (zp,X)` | 2 | 7 | NZ |
| `$22` | `SAX` | 1 | 3 | — |
| `$23` | `ST2 #k` | 2 | 5 | — |
| `$24` | `BIT zp` | 2 | 4 | NVZ |
| `$25` | `AND zp` | 2 | 4 | NZ |
| `$26` | `ROL zp` | 2 | 6 | NZC |
| `$27` | `RMB2 zp` | 2 | 7 | — |
| `$28` | `PLP` | 1 | 4 | P |
| `$29` | `AND #k` | 2 | 2 | NZ |
| `$2A` | `ROL A` | 1 | 2 | NZC |
| `$2B` | Reserved | 1 | 2 | — |
| `$2C` | `BIT abs` | 3 | 5 | NVZ |
| `$2D` | `AND abs` | 3 | 5 | NZ |
| `$2E` | `ROL abs` | 3 | 7 | NZC |
| `$2F` | `BBR2 zp,rel` | 3 | 6 / 8 | — |

## `$30–$3F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$30` | `BMI rel` | 2 | 2 / 4 | — |
| `$31` | `AND (zp),Y` | 2 | 7 | NZ |
| `$32` | `AND (zp)` | 2 | 7 | NZ |
| `$33` | Reserved | 1 | 2 | — |
| `$34` | `BIT zp,X` | 2 | 4 | NVZ |
| `$35` | `AND zp,X` | 2 | 4 | NZ |
| `$36` | `ROL zp,X` | 2 | 6 | NZC |
| `$37` | `RMB3 zp` | 2 | 7 | — |
| `$38` | `SEC` | 1 | 2 | C |
| `$39` | `AND abs,Y` | 3 | 5 | NZ |
| `$3A` | `DEC A` | 1 | 2 | NZ |
| `$3B` | Reserved | 1 | 2 | — |
| `$3C` | `BIT abs,X` | 3 | 5 | NVZ |
| `$3D` | `AND abs,X` | 3 | 5 | NZ |
| `$3E` | `ROL abs,X` | 3 | 7 | NZC |
| `$3F` | `BBR3 zp,rel` | 3 | 6 / 8 | — |

## `$40–$4F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$40` | `RTI` | 1 | 7 | P |
| `$41` | `EOR (zp,X)` | 2 | 7 | NZ |
| `$42` | `SAY` | 1 | 3 | — |
| `$43` | `TMA #k` | 2 | 4 | — |
| `$44` | `BSR rel` | 2 | 8 | — |
| `$45` | `EOR zp` | 2 | 4 | NZ |
| `$46` | `LSR zp` | 2 | 6 | NZC |
| `$47` | `RMB4 zp` | 2 | 7 | — |
| `$48` | `PHA` | 1 | 3 | — |
| `$49` | `EOR #k` | 2 | 2 | NZ |
| `$4A` | `LSR A` | 1 | 2 | NZC |
| `$4B` | Reserved | 1 | 2 | — |
| `$4C` | `JMP abs` | 3 | 4 | — |
| `$4D` | `EOR abs` | 3 | 5 | NZ |
| `$4E` | `LSR abs` | 3 | 7 | NZC |
| `$4F` | `BBR4 zp,rel` | 3 | 6 / 8 | — |

## `$50–$5F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$50` | `BVC rel` | 2 | 2 / 4 | — |
| `$51` | `EOR (zp),Y` | 2 | 7 | NZ |
| `$52` | `EOR (zp)` | 2 | 7 | NZ |
| `$53` | `TAM #k` | 2 | 5 | — |
| `$54` | `CSL` | 1 | 3 | — |
| `$55` | `EOR zp,X` | 2 | 4 | NZ |
| `$56` | `LSR zp,X` | 2 | 6 | NZC |
| `$57` | `RMB5 zp` | 2 | 7 | — |
| `$58` | `CLI` | 1 | 2 | I |
| `$59` | `EOR abs,Y` | 3 | 5 | NZ |
| `$5A` | `PHY` | 1 | 3 | — |
| `$5B` | Reserved | 1 | 2 | — |
| `$5C` | Reserved | 1 | 2 | — |
| `$5D` | `EOR abs,X` | 3 | 5 | NZ |
| `$5E` | `LSR abs,X` | 3 | 7 | NZC |
| `$5F` | `BBR5 zp,rel` | 3 | 6 / 8 | — |

## `$60–$6F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$60` | `RTS` | 1 | 7 | — |
| `$61` | `ADC (zp,X)` | 2 | 7 | NVZC |
| `$62` | `CLA` | 1 | 2 | — |
| `$63` | Reserved | 1 | 2 | — |
| `$64` | `STZ zp` | 2 | 4 | — |
| `$65` | `ADC zp` | 2 | 4 | NVZC |
| `$66` | `ROR zp` | 2 | 6 | NZC |
| `$67` | `RMB6 zp` | 2 | 7 | — |
| `$68` | `PLA` | 1 | 4 | NZ |
| `$69` | `ADC #k` | 2 | 2 | NVZC |
| `$6A` | `ROR A` | 1 | 2 | NZC |
| `$6B` | Reserved | 1 | 2 | — |
| `$6C` | `JMP (abs)` | 3 | 7 | — |
| `$6D` | `ADC abs` | 3 | 5 | NVZC |
| `$6E` | `ROR abs` | 3 | 7 | NZC |
| `$6F` | `BBR6 zp,rel` | 3 | 6 / 8 | — |

## `$70–$7F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$70` | `BVS rel` | 2 | 2 / 4 | — |
| `$71` | `ADC (zp),Y` | 2 | 7 | NVZC |
| `$72` | `ADC (zp)` | 2 | 7 | NVZC |
| `$73` | `TII src,dst,len` | 7 | 17 + 6n | — |
| `$74` | `STZ zp,X` | 2 | 4 | — |
| `$75` | `ADC zp,X` | 2 | 4 | NVZC |
| `$76` | `ROR zp,X` | 2 | 6 | NZC |
| `$77` | `RMB7 zp` | 2 | 7 | — |
| `$78` | `SEI` | 1 | 2 | I |
| `$79` | `ADC abs,Y` | 3 | 5 | NVZC |
| `$7A` | `PLY` | 1 | 4 | NZ |
| `$7B` | Reserved | 1 | 2 | — |
| `$7C` | `JMP (abs,X)` | 3 | 7 | — |
| `$7D` | `ADC abs,X` | 3 | 5 | NVZC |
| `$7E` | `ROR abs,X` | 3 | 7 | NZC |
| `$7F` | `BBR7 zp,rel` | 3 | 6 / 8 | — |

## `$80–$8F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$80` | `BRA rel` | 2 | 4 | — |
| `$81` | `STA (zp,X)` | 2 | 7 | — |
| `$82` | `CLX` | 1 | 2 | — |
| `$83` | `TST #k,zp` | 3 | 7 | NVZ |
| `$84` | `STY zp` | 2 | 4 | — |
| `$85` | `STA zp` | 2 | 4 | — |
| `$86` | `STX zp` | 2 | 4 | — |
| `$87` | `SMB0 zp` | 2 | 7 | — |
| `$88` | `DEY` | 1 | 2 | NZ |
| `$89` | `BIT #k` | 2 | 2 | NVZ |
| `$8A` | `TXA` | 1 | 2 | NZ |
| `$8B` | Reserved | 1 | 2 | — |
| `$8C` | `STY abs` | 3 | 5 | — |
| `$8D` | `STA abs` | 3 | 5 | — |
| `$8E` | `STX abs` | 3 | 5 | — |
| `$8F` | `BBS0 zp,rel` | 3 | 6 / 8 | — |

## `$90–$9F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$90` | `BCC rel` | 2 | 2 / 4 | — |
| `$91` | `STA (zp),Y` | 2 | 7 | — |
| `$92` | `STA (zp)` | 2 | 7 | — |
| `$93` | `TST #k,abs` | 4 | 8 | NVZ |
| `$94` | `STY zp,X` | 2 | 4 | — |
| `$95` | `STA zp,X` | 2 | 4 | — |
| `$96` | `STX zp,Y` | 2 | 4 | — |
| `$97` | `SMB1 zp` | 2 | 7 | — |
| `$98` | `TYA` | 1 | 2 | NZ |
| `$99` | `STA abs,Y` | 3 | 5 | — |
| `$9A` | `TXS` | 1 | 2 | — |
| `$9B` | Reserved | 1 | 2 | — |
| `$9C` | `STZ abs` | 3 | 5 | — |
| `$9D` | `STA abs,X` | 3 | 5 | — |
| `$9E` | `STZ abs,X` | 3 | 5 | — |
| `$9F` | `BBS1 zp,rel` | 3 | 6 / 8 | — |

## `$A0–$AF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$A0` | `LDY #k` | 2 | 2 | NZ |
| `$A1` | `LDA (zp,X)` | 2 | 7 | NZ |
| `$A2` | `LDX #k` | 2 | 2 | NZ |
| `$A3` | `TST #k,zp,X` | 3 | 7 | NVZ |
| `$A4` | `LDY zp` | 2 | 4 | NZ |
| `$A5` | `LDA zp` | 2 | 4 | NZ |
| `$A6` | `LDX zp` | 2 | 4 | NZ |
| `$A7` | `SMB2 zp` | 2 | 7 | — |
| `$A8` | `TAY` | 1 | 2 | NZ |
| `$A9` | `LDA #k` | 2 | 2 | NZ |
| `$AA` | `TAX` | 1 | 2 | NZ |
| `$AB` | Reserved | 1 | 2 | — |
| `$AC` | `LDY abs` | 3 | 5 | NZ |
| `$AD` | `LDA abs` | 3 | 5 | NZ |
| `$AE` | `LDX abs` | 3 | 5 | NZ |
| `$AF` | `BBS2 zp,rel` | 3 | 6 / 8 | — |

## `$B0–$BF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$B0` | `BCS rel` | 2 | 2 / 4 | — |
| `$B1` | `LDA (zp),Y` | 2 | 7 | NZ |
| `$B2` | `LDA (zp)` | 2 | 7 | NZ |
| `$B3` | `TST #k,abs,X` | 4 | 8 | NVZ |
| `$B4` | `LDY zp,X` | 2 | 4 | NZ |
| `$B5` | `LDA zp,X` | 2 | 4 | NZ |
| `$B6` | `LDX zp,Y` | 2 | 4 | NZ |
| `$B7` | `SMB3 zp` | 2 | 7 | — |
| `$B8` | `CLV` | 1 | 2 | V |
| `$B9` | `LDA abs,Y` | 3 | 5 | NZ |
| `$BA` | `TSX` | 1 | 2 | NZ |
| `$BB` | Reserved | 1 | 2 | — |
| `$BC` | `LDY abs,X` | 3 | 5 | NZ |
| `$BD` | `LDA abs,X` | 3 | 5 | NZ |
| `$BE` | `LDX abs,Y` | 3 | 5 | NZ |
| `$BF` | `BBS3 zp,rel` | 3 | 6 / 8 | — |

## `$C0–$CF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$C0` | `CPY #k` | 2 | 2 | NZC |
| `$C1` | `CMP (zp,X)` | 2 | 7 | NZC |
| `$C2` | `CLY` | 1 | 2 | — |
| `$C3` | `TDD src,dst,len` | 7 | 17 + 6n | — |
| `$C4` | `CPY zp` | 2 | 4 | NZC |
| `$C5` | `CMP zp` | 2 | 4 | NZC |
| `$C6` | `DEC zp` | 2 | 6 | NZ |
| `$C7` | `SMB4 zp` | 2 | 7 | — |
| `$C8` | `INY` | 1 | 2 | NZ |
| `$C9` | `CMP #k` | 2 | 2 | NZC |
| `$CA` | `DEX` | 1 | 2 | NZ |
| `$CB` | Reserved | 1 | 2 | — |
| `$CC` | `CPY abs` | 3 | 5 | NZC |
| `$CD` | `CMP abs` | 3 | 5 | NZC |
| `$CE` | `DEC abs` | 3 | 7 | NZ |
| `$CF` | `BBS4 zp,rel` | 3 | 6 / 8 | — |

## `$D0–$DF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$D0` | `BNE rel` | 2 | 2 / 4 | — |
| `$D1` | `CMP (zp),Y` | 2 | 7 | NZC |
| `$D2` | `CMP (zp)` | 2 | 7 | NZC |
| `$D3` | `TIN src,dst,len` | 7 | 17 + 6n | — |
| `$D4` | `CSH` | 1 | 3 | — |
| `$D5` | `CMP zp,X` | 2 | 4 | NZC |
| `$D6` | `DEC zp,X` | 2 | 6 | NZ |
| `$D7` | `SMB5 zp` | 2 | 7 | — |
| `$D8` | `CLD` | 1 | 2 | D |
| `$D9` | `CMP abs,Y` | 3 | 5 | NZC |
| `$DA` | `PHX` | 1 | 3 | — |
| `$DB` | Reserved | 1 | 2 | — |
| `$DC` | Reserved | 1 | 2 | — |
| `$DD` | `CMP abs,X` | 3 | 5 | NZC |
| `$DE` | `DEC abs,X` | 3 | 7 | NZ |
| `$DF` | `BBS5 zp,rel` | 3 | 6 / 8 | — |

## `$E0–$EF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$E0` | `CPX #k` | 2 | 2 | NZC |
| `$E1` | `SBC (zp,X)` | 2 | 7 | NVZC |
| `$E2` | Reserved | 1 | 2 | — |
| `$E3` | `TIA src,dst,len` | 7 | 17 + 6n | — |
| `$E4` | `CPX zp` | 2 | 4 | NZC |
| `$E5` | `SBC zp` | 2 | 4 | NVZC |
| `$E6` | `INC zp` | 2 | 6 | NZ |
| `$E7` | `SMB6 zp` | 2 | 7 | — |
| `$E8` | `INX` | 1 | 2 | NZ |
| `$E9` | `SBC #k` | 2 | 2 | NVZC |
| `$EA` | `NOP` | 1 | 2 | — |
| `$EB` | Reserved | 1 | 2 | — |
| `$EC` | `CPX abs` | 3 | 5 | NZC |
| `$ED` | `SBC abs` | 3 | 5 | NVZC |
| `$EE` | `INC abs` | 3 | 7 | NZ |
| `$EF` | `BBS6 zp,rel` | 3 | 6 / 8 | — |

## `$F0–$FF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$F0` | `BEQ rel` | 2 | 2 / 4 | — |
| `$F1` | `SBC (zp),Y` | 2 | 7 | NVZC |
| `$F2` | `SBC (zp)` | 2 | 7 | NVZC |
| `$F3` | `TAI src,dst,len` | 7 | 17 + 6n | — |
| `$F4` | `SET` | 1 | 2 | T |
| `$F5` | `SBC zp,X` | 2 | 4 | NVZC |
| `$F6` | `INC zp,X` | 2 | 6 | NZ |
| `$F7` | `SMB7 zp` | 2 | 7 | — |
| `$F8` | `SED` | 1 | 2 | D |
| `$F9` | `SBC abs,Y` | 3 | 5 | NVZC |
| `$FA` | `PLX` | 1 | 4 | NZ |
| `$FB` | Reserved | 1 | 2 | — |
| `$FC` | Reserved | 1 | 2 | — |
| `$FD` | `SBC abs,X` | 3 | 5 | NVZC |
| `$FE` | `INC abs,X` | 3 | 7 | NZ |
| `$FF` | `BBS7 zp,rel` | 3 | 6 / 8 | — |

---

[← One press of Right](20-frame.md) · [Guide contents](README.md) · [Register and signal index →](appendix-registers.md)
