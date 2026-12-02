/* Recompiler: discovers code blocks while the game runs (plus static flow
   from what was seen), then emits each block as a C function. */
#include "recomp.h"
#include "cpc.h"
#include "z80.h"
#include "z80_tables.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INS 48

typedef struct { uint16_t addr; uint8_t src, len; uint32_t off; uint64_t hash; } Blk;
static Blk *blk; static int nblk, capblk;
static uint8_t *pool; static size_t npool, cappool;
static int32_t *htab; static size_t hcap;      /* open addressing on hash */
static uint8_t rom_seen[4][65536];             /* ROM block starts already added */
static uint16_t expect_next; static int have_expect;
int rc_ram_blocks, rc_rom_blocks, rc_emitted;

static uint8_t fetch_cur(void *ctx, uint16_t a) { (void)ctx; return RD(a); }
typedef struct { const uint8_t *b; uint16_t base; } BytesCtx;
static uint8_t fetch_bytes(void *ctx, uint16_t a) {
    BytesCtx *c = (BytesCtx *)ctx;
    return c->b[(uint16_t)(a - c->base)];
}

static uint64_t fnv(const uint8_t *p, int n, uint64_t h) {
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

static int ends_block(const ZIns *z) {
    const ZOp *o = z->op;
    if (o->flow == F_END || o->flow == F_JPIND || o->flow == F_RST) return 1;
    if ((o->flow == F_JP || o->flow == F_JR || o->flow == F_RET) && !o->cond) return 1;
    if (o->flow == F_CALL) return 1;
    return 0;
}

/* decode a block from current memory; returns byte length, fills targets */
static int scan_block(uint16_t addr, uint8_t *out, int *targets, int *ntg) {
    uint16_t p = addr; int nins = 0, len = 0;
    *ntg = 0;
    for (;;) {
        ZIns z;
        z80_decode(fetch_cur, 0, p, &z);
        if (((p ^ (uint16_t)(p + z.len - 1)) & 0xC000) || (uint32_t)p + z.len > 0x10000) break;  /* don't cross 16K */
        if (len + z.len > 250) break;
        for (int i = 0; i < z.len; i++) out[len + i] = RD((uint16_t)(p + i));
        len += z.len; nins++;
        if (z.target >= 0 && *ntg < 60) targets[(*ntg)++] = z.target;
        if (z.op->flow == F_CALL || (z.op->cond && z.op->flow != F_NONE)) { if (*ntg < 60) targets[(*ntg)++] = z.next; }
        p = z.next;
        if (ends_block(&z) || nins >= MAX_INS || p == 0) {   /* p == 0: reached the top of memory */
            if (!ends_block(&z) && *ntg < 60) targets[(*ntg)++] = p;
            break;
        }
    }
    return len;
}

static int add_block(uint16_t addr, int src, const uint8_t *bytes, int len) {
    if (len <= 0) return 0;
    uint64_t h = fnv(bytes, len, fnv((const uint8_t *)&addr, 2, 1469598103934665603ull ^ (uint64_t)src));
    if (!hcap || (size_t)nblk * 2 >= hcap) {
        size_t nc = hcap ? hcap * 2 : 1 << 16;
        int32_t *nt = (int32_t *)malloc(nc * sizeof *nt);
        for (size_t i = 0; i < nc; i++) nt[i] = -1;
        for (int i = 0; i < nblk; i++) {
            size_t k = blk[i].hash & (nc - 1);
            while (nt[k] >= 0) k = (k + 1) & (nc - 1);
            nt[k] = i;
        }
        free(htab); htab = nt; hcap = nc;
    }
    size_t k = h & (hcap - 1);
    while (htab[k] >= 0) {
        Blk *b = &blk[htab[k]];
        if (b->hash == h && b->addr == addr && b->src == src && b->len == len && !memcmp(pool + b->off, bytes, (size_t)len)) return 0;
        k = (k + 1) & (hcap - 1);
    }
    if (nblk == capblk) { capblk = capblk ? capblk * 2 : 4096; blk = (Blk *)realloc(blk, (size_t)capblk * sizeof *blk); }
    if (npool + (size_t)len > cappool) { cappool = cappool ? cappool * 2 : 1 << 20; while (cappool < npool + (size_t)len) cappool *= 2; pool = (uint8_t *)realloc(pool, cappool); }
    memcpy(pool + npool, bytes, (size_t)len);
    blk[nblk].addr = addr; blk[nblk].src = (uint8_t)src; blk[nblk].len = (uint8_t)len; blk[nblk].off = (uint32_t)npool; blk[nblk].hash = h;
    npool += (size_t)len;
    htab[k] = nblk++;
    if (src == SRC_RAM) rc_ram_blocks++; else rc_rom_blocks++;
    return 1;
}

/* discover the block at addr and follow static flow from it */
static void discover(uint16_t addr) {
    static uint16_t work[4096]; int nw = 0;
    int budget = 256;
    work[nw++] = addr;
    while (nw && budget-- > 0) {
        uint16_t a = work[--nw];
        int src = code_source(a);
        if (src != SRC_RAM && rom_seen[src][a]) continue;
        uint8_t bytes[256]; int tg[64], ntg;
        int len = scan_block(a, bytes, tg, &ntg);
        if (!len) continue;
        if (src != SRC_RAM) rom_seen[src][a] = 1;
        int added = add_block(a, src, bytes, len);
        if (!added) continue;                  /* already known with these bytes */
        for (int i = 0; i < ntg && nw < 4096; i++) {
            uint16_t t = (uint16_t)tg[i];
            int ts = code_source(t);
            if (ts != SRC_RAM && rom_seen[ts][t]) continue;
            work[nw++] = t;
        }
    }
}

static void hook(uint16_t p) {
    if (!have_expect || p != expect_next) discover(p);
    ZIns z;
    z80_decode(fetch_cur, 0, p, &z);
    expect_next = z.next; have_expect = 1;
}

void rc_reset(void) {
    free(blk); blk = 0; nblk = capblk = 0;
    free(pool); pool = 0; npool = cappool = 0;
    free(htab); htab = 0; hcap = 0;
    memset(rom_seen, 0, sizeof rom_seen);
    rc_ram_blocks = rc_rom_blocks = 0;
}
void rc_trace_begin(void) { trace_hook = hook; have_expect = 0; }
void rc_trace_end(void) { trace_hook = 0; }
int rc_block_count(void) { return nblk; }

/* ---------------- emitter ---------------- */
static void subst(FILE *f, const char *t, const ZIns *z) {
    for (const char *p = t; *p; p++) {
        if (*p != '@') { fputc(*p, f); continue; }
        if (!strncmp(p, "@NN", 3)) { fprintf(f, "0x%04X", z->nn & 0xFFFF); p += 2; }
        else if (!strncmp(p, "@N", 2)) { fprintf(f, "0x%02X", z->n & 0xFF); p += 1; }
        else if (!strncmp(p, "@D", 2)) { fprintf(f, "(%d)", z->d); p += 1; }
        else if (!strncmp(p, "@PC", 3)) { fprintf(f, "0x%04X", z->next); p += 2; }
        else if (!strncmp(p, "@ADDR", 5)) { fprintf(f, "0x%04X", z->addr); p += 4; }
        else if (!strncmp(p, "@JR", 3)) { fprintf(f, "0x%04X", (uint16_t)(z->next + z->d)); p += 2; }
        else if (!strncmp(p, "@X", 2)) { fprintf(f, "%d", z->op->nops_x); p += 1; }
        else fputc(*p, f);
    }
}

static int count_ins(const Blk *b) {
    BytesCtx c = {pool + b->off, b->addr};
    int n = 0; int p = b->addr; int end = b->addr + b->len;
    while (p < end) { ZIns z; z80_decode(fetch_bytes, &c, (uint16_t)p, &z); p += z.len; n++; }
    return n;
}
static void emit_block(FILE *f, int idx, const Blk *b) {
    BytesCtx c = {pool + b->off, b->addr};
    int ram_blk = b->src == SRC_RAM;
    uint8_t p0 = (uint8_t)(b->addr >> 8), p1 = (uint8_t)((b->addr + b->len - 1) >> 8);
    int nins = count_ins(b);
    fprintf(f, "static void b%d(int e){", idx);
    if (ram_blk) fprintf(f, " uint32_t g0=pgen[%u],g1=pgen[%u];", p0, p1);
    fprintf(f, " switch(e){");
    for (int i = 0; i < nins; i++) fprintf(f, "case %d:goto L%d;", i, i);
    fprintf(f, "default:return;}\n");
    int p = b->addr; int end = b->addr + b->len, k = 0;
    while (p < end) {
        ZIns z;
        z80_decode(fetch_bytes, &c, (uint16_t)p, &z);
        fprintf(f, " L%d: /*%04X ", k++, p); subst(f, z.op->name, &z);
        fprintf(f, "*/ cyc+=%d; R_ADD(%d); {", z.op->nops, z.op->m1);
        subst(f, z.op->tmpl, &z);
        fputc('}', f);
        int last = (p + z.len >= end);
        if (!last) {
            fprintf(f, " if(cyc>=ev_cyc) Z_JUMP(0x%04X);", z.next);
            if (ram_blk && z.op->writes) fprintf(f, " if(pgen[%u]!=g0||pgen[%u]!=g1) Z_JUMP(0x%04X);", p0, p1, z.next);
        }
        fputc('\n', f);
        p += z.len;
        if (last && !(z.op->flow != F_NONE && !z.op->cond)) fprintf(f, " pc=0x%04X;\n", z.next);
    }
    if (ram_blk) fprintf(f, " (void)g0;(void)g1;");
    fprintf(f, "}\n");
}

/* Drop blocks that add nothing. Blocks can be entered at any instruction,
   so a block whose every instruction (same address, same bytes) is already
   inside kept blocks is redundant. Longest blocks are kept first. */
static uint64_t *cov; static size_t covcap, covn;
static int cov_has_add(uint64_t key, int add) {
    if (!key) key = 1;
    if (add && (covn + 1) * 2 > covcap) {
        size_t nc = covcap ? covcap * 2 : 1 << 18;
        uint64_t *nt = (uint64_t *)calloc(nc, sizeof *nt);
        for (size_t i = 0; i < covcap; i++) if (cov[i]) {
            size_t k = (size_t)(cov[i] * 0x9E3779B97F4A7C15ull) & (nc - 1);
            while (nt[k]) k = (k + 1) & (nc - 1);
            nt[k] = cov[i];
        }
        free(cov); cov = nt; covcap = nc;
    }
    if (!covcap) return 0;
    size_t k = (size_t)(key * 0x9E3779B97F4A7C15ull) & (covcap - 1);
    while (cov[k]) { if (cov[k] == key) return 1; k = (k + 1) & (covcap - 1); }
    if (add) { cov[k] = key; covn++; }
    return 0;
}
static uint64_t ins_key(const Blk *b, int p, int len) {
    uint64_t h = fnv(pool + b->off + (p - b->addr), len, 1469598103934665603ull);
    return (h & 0xFFFFFFFFFFull) | ((uint64_t)p << 40) | ((uint64_t)b->src << 56);
}
static Blk *sort_base;
static int by_len_desc(const void *x, const void *y) {
    const Blk *a = &sort_base[*(const int *)x], *b = &sort_base[*(const int *)y];
    if (a->len != b->len) return b->len - a->len;
    return *(const int *)x - *(const int *)y;
}
static uint8_t *compute_keep(void) {
    uint8_t *keep = (uint8_t *)calloc((size_t)nblk + 1, 1);
    int *order = (int *)malloc(sizeof(int) * ((size_t)nblk + 1));
    for (int i = 0; i < nblk; i++) order[i] = i;
    sort_base = blk;
    qsort(order, (size_t)nblk, sizeof(int), by_len_desc);
    free(cov); cov = 0; covcap = covn = 0;
    for (int oi = 0; oi < nblk; oi++) {
        const Blk *b = &blk[order[oi]];
        BytesCtx c = {pool + b->off, b->addr};
        int p = b->addr, end = b->addr + b->len, all = 1;
        while (p < end) {
            ZIns z; z80_decode(fetch_bytes, &c, (uint16_t)p, &z);
            if (!cov_has_add(ins_key(b, p, z.len), 0)) { all = 0; break; }
            p += z.len;
        }
        if (all) continue;
        keep[order[oi]] = 1;
        p = b->addr;
        while (p < end) {
            ZIns z; z80_decode(fetch_bytes, &c, (uint16_t)p, &z);
            cov_has_add(ins_key(b, p, z.len), 1);
            p += z.len;
        }
    }
    free(order); free(cov); cov = 0; covcap = covn = 0;
    return keep;
}

int rc_emit(const char *dir, int per_file) {
    uint8_t *keep = compute_keep();
    /* compact the kept blocks to the front */
    int nk = 0;
    for (int i = 0; i < nblk; i++) if (keep[i]) blk[nk++] = blk[i];
    free(keep);
    rc_emitted = nk;
    int nblk_all = nblk; nblk = nk;
    int nparts = (nblk + per_file - 1) / per_file;
    for (int part = 0; part < nparts; part++) {
        char nm[1024]; snprintf(nm, sizeof nm, "%s/blocks_%d.c", dir, part);
        FILE *f = fopen(nm, "w");
        if (!f) return -1;
        fprintf(f, "/* Recompiled Z80 blocks (generated). */\n#include \"blocks_rt.h\"\n#include \"cpc.h\"\n");
        int a = part * per_file, e = a + per_file; if (e > nblk) e = nblk;
        size_t boff = 0;
        for (int i = a; i < e; i++) emit_block(f, i, &blk[i]);
        fprintf(f, "static const uint8_t bytes_[] = {");
        for (int i = a; i < e; i++)
            for (int k = 0; k < blk[i].len; k++) fprintf(f, "%s%u", (i == a && k == 0) ? "" : ",", pool[blk[i].off + k]);
        if (a == e) fprintf(f, "0");
        fprintf(f, "};\nstatic const BlockDesc tab_[] = {\n");
        int nent = 0;
        for (int i = a; i < e; i++) {
            BytesCtx c = {pool + blk[i].off, blk[i].addr};
            int p = blk[i].addr; int endb = blk[i].addr + blk[i].len, k = 0;
            while (p < endb) {
                ZIns z; z80_decode(fetch_bytes, &c, (uint16_t)p, &z);
                fprintf(f, "{0x%04X,%u,%u,%u,%d,b%d},\n", p, blk[i].src, (unsigned)(endb - p), (unsigned)(boff + (p - blk[i].addr)), k, i);
                p += z.len; k++; nent++;
            }
            boff += blk[i].len;
        }
        fprintf(f, "};\nconst BlockPart blk_part_%d = {tab_, %d, bytes_};\n", part, nent);
        fclose(f);
    }
    char nm[1024]; snprintf(nm, sizeof nm, "%s/blocks_index.c", dir);
    FILE *f = fopen(nm, "w");
    if (!f) return -1;
    fprintf(f, "#include \"blocks_rt.h\"\n");
    for (int i = 0; i < nparts; i++) fprintf(f, "extern const BlockPart blk_part_%d;\n", i);
    fprintf(f, "const BlockPart *const blk_parts[] = {");
    for (int i = 0; i < nparts; i++) fprintf(f, "&blk_part_%d,", i);
    fprintf(f, "0};\n");
    fclose(f);
    (void)nblk_all;
    free(htab); htab = 0; hcap = 0;   /* blocks were compacted: hash index is rebuilt on next add */
    return nparts;
}
