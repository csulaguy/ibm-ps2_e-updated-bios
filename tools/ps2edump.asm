; PS2EDUMP.COM 2.0 - PS/2 E (9533) capture shell. CONFIG.SYS: SHELL=A:\PS2EDUMP.COM
; nasm -f bin -o PS2EDUMP.COM ps2edump.asm
;
; At every boot: CMOS snapshot "boot" into A:\CMOSLOG.TXT (hex + bytes changed since the last snapshot;
; the diff leaves out 00-0D, the RTC clock and status registers).
; First boot (no BIOS1.BIN yet): writes dump set 1 automatically.
; Commands:
;   SC       run IBM's System Configuration from the RAM disk (TPRAM.SYS; SC.EXE + USERINT.EXE copied there
;            once per boot, less floppy seeking); CMOS snapshot before and after
;   MENU     run IBM's Starter Disk menu (A:\COMMAND.COM); CMOS snapshot before and after
;   CMOS     CMOS snapshot only
;   DUMP     write the next dump set n = 1..9:
;              BIOSn.BIN 128 KB E000:0000-F000:FFFF   CMOSn.BIN 128 B CMOS 00-7F
;              NVRAMn.BIN 2 KB  extended NVRAM (index ports 74h/75h, data 76h), where SC.EXE keeps its settings
;              IDEn.BIN  512 B ATA IDENTIFY, 1F0h master   MBRn.BIN 512 B drive 80h sector 0 (INT 13h)
;              I13n.BIN  16 B  INT 13h AH=08 80h: AX BX CX DX flags; INT 15h C0 model submodel rev
;   REBOOT   warm boot
;   anything else is written to the log as a note (say what you changed: "LPT 3BC -> 378")
; A snapshot also runs at each boot, so a setup program that reboots on save is still caught.
        cpu 386
        org 100h
start:
        mov sp,stack_top
        mov bx,(prog_end-start+100h+15)/16
        mov ah,4Ah              ; shrink to our size so EXEC has memory (ES = PSP)
        int 21h
        mov dx,s_banner
        call puts
        mov si,l_boot
        call snap
        mov dx,n_bios1
        call fexists
        jnc mainloop
        mov al,'1'
        call dumpset
mainloop:
        mov dx,s_prompt
        call puts
        mov dx,inbuf
        mov byte [inbuf],78
        mov ah,0Ah
        int 21h
        mov dx,s_crlf
        call puts
        xor cx,cx               ; uppercase, trimmed ASCIIZ copy in line
        mov cl,[inbuf+1]
        mov si,inbuf+2
        mov di,line
.sk:    jcxz .end
        cmp byte [si],' '
        jne .cp
        inc si
        dec cx
        jmp .sk
.cp:    jcxz .end
        lodsb
        cmp al,'a'
        jb .st
        cmp al,'z'
        ja .st
        sub al,20h
.st:    stosb
        dec cx
        jmp .cp
.end:   mov byte [di],0
.tr:    cmp di,line
        je .tz
        cmp byte [di-1],' '
        jne .tz
        dec di
        mov byte [di],0
        jmp .tr
.tz:    cmp byte [line],0
        je mainloop
        mov si,c_sc
        call streq
        jne .n1
        call setup_ram          ; SC.EXE + USERINT.EXE to the RAM disk (once per boot)
        mov si,l_besc
        call snap
        mov dx,p_sc
        call run
        mov dl,0                ; current drive back to A:
        mov ah,0Eh
        int 21h
        mov si,l_afsc
        call snap
        jmp mainloop
.n1:    mov si,c_menu
        call streq
        jne .n2
        mov si,l_bemenu
        call snap
        mov dx,p_menu
        call run
        mov si,l_afmenu
        call snap
        jmp mainloop
.n2:    mov si,c_cmos
        call streq
        jne .n3
        mov si,l_cmos
        call snap
        jmp mainloop
.n3:    mov si,c_dump
        call streq
        jne .n4
        mov al,'1'
