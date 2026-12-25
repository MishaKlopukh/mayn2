.( === MAYN-Forth SoC Module Test ===) CR

\ 1. Timer & blocking SLEEP
CYCLES@ 50 SLEEP CYCLES@ SWAP - 50 >= . CR

\ 2. Shared SRAM & atomic test-and-set LOCK (65535 cells, LOCK at offset 65535)
65535 SHRAM-LOCK
1234 SHRAM !
SHRAM @ . CR
65535 SHRAM-UNLOCK

\ 3. Default Mailbox 0 (Window 1 @ 0x20000)
77 MBOX0!
MBOX0-COUNT .
MBOX0@ . CR

\ 4. Dynamically provision Mailbox 1 (tile 0x201) onto Window 2
2 TILE-MBOX0 1+ 0 MUX-MAP
99 2 WIN-ADDR MBOX!
2 WIN-ADDR MBOX@ . CR
2 MUX-UNMAP

\ 5. Dynamically provision Shared UART (tile 0x300) onto Window 3
3 TILE-UART 0 MUX-MAP
83 3 WIN-ADDR !   \ 'S'
10 3 WIN-ADDR !   \ '\n'
3 MUX-UNMAP

BYE
