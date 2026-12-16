// The engine's files, packed by tools/pack-res.py (see res.c).
    .section .rodata
    .globl fs_res_start
    .globl fs_res_end
    .balign 16
fs_res_start:
    .incbin "build/res.bin"
fs_res_end:
    .byte 0
