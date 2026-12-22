; Phase 2: Complete M68000 + M68010 + M68020 ISA & Addressing Modes differential test

start:
        ; Special register moves
        move    d0,ccr
        move    ccr,d1
        move    #$2700,sr
        move    sr,(a0)
        move    a1,usp
        move    usp,a2

        ; Immediate to CCR / SR
        ori     #$0f,ccr
        andi    #$f0,ccr
        eori    #$01,ccr
        ori     #$0700,sr
        andi    #$f8ff,sr
        eori    #$2000,sr

        ; MOVEP / MOVEC / MOVES
        movep.w d0,4(a0)
        movep.l 8(a1),d2
        movec   vbr,d0
        movec   a0,cacr
        movec   sfc,d1
        movec   d2,dfc
        moves.b d0,(a0)
        moves.l (a1)+,a2

        ; Extended arithmetic & BCD
        addx.b  d0,d1
        addx.l  -(a0),-(a1)
        subx.w  d2,d3
        subx.b  -(a2),-(a3)
        negx.l  d4
        cmpm.w  (a0)+,(a1)+
        abcd    d0,d1
        abcd    -(a0),-(a1)
        sbcd    d2,d3
        nbcd    (a0)

        ; System / misc 68000 & 68010/020
        chk.w   d0,d1
        chk.l   (a0),d2
        tas     (a1)
        reset
        stop    #$2700
        trapv
        illegal
        rtd     #8
        bkpt    #3
        link.l  a6,#-$10000

        ; 68020 32-bit multiply / divide
        mulu.l  d0,d1
        mulu.l  (a0),d2:d3
        muls.l  d4,d5
        muls.l  #100,d6:d7
        divu.l  d0,d1
        divu.l  (a0),d2:d3
        divul.l d4,d5:d6
        divs.l  d1,d2
        divs.l  d3,d4:d5
        divsl.l (a1),d6:d7

        ; 68020 bitfield instructions
        bftst   d0{4:8}
        bfextu  (a0){0:32},d1
        bfchg   4(a1){d0:d1}
        bfexts  d2{d3:16},d4
        bfclr   (a2){8:4}
        bfffo   d5{0:32},d6
        bfset   (a3){1:1}
        bfins   d7,(a4){d0:12}

        ; 68020 extb.l, bra.l, trapcc, cas, pack, unpk
        extb.l  d0
        bra.l   target
        bsr.l   target
        bne.l   target
        trapeq
        trapne.w #$1234
        trapgt.l #$deadbeef
        cas.w   d0,d1,(a0)
        pack    d0,d1,#$1234
        unpk    -(a0),-(a1),#$0000

        ; 68020 scaled index & full extension word EA modes
        move.l  (a0,d0.l*4),d1
        move.w  16(a1,d2.w*2),d3
        move.l  ($1000.w,a0,d0.l*4),d1
        move.l  ($123456.l,a0,d1.l*8),d2
        move.l  (za0,d0.l*4),d3
        move.l  ([8,a0,d0.l*4],16),d4
        move.l  ([8,a0],d0.l*4,16),d5
        move.l  ([a0]),d6

target:
        rts
