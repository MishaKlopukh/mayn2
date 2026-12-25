\ MAYN-OS Automated Test (Multitasking, RAMFS, Resource Manager)
OS-BOOT

\ 1. Cooperative Multitasking: two interleaved tasks using YIELD & TASK-SLEEP
: TASK-A
    3 0 DO
        ." [A:" I . ." ] "
        YIELD
    LOOP ;

: TASK-B
    3 0 DO
        ." [B:" I . ." ] "
        20 TASK-SLEEP
    LOOP ;

' TASK-A SPAWN DROP
' TASK-B SPAWN DROP
PS
RUN-TASKS
CR

\ 1b. Preemptive Multitasking: two tight CPU-hog loops with ZERO YIELD!
VARIABLE _cnt_a
VARIABLE _cnt_b
VARIABLE _last_b
VARIABLE _interleaves
0 _cnt_a !  0 _cnt_b !  0 _last_b !  0 _interleaves !

: CPU-HOG-A
    40 0 DO
        1 _cnt_a +!
        _cnt_b @ DUP _last_b @ <> IF
            _last_b !
            1 _interleaves +!
        ELSE
            DROP
        THEN
    LOOP ;

: CPU-HOG-B
    40 0 DO
        1 _cnt_b +!
    LOOP ;

: TEST-PREEMPT
    250 PREEMPT-ON
    ['] CPU-HOG-A SPAWN DROP
    ['] CPU-HOG-B SPAWN DROP
    RUN-TASKS
    PREEMPT-OFF
    ." Preempt: A=" _cnt_a @ . ." B=" _cnt_b @ .
    ." interleaves=" _interleaves @ . ." irq_ticks=" IRQ-TICKS@ . CR ;
TEST-PREEMPT

\ 2. RAMFS: write files, list, read, and execute a stored Forth script
: SETUP-FS
    S" Hello from MAYN-OS RAMFS!" S" readme.txt" FWRITE
    S" 6 7 * . CR"                S" calc.fth"   FWRITE ;
SETUP-FS
LS
: TEST-FS
    S" readme.txt" CAT
    ." Script output: " S" calc.fth" EXEC-FILE ;
TEST-FS

\ 3. Multi-Core SMP Job Dispatch across Worker Cores (Cores 1..3)
: TEST-SMP
    CORES
    OP-MUL  6  7 SMP-SUBMIT DROP
    OP-ADD 19 23 SMP-SUBMIT DROP
    OP-SUB 99 57 SMP-SUBMIT DROP
    OP-XOR 45  7 SMP-SUBMIT DROP
    4 0 DO
        SMP-WAIT
        SWAP ." [Core " . ." ] result = " . CR
    LOOP ;
TEST-SMP

\ 3b. Arbitrary-Code SMP Kernel: compile (argA*argA + argB) into Shared SRAM & run on workers!
SMP-KERNEL
    0 rSP >REL 1 16 1 SWI1,     \ #SP+1 -> ALU_A (argA)
    0 rSP >REL 1 17 1 SWI1,     \ #SP+1 -> ALU_B (argA)
    0 0 1 16 22 SWI1,           \ #ALU_MUL -> ALU_A (argA*argA)
    0 rSP >REL 1 17 2 SWI1,     \ #SP+2 -> ALU_B (argB)
    0 0 1 rFP 20 SWI1,          \ #ALU_ADD -> FP (result)
END-KERNEL
CONSTANT K-SQPLUS

: TEST-SMP-CODE
    K-SQPLUS  6  6 SMP-CALL DROP    \ 6*6 + 6 = 42
    K-SQPLUS 10 23 SMP-CALL DROP    \ 10*10 + 23 = 123
    2 0 DO
        SMP-WAIT
        SWAP ." [Core " . ." ] K-SQPLUS = " . CR
    LOOP ;
TEST-SMP-CODE

\ 4. Dynamic SoC Resource Manager: acquire Mailbox 2, use it, release it
TILE-MBOX0 2 + 0 DEV-ACQUIRE
DEVS
DUP 321 SWAP MBOX!
DUP MBOX@ ." MBOX2: " . CR
DROP DEV-RELEASE

\ 5. Persistent Block Storage: write string to LBA 0 (survives reboot!)
: TEST-DISK
    S" Survived reboot on MAYN disk!" 0 DISK-WRITE-STR ;
TEST-DISK

SMP-SHUTDOWN
UPTIME
MEMINFO
BYE
