; xlat.asm - PS/2 E (9533) BIOS 61G3112: LBA-assisted translation for IDE drives over 528 MB
; Assembled at E000:XLAT_ORG and placed in the 0xCC filler of the E000 half (just below IBM's code at C0D0).
; nasm -f bin -DXLAT_ORG=0xB800 -o xlat.bin xlat.asm   (tools/ps2epatch.py does this and applies the hooks)
;
; IBM's fixed-disk code builds the drive parameter table (FDPT) in the EBDA from ATA IDENTIFY (E000:D9AB):
;   [0] cyl  [2] heads  [5] precomp  [8] control  [9] multi count  [0E] spt  -- physical geometry.
; The BIOS then hands that geometry out through INT 13h: AH=08 returns (cyl-2) in 10 bits, which wraps for
; drives with more than 1024 cylinders (4066 -> 993), and AH=02/03/04 can only reach cylinders 0-1023.
;
; Fix: the FDPT stays physical (INIT DRIVE PARAMETERS, AH=09, still uses it), and two bytes the table does not
; use on ATA (XT-era fields) carry the translation:
;   [4] logical heads (0 = no translation)    [7] bit 0: the drive takes LBA addressing
; Hooks (see ps2epatch.py):
;   post   - jumped to from E000:D9FB (end of the FDPT builder): picks the logical head count
;   xlat   - called from E000:DD4D (task-file register setup): logical CHS -> LBA (or physical CHS)
;   geo08  - called from E000:DED4 (INT 13h AH=08): reports the logical geometry
        cpu 386
        bits 16
        org XLAT_ORG
        jmp near post                   ; XLAT_ORG+0  (entered by JMP from D9FB)
        jmp near xlat                   ; XLAT_ORG+3  (CALL from DD4D)
        jmp near geo08                  ; XLAT_ORG+6  (CALL from DED4)

FDPT_LH  equ 4
FDPT_FL  equ 7
GETFDPT  equ 0E304h             ; IBM: DL bit 0 = drive -> ES:BX = FDPT (clobbers AX)

; ---------------------------------------------------------------- post
; Entered by JMP from D9FB. DS:SI = FDPT being built, ES:DI = IDENTIFY data (0:7C00).
; Must finish with IBM's tail: clc / pop si / pop ds / ret.
post:
        pushad
        mov bp,si                       ; FDPT pointer (pushad saved BP)
        mov byte [si+FDPT_LH],0
        mov byte [si+FDPT_FL],0
        test byte [es:di+63h],02h       ; IDENTIFY word 49 bit 9: LBA supported
        jz .nolba
        mov byte [si+FDPT_FL],1
.nolba: movzx eax,word [si]             ; physical cylinders
        cmp eax,1024
        jbe .done                       ; fits CHS as it is
        movzx ecx,byte [si+2]           ; physical heads
        jcxz .done
        cmp cl,16
        ja .done
        movzx ebx,byte [si+0Eh]         ; sectors per track
        or bx,bx
        jz .done
        mul ecx                         ; cyl * heads
        mul ebx                         ; * spt = total sectors (CHS capacity)
        mov edi,eax
        mov si,lh_table                 ; smallest standard head count that keeps cylinders <= 1024
.next:  movzx ecx,byte [cs:si]
        cmp cl,255
        je .pick
        mov eax,1024
        mul ecx
        mul ebx                         ; 1024 * heads * spt
        cmp edi,eax
        jbe .pick
        inc si
        jmp short .next
.pick:  mov [ds:bp+FDPT_LH],cl
.done:  popad
        clc
        pop si
        pop ds
        ret

lh_table db 32,64,128,255

; ---------------------------------------------------------------- xlat
; Called from DD4D in place of IBM's register setup (DD4D-DD6F). On entry: AH = function, CX/DH = cylinder/
; sector/head as the caller gave them, DL = drive (0/1), BP = IBM's frame (bp-8 sector, bp-7 cyl low,
; bp-6 cyl high, bp-5 drive/head). Leaves all registers as IBM's code did (DH masked to 4 bits).
xlat:
        pushad
        mov bl,cl                       ; IBM's original setup (done with BX so AX/CX/DX stay intact)
        and bl,3Fh
        mov [bp-8],bl
        mov [bp-7],ch
        mov bl,cl
        shr bl,6
        mov [bp-6],bl
        mov bl,dh
        and bl,0Fh
        mov bh,dl
        shl bh,4
        or bl,bh
        or bl,0A0h
        mov [bp-5],bl
        cmp ah,02h                      ; translate only sector-addressed functions: 02-04, 0A-0C
        jb .out
        cmp ah,04h
        jbe .tr
        cmp ah,0Ah
        jb .out
        cmp ah,0Ch
        ja .out
