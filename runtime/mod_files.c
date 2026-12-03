/*
 * mod_files.c - what a mod's file changes, down to archive entries and pictures, and merged files (mod_files.h).
 *
 * SARC (the game's .arc archives, uncompressed): a header, SFAT (one node per entry: name hash, name offset, data
 * start/end), SFNT (the names), then the entries' data, each aligned. BNTX (texture files, "timg/__Combined.bntx" in
 * the UI archives): a header, NX (texture count, BRTI pointers, BRTD), one BRTI per texture (format, size, layout,
 * a pointer to its mip offsets), names, a dictionary, BRTD (all pictures' data), then the relocation table (_RLT)
 * whose entries all lie before BRTD. Mods made with the usual tools keep the game's layout up to BRTD (same BRTI
 * places, mip counts, names) and change a texture's fields and data: so a merged file is the game's front part with
 * each texture's fields and data taken from the mod that changed it, the data laid out anew, and the sizes fixed.
 */
#define _GNU_SOURCE
#include "mod_files.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { const uint8_t *p; size_t n; } Buf;

static Buf map_file(const char *path) {
    Buf b = { NULL, 0 };
    int fd = path ? open(path, O_RDONLY) : -1;
    struct stat st;
    if (fd < 0) return b;
    if (fstat(fd, &st) == 0 && st.st_size > 0) {
        void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (p != MAP_FAILED) { b.p = p; b.n = (size_t)st.st_size; }
    }
    close(fd);
    return b;
}

static void unmap(Buf b) { if (b.p) munmap((void *)b.p, b.n); }

static uint16_t r16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t r32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t r64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void w64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static size_t align_up(size_t v, size_t a) { return a > 1 ? (v + a - 1) / a * a : v; }

uint64_t mod_hash(const void *data, size_t n) {
    const uint8_t *p = data;
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) { h = (h ^ r64(p + i)) * 0x100000001B3ull; h ^= h >> 29; }
    for (; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h ? h : 1;                                    /* (0 means "left out") */
}

void mod_changes_add(ModChanges *out, const char *key, uint64_t hash) {
    if (out->n % 64 == 0) out->c = realloc(out->c, (size_t)(out->n + 64) * sizeof *out->c);
    out->c[out->n].key = strdup(key);
    out->c[out->n++].hash = hash;
}

void mod_changes_free(ModChanges *c) {
    for (int i = 0; i < c->n; i++) free(c->c[i].key);
    free(c->c);
    c->c = NULL;
    c->n = 0;
}

/* ---- growable output ---- */

typedef struct { uint8_t *p; size_t n, cap; } Out;

static void out_reserve(Out *o, size_t n) {
    if (n <= o->cap) return;
    o->cap = n > o->cap * 2 ? n : o->cap * 2;
    o->p = realloc(o->p, o->cap);
}
static void out_put(Out *o, const void *p, size_t n) { out_reserve(o, o->n + n); memcpy(o->p + o->n, p, n); o->n += n; }
static void out_pad(Out *o, size_t to) { if (to > o->n) { out_reserve(o, to); memset(o->p + o->n, 0, to - o->n); o->n = to; } }

/* ---- BNTX ---- */

typedef struct { uint64_t brti, mip_arr, data; uint32_t mips, size, align; } Tex;
typedef struct { Buf b; uint32_t count, shift, rlt; uint64_t brtd; Tex *t; } Bntx;

/* off..off+len inside 0..limit, without adding first (a mod file's 64-bit offsets could wrap the sum around) */
static int fits(uint64_t off, uint64_t len, uint64_t limit) { return off <= limit && len <= limit - off; }

