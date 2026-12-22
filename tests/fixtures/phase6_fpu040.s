; Phase 6: Motorola 68881 / 68882 / 68040 FPU differential test

start:
        ; FMOVE reg-reg, int/float mem/imm -> FPn, FPn -> mem
        fmove.x fp0,fp1
        fmove.l d0,fp2
        fmove.w #42,fp3
        fmove.s #1.5,fp4
        fmove.d #-3.25,fp5
        fmove.x #2.0,fp6
        fmove.s (a0),fp0
        fmove.d 8(a1),fp1
        fmove.x fp2,(a2)
        fmove.l fp3,d1

        ; Control registers & FMOVECR & FMOVEM
        fmove.l d0,fpcr
        fmove.l fpsr,d1
        fmove.l fpiar,(a0)
        fmovecr.x #0,fp0
        fmovem.x fp0-fp7,-(sp)
        fmovem.x (sp)+,fp0-fp7
        fmovem.x fp0/fp2-fp4,(a0)
        fmovem.l fpcr/fpsr/fpiar,-(sp)
        fmovem.l (sp)+,fpcr/fpsr/fpiar

        ; Arithmetic, monadic & transcendental
        fadd.x  fp1,fp0
        fadd.d  (a0),fp2
        fsub.s  #0.5,fp3
        fmul.x  fp4,fp5
        fdiv.l  d2,fp6
        fsqrt.x fp0,fp1
        fsqrt.x fp2
        fabs.x  fp3
        fneg.d  (a1),fp4
        fsin.x  fp0,fp1
        fcos.x  fp2
        fint.x  fp3
        fintrz.x fp4
        fcmp.x  fp0,fp1
        fcmp.s  #0.0,fp2
        ftst.x  fp0
        ftst.d  (a0)

        ; 68040/060 rounded FPU ops
        fsmove.d (a0),fp0
        fdmove.s (a1),fp1
        fsadd.x fp0,fp1
        fdmul.d (a2),fp2
        fsdiv.x fp3,fp4
        fdsqrt.x fp5

        ; Branches, Scc, DBcc, FNOP, FSAVE, FRESTORE
        fbeq.w  done
        fbgt.l  done
        fslt    d0
        moveq   #3,d7
.floop:
        fnop
        fdbeq   d7,.floop
        fsave   -(sp)
        frestore (sp)+

done:
        rts
