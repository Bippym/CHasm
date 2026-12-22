; Included helper for Phase 3 test
INC_MAGIC equ $4242

        rsreset
st_x    rs.w    1
st_y    rs.w    1
st_ptr  rs.l    1
st_flag rs.b    1
st_pad  rs.b    1
st_size equ     __RS
