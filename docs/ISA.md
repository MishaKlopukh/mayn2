# MAYN Instruction Specification

## 64-bit Core Registers (mapped to memory address)

- 0x00 IP - instruction pointer
- 0x01 RP - return pointer
- 0x02 SP - general purpose / stack pointer
- 0x03 FP - general purpose / frame pointer
- 0x04 RA - general purpose
- 0x05 RB - general purpose
- 0x06 RC - general purpose / condition
- 0x07 SW - switch (RC != 0 ? RA : RB)

## Instruction Format (big endian)

128-bit double-word:
```
┌──────┬─────┬─────┬─────┬────────┐┌────────┐
│ SWI  │ DRS │ SRS │ LIT │ DST    ││ SRC    │
│ 1b'0 │ 3b  │ 3b  │ 1b  │  56b   ││  64b   │
└──────┴─────┴─────┴─────┴────────┘└────────┘
```

64-bit single-word:
```
┌──────┬─────┬─────┬─────┬────────┬────────┐
│ SWI  │ DRS │ SRS │ LIT │ DST    │ SRC    │
│ 1b'1 │ 3b  │ 3b  │ 1b  │  24b   │  32b   │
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

sign_extend(value[X]) [64] => { value{0}*[64-X], value[X] }

resolve_rs(xrs[3]) [64] => {
    xrs == b'000 ?? {
        b'0*[64]
    } : {
        <- MEM{~xrs[3]}
    }
}

while IP != 0 {

    { SWI[1], DRS[3], SRS[3], LIT[1], DST[24], SRC[32] } <- MEM{IP}

    SWI == 1 ?? {
        DST[64] := DRS == 0
            ? zero_extend(DST[24])
            : sign_extend(DST[24])
        SRC[64] := SRS == 0 && LIT == 1
            ? zero_extend(SRC[32])
            : sign_extend(SRC[32])
    } : {
        DST[64] := sign_extend({DST[24], SRC[32]}[56])
        IP[64] <- IP[64] + 1
        SRC[64] <- MEM{IP}
    }

    IP[64] <- IP[64] + 1

    SRC[64] := SRC[64] + resolve_rs(SRS[3])

    LIT == 0 ?? {
        VAL[64] := SRC[64]
    } : {
        VAL[64] <- MEM{SRC[64]}
    }

    DST[64] := DST[64] + resolve_rs(DRS[3])

    DST[64] == 0 ?? {
        RP[64] <- IP[64]
    }

    VAL[64] -> MEM{DST[64]}

} loop
```

For an SWI, unbased absolute destinations use the complete unsigned 24-bit field and unbased indirect sources use the complete unsigned 32-bit field. Base-relative offsets and all immediate values, including control-flow targets, remain signed. DWI extension is unchanged.

## Assembly Syntax

```
#IGNORE-SPACES
#CASE-INSENSITIVE

<HEX> := [0-9A-F]+
<DECIMAL> := [0-9]+
<BINARY> := (0|1)+
<SIGN> := \+ | -
<LITMODE> := \@ | \#
<TERMINATOR> := , | ; | \n

<NUMBER> := <DECIMAL> | ( 0x<HEX> ) | ( b\'<BINARY> )

<REGISTER> := IP | RP | SP | FP | RA | RB | RC | SW

<VALUE> := <REGISTER> | ( <SIGN>? <NUMBER> ) | ( <REGISTER> <SIGN> <NUMBER> )

<INSTRUCTION> := ( <LITMODE>? <VALUE> ( -> | => ) <VALUE> ) | 
                 ( <VALUE> ( <- | <= ) <LITMODE>? <VALUE> )

<STATEMENT> := ( ( <SIGN>? <NUMBER> ) | <INSTRUCTION> ) <TERMINATOR>

PROGRAM :=
    <STATEMENT>*
```

Compilation semantics:

```
type t_cell = bits[64]

type t_value = {
    rel : uint[3],
    val : int[64] 
}

type t_instr = {
    swi : bool[1],
    drs : uint[3],
    srs : uint[3],
    lit : bool[1],
    src : int[64],
    dst : int[64]
}

TO COMPILE(<NUMBER>) -> n: int[64] {

    WHERE <NUMBER> :: (d: <DECIMAL>) {
        n = strtoll(d,,10);
    }

    WHERE <NUMBER> :: 0x(x: <HEX>) {
        n = strtoll(x,,16);
    }

    WHERE <NUMBER> :: b\'(b: <BINARY>) {
        n = strtoll(x,,2);
    }

}

TO COMPILE(<VALUE>) -> v: t_value {

    WHERE <VALUE> :: (r: <REGISTER>) {
        v.rel = 0;
        MATCH(r) {
        'IP':
            v.val = 0;
        'RP':
            v.val = 1;
        'SP':
            v.val = 2;
        'FP':
            v.val = 3;
        'RA':
            v.val = 4;
        'RB':
            v.val = 5;
        'RC':
            v.val = 6;
        'SW':
            v.val = 7;
        }
    }

    WHERE <VALUE> :: (s: <SIGN>?) (n: <NUMBER>) {
        v.rel = 0;
        v.val = COMPILE(n);
        IF(s == '-')
            v.val *= -1;
    }

    WHERE <VALUE> :: (r: <REGISTER>) (s: <SIGN>) (n: <NUMBER>) {
        v.val = COMPILE(n);
        IF(s == '-')
            v.val *= -1;
        MATCH(r) {
        'IP':
            v.rel = 7;
        'RP':
            v.rel = 6;
        'SP':
            v.rel = 5;
        'FP':
            v.rel = 4;
        'RA':
            v.rel = 3;
        'RB':
            v.rel = 2;
        'RC':
            v.rel = 1;
        'SW':
            ABORT('invalid selector');
        }
    }

}

TO COMPILE(<INSTRUCTION>) -> i: t_instr {
    WHERE <INSTRUCTION> :: (l: <LITMODE>?) (s: <VALUE>) (x: -> | =>) (d: <VALUE>) {
        MATCH(x) {
        '->':
            i.swi = 1;
        '=>':
            i.swi = 0;
        }
        MATCH(l) {
        '#':
            i.lit = 1;
        '@':
            i.lit = 0;
        '':
            i.lit = 0;
        }

        sv = COMPILE(s);
        i.srs = sv.rel;
        i.src = sv.val;

        dv = COMPILE(d);
        i.drs = dv.rel;
        i.dst = dv.val;
    }

    WHERE <INSTRUCTION> :: (d: <VALUE>) (x: <- | <=) (l: <LITMODE>?) (s: <VALUE>) {
        MATCH(x) {
        '<-':
            i.swi = 1;
        '<=':
            i.swi = 0;
        }
        MATCH(l) {
        '#':
            i.lit = 1;
        '@':
            i.lit = 0;
        '':
            i.lit = 0;
        }

        sv = COMPILE(s);
        i.srs = sv.rel;
        i.src = sv.val;

        dv = COMPILE(d);
        i.drs = dv.rel;
        i.dst = dv.val;
    }
}

TO COMPILE(<STATEMENT>) -> b: t_cell* {

    WHERE <STATEMENT> :: (x: <INSTRUCTION>) <TERMINATOR> {
        i = COMPILE(x);
        IF(i.swi) {
            b ++= PACK{
                BITS<1>(1),
                BITS<3>(i.drs),
                BITS<3>(i.srs),
                BITS<1>(i.lit), 
                BITS<56>(i.dst)
            };
            b ++= BITS<64>(i.src);
        } ELSE {
            b ++= PACK{
                BITS<1>(0),
                BITS<3>(i.drs),
                BITS<3>(i.srs),
                BITS<1>(i.lit), 
                BITS<24>(i.dst),
                BITS<32>(i.src)
            };
        }
    }

    WHERE <STATEMENT> :: (s: <SIGN>?) (n: <NUMBER>) <TERMINATOR> {
        v = COMPILE(n);
        IF(s == '-')
            v *= -1;
        b ++= v;
    }

}

COMPILE() -> b: t_cell* {
    EACH (s: <STATEMENT>) IN PROGRAM {
        b ++= COMPILE(s)
    }
}
```
