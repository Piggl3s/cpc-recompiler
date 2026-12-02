/* NEC uPD765 floppy controller (Amstrad DDI-1 / AMSDOS) with DSK and
   extended DSK images. Drive A only; data is transferred without overrun
   timing, which suits AMSDOS and most game loaders. */
#include "cpc.h"
#include <string.h>
#include <stdlib.h>
#if defined(FDC_DEBUG) || defined(MOTOR_DEBUG)
#include <stdio.h>
#endif

typedef struct { uint8_t c, h, r, n, st1, st2; uint8_t *data; int len; } Sector;
typedef struct { int nsec; Sector sec[64]; } Track;
typedef struct { Track trk[84][2]; int ntracks, nsides; uint8_t *img; } Disk;
#define MAX_DISKS 8
static Disk *disks[MAX_DISKS];
static int ndisks, cur_disk = -1;
/* the current disk, as the rest of the controller sees it */
static Track (*trk)[2];
static int ntracks, nsides, disk_in;
int fdc_auto_swap = 1;
static int dir_scans, other_read_since_scan = 1;
int fdc_swap_count;

static int cyl, seek_done, idx_rot;
static uint8_t cmd[9]; static int cmd_len, cmd_need;
static uint8_t res[7]; static int res_len, res_pos;
static int phase;   /* 0 idle/command, 1 exec read, 2 exec write, 3 result */
static Sector *xs; static int xpos;
static uint8_t x_eot, x_head, x_cmd, x_st1, x_st2;
static int x_fmt_bytes;
uint32_t fdc_last_touch;
extern uint32_t frame_count;

static int rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

static int parse_disk(Disk *D, const uint8_t *data, size_t len) {
    memset(D->trk, 0, sizeof D->trk);
    D->img = (uint8_t *)malloc(len); memcpy(D->img, data, len);
    uint8_t *img = D->img;
    int ext;
    if (len >= 256 && !memcmp(img, "EXTENDED", 8)) ext = 1;
    else if (len >= 256 && !memcmp(img, "MV - CPC", 8)) ext = 0;
    else return 0;
    D->ntracks = img[0x30]; D->nsides = img[0x31];
    if (D->ntracks > 84) D->ntracks = 84;
    if (D->nsides < 1) D->nsides = 1;
    if (D->nsides > 2) D->nsides = 2;
    size_t off = 0x100;
    for (int t = 0; t < D->ntracks; t++)
        for (int s = 0; s < D->nsides; s++) {
            size_t tsize = ext ? (size_t)img[0x34 + t * D->nsides + s] * 256 : (size_t)rd16(img + 0x32);
            if (tsize == 0) continue;
            if (off + 256 > len) return 1;
            uint8_t *ti = img + off;
            if (memcmp(ti, "Track-Info", 10)) { off += tsize; continue; }
            Track *T = &D->trk[t][s];
            int ns = ti[0x15]; if (ns > 64) ns = 64;
            size_t doff = off + 256;
            for (int i = 0; i < ns; i++) {
                uint8_t *si = ti + 0x18 + i * 8;
                Sector *S = &T->sec[i];
                S->c = si[0]; S->h = si[1]; S->r = si[2]; S->n = si[3]; S->st1 = si[4]; S->st2 = si[5];
                int sl = ext ? rd16(si + 6) : (128 << (ti[0x14] & 7));
                if (!ext && (S->n & 7) < 7) sl = 128 << (S->n & 7);
                if (!ext && sl > 0x1800) sl = 0x1800;
                if (doff + (size_t)sl > len) sl = (int)(len > doff ? len - doff : 0);
                S->data = img + doff; S->len = sl;
                doff += (size_t)sl;
            }
            T->nsec = ns;
            off += tsize;
        }
    return 1;
}
void dsk_select(int i) {
    if (i < 0 || i >= ndisks) return;
    cur_disk = i;
    trk = disks[i]->trk; ntracks = disks[i]->ntracks; nsides = disks[i]->nsides; disk_in = 1;
}
int dsk_add(const uint8_t *data, size_t len) {
    if (ndisks >= MAX_DISKS) return -1;
    Disk *D = (Disk *)calloc(1, sizeof(Disk));
    if (!parse_disk(D, data, len)) { free(D->img); free(D); return -1; }
    disks[ndisks] = D;
    int idx = ndisks++;
    if (cur_disk < 0) dsk_select(idx);
    return idx;
}
void dsk_eject_all(void) {
    dir_scans = 0; other_read_since_scan = 1;
    for (int i = 0; i < ndisks; i++) { free(disks[i]->img); free(disks[i]); disks[i] = 0; }
    ndisks = 0; cur_disk = -1; disk_in = 0; trk = 0; fdc_swap_count = 0;
}
int dsk_insert(const uint8_t *data, size_t len) {
    dsk_eject_all();
    return dsk_add(data, len) >= 0;
}
int dsk_count(void) { return ndisks; }
int dsk_current(void) { return cur_disk; }

