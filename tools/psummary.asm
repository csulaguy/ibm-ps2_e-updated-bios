; psummary.asm - PS/2 E (9533) boot summary screen, ThinkPad style (tpsetup summary_box layout)
; Far-called from a stub in F000's zero fill at the end of POST, right before IBM's INT 19h (F000:1DBB).
; Real mode, all registers and flags preserved. Countdown: CMOS 5Eh = 10xsssss (2-30 s), else 5 s.
; F1 runs setup (copied to RAM), Enter boots now, Space holds the screen until Enter or F1.
        cpu 386
        bits 16
        org SUM_ORG

; Entry, far-called from F000:1DBB, which was "call 3D4Bh / sti / int 19h / hlt" and is now
; "call far E000:SUM_ORG / int 19h". IBM's 3D4Bh (cache setup) is a near routine in F000: we reach it with a
; far jump and a return address pointing at a RETF that is already in IBM's code (F000:3633), which brings us
; back here. No new code in F000: its zero fill at CC00-DFFF is POST scratch RAM (segment FCC0 at F000:4FB5).
entry:
        push cs
        push word .back
        push word 3633h                 ; F000:3633 = retf
        jmp 0F000h:3D4Bh
.back:  sti
summary:
        pushf
        pushad
        push ds
        push es
        push fs
        push gs
        sti
        cld
        push cs
        pop ds
        mov ax,40h
        mov fs,ax
        mov ax,0B800h
        cmp byte [fs:49h],7
        jne .vs
        mov ax,0B000h
.vs:    mov es,ax
        mov gs,ax                       ; GS keeps the video segment while ES is lent to INT 13h
        ; clear screen
        xor di,di
        mov ax,0720h
        mov cx,80*25
        rep stosw
        ; title line
        mov bl,0Fh
        mov dx,0000h
        mov si,s_title
        call putsat
        mov si,s_bios
        call puts
        call putdate
        mov si,s_setver
        call puts
        ; box
        call drawbox
        mov bl,0Fh
        mov dx,0612h
        mov si,s_boxt
        call putsat
        mov bl,07h
        ; ---- left column
        mov dx,0803h
        mov si,s_cpu
        call putsat
        mov dx,0903h
        mov si,s_npu
        call putsat
        mov si,s_none
        test byte [fs:10h],2
        jz .np
        mov si,s_inst
.np:    call puts
        mov dx,0A03h
        mov si,s_clk
        call putsat
        mov dx,0B03h
        mov si,s_fda
        call putsat
        mov al,10h
        call cmosrd
        shr al,4
        call putfd
        mov dx,0C03h
        mov si,s_disp
        call putsat
        mov al,21h
        call cmosrd
        and ax,7
        shl ax,4
        add ax,2100h
        call puthex4
        mov si,s_hclose
        call puts
        mov dx,0D03h
        mov si,s_pn
        call putsat
        mov dx,0E03h
        mov si,s_date
        call putsat
        call putdate
%ifndef NO_QUICKMEM
        mov dx,0F03h
        mov si,s_memt
        call putsat
        mov al,5Dh
        call cmosrd
        mov si,s_quick
        test al,1
        jz .mt
        mov si,s_full
.mt:    call puts
%endif
        ; ---- right column
        mov dx,082Ah
        mov si,s_base
        call putsat
        int 12h
        movzx eax,ax
        call putkb
        mov dx,092Ah
        mov si,s_ext
        call putsat
        mov ah,88h
        int 15h
        jnc .ex
        xor ax,ax
