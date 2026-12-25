\ MAYN64 Instruction Emitters (only 64-bit-specific Forth file!)

\ SWI1, ( drs srs lit dst src -- )  Emit 64-bit single-word instruction
: SWI1,
    20236 ! 20235 ! 20234 ! 20233 ! 20232 !
    1 63 LSHIFT
    20232 @ 60 LSHIFT OR
    20233 @ 57 LSHIFT OR
    20234 @ 56 LSHIFT OR
    20235 @ 16777215 AND 32 LSHIFT OR
    20236 @ 4294967295 AND OR
    , ;

\ SWI0, ( drs srs lit dst src -- )  Emit 128-bit double-word instruction
: SWI0,
    20236 ! 20235 ! 20234 ! 20233 ! 20232 !
    20232 @ 60 LSHIFT
    20233 @ 57 LSHIFT OR
    20234 @ 56 LSHIFT OR
    20235 @ 1 56 LSHIFT 1 - AND OR
    ,
    20236 @ , ;
