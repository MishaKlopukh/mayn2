\ ============================================================================
\ MAYN-Forth Native-Code Compiler (forth/nc.fth)
\ Compiles Forth words directly to native MAYN64 / MAYN32 machine code (:NC ... ;NC)
\ Eliminates DTC NEXT/docol dispatch for ~5-10x speedup!
\ ============================================================================

\ --- Low-Level Native Instruction Emitters ---

\ Push a constant onto data stack (uses 1-word SWI1, if in [-2048..2047], else 2-word SWI0,)
: NC-LIT, ( n -- )
    0 rSP >REL 0 rSP -1 SWI1,   \ SP-1 -> SP
    DUP -2048 >= OVER 2047 <= AND IF
        >R rSP >REL 0 0 0 R> SWI1, \ n -> SP+0 (1-word)
    ELSE
        >R rSP >REL 0 0 0 R> SWI0, \ n => SP+0 (2-word)
    THEN ;

\ Emit a 4-instruction native binary ALU op: ( alu-result-addr -- )
\   #SP+0 -> ALU_B (17), #SP+1 -> ALU_A (16), SP+1 -> SP, #alu-op -> SP+0
: NC-BINOP, ( alu-op-addr -- )
    >R
    0 rSP >REL 1 17 0 SWI1,     \ #SP+0 -> ALU_B
    0 rSP >REL 1 16 1 SWI1,     \ #SP+1 -> ALU_A
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
    rSP >REL 0 1 0 R> SWI1, ;   \ #op   -> SP+0

\ Emit a 6-instruction native comparison returning Forth flag (-1 / 0)
: NC-CMP, ( alu-cmp-addr -- )
    >R
    0 rSP >REL 1 17 0 SWI1,     \ #SP+0 -> ALU_B
    0 rSP >REL 1 16 1 SWI1,     \ #SP+1 -> ALU_A
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
    0 0 1 17 R> SWI1,           \ #cmp  -> ALU_B
    0 0 0 16 0 SWI1,            \ 0     -> ALU_A
    rSP >REL 0 1 0 21 SWI1, ;   \ #ALU_SUB (0 - cmp) -> SP+0

\ Native conditional branch-if-zero: pops TOS, jumps to target if 0
: NC-0BRANCH, ( target -- patch-addr )
    >R
    0 rSP >REL 1 rRC 0 SWI1,    \ #SP+0 -> RC
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
    0 rIP >REL 0 rRA 4 SWI1,    \ IP+4  -> RA (fallthrough)
    HERE 1+                     \ patch-addr (2nd word of SWI0,)
    0 0 0 rRB R> SWI0,          \ target => RB
    0 0 1 rIP rSW SWI1, ;       \ #SW   -> IP

\ Native unconditional jump: target => IP
: NC-JMP, ( target -- )
    >R 0 0 0 rIP R> SWI0, ;

\ --- Token Matching Helper ---
: _nc_eq ( addr u lit-addr lit-u -- flag )
    ROT OVER <> IF 2DROP DROP FALSE EXIT THEN
    _streq ;

