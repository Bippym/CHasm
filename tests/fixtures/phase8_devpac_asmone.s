; Phase 8: Devpac / ASM-One / PhxAss full Motorola syntax differential test

        opt     o+
        ttl     "CHasm Devpac/ASM-One Test"
        idnt    "devpac_test"
        list
        nolist

; Register equates (Devpac / ASM-One)
PTR     equr    a0
CNT     equr    d7
SAVED   reg     d0-d3/a0-a2

; Devpac SO (positive structure offsets)
        clrso
so_a    so.w    1
so_b    so.l    1
so_size equ     __SO

; Devpac FO (negative stack frame offsets)
        clrfo
fo_tmp  fo.l    1
fo_cnt  fo.w    1

; RS with even alignment (rs.w 0)
        rsreset
rs_b    rs.b    1
        rs.w    0
rs_w    rs.w    1

CHECK_NARG macro
        moveq   #\#,d0
        ifnb    \1
        move.w  \1,d1
        endc
        endm

start:
        movem.l SAVED,-(sp)
        lea     data_tbl(pc),PTR
        moveq   #so_size,CNT
        move.w  so_a(PTR),d0
        move.l  so_b(PTR),d1
        move.l  fo_tmp(a6),d2
        move.w  fo_cnt(a6),d3
        move.w  #rs_w,d4

        ifmi    -5
        addq.w  #1,d0
        endc
        ifpl    0
        addq.w  #2,d0
        endc

        CHECK_NARG d2,d3
        movem.l (sp)+,SAVED
        rts

data_tbl:
        blk.w   4,$1234
        dc.s    1.5,-2.25
        dc.d    3.5
