\ ============================================================================
\ MAYN SoC Hardware Module Library (forth/soc.fth)
\ Exposes: Programmable Muxer, Timer/Sleep, Shared SRAM + Lock, Mailboxes, ALU Status
\ ============================================================================

\ --- Local Peripheral Base Addresses ---
 8 CONSTANT MUX-IDX
 9 CONSTANT MUX-TILE
10 CONSTANT MUX-BASE
11 CONSTANT MUX-CTRL
12 CONSTANT CORE-ID-ADDR
13 CONSTANT CORE-CNT-ADDR
14 CONSTANT SYS-SAVE-IMG

: CORE-ID    ( -- id ) CORE-ID-ADDR @ ;
: CORE-COUNT ( -- n )  CORE-CNT-ADDR @ ;
: SAVE-IMAGE ( -- )    HERE SYS-SAVE-IMG ! ;

18 CONSTANT ALU-STATUS-ADDR

32 CONSTANT TIMER-CYCLES
33 CONSTANT TIMER-WAKE
34 CONSTANT TIMER-WAIT

48 CONSTANT UART-TX
49 CONSTANT UART-RX
50 CONSTANT UART-STATUS

56 CONSTANT INT-VEC
57 CONSTANT INT-ENABLE
58 CONSTANT INT-PEND
59 CONSTANT INT-PERIOD
60 CONSTANT INT-TRIGGER
61 CONSTANT INT-SAVED-IP
62 CONSTANT INT-RETI

\ --- SoC Tile IDs & Default Window Layout (win_size = 65536 = 0x10000) ---
65536 CONSTANT WIN-SIZE
  256 CONSTANT TILE-SHRAM       \ 0x100: Shared SRAM
  512 CONSTANT TILE-MBOX0       \ 0x200: Mailbox 0 (Mailbox N = TILE-MBOX0 + N)
  768 CONSTANT TILE-UART        \ 0x300: Shared UART
 1024 CONSTANT TILE-BLK         \ 0x400: Block storage device (256 words/block)
 1280 CONSTANT TILE-DMA         \ 0x500: Autonomous Shared-SRAM DMA engine
 1536 CONSTANT TILE-DIV         \ 0x600: Hardware integer divider (UDIV/UMOD/SDIV/SMOD)
 1792 CONSTANT TILE-FPU         \ 0x700: IEEE-754 single-precision FPU
 2048 CONSTANT TILE-FB          \ 0x800: 256x192 24-bit RGB Framebuffer + 2D Blitter
 2304 CONSTANT TILE-INPUT       \ 0x900: Keyboard & Mouse HID Event FIFO

\ WIN-ADDR ( win -- addr )  Base address of muxer window 0..7
: WIN-ADDR ( win -- addr )
    1+ WIN-SIZE * ;

\ --- Programmable Muxer (0x08..0x0F) ---
: MUX-MAP ( win tile base -- )
    ROT MUX-IDX !
    SWAP MUX-TILE !
    MUX-BASE !
    1 MUX-CTRL ! ;

: MUX-UNMAP ( win -- )
    MUX-IDX !
    0 MUX-CTRL ! ;

\ --- Timer & Zero-Busy-Wait Blocking Sleep (0x20..0x2F) ---
: CYCLES@ ( -- u )
    TIMER-CYCLES @ ;

: WAIT-UNTIL ( target-cycle -- )
    TIMER-WAKE !
    TIMER-WAIT @ DROP ;

: SLEEP ( cycles -- )
    CYCLES@ + WAIT-UNTIL ;

\ --- ALU Status Flags (0x12) ---
: ALU-STATUS@ ( -- flags )
    ALU-STATUS-ADDR @ ;

\ --- Shared SRAM & Atomic Test-and-Set Lock (default Window 0 @ 0x10000) ---
0 WIN-ADDR CONSTANT SHRAM

: SHRAM-LOCK ( sram-cells -- )
    SHRAM +
    BEGIN DUP @ 0= UNTIL
    DROP ;

: SHRAM-UNLOCK ( sram-cells -- )
    SHRAM + 0 SWAP ! ;

\ --- Inter-Core Mailbox FIFOs (default Window 1 @ 0x20000) ---
1 WIN-ADDR CONSTANT MBOX0

: MBOX! ( x mbox-addr -- )
    ! ;                         \ offset 0: TX (stalls if full)

: MBOX@ ( mbox-addr -- x )
    1+ @ ;                      \ offset 1: RX (stalls if empty)

: MBOX-COUNT ( mbox-addr -- n )
    2 + @ 65535 AND ;           \ offset 2: STATUS[15:0]

: MBOX0!     MBOX0 MBOX! ;
: MBOX0@     MBOX0 MBOX@ ;
: MBOX0-COUNT MBOX0 MBOX-COUNT ;

\ --- Block Storage Device (tile 0x400, 256 words/block) ---
256 CONSTANT BLK-WORDS

: BLK-BUF    ( blk-addr -- buf-addr ) 256 + ;
: BLK-STATUS ( blk-addr -- status )   2 + @ ;
: BLK-COUNT  ( blk-addr -- n )        3 + @ ;

