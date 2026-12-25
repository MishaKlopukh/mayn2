\ ============================================================================
\ MAYN-Forth Standard Library (Forth-2012 Core & Core Extensions)
\ Reference: https://forth-standard.org/standard/core
\ Note: MAYN is word-addressed (1 char = 1 cell = 1 address unit).
\ ============================================================================

\ --- Constants & Booleans (6.2) ---
: TRUE  -1 ;
: FALSE  0 ;
: BL    32 ;

\ --- Stack Manipulation (6.1 & 6.2) ---
: NIP   SWAP DROP ;
: TUCK  SWAP OVER ;
: ?DUP  DUP IF DUP THEN ;
: 2DROP DROP DROP ;
: 2DUP  OVER OVER ;
: 2SWAP ROT >R ROT R> ;
: 2OVER >R >R 2DUP R> R> 2SWAP ;
: DEPTH 12288 SP@ - 2 - ;
: PICK  2 + SP@ + @ ;
: +!    DUP @ ROT + SWAP ! ;

\ --- Double-Cell & Return-Stack Native Words (6.1 & 6.2) ---
CODE 2>R
    0 rSP >REL 1 rRA 1 SWI1,
    0 rSP >REL 1 rRB 0 SWI1,
    0 rSP >REL 0 rSP 2 SWI1,
    0 rFP >REL 0 rFP -2 SWI1,
    rFP >REL 0 1 1 rRA SWI1,
    rFP >REL 0 1 0 rRB SWI1,
END-CODE

CODE 2R>
    0 rFP >REL 1 rRA 1 SWI1,
    0 rFP >REL 1 rRB 0 SWI1,
    0 rFP >REL 0 rFP 2 SWI1,
    0 rSP >REL 0 rSP -2 SWI1,
    rSP >REL 0 1 1 rRA SWI1,
    rSP >REL 0 1 0 rRB SWI1,
END-CODE

CODE 2R@
    0 rFP >REL 1 rRA 1 SWI1,
    0 rFP >REL 1 rRB 0 SWI1,
    0 rSP >REL 0 rSP -2 SWI1,
    rSP >REL 0 1 1 rRA SWI1,
    rSP >REL 0 1 0 rRB SWI1,
END-CODE

CODE I
    0 rFP >REL 1 rRA 0 SWI1,
    0 rSP >REL 0 rSP -1 SWI1,
    rSP >REL 0 1 0 rRA SWI1,
END-CODE

CODE J
    0 rFP >REL 1 rRA 2 SWI1,
    0 rSP >REL 0 rSP -1 SWI1,
    rSP >REL 0 1 0 rRA SWI1,
END-CODE

CODE UNLOOP
    0 rFP >REL 0 rFP 2 SWI1,
END-CODE

\ --- Arithmetic & Comparisons (6.1 & 6.2) ---
: 1+     1 + ;
: 1-     1 - ;
: 2*     1 LSHIFT ;
: 2/     1 ARSHIFT ;
: NEGATE 0 SWAP - ;
: ABS    DUP 0 < IF NEGATE THEN ;
: <>     = 0= ;
: 0<>    0 <> ;
: 0<     0 < ;
: >      SWAP < ;
: 0>     0 > ;
: <=     > 0= ;
: >=     < 0= ;
: MIN    2DUP < IF DROP ELSE NIP THEN ;
: MAX    2DUP > IF DROP ELSE NIP THEN ;
: S>D    DUP 0< ;
: WITHIN OVER - >R - R> U< ;

\ --- Memory, Cells & Characters (6.1 & 6.2) ---
: CELL    1 ;
: CELLS   ;
: CELL+   1+ ;
: CHARS   ;
: CHAR+   1+ ;
: ALIGN   ;
: ALIGNED ;
: C@      @ ;
: C!      ! ;
: C,      , ;
: 2@      DUP CELL+ @ SWAP @ ;
: 2!      SWAP OVER ! CELL+ ! ;
: COUNT   DUP 1+ SWAP @ ;
: COMPILE, , ;
: PAD     HERE 64 + ;
: UNUSED  1048576 HERE - ;