static int bntx_parse(Buf b, Bntx *x) {
    memset(x, 0, sizeof *x);
    x->b = b;
    if (b.n < 0x40 || memcmp(b.p, "BNTX", 4) || r16(b.p + 0xC) != 0xFEFF || memcmp(b.p + 0x20, "NX  ", 4)) return -1;
    x->shift = b.p[0xE];
    x->rlt = r32(b.p + 0x18);
    x->count = r32(b.p + 0x24);
    uint64_t info = r64(b.p + 0x28);
    x->brtd = r64(b.p + 0x30);
    if (x->shift > 16 || x->count > 100000 || !fits(x->brtd, 0x10, b.n) || x->rlt > b.n || x->rlt < x->brtd + 0x10 ||
        memcmp(b.p + x->brtd, "BRTD", 4) || !fits(info, 8ull * x->count, x->brtd)) return -1;
    x->t = calloc(x->count ? x->count : 1, sizeof *x->t);
    for (uint32_t i = 0; i < x->count; i++) {
        Tex *t = &x->t[i];
        t->brti = r64(b.p + info + 8ull * i);
        if (!fits(t->brti, 0xA0, x->brtd) || memcmp(b.p + t->brti, "BRTI", 4)) return -1;
        t->mips = r16(b.p + t->brti + 0x16);
        t->size = r32(b.p + t->brti + 0x50);
        t->align = r32(b.p + t->brti + 0x54);
        t->mip_arr = r64(b.p + t->brti + 0x70);
        if (!t->mips || !fits(t->mip_arr, 8ull * t->mips, x->brtd)) return -1;
        t->data = r64(b.p + t->mip_arr);
        if (t->data < x->brtd + 0x10 || !fits(t->data, t->size, x->rlt)) return -1;
        for (uint32_t k = 1; k < t->mips; k++)
            if (r64(b.p + t->mip_arr + 8ull * k) < t->data || r64(b.p + t->mip_arr + 8ull * k) > t->data + t->size) return -1;
    }
    return 0;
}

static void bntx_free(Bntx *x) { free(x->t); x->t = NULL; }

/* Laid out as the game's up to BRTD: same textures in the same places */
static int bntx_same_shape(const Bntx *a, const Bntx *g) {
    if (a->count != g->count || a->brtd != g->brtd) return 0;
    for (uint32_t i = 0; i < a->count; i++)
        if (a->t[i].brti != g->t[i].brti || a->t[i].mips != g->t[i].mips || a->t[i].mip_arr != g->t[i].mip_arr ||
            r64(a->b.p + a->t[i].brti + 0x60) != r64(g->b.p + g->t[i].brti + 0x60)) return 0;
    return 1;
}

/* A texture's fields (BRTI 0x10-0x5F) as they matter: the packaged layout (0x34) only by its low 3 bits, the block
 * height (mod tools write 0x40-0x44 where the game has 0-4: texture.c reads it the same way) */
static void tex_fields(const Bntx *a, uint32_t i, uint8_t f[0x50]) {
    memcpy(f, a->b.p + a->t[i].brti + 0x10, 0x50);
    w32(f + 0x24, r32(f + 0x24) & 7);
}

static int tex_differs(const Bntx *a, const Bntx *g, uint32_t i) {
    const Tex *x = &a->t[i], *y = &g->t[i];
    uint8_t fa[0x50], fg[0x50];
    tex_fields(a, i, fa);
    tex_fields(g, i, fg);
    return x->size != y->size || memcmp(fa, fg, 0x50) || memcmp(a->b.p + x->data, g->b.p + y->data, x->size);
}

static uint64_t tex_hash(const Bntx *a, uint32_t i) {
    const Tex *x = &a->t[i];
    uint8_t f[0x50];
    tex_fields(a, i, f);
    return mod_hash(f, 0x50) ^ (mod_hash(a->b.p + x->data, x->size) * 31);
}

static void tex_name(const Bntx *a, uint32_t i, char *out, size_t size) {
    uint64_t p = r64(a->b.p + a->t[i].brti + 0x60);
    size_t len = fits(p, 2, a->brtd) ? r16(a->b.p + p) : 0;
    if (!fits(p, 2 + (uint64_t)len, a->brtd)) len = 0;
    if (len >= size) len = size - 1;
    memcpy(out, a->b.p + p + 2, len);
    out[len] = 0;
}

static const Bntx *sort_bntx;                            /* (qsort's context: merging runs on one thread) */
static int cmp_data(const void *a, const void *b) {
    const Bntx *g = sort_bntx;
    uint64_t x = g->t[*(const uint32_t *)a].data, y = g->t[*(const uint32_t *)b].data;
    return x < y ? -1 : x > y;
}

