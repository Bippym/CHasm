; Phase 4: Branch relaxation & instruction sizing optimizations

start:
        move.l  #0,d0           ; -> moveq #0,d0
        move.l  #-42,d1         ; -> moveq #-42,d1
        move.l  #$00010000,d2   ; -> moveq #1,d2 ; swap d2
        move.l  #$90,d3         ; -> moveq #$48,d3 ; add.w d3,d3
        movea.l #0,a0           ; -> suba.l a0,a0
        cmp.w   #0,d0           ; -> tst.w d0
        cmpi.l  #0,(a0)         ; -> tst.l (a0)
        lea     4(a1),a1        ; -> addq.l #4,a1
        lea     -8(a2),a2       ; -> subq.l #8,a2
        add.l   #4,a0           ; -> addq.l #4,a0
        sub.w   #1,d2           ; -> subq.w #1,d2
        move.w  0(a0),d3        ; -> move.w (a0),d3
        bra     near_target     ; -> bra.s
        nop
near_target:
        bne     start           ; -> bne.s
        rts
