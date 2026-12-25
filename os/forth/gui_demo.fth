\ ============================================================================
\ MAYN-OS Interactive Desktop GUI Demo (os/gui_demo.fth)
\ Run live:  make run-gui
\ Run test:  make test-gui
\ ============================================================================

VARIABLE _gui_count
VARIABLE _gui_running
VARIABLE _paint_col
VARIABLE _canvas_dirty

0 _gui_count !
1 _gui_running !
COL-ACCENT _paint_col !

\ Persistent 96x96 paint canvas buffer in RAM (starts filled with dark slate)
96 CONSTANT CAN-W
96 CONSTANT CAN-H
146 CONSTANT CAN-X
42  CONSTANT CAN-Y
CAN-W CAN-H * BUFFER: _canvas

: CANVAS-CLEAR
    CAN-W CAN-H * 0 DO
        COL-BAR _canvas I + !
    LOOP ;

: CANVAS-DOT ( mx my -- )
    CAN-Y - SWAP CAN-X - SWAP   \ ( cx cy )
    2DUP 0 >= SWAP 0 >= AND IF
        2DUP CAN-H < SWAP CAN-W < AND IF
            2DUP CAN-W * + _canvas + _paint_col @ SWAP !
            \ 2x2 brush for crisp visibility
            DUP 1+ CAN-H < IF
                OVER 1+ CAN-W < IF
                    2DUP 1+ CAN-W * + _canvas + _paint_col @ SWAP !
                    2DUP CAN-W * + 1+ _canvas + _paint_col @ SWAP !
                    1+ CAN-W * + 1+ _canvas + _paint_col @ SWAP !
                    EXIT
                THEN
            THEN
        THEN
    THEN
    2DROP ;

: CANVAS-BLIT
    CAN-H 0 DO
        CAN-W 0 DO
            _canvas J CAN-W * I + + @
            CAN-X I + CAN-Y J + GUI-PIXEL!
        LOOP
    LOOP ;

: GUI-REDRAW
    COL-DESKTOP GUI-CLEAR

    \ Top Status Bar
    0 0 256 14 COL-BAR GUI-RECT
    S" MAYN-OS Desktop" 4 3 COL-ACCENT COL-NONE GUI-TEXT
    S" Q:Quit" 204 3 COL-YELLOW COL-NONE GUI-TEXT

    \ Window 1: Interactive Counter & Buttons
    S" Counter" 8 24 124 128 GUI-WINDOW
    S" Value:" 16 44 COL-TEXT COL-NONE GUI-TEXT
    _gui_count @ 72 44 COL-GREEN COL-NONE GUI-NUM
    S" +1"    16 64  48 15 COL-BTN    GUI-BUTTON
    S" -1"    72 64  48 15 COL-BTN    GUI-BUTTON
    S" CLR"   16 86  48 15 COL-BTN-HI GUI-BUTTON
    S" QUIT"  72 86  48 15 COL-RED    GUI-BUTTON
    S" Keys: + - c q" 16 112 COL-TEXT COL-NONE GUI-TEXT
    S" Click buttons" 16 126 COL-ACCENT COL-NONE GUI-TEXT

    \ Window 2: Paint Canvas + Color Swatches
    S" Paint" 140 24 108 150 GUI-WINDOW
    CANVAS-BLIT
    146 144 20 12 COL-ACCENT GUI-RECT
    170 144 20 12 COL-GREEN  GUI-RECT
    194 144 20 12 COL-YELLOW GUI-RECT
    218 144 20 12 COL-RED    GUI-RECT

    \ Footer with live mouse coordinates
    0 178 256 14 COL-BAR GUI-RECT
    S" Mouse X:" 4 181 COL-TEXT COL-NONE GUI-TEXT
    IN@ IN-MX@ 70 181 COL-WHITE COL-NONE GUI-NUM
    S" Y:" 104 181 COL-TEXT COL-NONE GUI-TEXT
    IN@ IN-MY@ 122 181 COL-WHITE COL-NONE GUI-NUM

    \ Mouse cursor on top
    IN@ IN-MX@ IN@ IN-MY@ GUI-CURSOR
    GUI-PRESENT ;

