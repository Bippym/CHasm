; Phase 3: Preprocessor, Conditionals, Includes, Macros, Rept, RS differential test

        include "inc_helper.i"

ENABLE_FEATURE equ 1

PUSH_PAIR macro
        move.\0 \1,-(sp)
        move.\0 \2,-(sp)
        bra.s   .skip\@
        nop
.skip\@:
        endm

start:
        move.w  #INC_MAGIC,d0
        move.w  #st_x,d1
        move.w  #st_y,d2
        move.w  #st_ptr,d3
        move.w  #st_size,d4

        ifd     ENABLE_FEATURE
        moveq   #1,d5
        ifnd    MISSING_SYM
        moveq   #2,d6
        else
        moveq   #99,d6
        endc
        else
        ifne    1
        moveq   #88,d5
        endc
        endc

        ifeq    0
        addq.w  #1,d0
        endc

        ifgt    st_size-4
        addq.w  #2,d0
        endc

        PUSH_PAIR.l d0,d1
        PUSH_PAIR.w d2,d3

IDX     set     0
        rept    4
        dc.w    IDX*2
IDX     set     IDX+1
        endr

        rts