.nd:    mov [n_bios1+4],al
        mov dx,n_bios1
        push ax
        call fexists
        pop ax
        jc .free
        inc al
        cmp al,'9'
        jbe .nd
        mov dx,s_nofree
        call puts
        jmp mainloop
.free:  call dumpset
        jmp mainloop
.n4:    mov si,c_reboot
        call streq
        je reboot
        call logopen            ; anything else: a note
        jc mainloop
        mov si,s_note
        call logstr
        mov si,line
        call logstr
        mov si,s_crlfz
        call logstr
        call logclose
        mov dx,s_noted
        call puts
        jmp mainloop

reboot: mov ax,40h
        mov ds,ax
        mov word [72h],1234h
        jmp 0FFFFh:0

streq:  mov di,line             ; ZF=1 if line == ASCIIZ at SI
.l:     mov al,[si]
        cmp al,[di]
        jne .r
        inc si
        inc di
        or al,al
        jnz .l
.r:     ret

; ---- EXEC program at DX (empty command tail)
run:    mov [runname],dx
        push cs
        pop es
        mov word [pb],0
        mov word [pb+2],tail
        mov [pb+4],cs
        mov word [pb+6],5Ch
        mov [pb+8],cs
        mov word [pb+10],6Ch
        mov [pb+12],cs
        mov bx,pb
        mov [savesp],sp
        mov ax,4B00h
        int 21h
        cli
        mov bx,cs
        mov ss,bx
        mov sp,[cs:savesp]
        sti
        mov ds,bx
        mov es,bx
        jnc .ok
        mov dx,s_execf
        call puts
        mov dx,[runname]
        call putz
        mov dx,s_crlf
        call puts
.ok:    ret

; ---- find the TPRAM drive (volume label TPRAMDISK), copy SC.EXE and USERINT.EXE there, make it current
; Afterwards p_sc points at the RAM copy. Falls back to A:\SC.EXE if there is no RAM disk.
setup_ram:
        cmp byte [ramok],0
        je .look
        mov dl,[drv]            ; already copied this boot: just make it current
        sub dl,'A'
        mov ah,0Eh
        int 21h
        ret
.look:  mov byte [drv],'C'
.try:   mov al,[drv]
        mov [spec],al
        mov dx,80h              ; DTA = PSP:80
        mov ah,1Ah
        int 21h
        mov dx,spec
        mov cx,08h
        mov ah,4Eh
        int 21h
        jc .next
        mov si,80h+1Eh
        mov di,s_label
        mov cx,8
        repe cmpsb
        je .found
.next:  inc byte [drv]
        cmp byte [drv],'J'
        jbe .try
        mov dx,s_noram
        jmp puts
.found: mov ah,48h              ; 32 KB copy buffer
        mov bx,800h
        int 21h
        jc .nomem
        mov [bufseg],ax
        mov si,n_sc
        call copy1
        jc .free
        mov si,n_ui
        call copy1
        jc .free
        mov al,[drv]
        mov [p_sc],al
        mov byte [ramok],1
        mov dl,al
        sub dl,'A'
        mov ah,0Eh
        int 21h
.free:  mov es,[bufseg]
        mov ah,49h
        int 21h
        push cs
        pop es
        ret
.nomem: mov dx,s_noram
        jmp puts

copy1:  mov di,srcn+3           ; A:\<SI> -> <drv>:\<SI>; CF on error
        call strcpy
        mov di,dstn+3
        call strcpy
        mov al,[drv]
        mov [dstn],al
        mov dx,s_copy
        call puts
        mov dx,dstn
        call putz
        mov dx,srcn
        mov ax,3D00h
        int 21h
        jc .r
        mov [hs],ax
        mov dx,dstn
        xor cx,cx
        mov ah,3Ch
        int 21h
        jc .cls
        mov [hd],ax