/* The game's file with each texture from the last of the mods that changed it (all of the same shape as the game's) */
static int bntx_merge(Buf gb, const Buf *mb, int n, Out *o) {
    Bntx g, *m = calloc((size_t)n, sizeof *m);
    int ok = bntx_parse(gb, &g) == 0;
    for (int k = 0; k < n && ok; k++) ok = bntx_parse(mb[k], &m[k]) == 0 && bntx_same_shape(&m[k], &g);
    if (ok) {
        o->n = 0;
        out_put(o, gb.p, g.brtd + 0x10);                 /* (the front part and BRTD's header, as the game's) */
        uint32_t *order = malloc((g.count ? g.count : 1) * sizeof *order);
        for (uint32_t i = 0; i < g.count; i++) order[i] = i;
        sort_bntx = &g;
        qsort(order, g.count, sizeof *order, cmp_data);  /* (the data in the game's order) */
        for (uint32_t j = 0; j < g.count; j++) {
            uint32_t i = order[j];
            const Bntx *src = &g;
            for (int k = n - 1; k >= 0; k--)
                if (tex_differs(&m[k], &g, i)) { src = &m[k]; break; }
            const Tex *t = &src->t[i];
            size_t at = align_up(o->n, t->align > 0x200 && (t->align & (t->align - 1)) == 0 ? t->align : 0x200);
            out_pad(o, at);
            memcpy(o->p + t->brti + 0x10, src->b.p + t->brti + 0x10, 0x50);   /* (format, size, layout, ...) */
            for (uint32_t k = 0; k < t->mips; k++)
                w64(o->p + t->mip_arr + 8ull * k, at + (r64(src->b.p + t->mip_arr + 8ull * k) - t->data));
            out_put(o, src->b.p + t->data, t->size);
        }
        free(order);
        size_t end = align_up(o->n, (size_t)1 << g.shift);
        out_pad(o, end);
        uint32_t brtd_size = (uint32_t)(end - g.brtd);
        w32(o->p + g.brtd + 8, brtd_size);
        size_t rlt_len = gb.n - g.rlt;                   /* (the relocation table: its entries are all before BRTD) */
        out_put(o, gb.p + g.rlt, rlt_len);
        w32(o->p + end + 4, (uint32_t)end);
        uint32_t sections = r32(o->p + end + 8);
        for (uint32_t s = 0; s < sections && 0x10 + 24ull * (s + 1) <= rlt_len; s++)
            if (r32(o->p + end + 0x10 + 24 * s + 8) == g.brtd) w32(o->p + end + 0x10 + 24 * s + 12, brtd_size);
        w32(o->p + 0x18, (uint32_t)end);
        w32(o->p + 0x1C, (uint32_t)o->n);
    }
    for (int k = 0; k < n; k++) bntx_free(&m[k]);
    free(m);
    bntx_free(&g);
    return ok ? 0 : -1;
}

/* ---- SARC ---- */

typedef struct { const char *name; const uint8_t *data; size_t size; uint32_t align; uint8_t *owned; } Entry;
typedef struct { Entry *e; int n; uint32_t key; } Sarc;

static uint32_t name_hash(const char *s, uint32_t key) {
    uint32_t h = 0;
    for (; *s; s++) h = h * key + (uint32_t)(int32_t)(signed char)*s;
    return h;
}

static int sarc_parse(Buf b, Sarc *s) {
    memset(s, 0, sizeof *s);
    if (b.n < 0x30 || memcmp(b.p, "SARC", 4) || r16(b.p + 6) != 0xFEFF) return -1;
    uint32_t hl = r16(b.p + 4), data_off = r32(b.p + 0xC);
    const uint8_t *sfat = b.p + hl;
    if (hl + 0xC > b.n || memcmp(sfat, "SFAT", 4)) return -1;
    uint32_t n = r16(sfat + 6);
    s->key = r32(sfat + 8);
    size_t sfnt = hl + 0xC + 16ull * n;
    if (sfnt + 8 > b.n || memcmp(b.p + sfnt, "SFNT", 4) || data_off > b.n) return -1;
    size_t names = sfnt + r16(b.p + sfnt + 4);
    s->e = calloc(n ? n : 1, sizeof *s->e);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *node = sfat + 0xC + 16 * i;
        uint32_t attr = r32(node + 4), start = r32(node + 8), end = r32(node + 12);
        size_t at = names + (attr & 0xFFFF) * 4ull;
        if (!(attr >> 24) || at >= data_off || end < start || data_off + (size_t)end > b.n ||
            !memchr(b.p + at, 0, data_off - at)) { free(s->e); s->e = NULL; return -1; }
        Entry *e = &s->e[s->n++];
        e->name = (const char *)b.p + at;
        if (name_hash(e->name, s->key) != r32(node)) { free(s->e); s->e = NULL; return -1; }
        e->data = b.p + data_off + start;
        e->size = end - start;
        size_t abs = data_off + start;
        e->align = 4;
        while (e->align < 0x2000 && abs % (e->align * 2) == 0) e->align *= 2;
    }
    return 0;
}

static Entry *sarc_find(Sarc *s, const char *name) {
    for (int i = 0; i < s->n; i++) if (strcmp(s->e[i].name, name) == 0) return &s->e[i];
    return NULL;
}

