; Phase 7: Motorola 68030 / 68851 PMMU differential test

start:
        ; PMOVE / PMOVEFD (tc, srp, crp, tt0, tt1, mmusr)
        pmove   (a0),tc
        pmove   tc,(a0)
        pmovefd (a1),srp
        pmove   srp,8(a1)
        pmove   (a2),crp
        pmovefd (a3),tt0
        pmove   tt1,(a4)
        pmove   mmusr,(a5)
        pmove   (a5),mmusr

        ; 68030 PFLUSHA / PFLUSH
        pflusha
        pflush  sfc,#7
        pflush  dfc,#5
        pflush  d0,#3,(a0)
        pflush  #1,#7,4(a1)

        ; 68030 PTESTR / PTESTW (3 and 4 operands)
        ptestr  sfc,(a0),#7
        ptestr  d1,8(a1),#3,a2
        ptestw  #5,(a2),#0
        ptestw  dfc,(a3),#2,a4

        ; 68030 PLOADR / PLOADW
        ploadr  sfc,(a0)
        ploadw  d0,4(a1)
        ploadr  #1,(a2)

        rts
