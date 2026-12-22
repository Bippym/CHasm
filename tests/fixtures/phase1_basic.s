; Phase 1 M68000 core instruction & EA differential test

COUNT   equ 16
OFFSET  =   $100

start:
        moveq   #0,d0
        moveq   #-1,d1
        move.w  #$1234,d2
        move.l  #$deadbeef,d3
        move.b  #$7f,d4
        movea.l #$20000,a0
        move.l  a0,a1
        move.w  (a0),d0
        move.w  (a0)+,d1
        move.w  -(a1),d2
        move.w  12(a0),d3
        move.w  (12,a0),d4
        move.w  -4(a0,d0.w),d5
        move.w  8(a0,d1.l),d6
        move.w  $400.w,d7
        move.l  $123456.l,d0
        move.w  table(pc),d1
        move.w  start(pc,d0.w),d2

        lea     table(pc),a2
        pea     (a2)
        movem.l d0-d7/a0-a6,-(sp)
        movem.l (sp)+,d0-d7/a0-a6

        add.w   d1,d0
        add.l   d2,(a0)
        adda.l  #OFFSET,a0
        addi.w  #$100,d0
        addq.l  #8,a1
        sub.b   d3,d4
        subq.w  #1,d5
        cmp.w   d0,d1
        cmpi.l  #$12345678,d2
        tst.b   (a0)
        clr.l   d6
        neg.w   d7
        not.l   d0

        and.w   #$0ff0,d0
        or.l    d1,d2
        eor.w   d3,d4
        lsl.l   #4,d0
        lsr.w   d1,d2
        asr.b   #1,d3
        rol.w   #8,d4
        lsl.w   (a0)

        btst    #7,d0
        bset    d1,(a0)
        bclr    #0,$dff096
        bchg    #3,4(a0)

        mulu.w  d1,d0
        muls.w  #10,d2
        divu.w  d3,d4
        divs.w  (a0),d5

        swap    d0
        ext.w   d1
        ext.l   d2
        exg     d0,a0
        link    a6,#-16
        unlk    a6

.loop:
        addq.w  #1,d0
        cmp.w   #COUNT,d0
        bne.s   .loop
        bra.w   done

done:
        moveq   #3,d7
.db:
        nop
        dbf     d7,.db
        seq     d0
        bsr.s   sub_fn
        rts

sub_fn:
        jsr     (a2)
        jmp     done(pc)
        trap    #0
        rte
        rtr

        even
table:
        dc.b    "CHasm!",0
        even
        dc.w    $1122,$3344,OFFSET
        dc.l    $aabbccdd,table-start
        ds.w    4
        dcb.b   4,$55