: FILL ( c-addr u char -- )
    >R
    BEGIN DUP 0> WHILE
        OVER R@ SWAP !
        SWAP 1+ SWAP 1-
    REPEAT
    2DROP R> DROP ;

: ERASE ( addr u -- )
    0 FILL ;

: MOVE ( addr1 addr2 u -- )
    >R 2DUP U< IF
        R@ + SWAP R@ + SWAP
        BEGIN R@ 0> WHILE
            1- SWAP 1- SWAP
            OVER @ OVER !
            R> 1- >R
        REPEAT
    ELSE
        BEGIN R@ 0> WHILE
            OVER @ OVER !
            1+ SWAP 1+ SWAP
            R> 1- >R
        REPEAT
    THEN
    2DROP R> DROP ;

\ --- Defining Words: CREATE, >BODY, DOES>, VARIABLE, CONSTANT, BUFFER:, DEFER ---
\ CREATE layout:
\   +0..+1: docol_stub (2 words)
\   +2..+3: LIT <body_addr> (2 words)
\   +4..+5: EXIT, 0 (2 words; patched to BRANCH <does_code> by DOES>)
\   +6..  : body_addr (>BODY = xt + 6)
: CREATE ( "name" -- )
    :
    HERE 4 + XT-LIT , ,
    XT-EXIT ,
    0 ,
    0 STATE ! ;

: >BODY ( xt -- a-addr )
    6 + ;

: VARIABLE ( "name" -- )
    CREATE 0 , ;

: _find_xt ( hdr -- xt )
    DUP 1+ @ 32767 AND + 2 + ;

: (DOES>) ( -- )
    R>                      \ does_code_addr (right after (DOES>) in defining word)
    LATEST @ _find_xt       \ xt of most recently CREATEd word
    XT-BRANCH OVER 4 + !    \ patch EXIT -> BRANCH
    5 + ! ;                 \ patch slot -> does_code_addr

LATEST @ _find_xt
VARIABLE _v_does
_v_does !

: DOES> ( -- )
    _v_does @ , ; IMMEDIATE

: CONSTANT ( x "name" -- )
    :
    XT-LIT , ,
    XT-EXIT ,
    0 STATE ! ;

: BUFFER: ( u "name" -- )
    CREATE ALLOT ;

: DEFER ( "name" -- )
    CREATE 0 , DOES> @ EXECUTE ;

: DEFER! ( xt2 xt1 -- )
    >BODY ! ;

: DEFER@ ( xt1 -- xt2 )
    >BODY @ ;

\ :NONAME ( -- xt )  Start an anonymous colon definition (copies docol_stub from _d)
: _d ;
LATEST @ _find_xt
VARIABLE _v_docol
_v_docol !

: :NONAME
    HERE
    _v_docol @ @ ,
    _v_docol @ 1+ @ ,
    1 STATE ! ;

\ --- RECURSE (6.1) ---
: RECURSE
    LATEST @ _find_xt , ; IMMEDIATE

\ ROLL ( xu ... x0 u -- xu-1 ... x0 xu )
: ROLL
    DUP 0= IF DROP EXIT THEN
    SWAP >R 1- RECURSE R> SWAP ;

\ --- Dictionary Lookup, Parsing, Tick, POSTPONE, VALUE/TO, MARKER ---
: _toupper ( ch -- CH )
    DUP 97 >= OVER 122 <= AND IF 32 - THEN ;

: _streq ( addr1 addr2 u -- flag )
    BEGIN DUP 0> WHILE
        >R
        OVER @ _toupper OVER @ _toupper <> IF
            2DROP R> DROP FALSE EXIT
        THEN
        1+ SWAP 1+ SWAP
        R> 1-
    REPEAT
    2DROP DROP TRUE ;

