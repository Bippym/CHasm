        section code,code
        xdef    helper_fn,shared_data

helper_fn:
        addq.l  #1,d0
        rts

        section data,data_c
shared_data:
        dc.l    $cafebabe
