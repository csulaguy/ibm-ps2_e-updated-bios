; quickmem.asm - PS/2 E 61G3112: quick memory test (placed in F000's zero fill, see ps2epatch.py)
; IBM's POST tests every 64 KB block (conventional and extended) with F000:56C2, CX = words (8000h = whole
; block): data-line patterns, AA55/55AA/01010101/AAAA5555 write+verify passes, then it leaves the block all
; zero. POST relies on that end state (zeroed memory, every byte written once so parity is valid).
; F000:13A8 mov cx,8000h -> call quickcx. CMOS 5Dh bit 0 = 0 (set by setup only): zero the whole
; block in one pass (ES = block selector, limit FFFFh), then let IBM's test run on the first 128 bytes, whose
; tail zeroes them again -> same end state as the full test. Bit 0 = 1 / unset FF: IBM's full test (default,
; since v3 still failed on hardware).
; v1 and v2 hung after 640 KB on hardware: they passed index 5Dh, and IBM's helper F000:2025 takes the NMI
; mask from bit 7 of the index (it reselects 0Fh with that bit), so they re-enabled NMI in protected mode with no
; NMI handler. POST always passes indexes with bit 7 set (8Eh, D4h); so does this one now.
        cpu 386
        bits 16
        org QM_ORG
CMOSRD  equ 2025h
quickcx:
        push ax
        mov al,0DDh                     ; 5Dh with bit 7 set: IBM's helper leaves NMI masked
        call CMOSRD
        test al,1
        jnz .full                       ; bit 0 = 1 (also never-set FF): IBM's full test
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