static uint32_t sort_key;
static int cmp_hash(const void *a, const void *b) {
    uint32_t key = sort_key;
    uint32_t x = name_hash(((const Entry *)a)->name, key), y = name_hash(((const Entry *)b)->name, key);
    return x < y ? -1 : x > y;
}

static void sarc_write(Out *o, Entry *e, int n, uint32_t key) {
    sort_key = key;
    qsort(e, (size_t)n, sizeof *e, cmp_hash);
    size_t names = 0, top = 0x100;
    for (int i = 0; i < n; i++) { names += align_up(strlen(e[i].name) + 1, 4); if (e[i].align > top) top = e[i].align; }
    size_t data_off = align_up(0x14 + 0xC + 16ull * n + 8 + names, top);
    uint8_t h[0x14] = { 'S', 'A', 'R', 'C', 0x14, 0, 0xFF, 0xFE };
    out_put(o, h, sizeof h);
    uint8_t fat[0xC] = { 'S', 'F', 'A', 'T', 0xC, 0 };
    fat[6] = (uint8_t)n; fat[7] = (uint8_t)(n >> 8);
    w32(fat + 8, key);
    out_put(o, fat, sizeof fat);
    size_t name_at = 0, data_at = 0;
    for (int i = 0; i < n; i++) {
        uint8_t node[16];
        data_at = align_up(data_at, e[i].align);
        w32(node, name_hash(e[i].name, key));
        w32(node + 4, 0x01000000u | (uint32_t)(name_at / 4));
        w32(node + 8, (uint32_t)data_at);
        w32(node + 12, (uint32_t)(data_at + e[i].size));
        out_put(o, node, 16);
        name_at += align_up(strlen(e[i].name) + 1, 4);
        data_at += e[i].size;
    }
    uint8_t fnt[8] = { 'S', 'F', 'N', 'T', 8, 0, 0, 0 };
    out_put(o, fnt, sizeof fnt);
    for (int i = 0; i < n; i++) {
        size_t l = strlen(e[i].name) + 1, at = o->n;
        out_put(o, e[i].name, l);
        out_pad(o, at + align_up(l, 4));
    }
    out_pad(o, data_off);
    for (int i = 0; i < n; i++) {
        out_pad(o, align_up(o->n - data_off, e[i].align) + data_off);
        out_put(o, e[i].data, e[i].size);
    }
    w32(o->p + 8, (uint32_t)o->n);
    w32(o->p + 0xC, (uint32_t)data_off);
    memcpy(o->p + 0x10, "\x00\x01\x00\x00", 4);
}

/* ---- changes ---- */

static void bntx_changes(const char *prefix, Buf g, Buf m, ModChanges *out) {
    Bntx a = { 0 }, b = { 0 };
    char key[1024], name[256];
    if (bntx_parse(g, &b) == 0 && bntx_parse(m, &a) == 0 && bntx_same_shape(&a, &b)) {
        for (uint32_t i = 0; i < a.count; i++)
            if (tex_differs(&a, &b, i)) {
                tex_name(&a, i, name, sizeof name);
                snprintf(key, sizeof key, "%s|%s", prefix, name);
                mod_changes_add(out, key, tex_hash(&a, i));
            }
    } else mod_changes_add(out, prefix, mod_hash(m.p, m.n));
    bntx_free(&a);
    bntx_free(&b);
}

void mod_file_changes(const char *rel, const char *game_path, const char *mod_path, ModChanges *out) {
    Buf m = map_file(mod_path), g = map_file(game_path);
    if (!g.p) mod_changes_add(out, rel, m.p ? mod_hash(m.p, m.n) : 1);      /* (a new file) */
    else if (!m.p) mod_changes_add(out, rel, 1);
    else if (g.n == m.n && memcmp(g.p, m.p, g.n) == 0) {}                    /* (the game's own) */
    else {
        Sarc gs = { 0 }, ms = { 0 };
        if (sarc_parse(g, &gs) == 0 && sarc_parse(m, &ms) == 0) {
            char key[1024];
            for (int i = 0; i < ms.n; i++) {
                Entry *e = &ms.e[i], *ge = sarc_find(&gs, e->name);
                snprintf(key, sizeof key, "%s|%s", rel, e->name);
                if (ge && ge->size == e->size && memcmp(ge->data, e->data, e->size) == 0) continue;
                if (ge && e->size >= 4 && ge->size >= 4 && !memcmp(e->data, "BNTX", 4) && !memcmp(ge->data, "BNTX", 4))
                    bntx_changes(key, (Buf){ ge->data, ge->size }, (Buf){ e->data, e->size }, out);
                else mod_changes_add(out, key, mod_hash(e->data, e->size));
            }
            for (int i = 0; i < gs.n; i++)
                if (!sarc_find(&ms, gs.e[i].name)) {
                    snprintf(key, sizeof key, "%s|%s", rel, gs.e[i].name);
                    mod_changes_add(out, key, 0);
                }
        } else if (g.n >= 4 && m.n >= 4 && !memcmp(g.p, "BNTX", 4) && !memcmp(m.p, "BNTX", 4)) bntx_changes(rel, g, m, out);
        else mod_changes_add(out, rel, mod_hash(m.p, m.n));
        free(gs.e);
        free(ms.e);
    }
    unmap(m);
    unmap(g);
}

