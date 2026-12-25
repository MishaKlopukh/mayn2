\ ============================================================================
\ MAYN-OS v0.4 — Preemptive & Cooperative Multi-Core Forth OS (MAYN64 & MAYN32)
\ Requires: pre.fth, arch64/32.fth, prims.fth, core.fth, soc.fth
\ ============================================================================

\ ----------------------------------------------------------------------------
\ 1. Native Context Switcher, Preemptive Timer-IRQ ISR & Task Scheduler
\ ----------------------------------------------------------------------------
\ TCB layout (8 cells per task):
\   +0: state      (0 = FREE, 1 = READY, 2 = SLEEPING)
\   +1: saved SP
\   +2: saved FP
\   +3: wake_at    (cycle target when SLEEPING)
\   +4: dstack_top
\   +5: rstack_top
\   +6: ctx_mode   (0 = COOP, 1 = PREEMPT)
\   +7: ticks      (timer IRQ ticks charged to this task)

8 CONSTANT MAX-TASKS
8 CONSTANT TCB-SIZE
0 CONSTANT T-FREE
1 CONSTANT T-READY
2 CONSTANT T-SLEEP

MAX-TASKS TCB-SIZE * BUFFER: _tcbs
VARIABLE _cur_tid
VARIABLE _preempt_en
VARIABLE _preempt_q
VARIABLE _irq_ticks
VARIABLE _isr_cur_tid
VARIABLE _isr_try_tid
VARIABLE _isr_cnt

0 _cur_tid !
0 _preempt_en !
0 _preempt_q !
0 _irq_ticks !

: TCB ( tid -- addr )
    TCB-SIZE * _tcbs + ;

: IRQ-OFF ( -- )
    0 INT-ENABLE ! ;

: IRQ-ON ( -- )
    _preempt_en @ IF
        1 INT-PEND !
        _preempt_q @ INT-PERIOD !
        1 INT-ENABLE !
    THEN ;

: IRQ-TICKS@ ( -- n )
    _irq_ticks @ ;

\ Shared native routine: resume a preempted task whose SP & FP are loaded.
\ FP points to 9-word frame: [0:RA, 1:RB, 2:RC, 3:RP, 4:saved_ip, 5:ALU_A, 6:ALU_B, 7:VAR_IP, 8:VAR_TMP]
CREATE _resume_preempt
    0 rFP >REL 1 75 8 SWI1,     \ #FP+8 -> VAR_TMP (75)
    0 rFP >REL 1 64 7 SWI1,     \ #FP+7 -> VAR_IP  (64)
    0 rFP >REL 1 17 6 SWI1,     \ #FP+6 -> ALU_B   (17)
    0 rFP >REL 1 16 5 SWI1,     \ #FP+5 -> ALU_A   (16)
    0 rFP >REL 1 rRP 3 SWI1,    \ #FP+3 -> RP
    0 rFP >REL 1 rRC 2 SWI1,    \ #FP+2 -> RC
    0 rFP >REL 1 rRB 1 SWI1,    \ #FP+1 -> RB
    0 rFP >REL 1 rRA 0 SWI1,    \ #FP+0 -> RA
    0 rFP >REL 0 rFP 9 SWI1,    \ FP+9  -> FP
    0 rFP >REL 1 62 -5 SWI1,    \ #FP-5 -> INT_RETI (atomic RP-preserving return!)

\ Cooperative-to-preempted bridge: re-enables timer IRQ if _preempt_en != 0, then resumes
CREATE _switch_preempt
    0 0 1 rRC _preempt_en SWI0,     \ RC = *_preempt_en
    0 0 0 rRB _resume_preempt SWI0, \ RB = _resume_preempt (if RC == 0)
    0 rIP >REL 0 rRA 2 SWI1,        \ RA = IP + 2 (if RC != 0)
    0 0 1 rIP rSW SWI1,             \ branch
    0 0 0 58 1 SWI1,                \ 1 -> INT_PEND
    0 0 1 59 _preempt_q SWI0,       \ *_preempt_q -> INT_PERIOD (reset counter)
    0 0 0 57 1 SWI1,                \ 1 -> INT_ENABLE
    0 0 0 rIP _resume_preempt SWI0, \ jump to _resume_preempt

