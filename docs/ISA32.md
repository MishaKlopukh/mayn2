# MAYN32 Instruction Specification

## 32-bit Core Registers (mapped to memory address)

- 0x00 IP - instruction pointer
- 0x01 RP - return pointer
- 0x02 SP - general purpose / stack pointer
- 0x03 FP - general purpose / frame pointer
- 0x04 RA - general purpose
- 0x05 RB - general purpose
- 0x06 RC - general purpose / condition
- 0x07 SW - switch (RC != 0 ? RA : RB)

## Instruction Format (big endian)

64-bit double-word:
```
┌──────┬─────┬─────┬─────┬────────┐┌────────┐
│ SWI  │ DRS │ SRS │ LIT │ DST    ││ SRC    │
│ 1b'0 │ 3b  │ 3b  │ 1b  │  24b   ││  32b   │
└──────┴─────┴─────┴─────┴────────┘└────────┘
```

32-bit single-word:
```
┌──────┬─────┬─────┬─────┬────────┬────────┐
│ SWI  │ DRS │ SRS │ LIT │ DST    │ SRC    │
│ 1b'1 │ 3b  │ 3b  │ 1b  │  12b   │  12b   │
└──────┴─────┴─────┴─────┴────────┴────────┘
```
## Semantics

- SWI: Single Word Instruction
- DRS: Destination Register Select
- SRS: Source Register Select
- LIT: Literal Source Mode
- DST: Destination
- SRC: Source

Pseudocode:
```
IP = MEM{0}
RP = MEM{1}
SW = {
    MEM{6} == 0 ?? {
        MEM{5}
    } : {
        MEM{4}
    }
}

sign_extend(value[X]) [32] => { value{0}*[32-X], value[X] }

resolve_rs(xrs[3]) [32] => {
    xrs == b'000 ?? {
        b'0*[32]
    } : {
        <- MEM{~xrs[3]}
    }
}

while IP != 0 {

    { SWI[1], DRS[3], SRS[3], LIT[1], DST[12], SRC[12] } <- MEM{IP}

    SWI == 1 ?? {
        DST[32] := DRS == 0
            ? zero_extend(DST[12])
            : sign_extend(DST[12])
        SRC[32] := SRS == 0 && LIT == 1
            ? zero_extend(SRC[12])
            : sign_extend(SRC[12])
    } : {
        DST[32] := sign_extend({DST[12], SRC[12]}[24])
        IP[32] <- IP[32] + 1
        SRC[32] <- MEM{IP}
    }

    IP[32] <- IP[32] + 1

    SRC[32] := SRC[32] + resolve_rs(SRS[3])

    LIT == 0 ?? {
        VAL[32] := SRC[32]
    } : {
        VAL[32] <- MEM{SRC[32]}
    }

    DST[32] := DST[32] + resolve_rs(DRS[3])

    DST[32] == 0 ?? {
        RP[32] <- IP[32]
    }

    VAL[32] -> MEM{DST[32]}

} loop
```

## Assembly Syntax

Same as MAYN64 (`docs/ISA.md`), except:
- `<NUMBER>` parsed as 32-bit signed/unsigned cell (`int[32]`)
- `->` / `<-` emit 32-bit single-word (`SWI = 1`, `DST:12`, `SRC:12`)
- `=>` / `<=` emit 64-bit double-word (`SWI = 0`, `DST:24`, `SRC:32`)

For an SWI, unbased absolute memory addresses use the complete unsigned 12-bit range `0x000..0xFFF`. Base-relative offsets and immediate values—including direct control-flow targets—remain signed (`-2048..2047`). Distant targets use IP-relative SWIs when reachable or DWIs.