/* ---- merging ---- */

static int write_file(const char *path, const Out *o) {
    char tmp[4200];
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(o->p, 1, o->n, f) == o->n;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

static int same_entry(const Entry *a, const Entry *b) {
    if (!a || !b) return a == b;
    return a->size == b->size && memcmp(a->data, b->data, a->size) == 0;
}

int mod_file_merge(const char *game_path, const char *const *mods, int n, const char *out_path) {
    Buf g = map_file(game_path), *m = calloc((size_t)n, sizeof *m);
    int ok = g.p != NULL;
    for (int k = 0; k < n && ok; k++) ok = (m[k] = map_file(mods[k])).p != NULL;
    Out o = { 0 };
    int r = -1;
    Sarc gs = { 0 }, *ms = calloc((size_t)n, sizeof *ms);
    if (ok && sarc_parse(g, &gs) == 0) {
        for (int k = 0; k < n && ok; k++) ok = sarc_parse(m[k], &ms[k]) == 0;
        if (ok) {
            /* every name: the game's, then the ones mods add */
            int cap = gs.n, count = 0;
            for (int k = 0; k < n; k++) cap += ms[k].n;
            Entry *out = calloc((size_t)cap, sizeof *out);
            const char **names = malloc((size_t)cap * sizeof *names);
            int nn = 0;
            for (int i = 0; i < gs.n; i++) names[nn++] = gs.e[i].name;
            for (int k = 0; k < n; k++)
                for (int i = 0; i < ms[k].n; i++)
                    if (!sarc_find(&gs, ms[k].e[i].name)) {
                        int seen = 0;
                        for (int j = gs.n; j < nn && !seen; j++) seen = strcmp(names[j], ms[k].e[i].name) == 0;
                        if (!seen) names[nn++] = ms[k].e[i].name;
                    }
            Buf *bufs = malloc((size_t)n * sizeof *bufs);
            for (int j = 0; j < nn; j++) {
                Entry *ge = sarc_find(&gs, names[j]), *last = NULL;
                int changed = 0;
                for (int k = 0; k < n; k++) {
                    Entry *e = sarc_find(&ms[k], names[j]);
                    if (same_entry(e, ge)) continue;
                    bufs[changed++] = e ? (Buf){ e->data, e->size } : (Buf){ NULL, 0 };
                    last = e;
                }
                Entry pick = changed ? (last ? *last : (Entry){ 0 }) : *ge;
                if (changed && !last) continue;                   /* (the last mod that changed it leaves it out) */
                if (changed > 1 && ge && ge->size >= 4 && !memcmp(ge->data, "BNTX", 4)) {
                    int all = 1;
                    for (int c = 0; c < changed; c++) all = all && bufs[c].p && bufs[c].n >= 4 && !memcmp(bufs[c].p, "BNTX", 4);
                    Out t = { 0 };
                    if (all && bntx_merge((Buf){ ge->data, ge->size }, bufs, changed, &t) == 0) {
                        pick.data = pick.owned = t.p;
                        pick.size = t.n;
                    } else {
                        free(t.p);
                        fprintf(stderr, "mods: %s: %s can't be merged: the last mod's is used\n", out_path, names[j]);
                    }
                }
                pick.name = names[j];
                if (ge && ge->align > pick.align) pick.align = ge->align;
                out[count++] = pick;
            }
            free(bufs);
            sarc_write(&o, out, count, gs.key);
            for (int i = 0; i < count; i++) free(out[i].owned);
            free(out);
            free(names);
            r = 0;
        }
    } else if (ok && g.n >= 4 && !memcmp(g.p, "BNTX", 4)) r = bntx_merge(g, m, n, &o);
    if (r == 0) r = write_file(out_path, &o);
    free(o.p);
    for (int k = 0; k < n; k++) { free(ms[k].e); unmap(m[k]); }
    free(ms);
    free(gs.e);
    free(m);
    unmap(g);
    return r;
}