.ex:    movzx eax,ax
        call putkb
        mov dx,0A2Ah
        mov si,s_hdc
        call putsat
        mov cl,0
        call putdisk
        mov dx,0B2Ah
        mov si,s_hdd
        call putsat
        mov cl,1
        call putdisk
        mov dx,0C2Ah
        mov si,s_ser
        call putsat
        mov bp,0
        mov ch,'C'
        call putports
        mov dx,0D2Ah
        mov si,s_par
        call putsat
        mov bp,8
        mov ch,'L'
        call putports
        ; ---- under the box: drive model and geometry
        cmp byte [fs:75h],0
        je .nodisk
        mov dx,1202h
        mov si,s_hdmodel
        call putsat
        call putmodel
        call fdpt0
        jc .nodisk
        mov dx,1302h
        mov si,s_rep
        call putsat
        movzx eax,word [es:bx]
        movzx ecx,byte [es:bx+2]
        movzx edx,byte [es:bx+0Eh]
        call putchs
        mov ah,08h
        mov dl,80h
        int 13h
        jc .nodisk
        push dx
        push cx
        mov dx,1328h
        mov si,s_uses
        call putsat
        pop cx
        pop dx
        movzx eax,ch
        mov ah,cl
        shr ah,6
        inc eax
        push dx
        push cx
        movzx ecx,dh
        inc ecx
        pop dx                          ; old CX
        and dx,3Fh
        movzx edx,dx
        call putchs
        pop dx
.nodisk:
        ; ---- countdown
        mov al,5Eh
        call cmosrd
        mov ah,al
        and ah,0E0h
        cmp ah,80h
        jne .def
        and al,1Fh
        cmp al,2
        jb .def
        cmp al,30
        jbe .sec
.def:   mov al,5
.sec:   movzx ax,al
        mov cx,182
        mul cx
        mov cx,10
        div cx                          ; ticks = s * 18.2
        mov bp,ax
        mov si,[fs:6Ch]                 ; t0
        mov di,0FFFFh                   ; last shown
        xor ecx,ecx
.loop:  mov ax,[fs:6Ch]
        sub ax,si
        cmp ax,bp
        jae .boot
        mov dx,bp
        sub dx,ax                       ; ticks left
        mov ax,dx
        mov dx,10
        mul dx
        add ax,181
        adc dx,0
        mov bx,182
        div bx                          ; seconds left, rounded up
        cmp ax,di
        je .key
        mov di,ax
        push ax
        call clr24
        mov dx,1800h
        mov bl,07h
        push si
        mov si,s_press
        call putsat
        pop si
        pop ax
        movzx eax,ax
        call putu
.key:   inc ecx
        cmp ecx,60000000
        ja .boot                        ; BIOS tick not running: do not hang
        mov ah,01h
        int 16h
        jz .loop
        mov ah,00h
        int 16h
        cmp ah,3Bh
        je .setup
        cmp al,0Dh
        je .boot
        cmp al,' '
        jne .loop
        call clr24
        mov dx,1800h
        mov bl,07h
        mov si,s_held
        call putsat
.hold:  mov ah,00h
        int 16h
        cmp ah,3Bh
        je .setup
        cmp al,0Dh
        jne .hold
        jmp .boot
.setup: call runsetup
.boot:  call clr24
        mov ah,02h
        mov bh,0
        mov dx,1700h
        int 10h
        pop gs
        pop fs
        pop es
        pop ds
        popad
        popf
        retf

; F1: copy the setup program (C, setup/psetup.c) from E000:SETUP_ORG to 1000:0000 and far-call it. It returns
; only for "Exit Without Saving" (F10 restarts the machine); then we boot.
runsetup:
        push ds
        push es
        push si
        push di
        push cx
        push word 0E000h
        pop ds
        push word 1000h
        pop es
        mov si,SETUP_ORG
        xor di,di
        mov cx,SETUP_LEN
        cld
        rep movsb
        call 1000h:0000h
        pop cx
        pop di
        pop si
        pop es
        pop ds
        ret

; ---------------------------------------------------------------- helpers (DS = CS, GS = video, BL = attr)
; DH = row, DL = col -> DI
setpos: push ax
        movzx ax,dh
        imul ax,ax,80
        movzx di,dl
        add di,ax
        shl di,1
        pop ax
        ret
putsat: call setpos
puts:   push ax
.l:     lodsb
        or al,al
        jz .e
        call putc
        jmp .l
.e:     pop ax
        ret
putc:   mov [gs:di],al
        mov [gs:di+1],bl
        add di,2
        ret
; EAX unsigned decimal
putu:   push eax
        push ecx
        push edx
        xor cx,cx
        mov ecx,10
        push word 0FFFFh
.d:     xor edx,edx
        div ecx
        push dx
        or eax,eax
        jnz .d
.o:     pop ax
        cmp ax,0FFFFh
        je .x
        add al,'0'
        call putc
        jmp .o