\ Hardware Timer-IRQ Preemptive Scheduler ISR (runs with in_irq = 1)
CREATE _preempt_isr
    \ 1. Push full 9-word machine context onto interrupted task's return stack
    0 rFP >REL 0 rFP -9 SWI1,       \ FP - 9 -> FP
    rFP >REL 0 1 0 rRA SWI1,        \ #RA -> FP+0
    rFP >REL 0 1 1 rRB SWI1,        \ #RB -> FP+1
    rFP >REL 0 1 2 rRC SWI1,        \ #RC -> FP+2
    rFP >REL 0 1 3 rRP SWI1,        \ #RP -> FP+3
    rFP >REL 0 1 4 61 SWI1,         \ #INT_SAVED_IP -> FP+4
    rFP >REL 0 1 5 16 SWI1,         \ #ALU_A -> FP+5
    rFP >REL 0 1 6 17 SWI1,         \ #ALU_B -> FP+6
    rFP >REL 0 1 7 64 SWI1,         \ #VAR_IP -> FP+7
    rFP >REL 0 1 8 75 SWI1,         \ #VAR_TMP -> FP+8

    \ 2. Clear pending timer IRQ (bit 0) and increment _irq_ticks
    0 0 0 58 1 SWI1,                \ 1 -> INT_PEND
    0 0 1 rRA _irq_ticks SWI0,      \ RA = *_irq_ticks
    0 rRA >REL 0 rRA 1 SWI1,        \ RA = RA + 1
    0 0 1 _irq_ticks rRA SWI0,      \ RA -> *_irq_ticks

    \ 3. Save current task SP, FP, ctx_mode=1 into cur_tcb and bump cur_tcb[7]
    0 0 1 rRA _cur_tid SWI0,        \ RA = *_cur_tid
    0 0 1 _isr_cur_tid rRA SWI0,    \ _isr_cur_tid = cur_tid
    0 0 1 16 rRA SWI1,              \ cur_tid -> ALU_A
    0 0 0 17 3 SWI1,                \ 3 -> ALU_B
    0 0 1 16 26 SWI1,               \ #ALU_SHL -> ALU_A (cur_tid * 8)
    0 0 0 17 _tcbs SWI0,            \ _tcbs -> ALU_B
    0 0 1 rRB 20 SWI1,              \ RB = cur_tcb
    rRB >REL 0 1 1 rSP SWI1,        \ cur_tcb[1] = SP
    rRB >REL 0 1 2 rFP SWI1,        \ cur_tcb[2] = FP
    rRB >REL 0 0 6 1 SWI1,          \ cur_tcb[6] = 1 (CTX-PREEMPT)
    0 rRB >REL 1 rRA 7 SWI1,        \ RA = cur_tcb[7]
    0 rRA >REL 0 rRA 1 SWI1,        \ RA++
    rRB >REL 0 1 7 rRA SWI1,        \ cur_tcb[7] = RA

    \ 4. Round-robin scan for next T-READY task (7 tries)
    0 0 1 rRA _isr_cur_tid SWI0,
    0 0 1 _isr_try_tid rRA SWI0,
    0 0 0 rRB 7 SWI1,
    0 0 1 _isr_cnt rRB SWI0,

HERE                                \ ( loop_addr )
    \ try_tid = (try_tid + 1) & 7
    0 0 1 rRA _isr_try_tid SWI0,
    0 rRA >REL 0 16 1 SWI1,         \ try_tid + 1 -> ALU_A
    0 0 0 17 7 SWI1,                \ 7 -> ALU_B
    0 0 1 rRA 23 SWI1,              \ RA = #ALU_AND
    0 0 1 _isr_try_tid rRA SWI0,

    \ try_tcb = _tcbs + (try_tid << 3)
    0 0 1 16 rRA SWI1,
    0 0 0 17 3 SWI1,
    0 0 1 16 26 SWI1,
    0 0 0 17 _tcbs SWI0,
    0 0 1 rRB 20 SWI1,              \ RB = try_tcb
    0 0 1 75 rRB SWI1,              \ VAR_TMP (75) = try_tcb

    \ If try_tcb[0] == T-READY (1) -> jump to _isr_found
    0 rRB >REL 1 16 0 SWI1,
    0 0 0 17 1 SWI1,
    0 0 1 rRC 29 SWI1,              \ RC = #ALU_EQ
    0 0 0 rRA 0 SWI0, HERE 1-       \ ( loop_addr found_patch )
    0 rIP >REL 0 rRB 2 SWI1,        \ RB = fallthrough
    0 0 1 rIP rSW SWI1,             \ if READY -> _isr_found

    \ Decrement _isr_cnt; if > 0 loop, else resume current task
    0 0 1 rRA _isr_cnt SWI0,
    0 rRA >REL 0 rRC -1 SWI1,
    0 0 1 _isr_cnt rRC SWI0,
    SWAP 0 0 0 rRA 4 ROLL SWI0,     \ ( found_patch ) emit jump target = loop_addr!
    0 0 0 rRB _resume_preempt SWI0,
    0 0 1 rIP rSW SWI1,

