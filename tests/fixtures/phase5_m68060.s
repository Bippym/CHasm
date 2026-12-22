; Phase 5: M68030 / M68040 / M68060 instructions differential test

start:
        ; 68040/060 cache control
        cinvl   dc,(a0)
        cinvp   ic,(a1)
        cinva   bc
        cinva   nc
        cpushl  dc,(a2)
        cpushp  bc,(a3)
        cpusha  bc
        cpusha  ic

        ; 68040/060 MOVE16 (all 5 forms)
        move16  (a0)+,(a1)+
        move16  (a2)+,$100000.l
        move16  $200000.l,(a3)+
        move16  (a4),$300000.l
        move16  $400000.l,(a5)

        ; 68040/060 MMU PFLUSH / PTEST
        pflushn (a0)
        pflush  (a1)
        pflushan
        pflusha

        ; 68060 PLPA & LPSTOP
        plpaw   (a2)
        plpar   (a3)
        lpstop  #$2000

        ; 68020-060 CMP2 / CHK2
        cmp2.b  (a0),d0
        cmp2.w  4(a1),a2
        chk2.l  (a3),d4

        ; 68030/040/060 MOVEC control registers
        movec   tc,d0
        movec   d1,itt0
        movec   dtt1,d2
        movec   urp,a0
        movec   a1,srp
        movec   pcr,d3
        movec   d4,buscr

        rts