.lp:    push ds
        mov bx,[hs]
        mov cx,8000h
        xor dx,dx
        mov ds,[cs:bufseg]
        mov ah,3Fh
        int 21h
        pop ds
        jc .both
        or ax,ax
        jz .both
        mov cx,ax
        push ds
        mov bx,[hd]
        xor dx,dx
        mov ds,[cs:bufseg]
        mov ah,40h
        int 21h
        pop ds
        jc .both
        jmp .lp
.both:  pushf
        mov bx,[hd]
        mov ah,3Eh
        int 21h
        popf
.cls:   pushf
        mov bx,[hs]
        mov ah,3Eh
        int 21h
        mov dx,s_crlf
        call puts
        popf
.r:     ret

strcpy: push si
.l:     lodsb
        stosb
        or al,al
        jnz .l
        pop si
        ret

; ---- CMOS snapshot, label = ASCIIZ at SI
snap:   push si
        mov di,cur
        xor cx,cx
.rd:    mov al,cl
        or al,80h
        out 70h,al
        jmp $+2
        in al,71h
        stosb
        inc cl
        cmp cl,80h
        jb .rd
        mov al,0Dh
        out 70h,al
        mov byte [haveprev],0   ; previous snapshot + sequence from A:\LAST.BIN (129 bytes)
        mov dx,n_last
        mov ax,3D00h
        int 21h
        jc .np
        mov bx,ax
        mov dx,prev
        mov cx,129
        mov ah,3Fh
        int 21h
        pushf
        push ax
        mov ah,3Eh
        int 21h
        pop ax
        popf
        jc .np
        cmp ax,129
        jne .np
        mov byte [haveprev],1
        mov al,[prev+128]
        inc al
        mov [seq],al
        jmp .hd
.np:    mov byte [seq],1
.hd:    call logopen
        pop si
        jc .ret
        push si
        mov si,s_hdr
        call logstr
        mov al,[seq]
        call logdec
        mov al,' '
        call logch
        pop si
        call logstr
        mov si,s_crlfz
        call logstr
        xor bx,bx               ; 8 rows of 16
.row:   mov al,bl
        call loghex
        mov al,':'
        call logch
        mov cx,16
.col:   mov al,' '
        call logch
        mov al,[cur+bx]
        call loghex
        inc bx
        loop .col
        mov si,s_crlfz
        call logstr
        cmp bx,128
        jb .row
        cmp byte [haveprev],0
        je .first
        mov si,s_chg
        call logstr
        mov dx,s_chg
        call putz
        xor bx,bx
        xor bp,bp
.df:    cmp bx,0Eh              ; skip RTC time and status A-D (00-0D): they always change
        jb .dn
        mov al,[cur+bx]
        cmp al,[prev+bx]
        je .dn
        inc bp
        mov di,tmp
        mov al,' '
        stosb
        mov al,bl
        call hex2
        mov al,':'
        stosb
        mov al,[prev+bx]
        call hex2
        mov al,'>'
        stosb
        mov al,[cur+bx]
        call hex2
        mov byte [di],0
        mov si,tmp
        call logstr
        mov dx,tmp
        call putz
.dn:    inc bx
        cmp bx,128
        jb .df
        or bp,bp
        jnz .dd
        mov si,s_none
        call logstr
        mov dx,s_none
        call putz
.dd:    mov si,s_crlfz
        call logstr
        mov dx,s_crlf
        call puts
        jmp .sv
.first: mov si,s_first
        call logstr
.sv:    call nvsnap
        call logclose
        mov al,[seq]
        mov [cur+128],al
        mov dx,n_last
        mov si,cur
        mov cx,129
        call wfile
.ret:   ret

; ---- extended NVRAM (PS/2: index 74h low / 75h high, data 76h), 2 KB; diff vs A:\LASTNV.BIN into the open log
nvread: push cs                 ; DI = buffer
        pop es
        xor bx,bx
        cld