void fdc_reset(void) { phase = 0; cmd_len = 0; cyl = 0; seek_done = 0; res_len = res_pos = 0; }
static int motor_on;
void fdc_motor(int on) {
#ifdef MOTOR_DEBUG
    { extern uint16_t pc; if (frame_count > 620 && frame_count < 700) fprintf(stderr, "fr %u motor %d pc=%04X\n", frame_count, on, pc); }
#endif
    motor_on = on; }
int fdc_active_recently(void) { return motor_on && frame_count - fdc_last_touch < 25; }

static void result(int n, uint8_t st0, uint8_t st1, uint8_t st2, uint8_t c, uint8_t h, uint8_t r, uint8_t nn) {
#ifdef FDC_DEBUG
    if (frame_count > 500) fprintf(stderr, "   result %02X %02X %02X  %02X %02X %02X %02X\n", st0, st1, st2, c, h, r, nn);
#endif
    res[0] = st0; res[1] = st1; res[2] = st2; res[3] = c; res[4] = h; res[5] = r; res[6] = nn;
    res_len = n; res_pos = 0; phase = 3;
}
static Track *cur_track(int head) {
    if (!disk_in || cyl >= ntracks) return 0;
    if (head >= nsides) return 0;
    return &trk[cyl][head];
}
static Sector *find_sector(Track *T, uint8_t c, uint8_t h, uint8_t r);
/* sector missing here but present on another disk of the game: swap to it */
static Sector *auto_swap(int head, uint8_t c, uint8_t h, uint8_t r) {
    if (!fdc_auto_swap || ndisks < 2) return 0;
    for (int k = 1; k < ndisks; k++) {
        int d = (cur_disk + k) % ndisks;
        Disk *D = disks[d];
        if (cyl >= D->ntracks || head >= D->nsides) continue;
        Track *T = &D->trk[cyl][head];
        for (int i = 0; i < T->nsec; i++)
            if (T->sec[i].r == r && T->sec[i].c == c) {
                dsk_select(d); fdc_swap_count++;
                return find_sector(&trk[cyl][head], c, h, r);
            }
    }
    return 0;
}
static Sector *find_sector(Track *T, uint8_t c, uint8_t h, uint8_t r) {
    if (!T) return 0;
    for (int i = 0; i < T->nsec; i++) {
        int k = (idx_rot + i) % T->nsec;
        Sector *S = &T->sec[k];
        if (S->r == r && S->c == c && S->h == h) { idx_rot = (k + 1) % T->nsec; return S; }
    }
    for (int i = 0; i < T->nsec; i++) {          /* tolerate head mismatch */
        Sector *S = &T->sec[i];
        if (S->r == r && S->c == c) return S;
    }
    return 0;
}
/* A loader that keeps re-reading the directory and nothing else is looking
   for a file that is on another disk: after 3 such scans, swap disks. */
