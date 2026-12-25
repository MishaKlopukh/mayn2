\ ============================================================================
\ MAYN-OS v0.1 — Cooperative Multitasking Forth OS for MAYN64 & MAYN32
\ Requires: pre.fth, arch64/32.fth, prims.fth, core.fth, soc.fth
\ ============================================================================

\ ----------------------------------------------------------------------------
\ 1. Native Context Switcher & Cooperative Task Scheduler
\ ----------------------------------------------------------------------------
\ TCB layout (6 cells per task):
\   +0: state   (0 = FREE, 1 = READY, 2 = SLEEPING)
\   +1: saved SP
\   +2: saved FP
\   +3: wake_at (cycle target when SLEEPING)
\   +4: dstack_top
\   +5: rstack_top

8 CONSTANT MAX-TASKS
6 CONSTANT TCB-SIZE
0 CONSTANT T-FREE
1 CONSTANT T-READY
2 CONSTANT T-SLEEP

MAX-TASKS TCB-SIZE * BUFFER: _tcbs
VARIABLE _cur_tid
0 _cur_tid !

: TCB ( tid -- addr )
    TCB-SIZE * _tcbs + ;

\ Native context switch: ( old-tcb new-tcb -- )
\ Saves SP & FP into old-tcb (+1, +2), loads SP & FP from new-tcb (+1, +2)
\ Note: VAR_IP is saved on the return stack automatically by entering (SWITCH)!
CODE (SWITCH)
    0 rSP >REL 1 rRA 0 SWI1,    \ RA = new-tcb
    0 rSP >REL 1 rRB 1 SWI1,    \ RB = old-tcb
    0 rSP >REL 0 rSP 2 SWI1,    \ pop both args before saving SP
    rRB >REL 0 1 1 rSP SWI1,    \ old-tcb[1] = SP
    rRB >REL 0 1 2 rFP SWI1,    \ old-tcb[2] = FP
    0 rRA >REL 1 rSP 1 SWI1,    \ SP = new-tcb[1]
    0 rRA >REL 1 rFP 2 SWI1,    \ FP = new-tcb[2]
END-CODE

: SWITCH ( old-tcb new-tcb -- )
    (SWITCH) ;

\ Initialize Task 0 (the boot/shell task)
: SCHED-INIT
    _tcbs MAX-TASKS TCB-SIZE * ERASE
    T-READY 0 TCB !
    12288 0 TCB 4 + !
    16384 0 TCB 5 + !
    0 _cur_tid ! ;

\ Allocate 64-cell data stack & 64-cell return stack per spawned task
64 CONSTANT TASK-STK-SZ

: _find_free_tid ( -- tid | -1 )
    MAX-TASKS 1 DO
        I TCB @ T-FREE = IF I UNLOOP EXIT THEN
    LOOP
    -1 ;

\ Wake any sleeping tasks whose wake cycle has arrived
VARIABLE _now
: _wake_sleepers
    CYCLES@ _now !
    MAX-TASKS 0 DO
        I TCB @ T-SLEEP = IF
            I TCB 3 + @ _now @ <= IF
                T-READY I TCB !
            THEN
        THEN
    LOOP ;

\ Find next READY task (round-robin from _cur_tid + 1)
: _next_ready ( -- tid )
    _wake_sleepers
    MAX-TASKS 1+ 1 DO
        _cur_tid @ I + MAX-TASKS MOD
        DUP TCB @ T-READY = IF UNLOOP EXIT THEN
        DROP
    LOOP
    \ If all other tasks are sleeping, wait a bit and retry
    _cur_tid @ ;

\ YIELD ( -- )  Cooperatively switch to the next READY task
: YIELD
    _cur_tid @
    _next_ready
    2DUP = IF 2DROP EXIT THEN
    DUP _cur_tid !
    SWAP TCB SWAP TCB SWITCH ;