.r:     mov ax,bx
        cli
        out 74h,al
        jmp $+2
        mov al,ah
        out 75h,al
        jmp $+2
        in al,76h
        sti
        stosb
        inc bx
        cmp bx,NVSIZE
        jb .r
        ret
nvsnap: mov di,nvcur
        call nvread
        mov dx,n_lastnv
        mov ax,3D00h
        int 21h
        jc .first
        mov bx,ax
        mov dx,nvprev
        mov cx,NVSIZE
        mov ah,3Fh
        int 21h
        pushf
        push ax
        mov ah,3Eh
        int 21h
        pop ax
        popf
        jc .first
        cmp ax,NVSIZE
        jne .first
        mov si,s_nvchg
        call logstr
        mov dx,s_nvchg
        call putz
        xor bx,bx
        xor bp,bp
.df:    mov al,[nvcur+bx]
        cmp al,[nvprev+bx]
        je .dn
        inc bp
        mov di,tmp
        mov al,' '
        stosb
        mov al,bh
        call hex2
        mov al,bl
        call hex2
        mov al,':'
        stosb
        mov al,[nvprev+bx]
        call hex2
        mov al,'>'
        stosb
        mov al,[nvcur+bx]
        call hex2
        mov byte [di],0
        mov si,tmp
        call logstr
        mov dx,tmp
        call putz
.dn:    inc bx
        cmp bx,NVSIZE
        jb .df
        or bp,bp
        jnz .dd
        mov si,s_none
        call logstr
        mov dx,s_none
        call putz
.dd:    mov si,s_crlfz
        call logstr
        mov dx,s_crlf
        call puts
        jmp .sv
.first: mov si,s_nvfirst        ; first time: full hex dump of the NVRAM into the log
        call logstr
        xor bx,bx
.row:   test bl,0Fh
        jnz .col
        mov al,bh
        call loghex
        mov al,bl
        call loghex
        mov al,':'
        call logch
.col:   mov al,' '
        call logch
        mov al,[nvcur+bx]
        call loghex
        inc bx
        test bl,0Fh
        jnz .nx
        mov si,s_crlfz
        call logstr
.nx:    cmp bx,NVSIZE
        jb .row
.sv:    mov dx,n_lastnv
        mov si,nvcur
        mov cx,NVSIZE
        jmp wfile

hex2:   push ax                 ; AL -> 2 hex digits at [DI]
        shr al,4
        call .d
        pop ax
        and al,0Fh
.d:     add al,'0'
        cmp al,'9'
        jbe .s
        add al,7
.s:     stosb
        ret
loghex: push di
        mov di,tmp2
        call hex2
        mov byte [di],0
        mov si,tmp2
        call logstr
        pop di
        ret
logdec: push di                 ; AL as 3 decimal digits
        mov di,tmp2
        xor ah,ah
        mov dl,100
        div dl
        add al,'0'
        stosb
        mov al,ah
        xor ah,ah
        mov dl,10
        div dl
        add ax,3030h
        stosw
        mov byte [di],0
        mov si,tmp2
        call logstr
        pop di
        ret
logch:  mov [tmp2],al
        mov byte [tmp2+1],0
        push si
        mov si,tmp2
        call logstr
        pop si
        ret

logopen:                        ; A:\CMOSLOG.TXT for append; CF=1 on error
        mov dx,n_log
        mov ax,3D01h
        int 21h
        jnc .op
        mov ah,3Ch
        xor cx,cx
        int 21h
        jc .err
.op:    mov [loghnd],ax
        mov bx,ax
        mov ax,4202h
        xor cx,cx
        xor dx,dx
        int 21h
        clc
        ret
.err:   mov dx,s_logf
        call puts
        stc
        ret
logclose:
        mov bx,[loghnd]
        mov ah,3Eh
        int 21h
        ret
logstr: push ax                 ; ASCIIZ at SI
        push bx
        push cx
        push dx
        mov dx,si
        xor cx,cx
.l:     lodsb
        or al,al
        jz .w
        inc cx
        jmp .l
