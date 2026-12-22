/* SPDX-License-Identifier: GPL-2.0-only
 * psetup - BIOS setup for the IBM PS/2 E (9533), AMI style. Runs from RAM (1000:0000), started by F1 on the
 * boot summary screen. Every setting is a CMOS bit field decoded from SC.EXE (see ../NOTES.md). Changes are
 * kept in a shadow copy, shown highlighted against what was in CMOS at start, and written by F10 with the
 * CRC at 32h/33h (CRC-16/CCITT, init FFFFh, over 10h-31h, big-endian); then the machine restarts.
 */
#include "hw.h"

#define PS_VER "1.0"

/* ---------------------------------------------------------------- colors: AMI blue */
#define A_N     0x1F    /* text */
#define A_HI    0x1E    /* bright / changed */
#define A_TITLE 0x1F
#define A_BAR   0x4F    /* selection bar */
#define A_BARCH 0x4E    /* selection bar on a changed row */
#define A_VAL   0x1B    /* values */
#define A_DIS   0x17
#define A_HELP  0x30    /* help line */

/* ---------------------------------------------------------------- screen */
static void vput(int x, int y, char c, u8 a) { u32 p = 0xB8000u + (y * 80 + x) * 2; pokeb(p, c); pokeb(p + 1, a); }
static void vstr(int x, int y, const char *s, u8 a) { while (*s && x < 80) vput(x++, y, *s++, a); }
static void vrect(int x0, int y0, int x1, int y1, char c, u8 a) {
    int x, y;
    for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) vput(x, y, c, a);
}
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void vcenter(int y, const char *s, u8 a) { vstr(40 - slen(s) / 2, y, s, a); }
static void vbox(int x0, int y0, int x1, int y1, int dbl, u8 a) {
    char h = dbl ? '\xCD' : '\xC4', v = dbl ? '\xBA' : '\xB3';
    int x, y;
    vput(x0, y0, dbl ? '\xC9' : '\xDA', a); vput(x1, y0, dbl ? '\xBB' : '\xBF', a);
    vput(x0, y1, dbl ? '\xC8' : '\xC0', a); vput(x1, y1, dbl ? '\xBC' : '\xD9', a);
    for (x = x0 + 1; x < x1; x++) { vput(x, y0, h, a); vput(x, y1, h, a); }
    for (y = y0 + 1; y < y1; y++) { vput(x0, y, v, a); vput(x1, y, v, a); }
}
static void set_text_mode(void) {
    struct regs r = {0};
    r.eax = 0x0003; bios_int(0x10, &r);
    r = (struct regs){0}; r.eax = 0x1003; r.ebx = 0; bios_int(0x10, &r);   /* bright backgrounds, no blink */
    r = (struct regs){0}; r.eax = 0x0100; r.ecx = 0x2000; bios_int(0x10, &r);   /* cursor off */
}
static u16 getkey(void) { struct regs r = {0}; r.eax = 0; bios_int(0x16, &r); return r.eax & 0xFFFF; }

static char *fmt_u(char *o, u32 v, int w, char pad) {
    char t[12]; int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n < w) t[n++] = pad;
    while (n) *o++ = t[--n];
    return o;
}
static char *scat(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }

/* ---------------------------------------------------------------- CMOS shadow */
static u8 cm[128], cm0[128];
static void cmos_load(void) { int i; for (i = 0; i < 128; i++) cm[i] = cm0[i] = cmos_read(i); }
static u16 crc_ccitt(const u8 *p, int n) {
    u16 c = 0xFFFF; int i, b;
    for (i = 0; i < n; i++) {
        c ^= p[i] << 8;
        for (b = 0; b < 8; b++) c = c & 0x8000 ? (c << 1) ^ 0x1021 : c << 1;
    }
    return c;
}