\ FIND ( c-addr -- c-addr 0 | xt 1 | xt -1 )
: FIND
    DUP COUNT               \ ( c-addr str len )
    LATEST @
    BEGIN DUP 0<> WHILE
        DUP 1+ @ 32767 AND  \ ( c-addr str len hdr hlen )
        2 PICK = IF
            DUP 2 + 3 PICK 3 PICK _streq IF
                \ Match!
                DUP _find_xt        \ ( c-addr str len hdr xt )
                SWAP 1+ @ 32768 AND \ immediate flag
                IF 1 ELSE -1 THEN
                >R >R 2DROP DROP R> R> EXIT
            THEN
        THEN
        @                   \ next link
    REPEAT
    2DROP DROP 0 ;

\ Input Buffer (TIB) & Stream Helpers
256 BUFFER: _tib
VARIABLE _tib_len
VARIABLE >IN
VARIABLE _src_id
0 _tib_len !
0 >IN !
0 _src_id !

: SOURCE ( -- c-addr u )
    _tib _tib_len @ ;

: SOURCE-ID ( -- 0 | -1 )
    _src_id @ ;

\ Read next char from TIB if available; return 0 at end of EVALUATE string, else UART_RX
: _next_ch ( -- ch )
    >IN @ _tib_len @ < IF
        _tib >IN @ + @
        1 >IN +!
    ELSE
        _src_id @ IF 0 ELSE KEY THEN
    THEN ;

128 BUFFER: _pbuf

: PARSE ( char "ccc<char>" -- c-addr u )
    >R _pbuf 0
    BEGIN
        _next_ch DUP 0<> OVER R@ <> AND
    WHILE
        2DUP + ! 1+
    REPEAT
    DROP R> DROP ;

: PARSE-NAME ( "name" -- c-addr u )
    BEGIN
        _next_ch DUP 0= IF DROP _pbuf 0 EXIT THEN
        DUP BL > IF TRUE ELSE DROP FALSE THEN
    UNTIL
    _pbuf 0 ROT             \ ( buf len ch )
    BEGIN
        >R 2DUP + R> SWAP ! 1+
        _next_ch DUP 0= OVER BL <= OR
    UNTIL
    DROP ;

: WORD ( char "ccc<char>" -- c-addr )
    DUP BL = IF
        DROP PARSE-NAME
    ELSE
        PARSE
    THEN
    \ Copy into _pbuf+64 as counted string [len, c0, ...]
    DUP _pbuf 64 + !
    _pbuf 65 + SWAP MOVE
    _pbuf 64 + ;

: ' ( "name" -- xt )
    BL WORD FIND 0= IF DROP 0 THEN ;

