/* SPDX-License-Identifier: GPL-2.0-only
 * psetup - BIOS setup for the IBM PS/2 E (9533), laid out like tpsetup (the ThinkPad 7xx setup). Runs from RAM
 * (1000:0000), started by F1 on the boot summary screen. Every setting is a CMOS bit field decoded from SC.EXE
 * (see ../NOTES.md). Changes are kept in a shadow copy, marked against what was in CMOS at start, and written by
 * F10 with the CRC at 32h/33h (CRC-16/CCITT, init FFFFh, over 10h-31h, big-endian); then the machine restarts.
 * The color scheme (F2/F3) is written to CMOS 5Fh at once (outside the CRC range).
 */
#include "hw.h"

#define PS_VER "1.1"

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

static char *fmt_u(char *o, u32 v, int base, int w, char pad) {
    char t[12]; int n = 0;
    do { t[n++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
    while (n < w) t[n++] = pad;
    while (n) *o++ = t[--n];
    return o;
}
static char *scat(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
/* tpsetup's printf: %u %x %X %c %s, width, '-' and '0' */
static void sfmt(char *o, const char *f, const u32 *a) {
    while (*f) {
        if (*f != '%') { *o++ = *f++; continue; }
        f++;
        { char pad = ' '; int w = 0, left = 0;
          if (*f == '-') { left = 1; f++; }
          if (*f == '0') { pad = '0'; f++; }
          while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
          switch (*f++) {
          case 'u': o = fmt_u(o, *a++, 10, w, pad); break;
          case 'x': o = fmt_u(o, *a++, 16, w, pad); break;
          case 'X': { char *p0 = o; o = fmt_u(o, *a++, 16, w, pad); for (; p0 < o; p0++) if (*p0 >= 'a') *p0 -= 32; break; }
          case 'c': *o++ = (char)*a++; break;
          case 's': { const char *s = (const char *)*a++; int n = 0;
                      if (!left) { int l = slen(s); while (l++ < w) *o++ = ' '; }
                      while (s[n]) *o++ = s[n++];
                      if (left) while (n++ < w) *o++ = ' ';
                      break; }
          }
        }
    }
    *o = 0;
}
#define LINE(x, y, a, f, ...) do { char _b[100]; u32 _v[] = { 0, ##__VA_ARGS__ }; sfmt(_b, f, _v + 1); vstr(x, y, _b, a); } while (0)
#define SFMT(buf, f, ...) do { u32 _v[] = { 0, ##__VA_ARGS__ }; sfmt(buf, f, _v + 1); } while (0)
static void wrap(int x, int y, int w, int rows, const char *t, u8 a) {
    while (*t && rows--) {
        int n = slen(t), cut = n, i; char b[80];
        if (n > w) { cut = w; while (cut > 0 && t[cut] != ' ') cut--; if (!cut) cut = w; }
        for (i = 0; i < cut; i++) b[i] = t[i];
        b[cut] = 0;
        vstr(x, y++, b, a);
        t += cut; while (*t == ' ') t++;
    }
}

/* ---------------------------------------------------------------- colors: tpsetup's schemes (F2/F3) */
struct scheme { const char *name; u8 n, hi, title, bar, val, help, dis; };
static const struct scheme schemes[] = {
    /*  name              text  bright title bar   value help  n/a */
    { "Blue",             0x1F, 0x1E, 0x1F, 0x4F, 0x1B, 0x1F, 0x18 },
    { "Blue/yellow",      0x1F, 0x1F, 0x1E, 0xE0, 0x1B, 0x17, 0x18 },
    { "Black",            0x0F, 0x0F, 0x0E, 0x30, 0x0B, 0x07, 0x08 },
    { "Black/cyan",       0x03, 0x0E, 0x0E, 0x30, 0x0E, 0x03, 0x08 },
    { "Classic blue",     0x17, 0x1F, 0x1F, 0x71, 0x1F, 0x17, 0x18 },
    { "Cyan",             0x30, 0x3F, 0x3F, 0x1F, 0x3F, 0x31, 0x38 },
    { "Grey",             0x70, 0x7F, 0x71, 0x1F, 0x71, 0x78, 0x78 },
    { "Monochrome",       0x07, 0x0F, 0x0F, 0x70, 0x0F, 0x07, 0x08 },
};
#define NSCHEMES (int)(sizeof(schemes) / sizeof(schemes[0]))
static int scheme_no;
#define C (&schemes[scheme_no])
static void scheme_load(void) { u8 v = cmos_read(0x5F); scheme_no = (v & 0xF8) == 0xA0 ? v & 7 : 0; }
static void cycle_scheme(int d) { scheme_no = (scheme_no + NSCHEMES + d) % NSCHEMES; cmos_write(0x5F, 0xA0 | scheme_no); }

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
static const char *const o_ser[] = { "Disabled", "SERIAL_1 (3F8h)", "SERIAL_2 (2F8h)" };
static const char *const o_par[] = { "PARALLEL_1 (3BCh)", "PARALLEL_2 (378h)", "PARALLEL_3 (278h)" };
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
    [S_SER]  = { "Serial Port",               o_ser,  3, "Built-in serial port. SERIAL_1 is COM1 at 3F8h, IRQ 4; SERIAL_2 is 2F8h, IRQ 3." },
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
    { "Load IBM Defaults", "IBM's settings: 1.44 MB drive A, SERIAL_1, PARALLEL_1, XGA-2 at 2160h",
      { 4, 0, 1, 0, 6, 0, 3, 1, 0, 2 } },
};
#define NPRE 4

/* ---------------------------------------------------------------- frame (tpsetup's) */
static char bios_date[9];
static void header(const char *sub) {
    char b[80];
    vrect(0, 0, 79, 24, ' ', C->n);
    vcenter(0, "IBM PS/2 E (9533) BIOS SETUP UTILITIES", C->title);
    SFMT(b, "BIOS 61G3112 %s  -  psetup " PS_VER ", GPL-2.0", (u32)bios_date);
    vcenter(1, b, C->n);
    if (sub) vcenter(2, sub, C->title);
}
static void keyline(const char *s) { vrect(0, 24, 79, 24, ' ', C->n); vstr(1, 24, s, C->hi); }
/* AMI-style Y/N box; returns 1 for yes */
static int confirm(const char *q, int def) {
    int w = slen(q) + 15, x0 = 40 - w / 2, yes = def;
    for (;;) {
        u16 k;
        vrect(x0, 10, x0 + w, 14, ' ', C->bar);
        vbox(x0, 10, x0 + w, 14, 1, C->bar);
        LINE(x0 + 3, 12, C->bar, "%s (Y/N)? %c", (u32)q, (u32)(yes ? 'Y' : 'N'));
        k = getkey();
        if ((k & 0xDF) == 'Y') return 1;
        if ((k & 0xDF) == 'N' || (k & 0xFF) == 0x1B) return 0;
        if ((k & 0xFF) == 0x0D) return yes;
        if ((k >> 8) == 0x4B || (k >> 8) == 0x4D || (k & 0xFF) == ' ') yes = !yes;
    }
}
static void message(const char *l1, const char *l2) {
    int w = slen(l1) > slen(l2) ? slen(l1) : slen(l2);
    int x0 = 40 - (w + 6) / 2;
    vrect(x0, 9, x0 + w + 6, 15, ' ', C->bar);
    vbox(x0, 9, x0 + w + 6, 15, 1, C->bar);
    vstr(x0 + 3, 11, l1, C->bar);
    vstr(x0 + 3, 12, l2, C->bar);
    vstr(x0 + 3, 14, "Press any key", C->bar);
    getkey();
}
void save_restart(void);
void restart(void);

/* ---------------------------------------------------------------- date and time (RTC, written at once) */
static u8 bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u8 tobcd(u8 v) { return ((v / 10) << 4) | (v % 10); }
static void fmt_date(char *o) {
    struct regs r = {0}; r.eax = 0x0400; bios_int(0x1A, &r);
    o = fmt_u(o, bcd((r.edx >> 8) & 0xFF), 10, 2, '0'); *o++ = '/';
    o = fmt_u(o, bcd(r.edx & 0xFF), 10, 2, '0'); *o++ = '/';
    o = fmt_u(o, bcd((r.ecx >> 8) & 0xFF) * 100 + bcd(r.ecx & 0xFF), 10, 4, '0'); *o = 0;
}
static void fmt_time(char *o) {
    struct regs r = {0}; r.eax = 0x0200; bios_int(0x1A, &r);
    o = fmt_u(o, bcd((r.ecx >> 8) & 0xFF), 10, 2, '0'); *o++ = ':';
    o = fmt_u(o, bcd(r.ecx & 0xFF), 10, 2, '0'); *o++ = ':';
    o = fmt_u(o, bcd((r.edx >> 8) & 0xFF), 10, 2, '0'); *o = 0;
}
/* type digits over a template like "mm/dd/yyyy"; returns 1 with buf filled, 0 on Esc */
static int edit_digits(int x, int y, char *buf) {
    int n = slen(buf), pos = 0; u16 k;
    for (;;) {
        int i;
        for (i = 0; i < n; i++) vput(x + i, y, buf[i], i == pos ? 0x70 : C->bar);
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

/* ---------------------------------------------------------------- pages (tpsetup's layout: list | options) */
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
#define LIST_Y0 4

static void page(const char *title, const u8 *rows) {
    int n = 0, sel = 0, i;
    while (rows[n] != 0xFF) n++;
    for (;;) {
        u16 k; int id, cur;
        header(title);
        vbox(0, 3, 79, 22, 1, C->n);
        for (i = 4; i < 22; i++) vput(52, i, '\xB3', C->n);
        vput(52, 3, '\xD1', C->n); vput(52, 22, '\xCF', C->n);
        for (i = 0; i < n; i++) {
            char v[24]; const char *nm; int ch = 0, y = LIST_Y0 + i;
            id = rows[i];
            if (id == R_DATE) { nm = "System Date"; fmt_date(v); }
            else if (id == R_TIME) { nm = "System Time"; fmt_time(v); }
            else { nm = set[id].name; scat(v, set[id].opt[get(cm, id)]); ch = changed(id); }
            if (ch) vput(1, y, '\x10', C->hi);
            LINE(2, y, ch ? C->hi : C->n, "%-26s", (u32)nm);
            LINE(29, y, i == sel ? C->bar : ch ? C->hi : C->val, " %-20s", (u32)v);
        }
        id = rows[sel];
        vstr(54, 4, "Available Options:", C->title);
        if (id < S_N) {
            cur = get(cm, id);
            for (i = 0; i < set[id].nopt; i++)
                LINE(55, 5 + i, i == cur ? C->bar : C->n, "%c %-20s", (u32)(i == cur ? '\x10' : ' '), (u32)set[id].opt[i]);
            wrap(54, 14, 24, 7, set[id].help, C->help);
        } else {
            vstr(55, 5, "Press Enter to edit", C->n);
            wrap(54, 14, 24, 7, id == R_DATE ? "Type the date, Enter. Written to the clock at once."
                                              : "Type the time, Enter. Written to the clock at once.", C->help);
        }
        if (nchanged()) vstr(2, 21, "\x10 changed, not saved yet: F10 saves", C->hi);
        keyline("ESC:Back  \x18\x19:Select  PgUp/PgDn:Modify  Enter:Edit  F2/F3:Color  F10:Save");
        k = getkey();
        if ((k >> 8) == 0x48) sel = (sel + n - 1) % n;
        else if ((k >> 8) == 0x50) sel = (sel + 1) % n;
        else if ((k & 0xFF) == 0x1B) return;
        else if ((k >> 8) == 0x3C) cycle_scheme(1);
        else if ((k >> 8) == 0x3D) cycle_scheme(-1);
        else if ((k >> 8) == 0x44) { if (confirm("Save current settings and restart", 1)) save_restart(); }
        else if (id < S_N) {
            int v = get(cm, id);
            if ((k >> 8) == 0x49 || (k & 0xFF) == '+' || (k & 0xFF) == 0x0D) put(cm, id, (v + 1) % set[id].nopt);
            else if ((k >> 8) == 0x51 || (k & 0xFF) == '-') put(cm, id, (v + set[id].nopt - 1) % set[id].nopt);
        } else if ((k & 0xFF) == 0x0D || (k >> 8) == 0x49 || (k >> 8) == 0x51) {
            char b[12]; int y = LIST_Y0 + sel;
            struct regs r = {0};
            if (id == R_DATE) {
                fmt_date(b);
                if (edit_digits(30, y, b)) {
                    u32 m = num(b, 2), d = num(b + 3, 2), yr = num(b + 6, 4);
                    if (m >= 1 && m <= 12 && d >= 1 && d <= 31 && yr >= 1980 && yr <= 2099) {
                        r.eax = 0x0500; r.ecx = (tobcd(yr / 100) << 8) | tobcd(yr % 100); r.edx = (tobcd(m) << 8) | tobcd(d);
                        bios_int(0x1A, &r);
                    } else message("That is not a valid date.", "");
                }
            } else {
                fmt_time(b);
                if (edit_digits(30, y, b)) {
                    u32 h = num(b, 2), mi = num(b + 3, 2), s = num(b + 6, 2);
                    if (h < 24 && mi < 60 && s < 60) {
                        r.eax = 0x0300; r.ecx = (tobcd(h) << 8) | tobcd(mi); r.edx = tobcd(s) << 8;
                        bios_int(0x1A, &r);
                    } else message("That is not a valid time.", "");
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- system information */
static u16 idbuf[256];
/* IBM's INT 13h AH=25h (IDENTIFY into ES:BX); returns 1 if the drive answered */
static int identify(int drv) {
    struct regs r = {0};
    r.eax = 0x2500; r.edx = 0x80 + drv; r.es = 0x1000; r.ebx = (u32)idbuf;
    if (drv >= peekb(0x475)) return 0;
    bios_int(0x13, &r);
    return !(r.flags & 1) && idbuf[1] && idbuf[3] && idbuf[6];
}
static void model_str(char *o) {
    int i, n = 0;
    for (i = 27; i < 47; i++) { o[n++] = idbuf[i] >> 8; o[n++] = idbuf[i] & 0xFF; }
    while (n && o[n - 1] == ' ') n--;
    o[n] = 0;
    while (*o == ' ') { for (i = 0; o[i]; i++) o[i] = o[i + 1]; }
}
static int bios_geom(int drv, u32 *c, u32 *h, u32 *s) {
    struct regs r = {0};
    r.eax = 0x0800; r.edx = 0x80 + drv;
    bios_int(0x13, &r);
    if (r.flags & 1) return 0;
    *c = (((r.ecx & 0xC0) << 2) | ((r.ecx >> 8) & 0xFF)) + 1;
    *h = ((r.edx >> 8) & 0xFF) + 1;
    *s = r.ecx & 0x3F;
    return 1;
}
static void page_sysinfo(void) {
    static const char *const fd[] = { "None", "360 KB 5\xAC\"", "1.2 MB 5\xAC\"", "720 KB 3\xAB\"", "1.44 MB 3\xAB\"", "", "2.88 MB 3\xAB\"" };
    for (;;) {
        char b[80], *o; u16 k; int y = 5, n, i;
        struct regs r = {0};
        u32 base, ext, c, h, s;
        u8 x21 = cm0[0x21];
        header("SYSTEM INFORMATION");
        vbox(0, 3, 79, 22, 1, C->n);
        LINE(3, y++, C->n, "Processor        : IBM 486SLC2, 50 MHz, 16 KB internal cache");
        LINE(3, y++, C->n, "Coprocessor      : %s", (u32)(peekb(0x410) & 2 ? "Installed" : "None"));
        bios_int(0x12, &r); base = r.eax & 0xFFFF;
        r = (struct regs){0}; r.eax = 0x8800; bios_int(0x15, &r); ext = r.flags & 1 ? 0 : r.eax & 0xFFFF;
        LINE(3, y++, C->n, "Memory           : %u KB total (%u KB base, %u KB extended)", ext + 1024, base, ext);
        n = cm0[0x10] >> 4;
        LINE(3, y, C->n, "Diskette Drive A : %s", (u32)(n < 7 && *fd[n] ? fd[n] : "?"));
        n = cm0[0x10] & 15;
        LINE(42, y++, C->n, "Diskette Drive B : %s", (u32)(n < 7 && *fd[n] ? fd[n] : "?"));
        for (n = 0; n < 2; n++) {
            if (!identify(n)) { if (n == 0) LINE(3, y++, C->n, "Hard Disk 0      : None"); continue; }
            {   u32 lba = idbuf[49] & 0x200, sec = lba ? idbuf[60] | ((u32)idbuf[61] << 16) : (u32)idbuf[1] * idbuf[3] * idbuf[6];
                char m[41]; model_str(m);
                LINE(3, y++, C->n, "Hard Disk %u      : %s, %u MB", (u32)n, (u32)m, sec / 2048);
                LINE(3, y++, C->n, "  Drive reports  : C/H/S %u/%u/%u, LBA %s", (u32)idbuf[1], (u32)idbuf[3], (u32)idbuf[6], (u32)(lba ? "yes" : "no"));
            }
            if (bios_geom(n, &c, &h, &s))
                LINE(3, y++, C->n, "  BIOS uses      : C/H/S %u/%u/%u = %u MB usable by DOS", c, h, s, c * h * s / 2048);
        }
        o = b; *o = 0;
        for (i = 0; i < 4; i++) { u16 p = peekw(0x400 + i * 2); if (p) { SFMT(o, "COM%u %03xh  ", (u32)(i + 1), (u32)p); while (*o) o++; } }
        for (i = 0; i < 3; i++) { u16 p = peekw(0x408 + i * 2); if (p) { SFMT(o, "LPT%u %03xh  ", (u32)(i + 1), (u32)p); while (*o) o++; } }
        LINE(3, y++, C->n, "Ports            : %s", (u32)(o == b ? "None" : b));
        LINE(3, y++, C->n, "Video            : XGA-2 at %xh, 1 MB aperture %s", (u32)(0x2100 + (x21 & 7) * 0x10),
             (u32)o_aper[(x21 >> 5) == 7 ? 0 : (x21 >> 5) + 1]);
        LINE(3, y++, C->n, "  Coprocessor    : registers %s, %s", (u32)o_cop[(x21 >> 3) & 3], (u32)o_rom[cm0[0x22] & 1]);
        r = (struct regs){0}; r.eax = 0xC000; bios_int(0x15, &r);
        if (!(r.flags & 1) && !(r.eax & 0xFF00) && r.es) {
            u32 t = (r.es << 4) + (r.ebx & 0xFFFF);
            LINE(3, y++, C->n, "System ID        : model %02Xh, submodel %02Xh, revision %02Xh",
                 (u32)peekb(t + 2), (u32)peekb(t + 3), (u32)peekb(t + 4));
        }
        LINE(3, y++, C->n, "BIOS             : 61G3112 %s, with large-disk support and setup", (u32)bios_date);
        keyline("ESC:Exit  F2/F3:Color");
        k = getkey();
        if ((k & 0xFF) == 0x1B || (k & 0xFF) == 0x0D) return;
        if ((k >> 8) == 0x3C) cycle_scheme(1);
        if ((k >> 8) == 0x3D) cycle_scheme(-1);
    }
}

/* ---------------------------------------------------------------- main menu (tpsetup's two columns) */
static void menu_item(int x, int y, const char *s, int on) {
    vrect(x, y, x + 34, y, ' ', on ? C->bar : C->n);
    vstr(x + 2, y, s, on ? C->bar : C->hi);
}
enum { A_INFO = 4, A_SAVE = NPRE, A_NOSAVE, A_BOOT };
void ps_main(void) {
    static const char *const left[] = { "Standard Setup", "Devices Setup", "Video (XGA-2) Setup", "Boot Setup", "System Information" };
    static const char *const lhelp[] = { "Date, time, diskette drives", "Built-in serial and parallel ports",
                                         "XGA-2 addresses, aperture, coprocessor ROM/RAM", "Boot summary delay",
                                         "Processor, memory, hard disk geometry, ports" };
    static const u8 *const lpages[] = { pg_std, pg_dev, pg_vid, pg_boot };
    static const char *const right3[] = { "Save Settings and Restart", "Restart Without Saving", "Continue Booting" };
    static const char *const rhelp3[] = { "Write the changed settings and restart the computer",
                                          "Forget the changes and restart the computer",
                                          "Forget the changes and start the operating system" };
    int col = 0, row = 0, i;
    for (i = 0; i < 8; i++) bios_date[i] = peekb(0xFFFF5 + i);
    set_text_mode();
    scheme_load();
    cmos_load();
    for (;;) {
        int n = col ? NPRE + 3 : 5; u16 k;
        if (row >= n) row = n - 1;
        header(0);
        vbox(1, 3, 78, 18, 1, C->n);
        for (i = 4; i < 18; i++) vput(40, i, '\xBA', C->n);
        vput(40, 3, '\xCB', C->n); vput(40, 18, '\xCA', C->n);
        for (i = 0; i < 5; i++) menu_item(3, 5 + i * 2, left[i], !col && i == row);
        for (i = 0; i < NPRE; i++) menu_item(42, 5 + i * 2, presets[i].name, col && i == row);
        for (i = 0; i < 3; i++) menu_item(42, 5 + (NPRE + i) * 2, right3[i], col && NPRE + i == row);
        vbox(1, 19, 78, 22, 0, C->n);
        vstr(3, 20, "ESC : Quit", C->n);
        vstr(27, 20, "\x18\x19\x1A\x1B : Select Item", C->n);
        vstr(55, 20, "F2/F3 : Change Color", C->n);
        vstr(3, 21, "Enter : Select", C->n);
        vstr(27, 21, "F10 : Save & Restart", C->n);
        LINE(55, 21, C->dis, "Color: %s", (u32)C->name);
        vrect(0, 23, 79, 23, ' ', C->title);
        vcenter(23, col ? (row < NPRE ? presets[row].help : rhelp3[row - NPRE]) : lhelp[row], C->title);
        if (nchanged()) LINE(2, 24, C->hi, "%u setting%s changed, not saved", (u32)nchanged(), (u32)(nchanged() == 1 ? "" : "s"));
        k = getkey();
        if ((k >> 8) == 0x48) row = (row + n - 1) % n;
        else if ((k >> 8) == 0x50) row = (row + 1) % n;
        else if ((k >> 8) == 0x4B || (k >> 8) == 0x4D || (k & 0xFF) == 0x09) col = !col;
        else if ((k >> 8) == 0x3C) cycle_scheme(1);
        else if ((k >> 8) == 0x3D) cycle_scheme(-1);
        else if ((k >> 8) == 0x44) { if (confirm("Save current settings and restart", 1)) save_restart(); }
        else if ((k & 0xFF) == 0x1B) {
            if (!nchanged() || confirm("Quit without saving", 0)) break;
        } else if ((k & 0xFF) == 0x0D) {
            if (!col) { if (row == A_INFO) page_sysinfo(); else page(left[row], lpages[row]); }
            else if (row < NPRE) {
                int j; char t[60];
                for (j = 0; j < S_N; j++) put(cm, j, presets[row].v[j]);
                SFMT(t, "%u setting%s now differ%s from CMOS.", (u32)nchanged(), (u32)(nchanged() == 1 ? "" : "s"), (u32)(nchanged() == 1 ? "s" : ""));
                message(presets[row].name + 5, nchanged() ? t : "Same as the settings in CMOS.");
            }
            else if (row == A_SAVE) { if (confirm("Save current settings and restart", 1)) save_restart(); }
            else if (row == A_NOSAVE) { if (!nchanged() || confirm("Restart without saving", 0)) restart(); }
            else if (!nchanged() || confirm("Quit without saving", 0)) break;
        }
    }
    set_text_mode();
}
/* ---------------------------------------------------------------- save / restart */
void save_restart(void) {
    int i;
    u16 c = crc_ccitt(cm + 0x10, 0x22);
    cm[0x32] = c >> 8; cm[0x33] = c & 0xFF;
    for (i = 0x0E; i < 0x80; i++) if (cm[i] != cm0[i]) cmos_write(i, cm[i]);
    header(0);
    vcenter(12, "Settings saved. Restarting ...", C->hi);
    restart();
}
void restart(void) {
    int i;
    cli();
    for (i = 0; i < 100000 && (inb(0x64) & 2); i++) ;
    outb(0x64, 0xFE);                               /* keyboard controller pulses reset */
    for (i = 0; i < 1000000; i++) ;
    outb(0x92, inb(0x92) | 1);                      /* PS/2 fast reset, if the 8042 did not */
    for (;;) ;
}