\ TASK-SLEEP ( cycles -- )  Put current task to sleep for N cycles
: TASK-SLEEP
    CYCLES@ + _cur_tid @ TCB 3 + !
    T-SLEEP _cur_tid @ TCB !
    BEGIN
        _wake_sleepers
        _cur_tid @ TCB @ T-READY <>
    WHILE
        _cur_tid @ _next_ready
        2DUP <> IF
            DUP _cur_tid !
            SWAP TCB SWAP TCB SWITCH
        ELSE
            2DROP 1 SLEEP
        THEN
    REPEAT ;

\ TASK-EXIT ( -- )  Mark current task FREE and switch away
: TASK-EXIT
    T-FREE _cur_tid @ TCB !
    _cur_tid @
    BEGIN
        _next_ready
        2DUP =
    WHILE
        DROP 1 SLEEP
    REPEAT
    DUP _cur_tid !
    SWAP TCB SWAP TCB SWITCH ;

\ Trampoline executed by every newly spawned task:
\ Runs task XT (passed on its data stack), then calls TASK-EXIT
: (TASK-START) ( xt -- )
    EXECUTE
    TASK-EXIT ;

VARIABLE _v_task_start
' (TASK-START) _v_task_start !

\ SPAWN ( xt -- tid )  Create a new READY task executing xt
: SPAWN
    _find_free_tid DUP 0< IF NIP EXIT THEN
    >R                      \ R: tid; stack: ( xt )
    HERE TASK-STK-SZ +      \ dstack_top
    TASK-STK-SZ ALLOT
    HERE TASK-STK-SZ +      \ rstack_top
    TASK-STK-SZ ALLOT
    \ Stack: ( xt dtop rtop )
    DUP R@ TCB 5 + !
    OVER R@ TCB 4 + !
    \ Seed task's return stack with initial Forth IP = (TASK-START) body (xt + 2)
    1- _v_task_start @ 2 + OVER !
    R@ TCB 2 + !            \ saved FP = rtop - 1
    \ Seed task's data stack with xt
    1- SWAP OVER !          \ dtop - 1 holds xt
    R@ TCB 1 + !            \ saved SP = dtop - 1
    T-READY R@ TCB !
    R> ;

\ RUN-TASKS ( -- )  Yield until all spawned tasks (1..MAX-TASKS-1) finish
: _any_bg_tasks ( -- flag )
    MAX-TASKS 1 DO
        I TCB @ T-FREE <> IF TRUE UNLOOP EXIT THEN
    LOOP
    FALSE ;

: RUN-TASKS
    BEGIN _any_bg_tasks WHILE
        YIELD
    REPEAT ;

\ PS ( -- )  List all active tasks
: PS
    ." TID  STATE" CR
    MAX-TASKS 0 DO
        I TCB @ DUP T-FREE <> IF
            I 3 .R SPACE SPACE
            CASE
                T-READY OF ." READY"    ENDOF
                T-SLEEP OF ." SLEEPING" ENDOF
                ." UNKNOWN"
            ENDCASE CR
        ELSE
            DROP
        THEN
    LOOP ;

\ ----------------------------------------------------------------------------
\ 2. SoC Resource / Window Manager
\ ----------------------------------------------------------------------------
8 BUFFER: _win_owner        \ 0 = free, else tile ID mapped to window 0..7

: DEVS-INIT
    _win_owner 8 ERASE
    TILE-SHRAM 0 _win_owner + !
    TILE-MBOX0 1 _win_owner + ! ;

\ DEV-ACQUIRE ( tile base -- win addr | -1 0 )
: DEV-ACQUIRE
    8 2 DO
        I _win_owner + @ 0= IF
            OVER I _win_owner + !
            I ROT ROT MUX-MAP
            I DUP WIN-ADDR UNLOOP EXIT
        THEN
    LOOP
    2DROP -1 0 ;

\ DEV-RELEASE ( win -- )
: DEV-RELEASE
    DUP MUX-UNMAP
    0 SWAP _win_owner + ! ;

: DEVS
    ." WIN  TILE" CR
    8 0 DO
        I _win_owner + @ DUP 0<> IF
            I 3 .R SPACE SPACE HEX . DECIMAL CR
        ELSE
            DROP
        THEN
    LOOP ;