.x:     pop edx
        pop ecx
        pop eax
        ret
putkb:  call putu
        mov si,s_kb
        jmp puts
; AX as 3 or 4 hex digits (leading zero nibble dropped)
puthex4:
        push cx
        mov cx,4
        test ah,0F0h
        jnz .h
        dec cx
        shl ax,4
.h:     rol ax,4
        push ax
        and al,0Fh
        add al,'0'
        cmp al,'9'
        jbe .p
        add al,7
.p:     call putc
        pop ax
        loop .h
        pop cx
        ret
; date from F000:FFF5
putdate:
        push ds
        push si
        push word 0F000h
        pop ds
        mov si,0FFF5h
        mov cx,8
.d:     lodsb
        call putc
        loop .d
        pop si
        pop ds
        ret
; CMOS read, AL = index (bit 7 clear: NMI stays enabled, as at the end of POST)
cmosrd: cli
        out 70h,al
        jmp $+2
        in al,71h
        sti
        ret
; diskette type nibble in AL
putfd:  movzx bx,al
        cmp bx,6
        jb .ok
        mov bx,7
.ok:    shl bx,1
        mov si,[fdtab+bx]
        mov bl,07h
        jmp puts
; ES:BX = FDPT of drive CL (0/1); CF if the drive is not there
fdptn:  cmp cl,[fs:75h]
        jae .no
        mov ax,[fs:0Eh]
        mov es,ax
        mov bx,3Dh
        or cl,cl
        jz .y
        mov bx,4Dh
.y:     clc
        ret
.no:    stc
        ret
fdpt0:  mov cl,0
        call fdptn
        ret
; "2000 MB LBA" for drive CL
putdisk:
        push es
        call fdptn
        jc .none
        movzx eax,word [es:bx]
        movzx ecx,byte [es:bx+2]
        mul ecx
        movzx ecx,byte [es:bx+0Eh]
        mul ecx
        shr eax,11
        mov cl,[es:bx+4]
        mov ch,[es:bx+7]
        pop es
        push es
        call putu
        mov si,s_mb
        test cl,cl
        jz .p
        mov si,s_mbchs
        test ch,1
        jz .p
        mov si,s_mblba
.p:     call puts
        pop es
        ret
.none:  pop es
        mov si,s_none
        jmp puts
; ports from 40:BP (4 words for COM, 3 for LPT), CH = 'C' or 'L'
putports:
        push di
        mov cx,0
        mov ah,0
.n:     mov dx,[fs:bp]
        or dx,dx
        jz .s
        cmp ah,2
        jae .s                          ; room for two in the column
        push ax
        mov si,s_com
        cmp bp,8
        jb .c
        cmp bp,0Eh
        jae .c2
        mov si,s_lpt
        jmp .c
.c2:    pop ax
        jmp .s
.c:     call puts
        pop ax
        mov al,cl
        add al,'1'
        call putc
        mov al,' '
        call putc
        push ax
        mov ax,dx
        call puthex4
        mov al,' '
        call putc
        pop ax
        inc ah
.s:     add bp,2
        inc cl
        cmp cl,4
        jb .n
        pop dx
        or ah,ah
        jnz .r
        mov si,s_none
        call puts
.r:     ret
; "C/H/S" EAX/ECX/EDX
putchs: push edx
        push ecx
        call putu
        mov al,'/'
        call putc
        pop eax
        call putu
        mov al,'/'
        call putc
        pop eax
        jmp putu