: HANDLE-CLICK ( mx my -- )
    2DUP 16 64 48 15 IN-RECT? IF 1 _gui_count +! 2DROP EXIT THEN
    2DUP 72 64 48 15 IN-RECT? IF -1 _gui_count +! 2DROP EXIT THEN
    2DUP 16 86 48 15 IN-RECT? IF 0 _gui_count ! CANVAS-CLEAR 2DROP EXIT THEN
    2DUP 72 86 48 15 IN-RECT? IF 0 _gui_running ! 2DROP EXIT THEN
    2DUP 146 144 20 12 IN-RECT? IF COL-ACCENT _paint_col ! 2DROP EXIT THEN
    2DUP 170 144 20 12 IN-RECT? IF COL-GREEN  _paint_col ! 2DROP EXIT THEN
    2DUP 194 144 20 12 IN-RECT? IF COL-YELLOW _paint_col ! 2DROP EXIT THEN
    2DUP 218 144 20 12 IN-RECT? IF COL-RED    _paint_col ! 2DROP EXIT THEN
    2DUP CAN-X CAN-Y CAN-W CAN-H IN-RECT? IF CANVAS-DOT EXIT THEN
    2DROP ;

: HANDLE-KEY ( key -- )
    DUP 113 = IF 0 _gui_running ! DROP EXIT THEN  \ 'q'
    DUP 27  = IF 0 _gui_running ! DROP EXIT THEN  \ ESC
    DUP 43  = IF 1 _gui_count +!  DROP EXIT THEN  \ '+'
    DUP 61  = IF 1 _gui_count +!  DROP EXIT THEN  \ '='
    DUP 45  = IF -1 _gui_count +! DROP EXIT THEN  \ '-'
    DUP 99  = IF 0 _gui_count ! CANVAS-CLEAR DROP EXIT THEN \ 'c'
    DROP ;

: HANDLE-EVENT ( ev -- )
    DUP EV-TYPE
    DUP EV-QUIT = IF 2DROP 0 _gui_running ! EXIT THEN
    DUP EV-KEY-DOWN = IF DROP EV-KEY HANDLE-KEY EXIT THEN
    DUP EV-MOUSE-DOWN = IF DROP DUP EV-MX SWAP EV-MY HANDLE-CLICK EXIT THEN
    DUP EV-MOUSE-MOVE = IF
        DROP IN@ IN-MBTN@ 1 AND IF
            DUP EV-MX SWAP EV-MY CANVAS-DOT
        ELSE
            DROP
        THEN
        EXIT
    THEN
    2DROP ;

: GUI-RUN
    GUI-INIT
    CANVAS-CLEAR
    1 _gui_running !
    GUI-REDRAW
    BEGIN _gui_running @ WHILE
        IN@ IN-WAIT HANDLE-EVENT
        BEGIN IN@ IN-COUNT 0> _gui_running @ AND WHILE
            IN@ IN-POP HANDLE-EVENT
        REPEAT
        GUI-REDRAW
    REPEAT ;

\ Automated headless test: injects clicks, paint strokes, and 'q', verifies state!
: GUI-TEST
    GUI-INIT
    CANVAS-CLEAR
    0 _gui_count !
    1 _gui_running !
    \ Inject: click [+1] twice at (30, 70), select YELLOW swatch (200, 150),
    \ paint at (180, 80) and (190, 90), press '+' key, then press 'q' to quit
    30 70 1 PACK-CLICK  IN@ IN-INJECT
    30 70 1 PACK-CLICK  IN@ IN-INJECT
    200 150 1 PACK-CLICK IN@ IN-INJECT
    180 80 1 PACK-CLICK IN@ IN-INJECT
    190 90 1 PACK-CLICK IN@ IN-INJECT
    43 PACK-KEY         IN@ IN-INJECT
    113 PACK-KEY        IN@ IN-INJECT
    GUI-REDRAW
    BEGIN _gui_running @ WHILE
        IN@ IN-WAIT HANDLE-EVENT
        GUI-REDRAW
    REPEAT
    ." GUI Test: count=" _gui_count @ .
    ." pixel=" 180 80 GUI-PIXEL@ HEX . DECIMAL
    ." frames=" FB@ 3 + @ . CR ;
