\ MAYN32 Instruction Emitters (only 32-bit-specific Forth file!)

\ SWI1, ( drs srs lit dst src -- )  Emit 32-bit single-word instruction
: SWI1,
    20236 ! 20235 ! 20234 ! 20233 ! 20232 !
    1 31 LSHIFT
    20232 @ 28 LSHIFT OR
    20233 @ 25 LSHIFT OR
    20234 @ 24 LSHIFT OR
    20235 @ 4095 AND 12 LSHIFT OR
    20236 @ 4095 AND OR
    , ;

\ SWI0, ( drs srs lit dst src -- )  Emit 64-bit double-word instruction
: SWI0,
    20236 ! 20235 ! 20234 ! 20233 ! 20232 !
    20232 @ 28 LSHIFT
    20233 @ 25 LSHIFT OR
    20234 @ 24 LSHIFT OR
    20235 @ 16777215 AND OR
    ,
    20236 @ , ;