HERE SWAP !                         \ patch _isr_found target!
    \ Switch to try_tid (try_tcb is in VAR_TMP = 75)
    0 0 1 rRA _isr_try_tid SWI0,
    0 0 1 _cur_tid rRA SWI0,
    0 0 1 rRB 75 SWI1,              \ RB = next_tcb
    0 rRB >REL 1 rSP 1 SWI1,        \ SP = next_tcb[1]
    0 rRB >REL 1 rFP 2 SWI1,        \ FP = next_tcb[2]
    0 rRB >REL 1 rRC 6 SWI1,        \ RC = next_tcb[6] (ctx_mode)
    0 0 0 rRA _resume_preempt SWI0, \ if PREEMPT -> _resume_preempt
    0 rIP >REL 0 rRB 2 SWI1,        \ if COOP -> fallthrough
    0 0 1 rIP rSW SWI1,
    0 0 1 62 69 SWI1,               \ #VAR_XT_EXIT (69) -> INT_RETI (atomic COOP resume!)

\ Native context switch: ( old-tcb new-tcb -- )  Called with IRQ-OFF
CODE (SWITCH)
    0 rSP >REL 1 rRA 0 SWI1,        \ RA = new-tcb
    0 rSP >REL 1 rRB 1 SWI1,        \ RB = old-tcb
    0 rSP >REL 0 rSP 2 SWI1,        \ pop both args before saving SP
    rRB >REL 0 1 1 rSP SWI1,        \ old-tcb[1] = SP
    rRB >REL 0 1 2 rFP SWI1,        \ old-tcb[2] = FP
    rRB >REL 0 0 6 0 SWI1,          \ old-tcb[6] = 0 (CTX-COOP)
    0 rRA >REL 1 rSP 1 SWI1,        \ SP = new-tcb[1]
    0 rRA >REL 1 rFP 2 SWI1,        \ FP = new-tcb[2]
    0 rRA >REL 1 rRC 6 SWI1,        \ RC = new-tcb[6] (ctx_mode)
    0 0 0 rRA _switch_preempt SWI0, \ if PREEMPT -> _switch_preempt
    0 rIP >REL 0 rRB 2 SWI1,        \ if COOP -> NEXT,
    0 0 1 rIP rSW SWI1,
END-CODE

: SWITCH ( old-tcb new-tcb -- )
    (SWITCH) ;

\ PREEMPT-ON ( quantum -- )  Enable hardware timer-IRQ preemptive multitasking
: PREEMPT-ON ( quantum -- )
    IRQ-OFF
    _preempt_q !
    _preempt_isr INT-VEC !
    1 _preempt_en !
    IRQ-ON ;

\ PREEMPT-OFF ( -- )  Disable preemptive multitasking (back to cooperative)
: PREEMPT-OFF ( -- )
    0 _preempt_en !
    0 INT-ENABLE !
    0 INT-PERIOD ! ;

\ Initialize Task 0 (the boot/shell task)
: SCHED-INIT
    PREEMPT-OFF
    0 _irq_ticks !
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
    _cur_tid @ ;

\ YIELD ( -- )  Cooperatively switch to the next READY task
: YIELD
    IRQ-OFF
    _cur_tid @
    _next_ready
    2DUP = IF 2DROP IRQ-ON EXIT THEN
    DUP _cur_tid !
    SWAP TCB SWAP TCB SWITCH
    IRQ-ON ;

\ TASK-SLEEP ( cycles -- )  Put current task to sleep for N cycles
: TASK-SLEEP
    IRQ-OFF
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
            IRQ-OFF
        ELSE
            2DROP 1 SLEEP
        THEN
    REPEAT
    IRQ-ON ;

\ TASK-EXIT ( -- )  Mark current task FREE and switch away
: TASK-EXIT
    IRQ-OFF
    T-FREE _cur_tid @ TCB !
    _cur_tid @
    BEGIN
        _next_ready
        2DUP =
    WHILE
        DROP 1 SLEEP
    REPEAT
    DUP _cur_tid !
    SWAP TCB SWAP TCB SWITCH
    IRQ-ON ;

\ Trampoline executed by every newly spawned task:
\ Re-enables IRQs (if preemptive mode is active), runs xt, then calls TASK-EXIT
: (TASK-START) ( xt -- )
    IRQ-ON
    EXECUTE
    TASK-EXIT ;

VARIABLE _v_task_start
' (TASK-START) _v_task_start !

\ SPAWN ( xt -- tid )  Create a new READY task executing xt
: SPAWN
    IRQ-OFF
    _find_free_tid DUP 0< IF NIP IRQ-ON EXIT THEN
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
    0 R@ TCB 6 + !          \ ctx_mode = 0 (CTX-COOP)
    0 R@ TCB 7 + !          \ ticks = 0
    T-READY R@ TCB !
    R> IRQ-ON ;

\ RUN-TASKS ( -- )  Wait until all spawned tasks (1..MAX-TASKS-1) finish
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
    ." TID  STATE     TICKS" CR
    MAX-TASKS 0 DO
        I TCB @ DUP T-FREE <> IF
            I 3 .R SPACE SPACE
            CASE
                T-READY OF ." READY   " ENDOF
                T-SLEEP OF ." SLEEPING" ENDOF
                ." UNKNOWN "
            ENDCASE
            SPACE SPACE I TCB 7 + @ . CR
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
