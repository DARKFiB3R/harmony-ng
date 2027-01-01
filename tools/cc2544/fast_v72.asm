; Fast receive loop for the CC2544 firmware v72 of the Harmony screen remotes.
;
; The stock firmware polls the Hub once per 0.95 ms tick, and needs about 2.4 ms for a frame it
; gets. In the active mode (0x30, kept up by the host during a transfer) this loop takes over once a
; frame came: it polls again at once, reads the frame straight into the queue to the host, and hands
; frames over while the radio works. Everything it does not know goes to the stock code: a frame to
; send, a frame of another type, a failed poll, the other power modes.
;
; Bursts (an nRF52840 Hub only): the frame 03 13 4E <n> <s> says that the Hub has large frames waiting,
; from number n on. What came before counts still if the session s is the same: the loop ends for each frame
; of the host, and nothing has to come twice for that. The loop then polls with
;   00 4E <next> <map, 4 bytes> <room> <round>
; next: the first number not received yet, map: bit i = next + 1 + i is here, room: how many to send, more
; than there are free slots, as the host empties some meanwhile (what finds none comes again). The
; Hub answers the poll (with a frame as always, and no burst, if one waits) and sends up to <room> frames of 62 bytes
; one after another without an ACK: [number, 6 bits; bit 7: last of the burst] [61 bytes]. What is
; missing comes again in the next burst. They go to the host in the order they came, by the chip's DMA,
; which needs no pause between two bytes: one exchange of k * 64 bytes for k frames that wait, the first
; byte 0x20 + k, each frame at the 2nd byte of its 64 bytes. What the host sends meanwhile, 32 bytes at
; most, comes in by the other DMA channel.
;
; Free to use in the main loop: R0-R7, 0x08-0x0F. XDATA 0x0444 to 0x060F is unused by the stock code.

tail    = 0x13                  ; queue to the host: next slot to hand over
head    = 0x14                  ; and next slot to fill (8 slots of 48 bytes from 0x00F6)
txtail  = 0x15                  ; queue from the host
txhead  = 0x16
wait0   = 0x08
wait1   = 0x09
polls   = 0x0C
empty   = 0x0D
s_recv  = 0x31AB                ; stock: takes a received frame out of the radio
s_retry = 0x0DB5                ; stock: repeats the poll, 15 times, over the channels; R1 = done
s_wdog  = 0x274C
s_read  = 0x1955                ; stock: reads a frame into R3:R2, at most R1 bytes; R1 = length
rxbuf   = 0x004A                ; its buffer
burst   = 0x000E                ; rounds without a large frame until bursts end, 0: no bursts
seqsave = 0x000F
held    = 0x0444                ; length of a frame this loop read for the stock code, and its complement
LLESTAT = 0x6188                ; bit 2: the radio does nothing
SEQ     = 0x601B                ; PID of the address entry
RFF     = 0x61C5                ; bit 3: the receive FIFO has a frame
lhead   = 0x0446                ; large frames to the host: slot to fill (7 slots of 64 bytes at large)
lfilled = 0x0447                ; frames put there, and handed over, both modulo 256
ltail   = 0x0448
ldone   = 0x0449
lnow    = 0x044A                ; large frames that wait for the host's clock; bit 7: the host has begun
mcast_on  = 0x044B             ; non-zero: pass multicast video frames straight through without bitmap/retry
mcast_ch  = 0x044C             ; locked RF channel for multicast video (written by host via 0x2E)
mcast_pfx = 0x044D             ; shared multicast address prefix (0xFE)
bround  = 0x044E
map0    = 0x30                  ; DATA 0x21 to 0xBF is unused by the stock code too
map1    = 0x31
map2    = 0x32
map3    = 0x33
bnext   = 0x34
bsess   = 0x35
more1   = 0x36                  ; not 0: the radio receives a burst
large   = 0x0450
LSLOTS  = 7
LLEN    = 63                    ; as the FIFO counts it: configuration byte and 62 bytes
dma0    = 0x06E0                ; channel 0: large frames to the host (8 bytes, unused by the stock code)
dma1    = 0x06E8                ; channel 1: what the host sends, into the buffer of the stock code
; 0x06F0 how long a burst waits for its first frame, 0x06F1 for the next one: 256 - ticks of 30.5 us. A lost
; frame must not end it. 0x06F4: large frames to the host at once while a burst comes in. 0x06F2 counts the frames that found no slot, 0x06F3 the bursts without their end.

