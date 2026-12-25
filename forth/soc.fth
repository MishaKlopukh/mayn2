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

\ --- SoC Tile IDs & Default Window Layout (win_size = 65536 = 0x10000) ---
65536 CONSTANT WIN-SIZE
  256 CONSTANT TILE-SHRAM       \ 0x100: Shared SRAM
  512 CONSTANT TILE-MBOX0       \ 0x200: Mailbox 0 (Mailbox N = TILE-MBOX0 + N)
  768 CONSTANT TILE-UART        \ 0x300: Shared UART
 1024 CONSTANT TILE-BLK         \ 0x400: Block storage device (256 words/block)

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
