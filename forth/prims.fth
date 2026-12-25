\ Shared Native Primitives & Control Flow (identical for MAYN64 and MAYN32)

\ NEXT, emits the 3-instruction DTC inner interpreter
: NEXT,
    0 0 1 rRB 64 SWI1,          \ #VAR_IP -> RB
    0 rRB >REL 0 64 1 SWI1,     \ RB+1    -> VAR_IP
    0 rRB >REL 1 rIP 0 SWI1, ;  \ #RB+0   -> IP

: END-CODE NEXT, ;

\ Native BRANCH and IP-relative 0BRANCH (VAR_TMP = 75 in unified boot.masm)
CODE BRANCH
    HERE 20230 !
    0 0 1 rRB 64 SWI1,
    0 rRB >REL 1 64 0 SWI1,
END-CODE

CODE 0BRANCH
    HERE 20231 !
    0 0 1 rRB 64 SWI1,
    0 rRB >REL 0 64 1 SWI1,
    0 rRB >REL 1 75 0 SWI1,
    0 rSP >REL 1 rRC 0 SWI1,
    0 rSP >REL 0 rSP 1 SWI1,
    0 rIP >REL 0 rRA 4 SWI1,
    0 rIP >REL 0 rRB 2 SWI1,
    0 0 1 rIP rSW SWI1,
    0 0 1 64 75 SWI1,
END-CODE

: XT-BRANCH  20230 @ ;
: XT-0BRANCH 20231 @ ;
: XT-LIT     68 @ ;
: XT-EXIT    69 @ ;
: SP@        2 @ ;

\ Structured control flow
: IF XT-0BRANCH , HERE 0 , ; IMMEDIATE
: THEN HERE SWAP ! ; IMMEDIATE
: ELSE XT-BRANCH , HERE 0 , SWAP HERE SWAP ! ; IMMEDIATE
: BEGIN HERE ; IMMEDIATE
: UNTIL XT-0BRANCH , , ; IMMEDIATE
: AGAIN XT-BRANCH , , ; IMMEDIATE
: WHILE XT-0BRANCH , HERE 0 , ; IMMEDIATE
: REPEAT SWAP XT-BRANCH , , HERE SWAP ! ; IMMEDIATE

\ Parenthesized comments (written literately with BEGIN/IF/THEN/AGAIN)
: ( BEGIN KEY DUP 41 = IF DROP EXIT THEN 0= IF EXIT THEN AGAIN ; IMMEDIATE

\ Native stack & return-stack primitives

\ DUP ( x -- x x )
CODE DUP
    0 rSP >REL 1 rRA 0 SWI1,    \ #SP+0 -> RA
    0 rSP >REL 0 rSP -1 SWI1,   \ SP-1  -> SP
    rSP >REL 0 1 0 rRA SWI1,    \ #RA   -> SP+0
END-CODE

\ DROP ( x -- )
CODE DROP
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
END-CODE

\ SWAP ( a b -- b a )
CODE SWAP
    0 rSP >REL 1 rRA 0 SWI1,    \ #SP+0 -> RA
    0 rSP >REL 1 rRB 1 SWI1,    \ #SP+1 -> RB
    rSP >REL 0 1 0 rRB SWI1,    \ #RB   -> SP+0
    rSP >REL 0 1 1 rRA SWI1,    \ #RA   -> SP+1
END-CODE

\ OVER ( a b -- a b a )
CODE OVER
    0 rSP >REL 1 rRA 1 SWI1,    \ #SP+1 -> RA
    0 rSP >REL 0 rSP -1 SWI1,   \ SP-1  -> SP
    rSP >REL 0 1 0 rRA SWI1,    \ #RA   -> SP+0
END-CODE

\ ROT ( a b c -- b c a )
CODE ROT
    0 rSP >REL 1 rRA 2 SWI1,    \ #SP+2 -> RA (a)
    0 rSP >REL 1 rRB 1 SWI1,    \ #SP+1 -> RB (b)
    0 rSP >REL 1 rRC 0 SWI1,    \ #SP+0 -> RC (c)
    rSP >REL 0 1 2 rRB SWI1,    \ #RB   -> SP+2
    rSP >REL 0 1 1 rRC SWI1,    \ #RC   -> SP+1
    rSP >REL 0 1 0 rRA SWI1,    \ #RA   -> SP+0
END-CODE

\ >R ( x -- ) ( R: -- x )
CODE >R
    0 rSP >REL 1 rRA 0 SWI1,    \ #SP+0 -> RA
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
    0 rFP >REL 0 rFP -1 SWI1,   \ FP-1  -> FP
    rFP >REL 0 1 0 rRA SWI1,    \ #RA   -> FP+0
END-CODE

\ R> ( -- x ) ( R: x -- )
CODE R>
    0 rFP >REL 1 rRA 0 SWI1,    \ #FP+0 -> RA
    0 rFP >REL 0 rFP 1 SWI1,    \ FP+1  -> FP
    0 rSP >REL 0 rSP -1 SWI1,   \ SP-1  -> SP
    rSP >REL 0 1 0 rRA SWI1,    \ #RA   -> SP+0
END-CODE

\ R@ ( -- x ) ( R: x -- x )
CODE R@
    0 rFP >REL 1 rRA 0 SWI1,    \ #FP+0 -> RA
    0 rSP >REL 0 rSP -1 SWI1,   \ SP-1  -> SP
    rSP >REL 0 1 0 rRA SWI1,    \ #RA   -> SP+0
END-CODE

\ EXECUTE ( xt -- )  Pop XT and jump directly without NEXT
CODE EXECUTE
    0 rSP >REL 1 rRB 0 SWI1,    \ #SP+0 -> RB
    0 rSP >REL 0 rSP 1 SWI1,    \ SP+1  -> SP
    0 0 1 rIP rRB SWI1,         \ #RB   -> IP