: ['] ( "name" -- )
    ' XT-LIT , , ; IMMEDIATE

VARIABLE _v_comma
: (COMMA-OP) , ; LATEST @ _find_xt _v_comma !

: POSTPONE ( "name" -- )
    BL WORD FIND
    DUP 0= IF 2DROP EXIT THEN
    0> IF
        ,                   \ immediate: compile directly
    ELSE
        XT-LIT , ,          \ non-immediate: compile LIT xt, COMPILE,
        _v_comma @ ,
    THEN ; IMMEDIATE

: VALUE ( x "name" -- )
    CREATE , DOES> @ ;

: TO ( x "name" -- )
    ' >BODY
    STATE @ IF
        XT-LIT , , POSTPONE !
    ELSE
        !
    THEN ; IMMEDIATE

: IS ( xt "name" -- )
    ' >BODY
    STATE @ IF
        XT-LIT , , POSTPONE !
    ELSE
        !
    THEN ; IMMEDIATE

: ACTION-OF ( "name" -- xt )
    ' >BODY
    STATE @ IF
        XT-LIT , , POSTPONE @
    ELSE
        @
    THEN ; IMMEDIATE

: MARKER ( "name" -- )
    HERE LATEST @
    CREATE , ,
    DOES>
        DUP @ LATEST !
        1+ @ 65 ! ;

\ --- Counted Loops: DO / ?DO / LOOP / +LOOP / LEAVE (6.1 & 6.2) ---
VARIABLE _xt_2tor
VARIABLE _xt_unloop
VARIABLE _v_2rfrom

CODE (2>R-OP)
    HERE _xt_2tor !
    0 rSP >REL 1 rRA 1 SWI1,
    0 rSP >REL 1 rRB 0 SWI1,
    0 rSP >REL 0 rSP 2 SWI1,
    0 rFP >REL 0 rFP -2 SWI1,
    rFP >REL 0 1 1 rRA SWI1,
    rFP >REL 0 1 0 rRB SWI1,
END-CODE

CODE (UNLOOP-OP)
    HERE _xt_unloop !
    0 rFP >REL 0 rFP 2 SWI1,
END-CODE

CODE (2R>-OP)
    HERE _v_2rfrom !
    0 rFP >REL 1 rRA 1 SWI1,
    0 rFP >REL 1 rRB 0 SWI1,
    0 rFP >REL 0 rFP 2 SWI1,
    0 rSP >REL 0 rSP -2 SWI1,
    rSP >REL 0 1 1 rRA SWI1,
    rSP >REL 0 1 0 rRB SWI1,
END-CODE

\ Leave patch stack (supports nested loops & multiple LEAVEs)
16 BUFFER: _lv_stk
VARIABLE _lv_sp
0 _lv_sp !

: _lv_push ( addr -- )
    _lv_stk _lv_sp @ + !
    1 _lv_sp +! ;

: _lv_resolve ( base-sp -- )
    BEGIN _lv_sp @ OVER > WHILE
        -1 _lv_sp +!
        HERE _lv_stk _lv_sp @ + @ !
    REPEAT
    DROP ;

: DO ( -- lv-base loop-addr )
    _lv_sp @
    _xt_2tor @ ,
    HERE ; IMMEDIATE

: ?DO ( -- lv-base loop-addr )
    _lv_sp @
    POSTPONE 2DUP POSTPONE =
    XT-0BRANCH , HERE 0 ,   \ if not equal, skip exit
    POSTPONE 2DROP
    XT-BRANCH , HERE _lv_push 0 ,
    HERE SWAP !             \ patch 0BRANCH here
    _xt_2tor @ ,
    HERE ; IMMEDIATE

: LEAVE ( -- )
    _xt_unloop @ ,
    XT-BRANCH , HERE _lv_push 0 , ; IMMEDIATE

: LOOP ( lv-base loop-addr -- )
    _v_2rfrom @ ,
    POSTPONE 1+
    POSTPONE 2DUP
    _xt_2tor @ ,
    POSTPONE <=
    XT-0BRANCH , ,
    _xt_unloop @ ,
    _lv_resolve ; IMMEDIATE

: +LOOP ( lv-base loop-addr -- )
    _v_2rfrom @ ,
    POSTPONE ROT
    POSTPONE +
    POSTPONE 2DUP
    _xt_2tor @ ,
    POSTPONE <=
    XT-0BRANCH , ,
    _xt_unloop @ ,
    _lv_resolve ; IMMEDIATE

\ --- CASE / OF / ENDOF / ENDCASE (6.2) ---
: CASE ( -- 0 )
    0 ; IMMEDIATE

: OF ( #of -- #of orig )
    POSTPONE OVER POSTPONE =
    XT-0BRANCH , HERE 0 ,
    POSTPONE DROP ; IMMEDIATE

: ENDOF ( #of orig1 -- orig2 #of+1 )
    XT-BRANCH , HERE 0 ,
    SWAP HERE SWAP !
    SWAP 1+ ; IMMEDIATE

: ENDCASE ( orig1 ... orign #of -- )
    POSTPONE DROP
    BEGIN DUP 0> WHILE
        SWAP HERE SWAP !
        1-
    REPEAT
    DROP ; IMMEDIATE

\ --- Single & Double-Cell Division/Multiplication (6.1) ---
: U/MOD ( u1 u2 -- rem quot )
    0 >R
    BEGIN 2DUP U< 0= WHILE
        DUP >R - R>
        R> 1+ >R
    REPEAT
    DROP R> ;

: /MOD ( n1 n2 -- rem quot )
    2DUP XOR 0< >R
    OVER 0< >R
    ABS SWAP ABS SWAP
    U/MOD
    R> IF SWAP NEGATE SWAP THEN
    R> IF NEGATE THEN ;

: /     /MOD NIP ;
: MOD   /MOD DROP ;
: */MOD >R * R> /MOD ;
: */    */MOD NIP ;

\ Word-width-aware bit count (64 on MAYN64, 32 on MAYN32)
: _BITS ( -- n )
    0 1 31 LSHIFT < IF 64 ELSE 32 THEN ;

\ D+ ( d1 d2 -- d3 )  Double-cell addition
: D+ ( lo1 hi1 lo2 hi2 -- lo3 hi3 )
    >R SWAP >R              \ ( lo1 lo2 ) ( R: hi2 hi1 )
    2DUP +                  \ ( lo1 lo2 lo3 )
    DUP ROT U< IF 1 ELSE 0 THEN \ ( lo1 lo3 carry )
    >R NIP R> R> + R> + ;

\ DNEGATE ( d -- -d )
: DNEGATE ( lo hi -- -lo -hi )
    INVERT SWAP INVERT SWAP 1 0 D+ ;

\ Clean exact UM* ( u1 u2 -- lo hi )
: UM* ( u1 u2 -- lo hi )
    0 0                     \ acc = (0, 0)
    2SWAP 0                 \ ( acc_lo acc_hi u1 m_lo m_hi=0 )
    _BITS 0 DO
        2 PICK 1 AND IF
            ROT >R 2>R      \ R-top: (m_lo m_hi), below: u1
            2R@ D+          \ acc += m
            2R> R> ROT ROT  \ restore ( acc_lo acc_hi u1 m_lo m_hi )
        THEN
        ROT 1 RSHIFT ROT ROT
        2DUP D+
    LOOP
    2DROP DROP ;

\ M* ( n1 n2 -- d )  Exact 2-cell signed multiply
: M* ( n1 n2 -- lo hi )
    2DUP XOR 0< >R
    ABS SWAP ABS UM*
    R> IF DNEGATE THEN ;

\ UM/MOD ( ud u1 -- u_rem u_quot )  Exact 2-cell / 1-cell unsigned division
VARIABLE _um_div
: UM/MOD ( lo hi u -- rem quot )
    _um_div !
    _BITS 0 DO
        DUP 0< >R           \ R: carry_out
        2* OVER 0< IF 1 OR THEN
        SWAP 2* SWAP        \ ( lo<<1 hi<<1|msb(lo) )
        R> OVER _um_div @ U< 0= OR IF
            _um_div @ - SWAP 1 OR SWAP
        THEN
    LOOP
    SWAP ;

\ SM/REM ( d n -- rem quot )  Symmetric signed 2-cell / 1-cell
: SM/REM ( lo hi n -- rem quot )
    2DUP XOR 0< >R          \ quot sign
    OVER 0< >R              \ rem sign
    ABS >R
    DUP 0< IF DNEGATE THEN
    R> UM/MOD
    R> IF SWAP NEGATE SWAP THEN
    R> IF NEGATE THEN ;

\ FM/MOD ( d n -- rem quot )  Floored signed 2-cell / 1-cell
: FM/MOD ( lo hi n -- rem quot )
    DUP >R SM/REM
    OVER DUP 0<> SWAP R@ XOR 0< AND IF
        1- SWAP R> + SWAP
    ELSE
        R> DROP
    THEN ;

\ --- Character & String I/O (6.1 & 6.2) ---
: SPACE  BL EMIT ;
: SPACES BEGIN DUP 0> WHILE SPACE 1- REPEAT DROP ;

: TYPE ( c-addr u -- )
    BEGIN DUP 0> WHILE
        OVER @ EMIT
        SWAP 1+ SWAP 1-
    REPEAT
    2DROP ;

: .(
    BEGIN
        _next_ch DUP 41 = IF DROP EXIT THEN
        DUP 0= IF DROP EXIT THEN
        EMIT
    AGAIN ; IMMEDIATE

: CHAR ( "name" -- char )
    PARSE-NAME DROP @ ;

: [CHAR] ( "name" -- )
    CHAR XT-LIT , , ; IMMEDIATE

: S" ( "ccc<quote>" -- )
    XT-BRANCH , HERE 0 ,
    HERE
    0 >R
    BEGIN
        _next_ch DUP 34 <> OVER 0<> AND
    WHILE
        , R> 1+ >R
    REPEAT
    DROP
    SWAP HERE SWAP !
    XT-LIT , ,
    XT-LIT , R> , ; IMMEDIATE

: C" ( "ccc<quote>" -- )
    XT-BRANCH , HERE 0 ,
    HERE 0 ,                \ reserve length cell; stack: ( patch-addr c-addr )
    0 >R
    BEGIN
        _next_ch DUP 34 <> OVER 0<> AND
    WHILE
        , R> 1+ >R
    REPEAT
    DROP
    DUP R> SWAP !           \ store length at c-addr
    SWAP HERE SWAP !
    XT-LIT , , ; IMMEDIATE

: ." ( "ccc<quote>" -- )
    POSTPONE S"
    POSTPONE TYPE ; IMMEDIATE

\ S\" ( "ccc<quote>" -- )  Escaped string literal (\n \r \t \\ \" \0)
: S\"
    XT-BRANCH , HERE 0 ,
    HERE
    0 >R
    BEGIN
        _next_ch DUP 34 <> OVER 0<> AND
    WHILE
        DUP 92 = IF
            DROP _next_ch
            CASE
                110 OF 10 ENDOF     \ \n
                114 OF 13 ENDOF     \ \r
                116 OF  9 ENDOF     \ \t
                 48 OF  0 ENDOF     \ \0
                 34 OF 34 ENDOF     \ \"
                 92 OF 92 ENDOF     \ \\
                DUP                 \ passthrough
            ENDCASE
        THEN
        , R> 1+ >R
    REPEAT
    DROP
    SWAP HERE SWAP !
    XT-LIT , ,
    XT-LIT , R> , ; IMMEDIATE

: [COMPILE] ( "name" -- )
    ' , ; IMMEDIATE

\ --- Error Control: QUIT, ABORT, ABORT" (6.1) ---
\ (Forward-declared via DEFER so QUIT uses REFILL + EVALUATE defined below)
DEFER QUIT

: ABORT
    12288 2 !               \ reset SP
    QUIT ;

: ABORT" ( flag -- )
    POSTPONE IF
    POSTPONE ."
    POSTPONE CR
    POSTPONE ABORT
    POSTPONE THEN ; IMMEDIATE

\ --- Base & Pictured Numeric Output: <# # #S HOLD HOLDS SIGN #> . U. .R U.R ---
VARIABLE BASE
: DECIMAL 10 BASE ! ;
: HEX     16 BASE ! ;
DECIMAL

VARIABLE _hld
: <#   PAD 64 + _hld ! ;
: HOLD ( char -- )
    _hld @ 1- DUP _hld ! ! ;

: HOLDS ( c-addr u -- )
    BEGIN DUP 0> WHILE
        1- 2DUP + @ HOLD
    REPEAT
    2DROP ;

: # ( ud1 -- ud2 )
    BASE @ UM/MOD >R
    DUP 9 > IF 55 + ELSE 48 + THEN
    HOLD
    R> 0 ;

: #S ( ud1 -- 0 0 )
    BEGIN # 2DUP OR 0= UNTIL ;

: SIGN ( n -- )
    0< IF 45 HOLD THEN ;

: #> ( ud -- c-addr u )
    2DROP _hld @ PAD 64 + OVER - ;

: U. ( u -- )
    0 <# #S #> TYPE SPACE ;

: . ( n -- )
    DUP ABS 0 <# #S ROT SIGN #> TYPE SPACE ;

: .R ( n width -- )
    >R DUP ABS 0 <# #S ROT SIGN #>
    R> OVER - SPACES TYPE ;

: U.R ( u width -- )
    >R 0 <# #S #>
    R> OVER - SPACES TYPE ;

\ --- ACCEPT, >NUMBER, EVALUATE, ENVIRONMENT? (6.1 & 6.2) ---
: ACCEPT ( c-addr +n1 -- +n2 )
    0 >R                    \ R: count
    BEGIN DUP R@ > WHILE
        KEY
        DUP 10 = OVER 13 = OR OVER 0= OR IF
            DROP 2DROP R> EXIT
        THEN
        2 PICK R@ + !
        R> 1+ >R
    REPEAT
    2DROP R> ;

: REFILL ( -- flag )
    _tib 255 ACCEPT _tib_len !
    0 >IN !
    _tib_len @ 0> ;

: _digit ( ch -- n true | false )
    _toupper
    DUP 48 >= OVER 57 <= AND IF 48 -
    ELSE DUP 65 >= OVER 90 <= AND IF 55 -
    ELSE DROP FALSE EXIT THEN THEN
    DUP BASE @ U< IF TRUE ELSE DROP FALSE THEN ;

\ >NUMBER ( ud1 c-addr1 u1 -- ud2 c-addr2 u2 )
: >NUMBER
    BEGIN DUP 0> WHILE
        OVER @ _digit 0= IF EXIT THEN
        >R                  \ ( lo hi addr u ) ( R: digit )
        2SWAP               \ ( addr u lo hi )
        DROP BASE @ UM*     \ ( addr u lo' hi' ) (simplified single->double)
        R> 0 D+
        2SWAP
        SWAP 1+ SWAP 1-
    REPEAT ;

\ EVALUATE ( c-addr u -- )  Interpret a string using current BASE & dictionary
: EVALUATE
    _tib_len @ >R >IN @ >R _src_id @ >R
    -1 _src_id !
    DUP _tib_len !
    _tib SWAP MOVE
    0 >IN !
    BEGIN
        PARSE-NAME DUP 0>
    WHILE
        \ Copy into _pbuf+64 as counted string
        DUP _pbuf 64 + !
        _pbuf 65 + SWAP MOVE
        _pbuf 64 + FIND
        DUP 0<> IF
            0> STATE @ 0= OR IF EXECUTE ELSE , THEN
        ELSE
            DROP COUNT
            \ Parse signed number in current BASE
            FALSE >R
            OVER @ 45 = IF SWAP 1+ SWAP 1- R> DROP TRUE >R THEN
            0 0 2SWAP >NUMBER
            NIP 0= IF
                DROP R> IF NEGATE THEN
                STATE @ IF XT-LIT , , THEN
            ELSE
                2DROP DROP R> DROP 63 EMIT CR
            THEN
        THEN
    REPEAT
    2DROP
    R> _src_id ! R> >IN ! R> _tib_len ! ;

: SAVE-INPUT ( -- >in tib-len src-id 3 )
    >IN @ _tib_len @ _src_id @ 3 ;

: RESTORE-INPUT ( >in tib-len src-id 3 -- flag )
    DROP _src_id ! _tib_len ! >IN ! FALSE ;

\ Real BASE-aware QUIT loop (clears return stack, reads lines via REFILL, runs EVALUATE)
: (QUIT)
    16384 3 !               \ reset FP
    0 STATE !
    BEGIN REFILL WHILE
        SOURCE EVALUATE
    REPEAT
    BYE ;
' (QUIT) IS QUIT

\ ENVIRONMENT? ( c-addr u -- false | i*x true )
: _env_eq ( c-addr u lit-addr lit-u -- flag )
    ROT OVER <> IF 2DROP DROP FALSE EXIT THEN
    _streq ;

: ENVIRONMENT?
    2DUP S" ADDRESS-UNIT-BITS" _env_eq IF 2DROP _BITS TRUE EXIT THEN
    2DUP S" FLOORED"           _env_eq IF 2DROP FALSE TRUE EXIT THEN
    2DUP S" MAX-U"             _env_eq IF 2DROP -1 TRUE EXIT THEN
    2DUP S" MAX-N"             _env_eq IF 2DROP -1 1 RSHIFT TRUE EXIT THEN
    2DUP S" MAX-INT"           _env_eq IF 2DROP -1 1 RSHIFT TRUE EXIT THEN
    2DROP FALSE ;