static void note_read(int head, uint8_t r) {
    if (!fdc_auto_swap || ndisks < 2 || head != 0) return;
    int sysfmt = (r & 0xC0) == 0x40;
    int dir_track = sysfmt ? 2 : 0;
    uint8_t base = sysfmt ? 0x41 : 0xC1;
    int is_dir = (cyl == dir_track) && r >= base && r < base + 4;
    if (!is_dir) { other_read_since_scan = 1; dir_scans = 0; return; }
    if (r != base) return;
    if (other_read_since_scan) { other_read_since_scan = 0; dir_scans = 1; return; }
    if (++dir_scans >= 3) {
        dsk_select((cur_disk + 1) % ndisks); fdc_swap_count++;
        dir_scans = 0; other_read_since_scan = 1;
    }
}
static void start_rw(void) {
    if ((cmd[0] & 0x1F) == 0x06) note_read((cmd[1] >> 2) & 1, cmd[4]);
    int drive = cmd[1] & 1, head = (cmd[1] >> 2) & 1;
    x_head = (uint8_t)head; x_eot = cmd[6]; x_cmd = cmd[0];
    uint8_t st0b = (uint8_t)(drive | (head << 2));
    if (drive != 0 || !disk_in) { result(7, 0x48 | st0b, 0, 0, cmd[2], cmd[3], cmd[4], cmd[5]); return; }
    Track *T = cur_track(head);
    xs = find_sector(T, cmd[2], cmd[3], cmd[4]);
    if (!xs) xs = auto_swap(head, cmd[2], cmd[3], cmd[4]);
    if (!xs) { result(7, 0x40 | st0b, 0x04, 0, cmd[2], cmd[3], cmd[4], cmd[5]); return; }
    xpos = 0;
    x_st1 = xs->st1 & 0x25; x_st2 = xs->st2 & 0x61;
    phase = ((cmd[0] & 0x1F) == 0x05 || (cmd[0] & 0x1F) == 0x09) ? 2 : 1;
}
static void next_sector_or_end(void) {
    int drive = cmd[1] & 1;
    uint8_t st0b = (uint8_t)(drive | (x_head << 2));
    if (x_st1 || (x_st2 & 0x21)) {   /* data error recorded in the image: stop */
        result(7, 0x40 | st0b, x_st1, x_st2, xs->c, xs->h, xs->r, xs->n); return;
    }
    if (cmd[4] >= x_eot) {            /* end of cylinder (no TC on the CPC) */
        result(7, 0x40 | st0b, 0x80, x_st2, xs->c, xs->h, cmd[4], xs->n); return;
    }
    cmd[4]++;
    xs = find_sector(cur_track(x_head), cmd[2], cmd[3], cmd[4]);
    if (!xs) { result(7, 0x40 | st0b, 0x04, 0, cmd[2], cmd[3], cmd[4], cmd[5]); return; }
    xpos = 0; x_st1 = xs->st1 & 0x25; x_st2 = xs->st2 & 0x61;
}

static int cmd_bytes(uint8_t c) {
    switch (c & 0x1F) {
    case 0x02: case 0x05: case 0x06: case 0x09: case 0x0C: case 0x11: case 0x19: case 0x1D: return 9;
    case 0x03: return 3;
    case 0x04: case 0x07: case 0x0A: return 2;
    case 0x08: return 1;
    case 0x0D: return 6;
    case 0x0F: return 3;
    default: return 1;
    }
}