: BLK-READ ( lba blk-addr -- )
    SWAP OVER !                 \ LBA -> +0
    1 SWAP 1+ ! ;               \ CMD=1 (READ) -> +1

: BLK-WRITE ( lba blk-addr -- )
    SWAP OVER !                 \ LBA -> +0
    2 SWAP 1+ ! ;               \ CMD=2 (WRITE) -> +1

\ --- Autonomous Shared-SRAM DMA Engine (tile 0x500) ---
: DMA-WAIT ( dma-addr -- )
    5 + @ DROP ;

: DMA-COPY ( src-off dst-off len dma-addr -- )
    >R
    R@ 2 + !                    \ LEN -> +2
    R@ 1+ !                     \ DST -> +1
    R@ !                        \ SRC -> +0
    1 R@ 3 + !                  \ CMD=1 (COPY) -> +3
    R> DMA-WAIT ;

: DMA-FILL ( val dst-off len dma-addr -- )
    >R
    R@ 2 + !                    \ LEN -> +2
    R@ 1+ !                     \ DST -> +1
    R@ !                        \ VAL -> +0
    2 R@ 3 + !                  \ CMD=2 (FILL) -> +3
    R> DMA-WAIT ;

\ --- Hardware Divider (tile 0x600) ---
: HW-UDIV ( a b div-addr -- q ) >R R@ 1+ ! R@ ! R> 4 + @ ;
: HW-UMOD ( a b div-addr -- r ) >R R@ 1+ ! R@ ! R> 5 + @ ;
: HW-SDIV ( a b div-addr -- q ) >R R@ 1+ ! R@ ! R> 6 + @ ;
: HW-SMOD ( a b div-addr -- r ) >R R@ 1+ ! R@ ! R> 7 + @ ;

\ --- IEEE-754 Single-Precision FPU (tile 0x700) ---
: FPU-ITOF ( n fpu -- f )     >R R@ ! R> 8 + @ ;
: FPU-FTOI ( f fpu -- n )     >R R@ ! R> 9 + @ ;
: FPU-ADD  ( fa fb fpu -- f ) >R R@ 1+ ! R@ ! R> 4 + @ ;
: FPU-SUB  ( fa fb fpu -- f ) >R R@ 1+ ! R@ ! R> 5 + @ ;
: FPU-MUL  ( fa fb fpu -- f ) >R R@ 1+ ! R@ ! R> 6 + @ ;
: FPU-DIV  ( fa fb fpu -- f ) >R R@ 1+ ! R@ ! R> 7 + @ ;
: FPU-FEQ  ( fa fb fpu -- b ) >R R@ 1+ ! R@ ! R> 10 + @ ;
: FPU-FLT  ( fa fb fpu -- b ) >R R@ 1+ ! R@ ! R> 11 + @ ;

\ --- Framebuffer Display Tile (tile 0x800, 256x192 RGB) ---
256 CONSTANT FB-W
192 CONSTANT FB-H

: FB-PRESENT ( fb -- )               1 SWAP 2 + ! ;
: FB-CLEAR   ( color fb -- )         SWAP OVER 8 + ! 2 SWAP 2 + ! ;
: FB-PIXEL!  ( color x y fb -- )     >R 256 * + 256 + R> + ! ;
: FB-PIXEL@  ( x y fb -- color )     >R 256 * + 256 + R> + @ ;

: FB-RECT ( x y w h color fb -- )
    >R
    R@ 8 + !    \ color
    R@ 7 + !    \ h
    R@ 6 + !    \ w
    R@ 5 + !    \ y
    R@ 4 + !    \ x
    3 R> 2 + ! ;

: FB-TEXT ( c-addr u x y fg bg fb -- )
    >R
    R@ 9 + !    \ bg
    R@ 8 + !    \ fg
    R@ 5 + !    \ y
    R@ 4 + !    \ x
    BEGIN DUP 0> WHILE
        OVER @ R@ 10 + !
        4 R@ 2 + !
        SWAP 1+ SWAP 1-
    REPEAT
    2DROP R> DROP ;

\ --- Keyboard & Mouse Input Tile (tile 0x900) ---
1 CONSTANT EV-KEY-DOWN
2 CONSTANT EV-KEY-UP
3 CONSTANT EV-MOUSE-DOWN
4 CONSTANT EV-MOUSE-UP
5 CONSTANT EV-MOUSE-MOVE
6 CONSTANT EV-QUIT

: IN-COUNT  ( in -- n )      @ ;
: IN-POP    ( in -- ev )     1+ @ ;
: IN-WAIT   ( in -- ev )     2 + @ ;
: IN-MX@    ( in -- x )      3 + @ ;
: IN-MY@    ( in -- y )      4 + @ ;
: IN-MBTN@  ( in -- mask )   5 + @ ;
: IN-INJECT ( ev in -- )     6 + ! ;

: EV-TYPE   ( ev -- type )   24 RSHIFT 255 AND ;
: EV-KEY    ( ev -- key )    65535 AND ;
: EV-MX     ( ev -- x )      255 AND ;
: EV-MY     ( ev -- y )      8 RSHIFT 255 AND ;
: EV-MBTN   ( ev -- btn )    16 RSHIFT 255 AND ;
