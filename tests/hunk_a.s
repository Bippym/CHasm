        section code,code
        xdef    _start
        xref    helper_fn,shared_data

_start:
        lea     shared_data,a0
        move.l  (a0),d0
        jsr     helper_fn
        move.l  #local_tbl,a1
        rts

        section data,data_c
local_tbl:
        dc.l    _start,shared_data,$12345678

        section bss,bss_c
scratch:
        ds.l    16