; drive 80h model string: INT 13h AH=25h (IBM's IDENTIFY) to 0:7C00, words 27-46
putmodel:
        push es
        push di
        xor ax,ax
        mov es,ax
        mov bx,7C00h
        mov ax,2500h
        mov dl,80h
        int 13h
        pop di
        pop es
        jc .x
        push ds
        push word 0
        pop ds
        mov si,7C00h+54
        mov cx,20
        ; find last non-blank to trim
        mov dx,40
.t:     mov bx,dx
        dec bx
        xor bx,1
        cmp byte [si+bx],' '
        ja .w
        dec dx
        jnz .t
.w:     mov cx,dx
        xor bx,bx
.c:     push bx
        xor bx,1
        mov al,[si+bx]
        pop bx
        cmp al,' '
        jae .ok
        mov al,'?'
.ok:    push bx
        mov bl,07h
        call putc
        pop bx
        inc bx
        loop .c
        pop ds
.x:     ret
clr24:  push di
        push ax
        push cx
        mov di,24*160
        mov ax,0720h
        mov cx,80
.f:     mov [gs:di],ax
        add di,2
        loop .f
        pop cx
        pop ax
        pop di
        ret
; double-line box rows 5-16, cols 1-78, separator row 7, divider col 40 rows 8-15
drawbox:
        mov bl,0Fh
        mov dx,0501h
        call setpos
        mov al,0C9h
        mov ah,0CDh
        mov cl,0BBh
        call hline
        mov dx,1001h
        call setpos
        mov al,0C8h
        mov ah,0CDh
        mov cl,0BCh
        call hline
        mov dx,0701h
        call setpos
        mov al,0CCh
        mov ah,0CDh
        mov cl,0B9h
        call hline
        mov dh,6
.v:     cmp dh,7
        je .nv
        mov dl,1
        call setpos
        mov al,0BAh
        call putc
        mov dl,78
        call setpos
        call putc
        cmp dh,8
        jb .nv
        mov dl,40
        call setpos
        mov al,0B3h
        call putc
.nv:    inc dh
        cmp dh,16
        jb .v
        mov dx,0728h
        call setpos
        mov al,0D1h
        call putc
        mov dx,1028h
        call setpos
        mov al,0CFh
        call putc
        ret
; AL first char, AH fill, CL last char: 78 columns from DI
hline:  call putc
        push cx
        mov cx,76
        mov al,ah
.f:     call putc
        loop .f
        pop cx
        mov al,cl
        jmp putc

s_title  db 'IBM PS/2 E (9533)', 0
s_bios   db '  BIOS 61G3112 ', 0
s_setver db '  Setup 1.1', 0
s_clk    db 'Processor Clock    : 50 MHz', 0
s_boxt   db 'System Configuration  -  IBM PS/2 E (9533)', 0
s_cpu    db 'Main Processor     : IBM 486SLC2', 0
s_npu    db 'Numeric Processor  : ', 0
s_fda    db 'Floppy Drive A:    : ', 0
s_fdb    db 'Floppy Drive B:    : ', 0
s_disp   db 'Display Type       : XGA-2 at ', 0
s_hclose db 'h', 0
s_pn     db 'BIOS Part Number   : 61G3112', 0
s_date   db 'BIOS Date          : ', 0
s_memt   db 'Memory Test        : ', 0
s_quick  db 'Quick', 0
s_full   db 'Full', 0
s_base   db 'Base Memory   : ', 0
s_ext    db 'Ext. Memory   : ', 0
s_hdc    db 'Hard Disk C:  : ', 0
s_hdd    db 'Hard Disk D:  : ', 0
s_ser    db 'Serial Ports  : ', 0
s_par    db 'Parallel Ports: ', 0
s_com    db 'COM', 0
s_lpt    db 'LPT', 0
s_kb     db ' KB', 0
s_mb     db ' MB', 0
s_mbchs  db ' MB CHS', 0
s_mblba  db ' MB LBA', 0
s_none   db 'None', 0
s_inst   db 'Installed', 0
s_hdmodel db 'Hard Disk C: ', 0
s_rep    db '  Drive reports C/H/S ', 0
s_uses   db 'BIOS uses C/H/S ', 0
s_press  db 'Press <F1> for SETUP, <Enter> to boot now ... ', 0
s_held   db 'Held. Press <F1> for SETUP or <Enter> to boot.', 0
fdtab    dw f0, f1, f2, f3, f4, f5, f6, f7
f0       db 'None', 0
f1       db '360 KB 5', 0ACh, '"', 0
f2       db '1.2 MB 5', 0ACh, '"', 0
f3       db '720 KB 3', 0ABh, '"', 0
f4       db '1.44 MB 3', 0ABh, '"', 0
f5       db '2.88 MB 3', 0ABh, '"', 0
f6       db '2.88 MB 3', 0ABh, '"', 0
f7       db 'Unknown', 0
