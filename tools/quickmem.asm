; quickmem.asm - PS/2 E 61G3112: quick memory test (placed in F000's zero fill, see ps2epatch.py)
; IBM's POST tests every 64 KB block (conventional and extended) with F000:56C2, CX = words (8000h = whole
; block): data-line patterns, AA55/55AA/01010101/AAAA5555 write+verify passes, then it leaves the block all
; zero. POST relies on that end state (zeroed memory, every byte written once so parity is valid).
; F000:13A8 mov cx,8000h -> call quickcx. CMOS 5Dh bit 0 = 1 (also the FF of a never-set byte): zero the whole
; block in one pass (ES = block selector, limit FFFFh), then let IBM's test run on the first 128 bytes, whose
; tail zeroes them again -> same end state as the full test. Bit 0 = 0: IBM's full test.
; v1 (no zero fill) hung after 640 KB on hardware.
        cpu 386
        bits 16
        org QM_ORG
CMOSRD  equ 2025h
quickcx:
        push ax
        mov al,5Dh
        call CMOSRD
        test al,1
        jz .full
        push eax
        push edi
        cld
        xor eax,eax
        xor di,di
        mov cx,4000h                    ; 4000h dwords = 64 KB
        rep stosd
        pop edi
        pop eax
        mov cx,40h
        pop ax
        ret
.full:  mov cx,8000h
        pop ax
        ret