.w:     mov bx,[loghnd]
        mov ah,40h
        int 21h
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; ---- dump set, AL = digit
dumpset:
        mov [n_bios1+4],al
        mov [n_cmos+4],al
        mov [n_nv+5],al
        mov [n_ide+3],al
        mov [n_mbr+3],al
        mov [n_i13+3],al
        mov dx,s_dump
        call puts
        mov dx,n_bios1
        call putz
        mov dx,s_crlf
        call puts
        mov dx,n_bios1
        call fcreate
        jc .fail
        mov ax,0E000h
        call dumpseg
        jc .fail
        mov ax,0F000h
        call dumpseg
        jc .fail
        mov bx,[handle]
        mov ah,3Eh
        int 21h
        push cs
        pop es
        mov di,buf
        xor cx,cx
.cm:    mov al,cl
        or al,80h
        out 70h,al
        jmp $+2
        in al,71h
        stosb
        inc cl
        cmp cl,80h
        jb .cm
        mov al,0Dh
        out 70h,al
        mov dx,n_cmos
        mov si,buf
        mov cx,128
        call wfile
        mov di,nvcur            ; extended NVRAM
        call nvread
        mov dx,n_nv
        mov si,nvcur
        mov cx,NVSIZE
        call wfile
        call clrbuf             ; IDENTIFY
        mov dx,1F6h
        mov al,0A0h
        out dx,al
        call ide_wait
        jc .noide
        mov dx,1F7h
        mov al,0ECh
        out dx,al
        call ide_wait
        jc .noide
        mov dx,1F7h
        in al,dx
        test al,08h
        jz .noide
        mov dx,1F0h
        mov di,buf
        mov cx,256
        cld
        rep insw
.noide: mov dx,n_ide
        mov si,buf
        mov cx,512
        call wfile
        call clrbuf             ; MBR
        mov bx,buf
        mov ax,0201h
        mov cx,0001h
        mov dx,0080h
        int 13h
        push cs
        pop es
        mov dx,n_mbr
        mov si,buf
        mov cx,512
        call wfile
        call clrbuf             ; INT 13h 08 + INT 15h C0
        mov ah,08h
        mov dl,80h
        push es
        int 13h
        pop es
        pushf
        mov [buf],ax
        mov [buf+2],bx
        mov [buf+4],cx
        mov [buf+6],dx
        pop ax
        mov [buf+8],ax
        mov ah,0C0h
        push es
        int 15h
        jc .no15
        mov ax,[es:bx+2]
        mov dl,[es:bx+4]
        pop es
        mov [buf+10],ax
        mov [buf+12],dl
        jmp .w13
.no15:  pop es
.w13:   mov dx,n_i13
        mov si,buf
        mov cx,16
        call wfile
        mov dx,s_dumpok
        call puts
        ret
.fail:  mov dx,s_wfail
        call puts
        ret

clrbuf: push cs
        pop es
        mov di,buf
        mov cx,256
        xor ax,ax
        cld
        rep stosw
        ret

dumpseg:                        ; AX = segment, 64 KB to [handle]; CF on error
        push ds
        mov ds,ax
        mov bx,[cs:handle]
        xor dx,dx
        mov cx,8000h
        mov ah,40h
        int 21h
        jc .r
        mov dx,8000h
        mov cx,8000h
        mov ah,40h
        int 21h
.r:     pop ds
        ret

ide_wait:                       ; CF=1 on timeout or no controller
        mov dx,1F7h
        mov si,40
.o:     xor cx,cx
.i:     in al,dx
        cmp al,0FFh
        je .t
        test al,80h
        jz .ok
        loop .i
        dec si
        jnz .o
.t:     stc
        ret
.ok:    clc
        ret

fexists:                        ; DX = name; CF=1 if missing
        mov ax,3D00h
        int 21h
        jc .r
        mov bx,ax
        mov ah,3Eh
        int 21h
        clc
