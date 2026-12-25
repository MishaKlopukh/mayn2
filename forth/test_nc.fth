.( === MAYN-Forth Native-Code Compiler Benchmark ===) CR

\ 1. Correctness tests for :NC ... ;NC
:NC NC-SQPLUS ( a b -- a*a+b )
    SWAP DUP * +
;NC

6 6 NC-SQPLUS . CR          \ 42
10 23 NC-SQPLUS . CR        \ 123

:NC NC-SUM ( n -- 1+2+...+n )
    0 SWAP                  \ ( acc i )
    BEGIN
        SWAP OVER + SWAP 1-
        DUP 0=
    UNTIL
    DROP
;NC

10 NC-SUM . CR              \ 55
100 NC-SUM . CR             \ 5050

\ 2. Speedup Benchmark: DTC Forth vs Native :NC (sum 1..500)
: DTC-SUM ( n -- sum )
    0 SWAP
    BEGIN DUP 0> WHILE
        SWAP OVER + SWAP 1-
    REPEAT
    DROP ;

VARIABLE _t0
VARIABLE _t_dtc
VARIABLE _t_nc

: BENCH
    CYCLES@ _t0 !
    500 DTC-SUM DROP
    CYCLES@ _t0 @ - _t_dtc !

    CYCLES@ _t0 !
    500 NC-SUM DROP
    CYCLES@ _t0 @ - _t_nc !

    ." DTC cycles   : " _t_dtc @ U. CR
    ." Native cycles: " _t_nc  @ U. CR
    ." Speedup      : " _t_dtc @ _t_nc @ / . ." x" CR ;

BENCH
BYE