\ --- Native Compiler Loop (:NC <name> ... ;NC) ---
: :NC ( "name" ... ;NC -- )
    CODE                        \ create native header (no docol_stub)
    BEGIN
        PARSE-NAME DUP 0>
    WHILE
        2DUP S" ;NC"    _nc_eq IF 2DROP NEXT, EXIT THEN
        2DUP S" \"      _nc_eq IF 2DROP BEGIN _next_ch DUP 10 = SWAP 0= OR UNTIL ELSE
        2DUP S" ("      _nc_eq IF 2DROP BEGIN _next_ch DUP 41 = SWAP 0= OR UNTIL ELSE
        2DUP S" DUP"    _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rSP >REL 0 rSP -1 SWI1,
            rSP >REL 0 1 0 rRA SWI1,
        ELSE
        2DUP S" DROP"   _nc_eq IF 2DROP
            0 rSP >REL 0 rSP 1 SWI1,
        ELSE
        2DUP S" SWAP"   _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rSP >REL 1 rRB 1 SWI1,
            rSP >REL 0 1 0 rRB SWI1,
            rSP >REL 0 1 1 rRA SWI1,
        ELSE
        2DUP S" OVER"   _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 1 SWI1,
            0 rSP >REL 0 rSP -1 SWI1,
            rSP >REL 0 1 0 rRA SWI1,
        ELSE
        2DUP S" NIP"    _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rSP >REL 0 rSP 1 SWI1,
            rSP >REL 0 1 0 rRA SWI1,
        ELSE
        2DUP S" 1+"     _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rRA >REL 0 rRA 1 SWI1,
            rSP >REL 0 1 0 rRA SWI1,
        ELSE
        2DUP S" 1-"     _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rRA >REL 0 rRA -1 SWI1,
            rSP >REL 0 1 0 rRA SWI1,
        ELSE
        2DUP S" 2*"     _nc_eq IF 2DROP
            0 rSP >REL 1 16 0 SWI1,
            0 0 0 17 1 SWI1,
            rSP >REL 0 1 0 26 SWI1,
        ELSE
        2DUP S" +"      _nc_eq IF 2DROP 20 NC-BINOP, ELSE
        2DUP S" -"      _nc_eq IF 2DROP 21 NC-BINOP, ELSE
        2DUP S" *"      _nc_eq IF 2DROP 22 NC-BINOP, ELSE
        2DUP S" AND"    _nc_eq IF 2DROP 23 NC-BINOP, ELSE
        2DUP S" OR"     _nc_eq IF 2DROP 24 NC-BINOP, ELSE
        2DUP S" XOR"    _nc_eq IF 2DROP 25 NC-BINOP, ELSE
        2DUP S" LSHIFT" _nc_eq IF 2DROP 26 NC-BINOP, ELSE
        2DUP S" RSHIFT" _nc_eq IF 2DROP 27 NC-BINOP, ELSE
        2DUP S" ="      _nc_eq IF 2DROP 29 NC-CMP,   ELSE
        2DUP S" <"      _nc_eq IF 2DROP 30 NC-CMP,   ELSE
        2DUP S" U<"     _nc_eq IF 2DROP 31 NC-CMP,   ELSE
        2DUP S" 0="     _nc_eq IF 2DROP
            0 rSP >REL 1 16 0 SWI1,
            0 0 0 17 0 SWI1,
            0 0 1 17 29 SWI1,
            0 0 0 16 0 SWI1,
            rSP >REL 0 1 0 21 SWI1,
        ELSE
        2DUP S" @"      _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rRA >REL 1 rRB 0 SWI1,
            rSP >REL 0 1 0 rRB SWI1,
        ELSE
        2DUP S" !"      _nc_eq IF 2DROP
            0 rSP >REL 1 rRA 0 SWI1,
            0 rSP >REL 1 rRB 1 SWI1,
            0 rSP >REL 0 rSP 2 SWI1,
            rRA >REL 0 1 0 rRB SWI1,
        ELSE
        2DUP S" BEGIN"  _nc_eq IF 2DROP HERE ELSE
        2DUP S" UNTIL"  _nc_eq IF 2DROP NC-0BRANCH, DROP ELSE
        2DUP S" AGAIN"  _nc_eq IF 2DROP NC-JMP, ELSE
        2DUP S" IF"     _nc_eq IF 2DROP 0 NC-0BRANCH, ELSE
        2DUP S" THEN"   _nc_eq IF 2DROP HERE SWAP ! ELSE
            \ Otherwise try parsing as a signed number in current BASE
            FALSE >R
            OVER @ 45 = IF SWAP 1+ SWAP 1- R> DROP TRUE >R THEN
            0 0 2SWAP >NUMBER
            NIP 0= IF
                DROP R> IF NEGATE THEN
                NC-LIT,
            ELSE
                2DROP DROP R> DROP ." ?NC " CR
            THEN
        THEN THEN THEN THEN THEN THEN THEN THEN THEN THEN
        THEN THEN THEN THEN THEN THEN THEN THEN THEN THEN
        THEN THEN THEN THEN THEN THEN THEN THEN THEN
    REPEAT
    2DROP NEXT, ;