.r:     ret
fcreate:                        ; DX = name; CF on error
        mov ah,3Ch
        xor cx,cx
        int 21h
        jc .r
        mov [handle],ax
.r:     ret
wfile:                          ; DX = name, SI = data, CX = length
        push cx
        push si
        call fcreate
        pop dx
        pop cx
        jc .f
        mov bx,[handle]
        mov ah,40h
        int 21h
        mov ah,3Eh
        int 21h
        ret
.f:     mov dx,s_wfail
        jmp puts
puts:   mov ah,9
        int 21h
        ret
putz:   push si                 ; ASCIIZ at DX
        mov si,dx
.l:     lodsb
        or al,al
        jz .r
        mov dl,al
        mov ah,2
        int 21h
        jmp .l
.r:     pop si
        ret

s_banner db 'PS2EDUMP 2.2 - PS/2 E capture shell. Log: A:\CMOSLOG.TXT',13,10
         db 'Commands: SC  MENU  CMOS  DUMP  REBOOT   (any other text = note in the log)',13,10,'$'
s_prompt db 'PS2E> $'
s_crlf   db 13,10,'$'
s_crlfz  db 13,10,0
s_noted  db 'Noted.',13,10,'$'
s_note   db '-- note: ',0
s_hdr    db '== #',0
s_chg    db 'changed:',0
s_none   db ' none',0
s_first  db '(first snapshot)',13,10,0
s_dump   db 'Writing dump set: $'
s_dumpok db 'Dump set written.',13,10,'$'
s_nofree db 'All dump sets 1-9 exist.',13,10,'$'
s_wfail  db 'Write failed (disk full or write-protected?)',13,10,'$'
s_logf   db 'Cannot open A:\CMOSLOG.TXT',13,10,'$'
s_execf  db 'Could not start $'
s_noram  db 'No RAM disk: running SC from the diskette.',13,10,'$'
s_copy   db 'Copying to RAM disk: $'
s_label  db 'TPRAMDIS'
spec     db 'C:\*.*',0
drv      db 'C'
ramok    db 0
bufseg   dw 0
hs       dw 0
hd       dw 0
n_sc     db 'SC.EXE',0
n_ui     db 'USERINT.EXE',0
srcn     db 'A:\',0,'            ',0
dstn     db 'C:\',0,'            ',0
l_boot   db 'boot',0
l_besc   db 'before SC',0
l_afsc   db 'after SC',0
l_bemenu db 'before MENU',0
l_afmenu db 'after MENU',0
l_cmos   db 'cmos',0
c_sc     db 'SC',0
c_menu   db 'MENU',0
c_cmos   db 'CMOS',0
c_dump   db 'DUMP',0
c_reboot db 'REBOOT',0
p_sc     db 'A:\SC.EXE',0
p_menu   db 'A:\COMMAND.COM',0
n_log    db 'A:\CMOSLOG.TXT',0
n_last   db 'A:\LAST.BIN',0
n_bios1  db 'BIOS1.BIN',0
n_cmos   db 'CMOS1.BIN',0
n_nv     db 'NVRAM1.BIN',0
n_lastnv db 'A:\LASTNV.BIN',0
s_nvchg  db 'nvram changed:',0
s_nvfirst db 'NVRAM (first snapshot):',13,10,0
n_ide    db 'IDE1.BIN',0
n_mbr    db 'MBR1.BIN',0
n_i13    db 'I131.BIN',0
tail     db 0,13
handle   dw 0
loghnd   dw 0
savesp   dw 0
runname  dw 0
seq      db 0
haveprev db 0
pb       times 14 db 0
tmp      times 16 db 0
tmp2     times 8 db 0
inbuf    times 82 db 0
line     times 82 db 0
NVSIZE   equ 2048
nvcur    times NVSIZE db 0
nvprev   times NVSIZE db 0
cur      times 130 db 0
prev     times 130 db 0
buf      times 512 db 0
         times 1024 db 0
stack_top:
prog_end:
