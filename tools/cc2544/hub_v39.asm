; Bursts of large frames from the Hub's own CC2544: added to its v39 firmware by patch.py. The air
; protocol is that of fast_v72.asm (the remote's side) and of the nRF52840 dongle.
;
; The host gives a large frame in one exchange: 2D <owner> 0 0 <61 bytes>, the owner being the remote's
; number (0 to 5) and in the upper 4 bits a session, never 0. The 3rd or 4th byte back is 0xA0 + free
; slots. With none free, or for another owner than before (whose frames then go), the host has to
; come again; it may end the exchange after these 4 bytes. The pause between two bytes is needed
; for the first 4 only. A pending frame of ours for the host stays pending.
;
; When the remote of the waiting frames polls, the ACK of its next poll gets the offer
; 03 13 4E <number of the first> <session> <checksum>, and its poll 00 4E ... a burst: see fast_v72.asm.
;
; Free to use: XDATA 0x0460 to 0x061F, DATA 0x11 to 0x14 and 0x16 to 0x1F, and in the radio's memory the pages
; 3 and 4: 0x6000 to 0x607F with the page in RAMCFG. The stock code has ACK payloads in 1, 2 and 7, and no
; interrupt of it uses the pages. 5 is the radio's own (no link any more with frames there), 6 its receive FIFO.

slots   = 11                    ; the first 7 in XDATA, two in each page of the radio's memory
less    = 0xF5                  ; 256 - slots
most    = 0x049D                ; frames of one burst: the next ones are here before the next poll then
first   = 0x049E                ; 256 - ticks of 30.5 us to wait for the host's first frame
after   = 0x049F                ; ticks of that which are over at the end of a frame
ring    = 0x0460                ; 7 slots of 64 bytes, 61 used; the 4 above are after the first two
rin     = 0x16                  ; frames that came in, by the interrupt only
rout    = 0x17                  ; frames the remote confirmed; modulo 64 the number of the first one here
rfill   = 0x18                  ; slot to fill
rfirst  = 0x19                  ; slot of the first one
rown    = 0x1A
rreq    = 0x1B                  ; the owner the host wants
bk      = 0x1C                  ; the frame to look at, from the first one on
broom   = 0x1D                  ; frames the remote still has room for
bseq    = 0x1E
bmix    = 0x1F                  ; 0x40: this round's frames are XORed
bmaph   = 0x14                  ; which of the frames 9 to 16 from the first one on the remote has; R4: of 1 to 8
rshow   = 0x12                  ; rout as the host sees it: later, for its frames keep this processor busy
hold    = 0x13                  ; not 0: no frame of the host now, its transfer would delay the answer to the poll
bent    = 0x11                  ; address entry: low byte of its address
linkst  = 0x22                  ; stock: 0 with the remote on this channel, others while it looks for it
entry   = 0x2E                  ; stock: address entry of the received frame
RFF     = 0x61C5
TXLEN   = 0x61D0                ; bytes in the transmit FIFO
LLESTAT = 0x6188                ; bit 2: the radio does nothing
RAMCFG  = 0x61C0
FIFOCFG = 0x61C6

; called in place of 0x40CD at the start
hinit:  MOV DPTR,#most
        MOV A,#9
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0xCD
        MOVX @DPTR,A
        INC DPTR
        MOV A,#8
        MOVX @DPTR,A
        CLR A
        MOV rshow,A
        MOV hold,A
        MOV rin,A
        MOV rout,A
        MOV rfill,A
        MOV rfirst,A
        MOV rown,A
        MOV rreq,A
        MOV bseq,A
        LJMP 0x40CD

page0:  CLR A
topage: MOV DPTR,#RAMCFG
        MOVX @DPTR,A
        RET

; called in the main loop in place of 0x3670 (the watchdog)
hmain:  MOV hold,#0
        MOV rshow,rout
        MOV A,rreq
        XRL A,rown
        JZ same
        CLR EA
        MOV rown,rreq
        CLR A
        MOV rin,A
        MOV rout,A
        MOV rshow,A
        MOV rfill,A
        MOV rfirst,A
        SETB EA
same:   LJMP 0x3670

; at the start of the interrupt of the host's chip select: one that is over already is not to be taken for an
; exchange. The stock code did what the last one had asked for once more, and dropped a frame for the host.
early:  JB P0.0,missed
        LJMP 0x420A
missed: LJMP 0x42D8

; in the interrupt of the host's chip select, in place of reading a byte (R7 = its number)
hbyte:  MOV A,U0DBUF
        PUSH ACC
        CJNE R7,#0,theirs
        XRL A,#0x2D
        JZ big
theirs: LJMP 0x422D
big:    POP ACC
        LCALL byte
        MOV R5,A
        XRL A,rown
        JZ ours
        MOV A,R5
        ANL A,#0xF0
        JZ probe
        CJNE R5,#0xFF,other
        SJMP peek
probe:  MOV U0DBUF,#0xA0        ; no owner: only asks whether this firmware is here
        SJMP rest0
other:
        MOV rreq,R5
        MOV U0DBUF,#0xA0
        SJMP rest0
ours:   MOV A,hold
        JNZ later
        MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.3,ours1
        MOV A,rin               ; a poll waits, and frames for it
        XRL A,rout
        JZ ours1
later:  MOV U0DBUF,#0xA0
        SJMP rest0
; to look and to try: 2D FF <address> 0 ... gives the bytes from there on, with bit 15 of the address a byte goes there
peek:   LCALL byte
        MOV R4,A
        ANL A,#0x7F
        MOV DPH,A
        LCALL byte
        MOV DPL,A
        MOV A,R4
        JNB ACC.7,peek1
        LCALL byte
        JB P0.0,over0
        MOVX @DPTR,A
        SJMP rest0
peek1:  MOVX A,@DPTR
        MOV U0DBUF,A
        INC DPTR
        LCALL byte
        JNB P0.0,peek1
        SJMP over0
rest0:  LJMP rest
over0:  LJMP over
ours1:  MOV A,rshow
        CLR C
        SUBB A,rin
        ADD A,#slots
        MOV R4,A                ; free slots, 7 for more
        ADD A,#0xF8
        JNC ours2
        MOV R4,#7
ours2:  MOV A,R4
        ADD A,#0xA0
        MOV U0DBUF,A
        MOV A,R4
        JZ rest
        MOV DPTR,#RAMCFG        ; the main loop may be in one of the pages
        MOVX A,@DPTR
        MOV R5,A
        MOV A,rfill
        LCALL slot
        LCALL byte
        LCALL byte
        MOV R4,#61
fill:   MOV A,U0CSR
        JB ACC.2,fill1
        JNB P0.0,fill
        MOV A,R5
        LCALL topage
        SJMP over               ; cut off: not taken
fill1:  MOV A,U0DBUF
        MOVX @DPTR,A
        INC DPTR
        DJNZ R4,fill
        MOV A,R5
        LCALL topage
        MOV A,rfill
        INC A
        CJNE A,#slots,fill2
        CLR A
fill2:  MOV rfill,A
        INC rin
rest:   JNB P0.0,rest
over:   ANL U0CSR,#0xFB
        CLR P1.3                ; ready again: nothing for the main loop to do
        LJMP 0x42D8

; the next byte of the host in A; 0 at the end of the exchange
byte:   MOV A,U0CSR
        JB ACC.2,byte1
        JNB P0.0,byte
        CLR A
        RET
byte1:  MOV A,U0DBUF
        RET

; DPTR = slot A, in the page that it sets
slot:   CJNE A,#7,slot1
slot1:  JNC slot2
        RR A
        RR A
        MOV B,A
        ANL A,#0xC0
        ADD A,#0x60
        MOV DPL,A
        MOV A,B
        ANL A,#0x3F
        ADDC A,#0x04
        MOV DPH,A
        RET
slot2:  ADD A,#0xF9
        MOV B,A
        CLR C
        RRC A
        ADD A,#3
        LCALL topage
        MOV A,B
        ANL A,#1
        RR A
        RR A
        MOV DPL,A
        MOV DPH,#0x60
        RET

; a frame of a remote is at 0x09:0x08, R7 bytes, the CRC right
got:    MOV DPL,0x08
        MOV DPH,0x09
        MOVX A,@DPTR
        JNZ usual
        INC DPTR
        MOVX A,@DPTR
        CJNE A,#0x4E,usual
        CJNE R7,#9,drop
        LCALL mine
        JNZ drop
        LCALL alive
        MOV hold,#1
        LCALL burst
        MOV rshow,rout
        MOV hold,#0
drop:   LJMP 0x3E93
usual:  LCALL mine
        JNZ usual1
        MOV A,rin
        XRL A,rout
        JZ usual1
        LCALL offer
usual1: MOV DPL,0x08
        MOV DPH,0x09
        LJMP 0x3ED1

; As the stock code does for every frame: the remote is there. Else its count of ms without a frame (from
; 0x00C8 on, 29 bytes for each remote) runs up, and the Hub looks for the remote on the other channels.
alive:  MOV A,entry
        MOV B,#29
        MUL AB
        ADD A,#0xC8
        MOV DPL,A
        CLR A
        ADDC A,#0
        MOV DPH,A
        CLR A
        MOVX @DPTR,A
        INC DPTR
        MOVX @DPTR,A
        MOV linkst,A
        MOV DPL,0x08
        MOV DPH,0x09
        INC DPTR
        RET

; A = 0: the frame came from the remote of the waiting ones
mine:   MOV A,rown
        JZ mine1
        XRL A,entry
        ANL A,#0x0F
        RET
mine1:  INC A
        RET

; the address entry: DPH, bent and A
which:  MOV A,entry
        MOV B,#12
        MUL AB
        ADD A,#0x18
        MOV bent,A
        MOV DPH,#0x60
        MOV DPL,A
        RET

; the offer as the payload of the next ACK, if none waits
offer:  LCALL which
        ADD A,#4
        MOV DPL,A
        MOVX A,@DPTR
        JNZ offer9
        INC DPTR
        MOVX A,@DPTR
        JNZ offer9
        MOV A,bent
        ADD A,#3
        MOV DPL,A
        MOVX A,@DPTR
        ANL A,#0x40             ; which buffer is next
        RR A
        MOV R0,A
        MOV A,entry
        ANL A,#1
        RR A
        RR A
        ORL A,R0
        MOV R0,A
        MOV A,entry
        ANL A,#0x0E
        JZ page7
        RR A
        SJMP page
page7:  MOV A,#7
page:   MOV DPTR,#RAMCFG
        MOVX @DPTR,A
        MOV DPH,#0x60
        MOV DPL,R0
        MOV A,#0x03
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x13
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x4E
        MOVX @DPTR,A
        INC DPTR
        MOV A,rout
        ANL A,#0x3F
        MOVX @DPTR,A
        INC DPTR
        MOV R1,A
        MOV A,rown
        MOVX @DPTR,A
        INC DPTR
        ADD A,R1
        ADD A,#0x64
        CPL A
        INC A
        MOVX @DPTR,A
        MOV DPTR,#RAMCFG
        CLR A
        MOVX @DPTR,A
        MOV A,R0
        ANL A,#0x20
        JZ first0
        MOV A,#1
first0: ADD A,#4
        ADD A,bent
        MOV DPH,#0x60
        MOV DPL,A
        MOV A,#6
        MOVX @DPTR,A
offer9: RET

; a burst: DPTR at the 2nd byte of the remote's poll
burst:  INC DPTR
        MOVX A,@DPTR            ; its first missing one
        CLR C
        SUBB A,rout
        ANL A,#0x3F
        MOV R2,A
        MOV A,rin
        CLR C
        SUBB A,rout
        CLR C
        SUBB A,R2
        JC burst9               ; not of these
        MOV A,rout
        ADD A,R2
        MOV rout,A
        MOV A,rfirst
        ADD A,R2
        LCALL wrap
        MOV rfirst,A
        INC DPTR
        MOVX A,@DPTR            ; which it has of the 15 after that one
        CLR C
        RLC A
        MOV R4,A
        INC DPTR
        MOVX A,@DPTR
        RLC A
        MOV bmaph,A
        INC DPTR
        INC DPTR
        INC DPTR
        MOVX A,@DPTR
        JZ burst9
        MOV R0,A
        MOV A,DPL
        PUSH ACC
        MOV A,DPH
        PUSH ACC
        MOV DPTR,#most
        MOVX A,@DPTR
        MOV broom,A
        POP ACC
        MOV DPH,A
        POP ACC
        MOV DPL,A
        MOV A,R0
        CLR C
        SUBB A,broom
        JNC room2
        MOV broom,R0
room2:
        INC DPTR
        MOVX A,@DPTR
        ANL A,#1
        RR A
        RR A
        MOV bmix,A
        MOV bk,#0
        MOV DPTR,#0x601C        ; the ACK payloads of entry 0 and 1 are in the transmit FIFO's memory
        LCALL both
        JNZ burst9
        MOV DPTR,#0x6028
        LCALL both
        JNZ burst9
        LCALL which             ; a frame went with this ACK: the remote expects no burst then
        ADD A,#4
        MOV DPL,A
        LCALL both
        JZ go
burst9: RET

go:     LCALL stop
        MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.3,go1
        LJMP 0x3970             ; a newer poll came: that one counts. Else each burst would answer the poll before.
go1:
        LCALL which
        MOVX A,@DPTR
        ORL A,#0x20             ; the sequence number is ours
        MOVX @DPTR,A
        MOV A,bent
        ADD A,#8
        MOV DPL,A
        MOVX A,@DPTR            ; frames sent: the stock code counts with it
        MOV R6,A
        MOV RFST,#0x91
        MOV DPTR,#FIFOCFG
        MOVX A,@DPTR
        ANL A,#0xDF             ; a frame shows once whole: the host's interrupt may delay its bytes
        MOVX @DPTR,A
        LCALL await
        JNZ more
        LJMP last
more:   MOV A,bk
        ADD A,rout
        ANL A,#0x3F
        ORL A,bmix
        MOV R5,A
        MOV A,rfirst
        ADD A,bk
        LCALL wrap
        PUSH ACC
        INC bk
        LCALL shift
        DEC broom
        MOV A,broom
        JZ final
        LCALL await
        JNZ space
final:  MOV hold,#1
        MOV A,R5
        ORL A,#0x80
        MOV R5,A
space:  MOV DPTR,#TXLEN
        MOVX A,@DPTR
        ADD A,#0xBF
        JNC fits                ; at most 64
        MOV rshow,rout
        MOV A,R5
        ANL A,#0x80
        MOV hold,A
        LCALL run
        SJMP space
fits:   MOV RFD,#63
        INC bseq
        MOV A,bseq
        RR A
        RR A
        ANL A,#0xC0
        ORL A,entry
        ORL A,#0x20             ; no ACK
        MOV RFD,A
        MOV RFD,R5
        POP ACC
        LCALL slot
        MOV R7,#61
        MOV A,bmix
        JNZ mixed
plain:  MOVX A,@DPTR
        MOV RFD,A
        INC DPTR
        DJNZ R7,plain
        SJMP loaded
mixed:  MOV R1,#0x5A
mix1:   MOVX A,@DPTR
        XRL A,R1
        MOV RFD,A
        INC DPTR
        MOV A,R1
        MOV B,#109
        MUL AB
        ADD A,#89
        MOV R1,A
        DJNZ R7,mix1
loaded: LCALL page0
        MOV RFST,#0x95
        LCALL run
        MOV A,R5
        JB ACC.7,last
        LJMP more
last:   MOV rshow,rout
        MOV DPTR,#TXLEN
        MOVX A,@DPTR
        JZ sent
        LCALL run
        SJMP last
sent:   LCALL ended
        MOV DPTR,#FIFOCFG
        MOVX A,@DPTR
        ORL A,#0x20
        MOVX @DPTR,A
        MOV DPH,#0x60
        MOV DPL,bent
        MOVX A,@DPTR
        ANL A,#0xDF
        MOVX @DPTR,A
        MOV A,bent
        ADD A,#8
        MOV DPL,A
        MOV A,R6
        MOVX @DPTR,A
        MOV RFST,#0x91
        LJMP 0x3970             ; receive again

; starts the transmitter if it does nothing
run:    MOV A,RFST
        JNZ run1
        MOV DPTR,#LLESTAT
        MOVX A,@DPTR
        JNB ACC.2,run1
        MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.7,run1          ; the last one just went out
        ANL RFIRQF0,#0xBF
        MOV RFST,#9
run1:   RET

; The radio does nothing any more, and its flag for that is taken. The flag comes a little later, and the stock
; loop starts the reception again when it sees one: that ends the reception that runs, which sets the flag again.
stop:   MOV A,RFST
        JNZ stop
        MOV RFST,#0x0B          ; the reception ends, after the ACK
ended:  LCALL quiet
        MOV R0,#40              ; 13 us or more; none comes if nothing was sent
ended1: MOV A,RFIRQF0
        JB ACC.6,ended2
        DJNZ R0,ended1
ended2: ANL RFIRQF0,#0xBF
        RET

quiet:  MOV A,RFST
        JNZ quiet
        MOV DPTR,#LLESTAT
        MOVX A,@DPTR
        JNB ACC.2,quiet
        RET

both:   MOVX A,@DPTR
        JNZ both1
        INC DPTR
        MOVX A,@DPTR
both1:  RET

; A modulo slots, for A below twice that
wrap:   MOV R0,A
        ADD A,#less
        JC wrap1
        MOV A,R0
wrap1:  RET

; next, for the 1.6 ms that the host may take to give one: the poll freed its slots only now. The remote waits
; 7.6 ms. With 0.33 ms a burst often ended without a frame, and the remote waited for nothing (71 KB/s, now 79).
await:  MOV R3,ST0
await1: LCALL next
        JNZ await2
        MOV A,bk
        XRL A,#slots
        JZ await2               ; all slots seen
        MOV rshow,rout
        MOV hold,#0
        LCALL run
        MOV DPTR,#TXLEN
        MOVX A,@DPTR
        JZ await3
        MOV DPTR,#after         ; with frames before it: 0.1 ms after the end of the last one
        MOVX A,@DPTR
        MOV B,A
        MOV A,ST0
        CLR C
        SUBB A,B
        MOV R3,A
await3: MOV DPTR,#first
        MOVX A,@DPTR
        MOV B,A
        MOV A,ST0
        CLR C
        SUBB A,R3
        ADD A,B
        JNC await1
        CLR A
await2: RET

; the next frame from bk on that the remote does not have. A = 0: none
next:   MOV A,rin
        CLR C
        SUBB A,rout
        CLR C
        SUBB A,bk
        JZ next1
        MOV A,R4
        JNB ACC.0,next2
        LCALL shift
        INC bk
        SJMP next
next2:  MOV A,#1
next1:  RET

shift:  CLR C
        MOV A,bmaph
        RRC A
        MOV bmaph,A
        MOV A,R4
        RRC A
        MOV R4,A
        RET