#if defined(FDC_DEBUG) || defined(MOTOR_DEBUG)
#include <stdio.h>
#endif
static void exec_cmd(void) {
#ifdef FDC_DEBUG
    if (frame_count > 500) fprintf(stderr,"fr %u disk %d cmd %02X c=%d tr=%d R=%02X eot=%02X\n", frame_count, cur_disk, cmd[0], cyl, cmd[2], cmd[4], cmd[6]);
#endif
    int drive = cmd[1] & 1, head = (cmd[1] >> 2) & 1;
    switch (cmd[0] & 0x1F) {
    case 0x03: phase = 0; break;                                      /* specify */
    case 0x04: {                                                       /* sense drive status */
        uint8_t st3 = (uint8_t)(drive | (head << 2));
        if (drive == 0 && disk_in) st3 |= 0x20 | (cyl == 0 ? 0x10 : 0);
        if (nsides > 1) st3 |= 0x08;
        res[0] = st3; res_len = 1; res_pos = 0; phase = 3; break; }
    case 0x07: cyl = 0; seek_done = 1 | (drive << 4); phase = 0; break;   /* recalibrate */
    case 0x0F: cyl = cmd[2]; seek_done = 1 | (drive << 4); phase = 0; break; /* seek */
    case 0x08:                                                         /* sense interrupt */
        if (seek_done) {
            int d = (seek_done >> 4) & 1;
            res[0] = (uint8_t)(0x20 | d | ((d || !disk_in) ? 0x08 : 0)); res[1] = (uint8_t)cyl;
            res_len = 2; seek_done = 0;
        } else { res[0] = 0x80; res_len = 1; }
        res_pos = 0; phase = 3; break;
    case 0x0A: {                                                       /* read id */
        Track *T = (drive == 0) ? cur_track(head) : 0;
        uint8_t st0b = (uint8_t)(drive | (head << 2));
        if (!T || !T->nsec) { result(7, 0x40 | st0b | (drive ? 0x08 : 0), 0x01, 0, 0, 0, 0, 0); break; }
        Sector *S = &T->sec[idx_rot % T->nsec]; idx_rot = (idx_rot + 1) % T->nsec;
        result(7, st0b, 0, 0, S->c, S->h, S->r, S->n); break; }
    case 0x06: case 0x0C: case 0x05: case 0x09: start_rw(); break;     /* read/write data */
    case 0x02: {                                                       /* read track */
        Track *T = (drive == 0) ? cur_track(head) : 0;
        if (!T || !T->nsec) { result(7, 0x40 | drive, 0x04, 0, cmd[2], cmd[3], cmd[4], cmd[5]); break; }
        xs = &T->sec[0]; xpos = 0; x_eot = cmd[6]; x_head = (uint8_t)head; x_st1 = x_st2 = 0;
        cmd[4] = xs->r; phase = 1; break; }
    case 0x0D: x_fmt_bytes = cmd[3] * 4; phase = x_fmt_bytes ? 2 : 3;  /* format: accept IDs */
        if (!x_fmt_bytes) result(7, (uint8_t)drive, 0, 0, 0, 0, 0, 0);
        xs = 0; break;
    default: res[0] = 0x80; res_len = 1; res_pos = 0; phase = 3; break;
    }
}

uint8_t fdc_read_status(void) {
    fdc_last_touch = frame_count;
    switch (phase) {
    case 1: return 0xF0;
    case 2: return 0xB0;
    case 3: return 0xD0;
    default: return cmd_len ? 0x90 : 0x80;
    }
}
uint8_t fdc_read_data(void) {
    fdc_last_touch = frame_count;
    if (phase == 1) {
        uint8_t v = (xs && xpos < xs->len) ? xs->data[xpos] : 0xE5;
        xpos++;
        int sl = xs ? (xs->len ? xs->len : 128 << (xs->n & 7)) : 0;
        if (xpos >= sl) next_sector_or_end();
        return v;
    }
    if (phase == 3) {
        uint8_t v = res[res_pos++];
        if (res_pos >= res_len) phase = 0;
        return v;
    }
    return 0xFF;
}
void fdc_write_data(uint8_t v) {
    fdc_last_touch = frame_count;
    if (phase == 0) {
        if (cmd_len == 0) cmd_need = cmd_bytes(v);
        cmd[cmd_len++] = v;
        if (cmd_len >= cmd_need) { cmd_len = 0; exec_cmd(); }
        return;
    }
    if (phase == 2) {
        if ((cmd[0] & 0x1F) == 0x0D) {
            if (--x_fmt_bytes <= 0) result(7, (uint8_t)(cmd[1] & 1), 0, 0, 0, 0, 0, 0);
            return;
        }
        if (xs && xpos < xs->len) xs->data[xpos] = v;
        xpos++;
        if (xs && xpos >= xs->len) next_sector_or_end();
    }
}