/* ---------------------------------------------------------------- settings */
enum { S_FDA, S_FDB, S_SER, S_PAR, S_XIO, S_APER, S_COP, S_ROM, S_MEMT, S_SUMT, S_N };
static const char *const o_fd[] = { "Not Installed", "360 KB 5\xAC\"", "1.2 MB 5\xAC\"", "720 KB 3\xAB\"", "1.44 MB 3\xAB\"", "2.88 MB 3\xAB\"" };
static const u8 fd_code[] = { 0, 1, 2, 3, 4, 6 };
static const char *const o_ser[] = { "Disabled", "SERIAL_1  3F8h IRQ 4", "SERIAL_2  2F8h IRQ 3" };
static const char *const o_par[] = { "PARALLEL_1  3BCh IRQ 7", "PARALLEL_2  378h IRQ 7", "PARALLEL_3  278h IRQ 7" };
static const char *const o_xio[] = { "2100h", "2110h", "2120h", "2130h", "2140h", "2150h", "2160h", "2170h" };
static const char *const o_aper[] = { "Disabled", "8 MB", "9 MB", "10 MB", "11 MB", "12 MB", "13 MB", "14 MB" };
static const char *const o_cop[] = { "C7C00h - C7FFFh", "CFC00h - CFFFFh", "D7C00h - D7FFFh", "DFC00h - DFFFFh" };
static const char *const o_rom[] = { "ROM", "RAM" };
static const char *const o_memt[] = { "Full (IBM)", "Quick (experimental)" };
static const char *const o_sumt[] = { "2 s", "3 s", "5 s", "10 s", "15 s", "20 s", "30 s" };
static const u8 sumt_s[] = { 2, 3, 5, 10, 15, 20, 30 };

struct setting { const char *name; const char *const *opt; u8 nopt; const char *help; };
static const struct setting set[S_N] = {
    [S_FDA]  = { "Diskette Drive A",          o_fd,   6, "Type of the first diskette drive (built-in drive: 1.44 MB 3\xAB\")." },
    [S_FDB]  = { "Diskette Drive B",          o_fd,   6, "Second diskette drive, e.g. an external 360 KB 5\xAC\" drive." },
    [S_SER]  = { "Serial Port",               o_ser,  3, "Built-in serial port: address and interrupt, or off." },
    [S_PAR]  = { "Parallel Port",             o_par,  3, "Built-in parallel port address. All three use IRQ 7." },
    [S_XIO]  = { "Video I/O Address",         o_xio,  8, "XGA-2 register block (instance). OS/2 and Windows XGA drivers expect 2160h." },
    [S_APER] = { "Video 1 MB VRAM Aperture",  o_aper, 8, "Maps video memory below 16 MB. It takes that address range from system RAM: keep Disabled." },
    [S_COP]  = { "Video CoProcessor Registers", o_cop, 4, "Memory address of the XGA-2 coprocessor registers (and its ROM below them)." },
    [S_ROM]  = { "Video CoProcessor ROM/RAM", o_rom,  2, "IBM default RAM." },
    [S_MEMT] = { "Memory Test",               o_memt, 2, "Full: IBM's test. Quick (experimental, hung on hardware so far): clear each 64 KB block, test 128 bytes." },
    [S_SUMT] = { "Boot Summary Delay",        o_sumt, 7, "How long the boot summary waits for F1 before booting. Enter boots at once." },
};

