; Hand-written Intel 4004 assembly accepted by i4004asm.
; It selects host port 0 and writes one nibble, so the emulator prints "4".
ORG $000
start:  FIM R0, $00
        SRC R0
        LDM 4
        OUT
stop:   JUN stop