; called in place of s_recv after a poll or a sent frame
fast:   PUSH head
        LCALL s_recv
        POP ACC
        XRL A,head
        JZ back                 ; no frame came
        MOV DPTR,#0x0003
        MOVX A,@DPTR
        JNZ back                ; the Hub wants numbered polls
        INC DPTR
        MOVX A,@DPTR
        XRL A,#1
        JNZ back                ; not connected
        INC DPTR
        MOVX A,@DPTR
        XRL A,#3
        JNZ back                ; not the active mode
        MOV polls,#200
        MOV empty,#8
        MOV burst,#0
loop:   LCALL s_wdog
        LCALL hand
        MOV A,txtail
        XRL A,txhead
        JNZ out                 ; a frame to send
        MOV DPTR,#mcast_on
        MOVX A,@DPTR
        JZ loop_u
        LJMP mlisten
loop_u: MOV A,head
        INC A
        ANL A,#7
        XRL A,tail
        JZ loop                 ; no room
        DJNZ polls,poll         ; now and then the stock loop gets its turn
out:    MOV R0,#0x1C            ; its next poll at once, not at the next tick
        MOV @R0,#1
; the stock code knows nothing of the large frames: they go to the host first, within about 0.1 s
leave:  MOV wait0,#0
        MOV wait1,#0
left:   LCALL room
        XRL A,#LSLOTS
        JZ back
        LCALL s_wdog
        LCALL hand
        DJNZ wait0,left
        DJNZ wait1,left
back:   RET

; load and start a poll as the stock 0x18C3 (payload 00 40 00 01 and checksum)
poll:   MOV A,RFST
        JNZ poll
        MOV A,burst
        JZ clear
        LCALL room
        ADD A,#0xFD
        JC clear                ; 3 or more slots free
        INC polls
        SJMP loop
clear:  MOV RFST,#0xF1
        MOV R3,#2
        LCALL pid
        MOV A,burst
        JNZ ask
        MOV RFD,#5
        MOV RFD,#0x00
        MOV RFD,#0x40
        MOV RFD,#0x00
        MOV RFD,#0x01
        MOV RFD,#0xBF
        SJMP start
ask:    LCALL room
        MOV R3,A
        MOV R0,#0x15
        MOVX A,@R0
        ADD A,R3
        MOV R3,A
        MOV RFD,#9
        MOV RFD,#0x00
        MOV RFD,#0x4E
        MOV RFD,bnext
        MOV RFD,map0
        MOV RFD,map1
        MOV RFD,map2
        MOV RFD,map3
        MOV RFD,R3
        MOV DPTR,#bround
        MOVX A,@DPTR
        INC A
        MOVX @DPTR,A
        MOV RFD,A
start:  MOV A,RFST
        JNZ start
        MOV RFIRQF0,#0
        MOV RFST,#9
        MOV wait1,ST0
wait:   LCALL hand
        MOV A,RFIRQF0
        JB ACC.6,ended1
        MOV A,ST0
        CLR C
        SUBB A,wait1
        JNB ACC.7,wait
        MOV RFST,#1             ; no end after 3.9 ms: without this the watchdog ends it, after up to 1 s
stuck:  MOV A,RFST
        JNZ stuck
        MOV RFST,#0x81          ; and what is left of a frame goes
        LJMP lost
ended1: ANL RFIRQF0,#0xBF
        MOV A,RFIRQF0
        JB ACC.5,answer
        MOV A,burst             ; no ACK, but the burst may come: what is sent into it is lost, as
        JZ retry                ; its next frame passes for the ACK
        LJMP listen
retry:  LCALL s_retry
        MOV A,R1
        JZ lost
held1:  LCALL s_recv
lost:   LJMP out

answer: MOV R3,#0xFE
        LCALL pid
        MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.3,bare          ; a frame came with the ACK: no burst follows
        LCALL frame
        CJNE R1,#2,whole        ; a large frame: the poll went out while a burst still came
        LJMP listen
whole:  CJNE R1,#1,taken
        SJMP held1
taken:  LJMP loop
bare:   MOV A,burst
        JNZ listen
        DJNZ empty,more
        LJMP leave
more:   LJMP loop

; the burst after a poll: the radio receives until the last frame, or some time without one
listen: MOV DPTR,#SEQ           ; the PID of the poll: received frames change it
        MOVX A,@DPTR
        MOV seqsave,A
idle:   MOV A,RFST
        JNZ idle
        LCALL swap
        MOV RFST,#8
        MOV more1,#1
        DEC burst
        MOV wait1,ST0
        MOV R0,#0xF0            ; first
        MOVX A,@R0
        MOV wait0,A
heard:  MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.3,quiet
        LCALL frame
        MOV A,R1
        JZ heard
        CJNE A,#1,isbig
        SJMP ended              ; a frame for the stock code
isbig:  MOV burst,#4
        MOV wait1,ST0
        MOV R0,#0xF1            ; next
        MOVX A,@R0
        MOV wait0,A
        MOV A,R1
        CJNE A,#3,heard
        SJMP ended
quiet:  LCALL hand
        MOV A,ST0
        CLR C
        SUBB A,wait1
        ADD A,wait0
        JNC heard
        MOV R0,#0xF3
        LCALL count
        MOV R1,#0
ended:  MOV more1,#0
        MOV RFST,#1
stops:  MOV A,RFST
        JNZ stops
        MOV wait1,ST0
idle1:  MOV DPTR,#LLESTAT
        MOVX A,@DPTR
        JB ACC.2,off
        MOV A,ST0
        CLR C
        SUBB A,wait1
        JNB ACC.7,idle1
off:
        LCALL swap
        MOV DPTR,#SEQ
        MOV A,seqsave
        MOVX @DPTR,A
        CJNE R1,#1,again
        LJMP held1
again:  LJMP loop

; The radio's settings for a burst and back: its registers change places with the table at 0x0610.
; The stock ones end a reception after one frame, or after 50 us without one.
swap:   MOV R0,#0x10
        MOV DPTR,#0x6001        ; REPEAT
        LCALL swap1
        MOV DPTR,#0x6012        ; time to wait for a frame, 0: no end
        LCALL swap1
        INC DPTR
        LCALL swap1
        MOV DPTR,#0x607E        ; dc offset: measured at the start only. Written back after each frame (0x90),
                                ; it lost 5 % of a burst's frames, and more after a longer pause.
        LCALL swap1
        MOV DPTR,#0x61A5
swap1:  MOVX A,@DPTR
        MOV R4,A
        MOVX A,@R0
        MOVX @DPTR,A
        MOV A,R4
        MOVX @R0,A
        INC R0
        RET

; the PID of the address entry + R3 / 2; the new entry in A and R4
pid:    MOV DPTR,#SEQ
        MOVX A,@DPTR
        MOV R4,A
        ADD A,R3
        ANL A,#6
        MOV R5,A
        MOV A,R4
        ANL A,#0xF9
        ORL A,R5
        MOVX @DPTR,A
        MOV R4,A
        RET

; takes a frame out of the radio. R1 = 1: left for the stock code, 2: a large one, 3: the last of a burst, 0: other
frame:  ANL RFIRQF0,#0xFE
        MOV R1,#0
        MOV A,RFD               ; length, one more than the payload's
        JZ gone
        CJNE A,#LLEN,small
        LJMP big
small:  MOV R6,A
        LCALL slot
        INC DPTR
        MOV A,RFD
        DEC R6
        MOV A,R6
        JZ gone
        MOV R7,A
        ADD A,#0xDF
        JC long                 ; more than 32
        MOV R4,#0
read:   MOV A,RFD
        MOVX @DPTR,A
        INC DPTR
        ADD A,R4
        MOV R4,A
        DJNZ R7,read
        JNZ gone                ; checksum
        MOV A,R6
        ADD A,#0xFC
        JC over1               ; less than 4
        LJMP stock
over1:
        LCALL slot
        INC DPTR
        MOVX A,@DPTR
        MOV R3,A
        INC DPTR
        MOVX A,@DPTR            ; type and flags
        MOV R5,A
        ANL A,#0x60
        JNZ stock               ; numbered polls wanted, or not for us
        MOV A,R5
        ANL A,#0x1F
        ADD A,#0xF1
        JZ stock                ; 0x0F, of the link itself
        DEC A
        ADD A,#0xFD
        JC take                 ; not 0x10 to 0x12 (0x13: a frame of an nRF52840 Hub): as it is
        INC DPTR
        MOVX A,@DPTR
        MOV R4,A
        MOV DPTR,#0x008F
        MOVX A,@DPTR
        XRL A,R4
        JNZ gone                ; not our address
        LCALL slot
        INC DPTR
        INC DPTR
        INC DPTR
        MOV A,#1
        MOVX @DPTR,A
take:   MOV A,R5
        CJNE A,#0x13,keep
        MOV A,R3
        CJNE A,#3,keep
        INC DPTR
        MOVX A,@DPTR
        CJNE A,#0x4E,keep
        SJMP offer
keep:   LCALL slot
        MOV A,#0x20
        MOVX @DPTR,A
        INC DPTR
        MOV A,#1
        MOVX @DPTR,A
        MOV A,head
        INC A
        ANL A,#7
        MOV head,A
        MOV empty,#8
gone:   RET
long:   MOV A,RFD
        DJNZ R7,long
        RET
offer:  INC DPTR                ; large frames wait: from which number on
        MOVX A,@DPTR
        MOV R3,A
        INC DPTR
        MOVX A,@DPTR
        MOV R4,A
        JZ fresh                ; an older Hub
        XRL A,bsess
        JNZ fresh
        MOV A,bnext
        CLR C
        SUBB A,R3
        ANL A,#0x3F
        ADD A,#0xDE
        JNC known               ; up to 33 frames further
fresh:  MOV bsess,R4
        MOV bnext,R3
        MOV map0,#0
        MOV map1,#0
        MOV map2,#0
        MOV map3,#0
known: MOV burst,#4
        MOV empty,#8
        RET

; the frame in the free slot goes to the stock code by its own buffer (R6 = length)
stock:  LCALL slot
        INC DPTR
        MOV R0,#rxbuf
        MOV R7,0x06
move:   MOVX A,@DPTR
        INC DPTR
        PUSH DPL
        PUSH DPH
        MOV DPH,#0
        MOV DPL,R0
        MOVX @DPTR,A
        POP DPH
        POP DPL
        INC R0
        DJNZ R7,move
        MOV DPTR,#held
        MOV A,R6
        MOVX @DPTR,A
        INC DPTR
        CPL A
        MOVX @DPTR,A
        MOV R1,#1
        RET

; a large frame: [number, bit 7: last] [61 bytes]
big:    MOV A,RFD
        MOV A,RFD
        MOV R4,A
        ANL A,#0x80
        RL A
        ADD A,#2
        MOV R1,A
        MOV DPTR,#mcast_on
        MOVX A,@DPTR
        JZ unicast_big          ; normal unicast burst: run bitmap/gap tracking
        LCALL room
        JZ none1
        SJMP store              ; multicast video: best-effort, skip bitmap/bnext state
unicast_big:
        MOV A,R4
        CLR C
        SUBB A,bnext
        ANL A,#0x3F             ; how far after the first missing one
        JZ first
        DEC A
        MOV R3,A
        ADD A,#0xE0
        JC drop                 ; not one of the 32 after it: an old one
        MOV A,R3
        RR A
        RR A
        RR A
        ANL A,#0x03
        ADD A,#map0
        MOV R0,A
        MOV A,R3
        ANL A,#0x07
        INC A
        MOV R3,A
        MOV A,#0x80
shift:  RL A
        DJNZ R3,shift
        MOV R3,A
        ANL A,@R0
        JNZ drop                ; here already
        LCALL room
        JZ none1
        MOV A,R3
        ORL A,@R0
        MOV @R0,A
        SJMP store
first:  LCALL room
        JZ none1
follow: INC bnext
        CLR C
        MOV A,map3
        RRC A
        MOV map3,A
        MOV A,map2
        RRC A
        MOV map2,A
        MOV A,map1
        RRC A
        MOV map1,A
        MOV A,map0
        RRC A
        MOV map0,A
        JC follow
        ANL bnext,#0x3F
store: MOV DPTR,#lhead
        MOVX A,@DPTR
        LCALL lslot
        INC DPTR
        MOV A,R4
        MOVX @DPTR,A
        INC DPTR
        MOV R7,#61
bytes:  MOV A,RFD
        MOVX @DPTR,A
        INC DPTR
        DJNZ R7,bytes
        MOV DPTR,#lhead
        MOVX A,@DPTR
        LCALL lnext
        MOVX @DPTR,A
        INC DPTR
        MOVX A,@DPTR
        INC A
        MOVX @DPTR,A            ; lfilled
        RET
none1:  MOV R0,#0xF2
        LCALL count
drop:   MOV R7,#61
        LJMP long

count:  MOVX A,@R0
        INC A
        MOVX @R0,A
        RET

; free slots for large frames in A
room:   MOV DPTR,#lfilled
        MOVX A,@DPTR
        MOV R7,A
        MOV DPTR,#ldone
        MOVX A,@DPTR
        MOV R2,A
        MOV A,R7
        CPL A
        INC A
        ADD A,R2
        ADD A,#LSLOTS
        RET

; the slot after A
lnext:  INC A
        CJNE A,#LSLOTS,lnx
        CLR A
lnx:    RET

; DPTR = large + 64 * A
lslot:  RR A
        RR A
        MOV B,A
        ANL A,#0xC0
        ADD A,#0x50
        MOV DPL,A
        MOV A,B
        ANL A,#0x3F
        ADDC A,#0x04
        MOV DPH,A
        RET

; called in place of s_read by the stock code
reread: MOV DPTR,#held
        MOVX A,@DPTR
        MOV R4,A
        INC DPTR
        MOVX A,@DPTR
        XRL A,R4
        CPL A
        JNZ radio
        MOVX @DPTR,A
        MOV A,R4
        MOV R1,A
        RET
radio:  LJMP s_read

; DPTR = slot at head
slot:   MOV A,head
at:     MOV B,#0x30
        MUL AB
        ADD A,#0xF6
        MOV DPL,A
        MOV A,B
        ADDC A,#0
        MOV DPH,A
        RET

; hand the next frame to the host as the stock 0x2A64: copy to its buffer (0x0680), interrupt line high
hand:   JB P1.2,busy
        MOV A,tail
        XRL A,head
        JZ hbig
        MOV A,tail
        LCALL at
        MOV R0,#0x80
        MOV R7,#33
copy:   MOVX A,@DPTR
        MOVX @R0,A
        INC DPTR
        INC R0
        DJNZ R7,copy
        MOV A,tail
        INC A
        ANL A,#7
        MOV tail,A
        SETB P1.2
busy:   RET
hbig:   MOV DPTR,#lnow
        MOVX A,@DPTR
        JZ arm
        JNB P0.0,busy           ; the host still clocks them out
        CLR EA
        LCALL fin
        SETB EA
arm:    LCALL room
        CPL A
        ADD A,#8                ; LSLOTS - room
        JZ busy
        MOV R7,A
        MOV A,more1
        JZ enough
        MOV R0,#0xF4            ; while a burst comes in: not each by itself, which costs the host much time
        MOVX A,@R0
        MOV R0,A
        MOV A,R7
        CLR C
        SUBB A,R0
        JC busy
enough:
        MOV DPTR,#ltail
        MOVX A,@DPTR
        MOV R0,A
        CPL A
        ADD A,#8                ; slots up to the last one, as the DMA does not go round
        MOV R2,A
        CLR C
        SUBB A,R7
        JC few
        MOV A,R7
        MOV R2,A
few:    MOV A,R0
        LCALL lslot
        MOV A,R2
        ADD A,#0x20
        MOVX @DPTR,A
        MOV R0,#0xE0            ; dma0: the address and the length, 64 * R2
        MOV A,DPH
        MOVX @R0,A
        INC R0
        MOV A,DPL
        MOVX @R0,A
        MOV R0,#0xE4
        MOV A,R2
        RR A
        RR A
        MOV R7,A
        ANL A,#0x3F
        MOVX @R0,A
        INC R0
        MOV A,R7
        ANL A,#0xC0
        MOVX @R0,A
        CLR EA
        JNB P0.0,later          ; an exchange of the host's own has begun
        MOV A,P0IFG
        JB ACC.0,later
        LCALL flush
        MOV D0CFGH,#0x06
        MOV D0CFGL,#0xE0
        MOV D1CFGH,#0x06
        MOV D1CFGL,#0xE8
        MOV DMAIRQ,#0
        MOV R7,#8
empty1: DJNZ R7,empty1
        MOV DMAARM,#3
        MOV DPTR,#lnow
        MOV A,R2
        MOVX @DPTR,A
        MOV R7,#8               ; the DMA reads its settings
ready:  DJNZ R7,ready
        MOV DMAREQ,#1           ; the first byte; the next ones follow by themselves
        SETB P1.2
later:  SETB EA
        RET

; nothing left of an exchange in the USART
flush:  MOV DMAARM,#0x83
        ORL U0UCR,#0x80
        ANL U0CSR,#0xFB
        RET

; an exchange of large frames is over: their slots are free, and a frame of the host goes into its queue.
; Not to be interrupted.
fin:    LCALL flush
        MOV DPTR,#lnow
        MOVX A,@DPTR
        ANL A,#7
        MOV R7,A
        CLR A
        MOVX @DPTR,A
        MOV DPTR,#ltail
        MOVX A,@DPTR
        ADD A,R7
        MOV R0,A
        ADD A,#0xF9             ; - LSLOTS
        JC round
        MOV A,R0
round:  MOVX @DPTR,A
        INC DPTR
        MOVX A,@DPTR
        ADD A,R7
        MOVX @DPTR,A            ; ldone
        MOV R0,#0xB0
        MOVX A,@R0
        JZ nohost
        MOV A,txhead
        INC A
        ANL A,#7
        MOV R7,A
        XRL A,txtail
        JZ lose                 ; no room, as the stock code
        MOV A,txhead
        MOV txhead,R7
        MOV B,#0x30
        MUL AB
        ADD A,#0x76
        MOV DPL,A
        MOV A,B
        ADDC A,#0x02
        MOV DPH,A
        MOV R7,#32
take1:  MOVX A,@R0
        MOVX @DPTR,A
        INC DPTR
        INC R0
        DJNZ R7,take1
lose:   MOV R0,#0xB0
        CLR A
        MOVX @R0,A
nohost: RET

; the interrupt of the host's chip select: the DMA has the first byte of large frames in place already
isr:    PUSH ACC
        PUSH PSW
        PUSH DPL
        PUSH DPH
        MOV DPTR,#lnow
        MOVX A,@DPTR
        JZ theirs1
        JB ACC.7,theirs1        ; the next exchange, before the main loop saw the end of that one
        ORL A,#0x80
        MOVX @DPTR,A
        SETB P1.3
        CLR P1.2
        MOV P0IFG,#0
        CLR IRCON.5
        POP DPH
        POP DPL
        POP PSW
        POP ACC
        RETI
theirs1: POP DPH
        POP DPL
        POP PSW
        POP ACC
        LJMP 0x297A

; in that interrupt of the stock code, in place of setting the clock, with the registers saved
begin:  LCALL 0x2718
        MOV DPTR,#lnow
        MOVX A,@DPTR
        JZ begun
        PUSH 0x07
        LCALL fin
        POP 0x07
begun:  RET

; called in place of s_init (0x0888) at the start
init:   MOV DPTR,#held
        MOV R7,#12
        CLR A
zero:   MOVX @DPTR,A
        INC DPTR
        DJNZ R7,zero
        MOV DPTR,#0x0610        ; as swap
        MOV A,#0x86
        MOVX @DPTR,A
        INC DPTR
        CLR A
        MOVX @DPTR,A
        INC DPTR
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x50
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x61
        MOVX @DPTR,A
        INC DPTR                ; frames asked for beyond the free slots
        MOV A,#33
        MOVX @DPTR,A
        MOV bsess,#0
        MOV more1,#0
        MOV DPTR,#dma0+2        ; to U0DBUF, one byte whenever it is empty, before the processor
        MOV A,#0x70
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0xC1
        MOVX @DPTR,A
        MOV DPTR,#dma0+6
        MOV A,#15
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x42
        MOVX @DPTR,A
        INC DPTR                ; dma1: from U0DBUF to hostbuf, 32 bytes, one whenever it has come
        MOV A,#0x70
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0xC1
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x06
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0xB0
        MOVX @DPTR,A
        INC DPTR
        CLR A
        MOVX @DPTR,A
        INC DPTR
        MOV A,#32
        MOVX @DPTR,A
        INC DPTR
        MOV A,#14
        MOVX @DPTR,A
        INC DPTR
        MOV A,#0x12
        MOVX @DPTR,A
        INC DPTR                ; 0x06F0
        MOV A,#0x06             ; 7.6 ms, both. With 1.2 and 2 ms this loop sometimes gave up a burst that
        MOVX @DPTR,A            ; still came, when the host had a frame to send. That frame went into the
        INC DPTR                ; burst and was lost, as the next one of the burst passes for its ACK: 1 of
        MOVX @DPTR,A            ; 100 key presses during a transfer (Harmony Elite), now none of 1600.
        INC DPTR
        CLR A
        MOVX @DPTR,A
        INC DPTR
        MOVX @DPTR,A
        INC DPTR
        MOV A,#3
        MOVX @DPTR,A
        LJMP 0x0888

; in place of the stock code for a frame of the host (0x2ACB): 2E <address:2> <n> <n bytes> goes into the
; RAM, to try settings without a new firmware
poke:   MOV A,txtail
        MOV B,#0x30
        MUL AB
        ADD A,#0x76
        MOV DPL,A
        MOV A,B
        ADDC A,#0x02
        MOV DPH,A
        MOVX A,@DPTR
        CJNE A,#0x2E,theirs
        INC DPTR
        MOVX A,@DPTR
        MOV R3,A
        INC DPTR
        MOVX A,@DPTR
        MOV R2,A
        INC DPTR
        MOVX A,@DPTR
        MOV R7,A
pokes:  INC DPTR
        MOVX A,@DPTR
        MOV R4,A
        PUSH DPL
        PUSH DPH
        MOV DPL,R2
        MOV DPH,R3
        MOV A,R4
        MOVX @DPTR,A
        INC DPTR
        MOV R2,DPL
        MOV R3,DPH
        POP DPH
        POP DPL
        DJNZ R7,pokes
        MOV A,txtail
        INC A
        ANL A,#7
        MOV txtail,A
        RET
theirs: LJMP 0x2ACB

; Multicast video RX mode: lock RF channel (mcast_ch) and address prefix (mcast_pfx)
; with continuous RX (swap). Streams 62-byte frames straight to host via large ring.
; Exits cleanly when host sends any frame (txtail != txhead) or clears mcast_on.
old_ch  = 0x06F5
old_pfx = 0x06F6
mlisten:
        MOV A,RFST
        JNZ mlisten
        LCALL swap
        MOV DPTR,#0x6000
        MOVX A,@DPTR
        MOV R4,A
        MOV DPTR,#old_ch
        MOVX @DPTR,A
        MOV DPTR,#mcast_ch
        MOVX A,@DPTR
        ANL A,#0x7F
        MOV R5,A
        MOV A,R4
        ANL A,#0x80
        ORL A,R5
        MOV DPTR,#0x6000
        MOVX @DPTR,A
        MOV DPTR,#0x601A
        MOVX A,@DPTR
        MOV DPTR,#old_pfx
        MOVX @DPTR,A
        MOV DPTR,#mcast_pfx
        MOVX A,@DPTR
        MOV DPTR,#0x601A
        MOVX @DPTR,A
mwait0: MOV A,RFST
        JNZ mwait0
        MOV RFST,#8
mheard: LCALL s_wdog
        LCALL hand
        MOV DPTR,#mcast_on
        MOVX A,@DPTR
        JZ mexit
        MOV A,txtail
        XRL A,txhead
        JNZ mexit
        MOV DPTR,#RFF
        MOVX A,@DPTR
        JNB ACC.3,mheard
        LCALL frame
        SJMP mheard
mexit:  MOV RFST,#1
mstops: MOV A,RFST
        JNZ mstops
        MOV wait1,ST0
midle1: MOV DPTR,#LLESTAT
        MOVX A,@DPTR
        JB ACC.2,moff
        MOV A,ST0
        CLR C
        SUBB A,wait1
        JNB ACC.7,midle1
moff:   MOV DPTR,#old_ch
        MOVX A,@DPTR
        MOV DPTR,#0x6000
        MOVX @DPTR,A
        MOV DPTR,#old_pfx
        MOVX A,@DPTR
        MOV DPTR,#0x601A
        MOVX @DPTR,A
        LCALL swap
        LJMP out