static int get(const u8 *c, int id) {
    int i;
    switch (id) {
    case S_FDA: case S_FDB: {
        u8 t = id == S_FDA ? c[0x10] >> 4 : c[0x10] & 15;
        for (i = 0; i < 6; i++) if (fd_code[i] == t) return i;
        return t == 5 ? 5 : 0;
    }
    case S_SER:  return !(c[0x31] & 4) ? 0 : (c[0x31] & 8) ? 1 : 2;
    case S_PAR:  i = (c[0x31] >> 5) & 3; return i > 2 ? 2 : i;
    case S_XIO:  return c[0x21] & 7;
    case S_APER: i = c[0x21] >> 5; return i == 7 ? 0 : i + 1;
    case S_COP:  return (c[0x21] >> 3) & 3;
    case S_ROM:  return c[0x22] & 1;
    case S_MEMT: return !(c[0x5D] & 1);             /* bit 0 = 0: quick */
    case S_SUMT: {
        u8 v = c[0x5E], s = v & 0x1F;
        if ((v & 0xE0) == 0x80) for (i = 0; i < 7; i++) if (sumt_s[i] == s) return i;
        return 2;
    }
    }
    return 0;
}
static void put(u8 *c, int id, int v) {
    switch (id) {
    case S_FDA: case S_FDB: {
        u8 a = id == S_FDA ? fd_code[v] : c[0x10] >> 4, b = id == S_FDB ? fd_code[v] : c[0x10] & 15;
        int n = (a != 0) + (b != 0);
        c[0x10] = c[0x1B] = (a << 4) | b;
        c[0x14] = (c[0x14] & 0x3E) | (n ? ((n - 1) << 6) | 1 : 0);
        break;
    }
    case S_SER:  c[0x31] = (c[0x31] & ~0x0C) | (v == 0 ? 0 : v == 1 ? 0x0C : 0x04); break;
    case S_PAR:  c[0x31] = (c[0x31] & ~0x60) | (v << 5); break;
    case S_XIO:  c[0x21] = (c[0x21] & ~7) | v; break;
    case S_APER: c[0x21] = (c[0x21] & 0x1F) | ((v == 0 ? 7 : v - 1) << 5); break;
    case S_COP:  c[0x21] = (c[0x21] & ~0x18) | (v << 3); break;
    case S_ROM:  c[0x22] = (c[0x22] & ~1) | v; break;
    case S_MEMT: c[0x5D] = (c[0x5D] & ~1) | !v; break;
    case S_SUMT: c[0x5E] = 0x80 | sumt_s[v]; break;
    }
}
static int changed(int id) { return get(cm, id) != get(cm0, id); }
static int nchanged(void) { int i, n = 0; for (i = 0; i < S_N; i++) n += changed(i); return n; }

/* ---------------------------------------------------------------- presets
 * The E has few settings; the presets differ in the memory test and the boot delay and put every port and
 * the XGA-2 back where IBM's drivers for that system expect them. */
struct preset { const char *name, *help; u8 v[S_N]; };
static const struct preset presets[] = {
    { "Load DOS / Windows 3.11 Settings", "2 s summary; IBM ports, XGA-2 at 2160h, aperture off",
      { 4, 0, 1, 0, 6, 0, 3, 1, 0, 0 } },
    { "Load OS/2 Warp Settings", "5 s summary; IBM ports, XGA-2 at 2160h for OS/2's XGA driver",
      { 4, 0, 1, 0, 6, 0, 3, 1, 0, 2 } },
    { "Load Windows 95 Settings", "3 s summary; IBM ports, XGA-2 at 2160h, aperture off",
      { 4, 0, 1, 0, 6, 0, 3, 1, 0, 1 } },
    { "Load IBM Defaults", "IBM's settings: 1.44 MB drive A, SERIAL_1, PARALLEL_1, XGA-2 2160h, full memory test",
      { 4, 0, 1, 0, 6, 0, 3, 1, 0, 2 } },
};
#define NPRE 4

/* ---------------------------------------------------------------- frame */
static void header(const char *page) {
    char t[80], *o = t;
    vrect(0, 0, 79, 24, ' ', A_N);
    o = scat(o, "IBM PS/2 E (9533) Setup " PS_VER "  -  BIOS 61G3112 ");
    { int i; for (i = 0; i < 8; i++) *o++ = peekb(0xFFFF5 + i); *o = 0; }
    vcenter(0, t, A_TITLE);
    if (page) vcenter(1, page, A_HI);
}
static void helpline(const char *s) { vrect(0, 24, 79, 24, ' ', A_HELP); vcenter(24, s, A_HELP); }
static void keyline(const char *s) { vrect(0, 23, 79, 23, ' ', A_N); vcenter(23, s, A_DIS); }
static void message(const char *a, const char *b) {
    vrect(12, 9, 67, 14, ' ', 0x4F); vbox(12, 9, 67, 14, 1, 0x4F);
    vcenter(11, a, 0x4F); if (b) vcenter(12, b, 0x4F);
    vcenter(14, " Press any key ", 0x4E);
    getkey();
}
static int confirm(const char *q) {
    u16 k;
    vrect(12, 9, 67, 13, ' ', 0x4F); vbox(12, 9, 67, 13, 1, 0x4F);
    vcenter(11, q, 0x4F);
    vcenter(13, " Y = Yes   N = No ", 0x4E);
    for (;;) {
        k = getkey() & 0xFF;
        if (k == 'y' || k == 'Y') return 1;
        if (k == 'n' || k == 'N' || k == 0x1B) return 0;
    }
}

/* ---------------------------------------------------------------- date and time (RTC, written at once) */
static u8 bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u8 tobcd(u8 v) { return ((v / 10) << 4) | (v % 10); }
static void fmt_date(char *o) {
    struct regs r = {0}; r.eax = 0x0400; bios_int(0x1A, &r);
    o = fmt_u(o, bcd((r.edx >> 8) & 0xFF), 2, '0'); *o++ = '/';
    o = fmt_u(o, bcd(r.edx & 0xFF), 2, '0'); *o++ = '/';
    o = fmt_u(o, bcd((r.ecx >> 8) & 0xFF) * 100 + bcd(r.ecx & 0xFF), 4, '0'); *o = 0;
}
static void fmt_time(char *o) {
    struct regs r = {0}; r.eax = 0x0200; bios_int(0x1A, &r);
    o = fmt_u(o, bcd((r.ecx >> 8) & 0xFF), 2, '0'); *o++ = ':';
    o = fmt_u(o, bcd(r.ecx & 0xFF), 2, '0'); *o++ = ':';
    o = fmt_u(o, bcd((r.edx >> 8) & 0xFF), 2, '0'); *o = 0;
}
/* type digits over a template like "mm/dd/yyyy"; returns 1 with buf filled, 0 on Esc */
static int edit_digits(int x, int y, char *buf) {
    int n = slen(buf), pos = 0; u16 k;
    for (;;) {
        int i;
        for (i = 0; i < n; i++) vput(x + i, y, buf[i], i == pos ? 0x70 : A_BAR);
        k = getkey();
        if ((k & 0xFF) == 0x1B) return 0;
        if ((k & 0xFF) == 0x0D) return 1;
        if ((k & 0xFF) >= '0' && (k & 0xFF) <= '9') {
            buf[pos] = k & 0xFF;
            do pos++; while (pos < n && (buf[pos] < '0' || buf[pos] > '9'));
            if (pos >= n) pos = 0;
        } else if ((k >> 8) == 0x4B || (k & 0xFF) == 8) {
            do pos = pos ? pos - 1 : n - 1; while (buf[pos] < '0' || buf[pos] > '9');
        } else if ((k >> 8) == 0x4D) {
            do pos = (pos + 1) % n; while (buf[pos] < '0' || buf[pos] > '9');
        }
    }
}
static u32 num(const char *s, int n) { u32 v = 0; while (n--) v = v * 10 + *s++ - '0'; return v; }

/* ---------------------------------------------------------------- pages */
#define R_DATE 100
#define R_TIME 101
static const u8 pg_std[] = { R_DATE, R_TIME, S_FDA, S_FDB, 0xFF };
static const u8 pg_dev[] = { S_SER, S_PAR, 0xFF };
static const u8 pg_vid[] = { S_XIO, S_APER, S_COP, S_ROM, 0xFF };
#ifdef NO_QUICKMEM
static const u8 pg_boot[] = { S_SUMT, 0xFF };           /* this ROM has IBM's memory test only */
#else
static const u8 pg_boot[] = { S_MEMT, S_SUMT, 0xFF };
#endif

static void page(const char *title, const u8 *rows) {
    int n = 0, sel = 0, i;
    while (rows[n] != 0xFF) n++;
    for (;;) {
        u16 k; int id;
        header(title);
        vbox(1, 3, 78, 20, 1, A_N);
        for (i = 0; i < n; i++) {
            char v[24]; const char *nm; int ch = 0, y = 5 + i * 2;
            id = rows[i];
            if (id == R_DATE) { nm = "Date (mm/dd/yyyy)"; fmt_date(v); }
            else if (id == R_TIME) { nm = "Time (hh:mm:ss)"; fmt_time(v); }
            else { nm = set[id].name; scat(v, set[id].opt[get(cm, id)]); ch = changed(id); }
            if (ch) vput(3, y, '\x10', A_HI);
            vstr(5, y, nm, ch ? A_HI : A_N);
            vrect(36, y, 76, y, ' ', i == sel ? (ch ? A_BARCH : A_BAR) : A_N);
            vstr(37, y, v, i == sel ? (ch ? A_BARCH : A_BAR) : ch ? A_HI : A_VAL);
        }
        vstr(3, 19, nchanged() ? "\x10 = changed, not saved yet (F10 saves)" : "", A_HI);
        keyline("ESC: Back   \x18\x19: Select   PgUp/PgDn or +/-: Change   F10: Save & Restart");
        id = rows[sel];
        helpline(id == R_DATE ? "Enter, type the date, Enter. Written to the clock at once."
               : id == R_TIME ? "Enter, type the time, Enter. Written to the clock at once." : set[id].help);
        k = getkey();
        if ((k >> 8) == 0x48) sel = (sel + n - 1) % n;
        else if ((k >> 8) == 0x50) sel = (sel + 1) % n;
        else if ((k & 0xFF) == 0x1B) return;
        else if ((k >> 8) == 0x44) {
            extern void save_restart(void);
            if (confirm("Save settings and restart?")) save_restart();
        } else if (id < S_N) {
            int v = get(cm, id), up = (k >> 8) == 0x51 || (k & 0xFF) == '+' || (k & 0xFF) == 0x0D || (k >> 8) == 0x4D,
                dn = (k >> 8) == 0x49 || (k & 0xFF) == '-' || (k >> 8) == 0x4B;
            if (up) put(cm, id, (v + 1) % set[id].nopt);
            if (dn) put(cm, id, (v + set[id].nopt - 1) % set[id].nopt);
        } else if ((k & 0xFF) == 0x0D) {
            char b[12]; int y = 5 + sel * 2;
            struct regs r = {0};
            if (id == R_DATE) {
                fmt_date(b);
                if (edit_digits(37, y, b)) {
                    u32 m = num(b, 2), d = num(b + 3, 2), yr = num(b + 6, 4);
                    if (m >= 1 && m <= 12 && d >= 1 && d <= 31 && yr >= 1980 && yr <= 2099) {
                        r.eax = 0x0500; r.ecx = (tobcd(yr / 100) << 8) | tobcd(yr % 100); r.edx = (tobcd(m) << 8) | tobcd(d);
                        bios_int(0x1A, &r);
                    } else message("That is not a valid date.", 0);
                }
            } else {
                fmt_time(b);
                if (edit_digits(37, y, b)) {
                    u32 h = num(b, 2), mi = num(b + 3, 2), s = num(b + 6, 2);
                    if (h < 24 && mi < 60 && s < 60) {
                        r.eax = 0x0300; r.ecx = (tobcd(h) << 8) | tobcd(mi); r.edx = tobcd(s) << 8;
                        bios_int(0x1A, &r);
                    } else message("That is not a valid time.", 0);
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- save / restart */
void save_restart(void) {
    int i;
    u16 c = crc_ccitt(cm + 0x10, 0x22);
    cm[0x32] = c >> 8; cm[0x33] = c & 0xFF;
    for (i = 0x0E; i < 0x80; i++) if (cm[i] != cm0[i]) cmos_write(i, cm[i]);
    header(0);
    vcenter(12, "Settings saved. Restarting ...", A_HI);
    cli();
    for (i = 0; i < 100000 && (inb(0x64) & 2); i++) ;
    outb(0x64, 0xFE);                               /* keyboard controller pulses reset */
    for (i = 0; i < 1000000; i++) ;
    outb(0x92, inb(0x92) | 1);                      /* PS/2 fast reset, if the 8042 did not */
    for (;;) ;
}

/* ---------------------------------------------------------------- main menu */
static void menu_item(int x, int y, const char *s, int on) {
    vrect(x - 1, y, x + 34, y, ' ', on ? A_BAR : A_N);
    vstr(x, y, s, on ? A_BAR : A_HI);
}
void ps_return(void);
void ps_main(void) {
    static const char *const left[] = { "Standard Setup", "Devices Setup", "Video (XGA-2) Setup", "Boot and Memory Setup" };
    static const char *const lhelp[] = { "Date, time, diskette drives", "Built-in serial and parallel ports",
                                         "XGA-2 addresses, aperture, coprocessor ROM/RAM", "Boot summary delay" };
    static const u8 *const lpages[] = { pg_std, pg_dev, pg_vid, pg_boot };
    static const char *const right2[] = { "Save Settings and Restart", "Exit Without Saving" };
    int col = 0, row = 0, i;
    set_text_mode();
    cmos_load();
    for (;;) {
        int n = col ? NPRE + 2 : 4; u16 k; char t[60];
        if (row >= n) row = n - 1;
        header(0);
        vbox(1, 2, 78, 17, 1, A_N);
        for (i = 3; i < 17; i++) vput(40, i, '\xBA', A_N);
        vput(40, 2, '\xCB', A_N); vput(40, 17, '\xCA', A_N);
        for (i = 0; i < 4; i++) menu_item(3, 4 + i * 2, left[i], !col && i == row);
        for (i = 0; i < NPRE; i++) menu_item(42, 4 + i * 2, presets[i].name, col && i == row);
        for (i = 0; i < 2; i++) menu_item(42, 4 + (NPRE + i) * 2, right2[i], col && NPRE + i == row);
        vbox(1, 18, 78, 21, 0, A_N);
        vstr(3, 19, "ESC : Exit", A_N);
        vstr(27, 19, "\x18\x19\x1A\x1B : Select Item", A_N);
        vstr(55, 19, "Enter : Select", A_N);
        vstr(3, 20, "F10 : Save & Restart", A_N);
        if (nchanged()) {
            char *o = t; o = fmt_u(o, nchanged(), 0, ' '); scat(o, nchanged() == 1 ? " setting changed, not saved" : " settings changed, not saved");
            vstr(40, 20, t, A_HI);
        }
        helpline(col ? (row < NPRE ? presets[row].help : row == NPRE ? "Write the changed settings to CMOS and restart"
                                                                  : "Leave setup and boot; changes are dropped")
                     : lhelp[row]);
        k = getkey();
        if ((k >> 8) == 0x48) row = (row + n - 1) % n;
        else if ((k >> 8) == 0x50) row = (row + 1) % n;
        else if ((k >> 8) == 0x4B || (k >> 8) == 0x4D || (k & 0xFF) == 9) col = !col;
        else if ((k >> 8) == 0x44) { if (confirm("Save settings and restart?")) save_restart(); }
        else if ((k & 0xFF) == 0x1B) {
            if (!nchanged() || confirm("Exit without saving your changes?")) break;
        } else if ((k & 0xFF) == 0x0D) {
            if (!col) page(left[row], lpages[row]);
            else if (row < NPRE) {
                int j, before;
                for (j = 0; j < S_N; j++) put(cm, j, presets[row].v[j]);
                before = nchanged();
                {   char *o = t; o = fmt_u(o, before, 0, ' '); scat(o, before == 1 ? " setting differs from CMOS." : " settings differ from CMOS.");
                    message(presets[row].name + 5, before ? t : "Same as the settings in CMOS.");
                }
            } else if (row == NPRE) { if (confirm("Save settings and restart?")) save_restart(); }
            else if (!nchanged() || confirm("Exit without saving your changes?")) break;
        }
    }
    set_text_mode();
}
