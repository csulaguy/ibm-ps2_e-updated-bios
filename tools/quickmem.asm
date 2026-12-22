; quickmem.asm - PS/2 E 61G3112: quick extended-memory test (placed in F000's zero fill, see ps2epatch.py)
; IBM's POST tests each 64 KB block above 1 MB with full patterns (F000:13A8 mov cx,8000h / call 56C2).
; This replaces the mov with a call: CMOS 5Dh bit 0 = 1 (also the FF of a never-set byte) -> test only the
; first 128 bytes of each block (data-line patterns + AA55 fill on that window), 0 -> IBM's full test.
; Runs in POST's protected mode; uses only ports and IBM's CMOS read helper F000:2025.
        bits 16
        org QM_ORG
CMOSRD  equ 2025h
quickcx:
        push ax
        mov al,5Dh
        call CMOSRD
        mov cx,8000h
        test al,1
        jz .full
        mov cx,40h
.full:  pop ax
        ret
