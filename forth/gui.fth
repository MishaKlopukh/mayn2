\ ============================================================================
\ MAYN-GUI: Lightweight Windowing & 2D Graphics Toolkit (forth/gui.fth)
\ Requires: forth/soc.fth + os/maynos.fth (for DEV-ACQUIRE)
\ ============================================================================

\ --- Color Palette (24-bit RGB: 0x00RRGGBB, 0x01000000 = transparent) ---
: RGB ( r g b -- col )
    SWAP 8 LSHIFT OR SWAP 16 LSHIFT OR ;

16777216        CONSTANT COL-NONE
 24  36  51 RGB CONSTANT COL-DESKTOP
 14  22  33 RGB CONSTANT COL-BAR
 35  48  66 RGB CONSTANT COL-WIN
 46  74 110 RGB CONSTANT COL-TITLE
 74 112 158 RGB CONSTANT COL-BORDER
232 240 248 RGB CONSTANT COL-TEXT
 54  75 102 RGB CONSTANT COL-BTN
 78 110 150 RGB CONSTANT COL-BTN-HI
 56 189 248 RGB CONSTANT COL-ACCENT
 34 197  94 RGB CONSTANT COL-GREEN
239  68  68 RGB CONSTANT COL-RED
250 204  21 RGB CONSTANT COL-YELLOW
255 255 255 RGB CONSTANT COL-WHITE
  0   0   0 RGB CONSTANT COL-BLACK

VARIABLE _fb_win
VARIABLE _fb_addr
VARIABLE _in_win
VARIABLE _in_addr

: GUI-INIT ( -- )
    TILE-FB    0 DEV-ACQUIRE _fb_addr ! _fb_win !
    TILE-INPUT 0 DEV-ACQUIRE _in_addr ! _in_win ! ;

: FB@ ( -- addr ) _fb_addr @ ;
: IN@ ( -- addr ) _in_addr @ ;

: GUI-CLEAR   ( color -- )               FB@ FB-CLEAR ;
: GUI-PRESENT ( -- )                     FB@ FB-PRESENT ;
: GUI-PIXEL!  ( color x y -- )           FB@ FB-PIXEL! ;
: GUI-PIXEL@  ( x y -- color )           FB@ FB-PIXEL@ ;
: GUI-RECT    ( x y w h color -- )       FB@ FB-RECT ;
: GUI-TEXT    ( c-addr u x y fg bg -- )  FB@ FB-TEXT ;

\ Outlined 1px rectangle: ( x y w h color -- )
VARIABLE _bx  VARIABLE _by  VARIABLE _bw  VARIABLE _bh  VARIABLE _bc
: GUI-BOX ( x y w h color -- )
    _bc ! _bh ! _bw ! _by ! _bx !
    _bx @ _by @ _bw @ 1 _bc @ GUI-RECT
    _bx @ _by @ _bh @ + 1- _bw @ 1 _bc @ GUI-RECT
    _bx @ _by @ 1 _bh @ _bc @ GUI-RECT
    _bx @ _bw @ + 1- _by @ 1 _bh @ _bc @ GUI-RECT ;

\ Titled window with drop shadow: ( c-addr u x y w h -- )
VARIABLE _wx  VARIABLE _wy  VARIABLE _ww  VARIABLE _wh
: GUI-WINDOW ( c-addr u x y w h -- )
    _wh ! _ww ! _wy ! _wx !
    \ Drop shadow
    _wx @ 2 + _wy @ 2 + _ww @ _wh @ COL-BLACK GUI-RECT
    \ Body + border
    _wx @ _wy @ _ww @ _wh @ COL-WIN GUI-RECT
    _wx @ _wy @ _ww @ _wh @ COL-BORDER GUI-BOX
    \ Title bar
    _wx @ 1+ _wy @ 1+ _ww @ 2 - 12 COL-TITLE GUI-RECT
    \ Title text
    _wx @ 5 + _wy @ 3 + COL-WHITE COL-NONE GUI-TEXT ;

\ Clickable button: ( c-addr u x y w h bg -- )
VARIABLE _btx  VARIABLE _bty  VARIABLE _btw  VARIABLE _bth  VARIABLE _btbg
: GUI-BUTTON ( c-addr u x y w h bg -- )
    _btbg ! _bth ! _btw ! _bty ! _btx !
    _btx @ _bty @ _btw @ _bth @ _btbg @ GUI-RECT
    _btx @ _bty @ _btw @ _bth @ COL-BORDER GUI-BOX
    _btx @ 4 + _bty @ 3 + COL-WHITE COL-NONE GUI-TEXT ;

\ Hit test: ( mx my x y w h -- flag )
VARIABLE _hx  VARIABLE _hy  VARIABLE _hw  VARIABLE _hh
: IN-RECT? ( mx my x y w h -- flag )
    _hh ! _hw ! _hy ! _hx !
    DUP _hy @ >= SWAP _hy @ _hh @ + < AND
    SWAP
    DUP _hx @ >= SWAP _hx @ _hw @ + < AND
    AND ;

\ Format signed integer and draw at ( n x y fg bg -- )
VARIABLE _nx  VARIABLE _ny  VARIABLE _nfg  VARIABLE _nbg
: GUI-NUM ( n x y fg bg -- )
    _nbg ! _nfg ! _ny ! _nx !
    DUP 0< IF NEGATE 1 ELSE 0 THEN >R
    0 <# #S R> IF 45 HOLD THEN #>
    _nx @ _ny @ _nfg @ _nbg @ GUI-TEXT ;

\ Draw a crisp 7x7 arrow mouse cursor at ( x y -- )
VARIABLE _cx  VARIABLE _cy
: GUI-CURSOR ( x y -- )
    _cy ! _cx !
    _cx @     _cy @     1 7 COL-WHITE GUI-RECT
    _cx @ 1+  _cy @ 1+  1 5 COL-WHITE GUI-RECT
    _cx @ 2 + _cy @ 2 + 1 4 COL-WHITE GUI-RECT
    _cx @ 3 + _cy @ 3 + 1 3 COL-WHITE GUI-RECT
    _cx @ 4 + _cy @ 4 + 1 2 COL-WHITE GUI-RECT
    _cx @     _cy @     1 1 COL-ACCENT GUI-RECT ;

\ Pack a synthetic mouse click or key event (for automated tests)
: PACK-CLICK ( x y btn -- ev )
    16 LSHIFT SWAP 8 LSHIFT OR OR EV-MOUSE-DOWN 24 LSHIFT OR ;

: PACK-KEY ( ch -- ev )
    EV-KEY-DOWN 24 LSHIFT OR ;