\ ----------------------------------------------------------------------------
\ 3. Simple RAM Filesystem (RAMFS)
\ ----------------------------------------------------------------------------
\ File entry layout (4 cells):
\   +0: used (0/1)
\   +1: name_addr (counted string)
\   +2: data_addr
\   +3: data_len

8 CONSTANT MAX-FILES
4 CONSTANT FENT-SIZE
MAX-FILES FENT-SIZE * BUFFER: _files

: FS-INIT
    _files MAX-FILES FENT-SIZE * ERASE ;

: FENT ( i -- addr )
    FENT-SIZE * _files + ;

: _copy_str ( c-addr u -- addr )
    HERE >R
    DUP ,
    BEGIN DUP 0> WHILE
        OVER @ ,
        SWAP 1+ SWAP 1-
    REPEAT
    2DROP R> ;

: _copy_raw ( c-addr u -- addr )
    HERE >R
    BEGIN DUP 0> WHILE
        OVER @ ,
        SWAP 1+ SWAP 1-
    REPEAT
    2DROP R> ;

\ FWRITE ( data-addr data-u name-addr name-u -- )  Create/save a file in RAMFS
: FWRITE
    MAX-FILES 0 DO
        I FENT @ 0= IF
            _copy_str I FENT 1+ !       \ name
            DUP I FENT 3 + !            \ len
            _copy_raw I FENT 2 + !      \ data
            1 I FENT !                  \ used = 1
            UNLOOP EXIT
        THEN
    LOOP
    2DROP 2DROP ." RAMFS full" CR ;

: _find_file ( name-addr name-u -- idx | -1 )
    MAX-FILES 0 DO
        I FENT @ IF
            I FENT 1+ @ COUNT
            2 PICK = IF
                2 PICK SWAP 2 PICK _streq IF
                    2DROP I UNLOOP EXIT
                THEN
            ELSE
                DROP
            THEN
        THEN
    LOOP
    2DROP -1 ;

: LS
    ." NAME             SIZE" CR
    MAX-FILES 0 DO
        I FENT @ IF
            I FENT 1+ @ COUNT DUP >R TYPE
            17 R> - SPACES
            I FENT 3 + @ . CR
        THEN
    LOOP ;

: CAT ( name-addr name-u -- )
    _find_file DUP 0< IF DROP ." Not found" CR EXIT THEN
    FENT DUP 2 + @ SWAP 3 + @ TYPE CR ;

: EXEC-FILE ( name-addr name-u -- )
    _find_file DUP 0< IF DROP ." Not found" CR EXIT THEN
    FENT DUP 2 + @ SWAP 3 + @ EVALUATE ;

\ ----------------------------------------------------------------------------
\ 4. Multi-Core SMP Job Dispatcher (Cores 1..N-1 running os/worker.masm)
\ ----------------------------------------------------------------------------
0 CONSTANT OP-HALT
1 CONSTANT OP-ADD
2 CONSTANT OP-SUB
3 CONSTANT OP-MUL
4 CONSTANT OP-XOR
5 CONSTANT OP-EXEC

SHRAM 256 +  CONSTANT SMP-JOBS  \ Job descriptors @ SHRAM + 0x100 (8 cells/slot)
SHRAM 1024 + CONSTANT SMP-CODE  \ Shared SRAM native kernel region @ SHRAM + 0x400
VARIABLE _smp_res_win
VARIABLE _smp_res_mb
VARIABLE _smp_next_slot
VARIABLE _smp_code_here
VARIABLE _saved_here

: SMP-INIT
    0 _smp_next_slot !
    SMP-CODE _smp_code_here !
    TILE-MBOX0 1+ 0 DEV-ACQUIRE \ Acquire Mailbox 1 (RES_MBOX)
    _smp_res_mb ! _smp_res_win ! ;

: _job_ptr ( slot -- addr )
    8 * SMP-JOBS + ;

\ SMP-SUBMIT ( op argA argB -- slot )  Dispatch built-in ALU job to any idle worker
: SMP-SUBMIT
    _smp_next_slot @ DUP 1+ 15 AND _smp_next_slot !
    DUP _job_ptr >R             \ ( op argA argB slot ) ( R: ptr )
    SWAP R@ 2 + !               \ ptr+2 = argB
    SWAP R@ 1+ !                \ ptr+1 = argA
    SWAP R> !                   \ ptr+0 = op
    DUP MBOX0! ;                \ notify workers via Mailbox 0

\ SMP-CALL ( code-addr argA argB -- slot )  Dispatch arbitrary native Shared-SRAM kernel
: SMP-CALL
    _smp_next_slot @ DUP 1+ 15 AND _smp_next_slot !
    DUP _job_ptr >R             \ ( code argA argB slot ) ( R: ptr )
    SWAP R@ 2 + !               \ ptr+2 = argB
    SWAP R@ 1+ !                \ ptr+1 = argA
    SWAP R@ 5 + !               \ ptr+5 = code-addr
    OP-EXEC R> !                \ ptr+0 = OP-EXEC
    DUP MBOX0! ;

\ Shared-SRAM Native Kernel Compiler:
\   SMP-KERNEL ( -- code-addr )  Switch HERE to Shared SRAM to emit native instructions
\   END-KERNEL ( -- )            Emit #RP -> IP return and restore local HERE
: SMP-KERNEL ( -- code-addr )
    HERE _saved_here !
    _smp_code_here @ DUP 65 ! ;

: END-KERNEL ( -- )
    0 0 1 rIP rRP SWI1,         \ #RP -> IP (return to worker .finish)
    HERE _smp_code_here !
    _saved_here @ 65 ! ;

\ SMP-WAIT ( -- worker-id result )  Wait for next completed job from any worker
: SMP-WAIT
    _smp_res_mb @ MBOX@         \ blocks until a worker posts completed slot
    _job_ptr
    DUP 4 + @ SWAP 3 + @ ;      \ ( worker-id result )

\ SMP-SHUTDOWN ( -- )  Send OP-HALT to every worker core (1..CORE-COUNT-1)
: SMP-SHUTDOWN
    CORE-COUNT 1 ?DO
        OP-HALT 0 0 SMP-SUBMIT DROP
    LOOP ;

: CORES
    ." Core " CORE-ID . ." of " CORE-COUNT . ." (" CORE-COUNT 1- . ." workers)" CR ;

\ ----------------------------------------------------------------------------
\ 5. Persistent Block Storage Helper (via Tile 0x400 / -B disk.img)
\ ----------------------------------------------------------------------------
VARIABLE _blk_win
VARIABLE _blk_addr

: DISK-INIT
    TILE-BLK 0 DEV-ACQUIRE
    _blk_addr ! _blk_win ! ;

\ Write a string (c-addr u) to block LBA as [len, c0, c1, ...]
: DISK-WRITE-STR ( c-addr u lba -- )
    >R
    DUP _blk_addr @ BLK-BUF !
    _blk_addr @ BLK-BUF 1+ SWAP MOVE
    R> _blk_addr @ BLK-WRITE ;

\ Read a string from block LBA into buffer -> ( c-addr u )
: DISK-READ-STR ( lba -- c-addr u )
    _blk_addr @ BLK-READ
    _blk_addr @ BLK-BUF COUNT ;

\ ----------------------------------------------------------------------------
\ 6. System Info & Boot
\ ----------------------------------------------------------------------------
: UPTIME
    ." Cycles: " CYCLES@ U. CR ;

: MEMINFO
    ." HERE: " HERE . ."  UNUSED: " UNUSED . CR ;

: OS-BOOT
    SCHED-INIT
    DEVS-INIT
    FS-INIT
    SMP-INIT
    DISK-INIT
    ." === MAYN-OS v0.3 (" _BITS . ." -bit, " CORE-COUNT . ." cores) ===" CR ;