.tr:    push es
        call GETFDPT                    ; ES:BX = FDPT (AX clobbered; AH no longer needed)
        movzx esi,byte [es:bx+FDPT_LH]  ; logical heads
        or si,si
        jz .pop
        movzx edi,byte [es:bx+0Eh]      ; spt
        mov al,cl                       ; AX = 10-bit cylinder
        shr al,6
        mov ah,al
        mov al,ch
        movzx eax,ax
        push dx
        mul esi                         ; cyl * LH
        pop dx
        push dx
        movzx edx,dh
        add eax,edx                     ; + head
        mul edi                         ; * spt
        pop dx
        push cx
        and cx,3Fh
        dec cx
        movzx ecx,cx
        add eax,ecx                     ; + sector - 1
        pop cx
        test byte [es:bx+FDPT_FL],1
        jz .chs
        mov [bp-8],al                   ; LBA mode: 1F3..1F5 = LBA 0-23, 1F6 = 1110 d LBA 24-27
        mov [bp-7],ah
        shr eax,16
        mov [bp-6],al
        and ah,0Fh
        shl dl,4
        or ah,dl
        or ah,0E0h
        mov [bp-5],ah
        jmp short .pop
.chs:   push dx                         ; drive without LBA: back to physical CHS
        movzx ecx,byte [es:bx+2]        ; physical heads
        push eax
        mov eax,ecx
        mul edi                         ; heads * spt
        mov ecx,eax
        pop eax
        xor edx,edx
        div ecx                         ; EAX = cylinder, EDX = remainder
        mov [bp-7],al
        mov [bp-6],ah
        mov eax,edx
        xor edx,edx
        div edi                         ; EAX = head, EDX = sector - 1
        inc dl
        mov [bp-8],dl
        pop dx
        shl dl,4
        or al,dl
        or al,0A0h
        mov [bp-5],al
.pop:   pop es
.out:   popad
        and dh,0Fh
        ret

; ---------------------------------------------------------------- geo08
; Called from DED4 (INT 13h AH=08) with ES:BX = FDPT; returns CH/CL/DH like IBM's code (which then sets
; DL, AX and returns). Untranslated drives get IBM's numbers, clamped to cylinder 1023 instead of wrapping.
geo08:
        push ebx
        push esi
        push edi
        movzx esi,byte [es:bx+FDPT_LH]
        or si,si
        jnz .log
        mov ax,[es:bx]
        sub ax,2                        ; IBM keeps the last cylinder for diagnostics
        cmp ax,1023
        jbe .ok
        mov ax,1023
        jmp short .ok
.log:   movzx eax,word [es:bx]          ; physical cyl
        movzx edi,byte [es:bx+2]        ; physical heads
        push edx
        mul edi
        xor edx,edx
        div esi                         ; logical cylinders = cyl * heads / LH
        pop edx
        cmp eax,1024
        jbe .c
        mov eax,1024
.c:     dec ax                          ; highest cylinder number
.ok:    mov ch,al
        and ax,300h
        shr ax,2
        or al,[es:bx+0Eh]
        mov cl,al
        or si,si
        jnz .lh
        mov dh,[es:bx+2]
        dec dh
        jmp short .r
.lh:    mov ax,si
        dec al
        mov dh,al
.r:     pop edi
        pop esi
        pop ebx
        ret
