/*
 * mods.c - the player's mods: finding them, their order, their data patches (mods.h).
 */
#define _GNU_SOURCE
#include "mods.h"
#include "guest_memory.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_MODS 256

typedef struct {
    Mod m;
    char **paths;                 /* its romfs files, relative ("region_common/ui/Game.arc"), sorted */
    int npaths;
} Entry;

static Entry list[MAX_MODS];
static int count;
static char folder[4096];
static char order_text[MAX_MODS * 260];

const char *mods_folder(void) {
    const char *d = getenv("LAA_MODS_DIR");
    if (d && *d) snprintf(folder, sizeof folder, "%s", d);
    else {
        const char *home = getenv("HOME");
        snprintf(folder, sizeof folder, "%s/.local/share/ZLAA/mods", home ? home : ".");
    }
    return folder;
}

static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }

static char *join(const char *a, const char *b) {
    char *r = malloc(strlen(a) + strlen(b) + 2);
    sprintf(r, "%s/%s", a, b);
    return r;
}

/* The first folder (breadth first, a few levels down) named `want` or, with `marker`, holding a child of that name */
static char *find_dir(const char *root, const char *want, const char *marker) {
    char *queue[512];
    int head = 0, tail = 0, depth[512];
    queue[tail] = strdup(root); depth[tail++] = 0;
    char *found = NULL;
    while (head < tail && !found) {
        char *dir = queue[head]; int dep = depth[head++];
        DIR *h = opendir(dir);
        struct dirent *e;
        while (h && (e = readdir(h)) != NULL && !found) {
            if (e->d_name[0] == '.') continue;
            char *full = join(dir, e->d_name);
            if (!is_dir(full)) { free(full); continue; }
            if (want && strcasecmp(e->d_name, want) == 0) { found = full; break; }
            if (marker && strcasecmp(e->d_name, marker) == 0) { found = strdup(dir); free(full); break; }
            if (dep < 6 && tail < 512) { queue[tail] = full; depth[tail++] = dep + 1; } else free(full);
        }
        if (h) closedir(h);
    }
    for (int k = 0; k < tail; k++) free(queue[k]);
    return found;
}

static void add_paths(Entry *e, const char *dir, const char *rel) {
    DIR *h = opendir(dir);
    struct dirent *d;
    while (h && (d = readdir(h)) != NULL) {
        if (strcmp(d->d_name, ".") == 0 || strcmp(d->d_name, "..") == 0) continue;
        char *full = join(dir, d->d_name);
        char *r = *rel ? join(rel, d->d_name) : strdup(d->d_name);
        if (is_dir(full)) { add_paths(e, full, r); free(r); }
        else {
            if (e->npaths % 64 == 0) e->paths = realloc(e->paths, (size_t)(e->npaths + 64) * sizeof *e->paths);
            e->paths[e->npaths++] = r;
        }
        free(full);
    }
    if (h) closedir(h);
}

static int count_patches(const char *dir) {
    int n = 0;
    DIR *h = opendir(dir);
    struct dirent *d;
    while (h && (d = readdir(h)) != NULL) {
        size_t l = strlen(d->d_name);
        if ((l > 7 && strcasecmp(d->d_name + l - 7, ".pchtxt") == 0) || (l > 4 && strcasecmp(d->d_name + l - 4, ".ips") == 0)) n++;
    }
    if (h) closedir(h);
    return n;
}

static int cmp_str(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static int cmp_entry(const void *a, const void *b) { return strcasecmp(((const Entry *)a)->m.name, ((const Entry *)b)->m.name); }

static void clear(void) {
    for (int i = 0; i < count; i++) {
        free(list[i].m.romfs); free(list[i].m.exefs);
        for (int k = 0; k < list[i].npaths; k++) free(list[i].paths[k]);
        free(list[i].paths);
    }
    memset(list, 0, sizeof list);
    count = 0;
}

int mods_scan(void) {
    clear();
    DIR *h = opendir(mods_folder());
    struct dirent *d;
    while (h && (d = readdir(h)) != NULL && count < MAX_MODS) {
        if (d->d_name[0] == '.' || strlen(d->d_name) >= sizeof list[0].m.name) continue;
        char *full = join(folder, d->d_name);
        if (!is_dir(full)) { free(full); continue; }
        Entry *e = &list[count];
        snprintf(e->m.name, sizeof e->m.name, "%s", d->d_name);
        e->m.romfs = find_dir(full, "romfs", NULL);
        if (!e->m.romfs) e->m.romfs = find_dir(full, NULL, "region_common");   /* (the game's folders without "romfs") */
        e->m.exefs = find_dir(full, "exefs", NULL);
        if (e->m.romfs) add_paths(e, e->m.romfs, "");
        if (e->npaths) qsort(e->paths, (size_t)e->npaths, sizeof *e->paths, cmp_str);
        e->m.files = e->npaths;
        e->m.patch_files = e->m.exefs ? count_patches(e->m.exefs) : 0;
        e->m.on = 1;
        count++;
        free(full);
    }
    if (h) closedir(h);
    qsort(list, (size_t)count, sizeof *list, cmp_entry);

    /* LAA_MODS: the order and switches the player chose; the others after them, on */
    const char *cfg = getenv("LAA_MODS");
    int placed = 0;
    for (const char *p = cfg ? cfg : ""; *p;) {
        const char *end = strchr(p, '|');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > 2 && p[1] == ':')
            for (int i = placed; i < count; i++)
                if (strlen(list[i].m.name) == len - 2 && strncmp(list[i].m.name, p + 2, len - 2) == 0) {
                    Entry t = list[i];
                    memmove(&list[placed + 1], &list[placed], (size_t)(i - placed) * sizeof *list);
                    list[placed] = t;
                    list[placed++].m.on = p[0] != '0';
                    break;
                }
        p += len + (end ? 1 : 0);
    }
    return count;
}

int mods_count(void) { return count; }
Mod *mods_get(int i) { return i >= 0 && i < count ? &list[i].m : NULL; }

void mods_move(int i, int to) {
    if (i < 0 || i >= count || to < 0 || to >= count || i == to) return;
    Entry t = list[i];
    if (to < i) memmove(&list[to + 1], &list[to], (size_t)(i - to) * sizeof *list);
    else memmove(&list[i], &list[i + 1], (size_t)(to - i) * sizeof *list);
    list[to] = t;
}

const char *mods_order(void) {
    order_text[0] = 0;
    for (int i = 0; i < count; i++) {
        size_t l = strlen(order_text), n = strlen(list[i].m.name);
        if (l + n + 4 >= sizeof order_text) break;
        if (i) order_text[l++] = '|';
        order_text[l++] = list[i].m.on ? '1' : '0';
        order_text[l++] = ':';
        memcpy(order_text + l, list[i].m.name, n + 1);
    }
    return order_text;
}

static int has_path(const Entry *e, const char *p) {
    return bsearch(&p, e->paths, (size_t)e->npaths, sizeof *e->paths, cmp_str) != NULL;
}

int mods_conflicts(int i, char *other, int size) {
    if (i < 0 || i >= count || !list[i].m.on) return 0;
    int best = 0;
    for (int j = 0; j < i; j++) {
        if (!list[j].m.on) continue;
        int n = 0;
        for (int k = 0; k < list[i].npaths; k++) n += has_path(&list[j], list[i].paths[k]);
        if (n > best) { best = n; snprintf(other, (size_t)size, "%s", list[j].m.name); }
    }
    return best;
}

int mods_romfs_roots(const char **roots, int *which, int max) {
    int n = 0;
    for (int i = 0; i < count && n < max; i++)
        if (list[i].m.on && list[i].m.romfs) { roots[n] = list[i].m.romfs; which[n++] = i; }
    return n;
}

/* ---- patches ---- */

typedef struct { uint64_t off; uint8_t *bytes; size_t len; } Patch;
typedef struct { Patch *p; int n; char build_id[65]; } PatchFile;

static void add_patch(PatchFile *f, uint64_t off, const uint8_t *b, size_t len) {
    if (!len) return;
    if (f->n % 32 == 0) f->p = realloc(f->p, (size_t)(f->n + 32) * sizeof *f->p);
    f->p[f->n].off = off;
    f->p[f->n].bytes = malloc(len);
    memcpy(f->p[f->n].bytes, b, len);
    f->p[f->n++].len = len;
}

static uint8_t *read_all(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; *len = (size_t)n; }
    return b;
}

static int hexval(int c) { return isdigit(c) ? c - '0' : isxdigit(c) ? tolower(c) - 'a' + 10 : -1; }

/* IPSwitch text patches: "@nsobid-<id>", "@flag offset_shift n", "@enabled"/"@disabled", "@stop",
 * "@little-endian"/"@big-endian", lines "<hex offset> <hex bytes | "text">", // comments. The offsets are the
 * NSO file's (its 0x100-byte header included) after the shift. */
static int parse_pchtxt(char *text, PatchFile *f) {
    int enabled = 0, little = 0;
    long shift = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (isspace((unsigned char)*line)) line++;
        if (!*line || (line[0] == '/' && line[1] == '/')) continue;
        if (strncasecmp(line, "@nsobid-", 8) == 0) {
            int k = 0;
            for (char *p = line + 8; isxdigit((unsigned char)*p) && k < 64; p++) f->build_id[k++] = (char)toupper(*p);
            f->build_id[k] = 0;
        } else if (strncasecmp(line, "@flag", 5) == 0) {
            char key[64]; char val[64];
            if (sscanf(line + 5, "%63s %63s", key, val) == 2 && strcmp(key, "offset_shift") == 0) shift = strtol(val, NULL, 0);
        } else if (strncasecmp(line, "@enabled", 8) == 0) enabled = 1;
        else if (strncasecmp(line, "@disabled", 9) == 0) enabled = 0;
        else if (strncasecmp(line, "@stop", 5) == 0) break;
        else if (strncasecmp(line, "@little-endian", 14) == 0) little = 1;
        else if (strncasecmp(line, "@big-endian", 11) == 0) little = 0;
        else if (line[0] == '@') continue;
        else if (enabled && isxdigit((unsigned char)line[0])) {
            char *p;
            uint64_t off = strtoull(line, &p, 16);
            if (!isspace((unsigned char)*p)) continue;      /* (not a patch line) */
            while (isspace((unsigned char)*p)) p++;
            uint8_t bytes[4096];
            size_t n = 0;
            if (*p == '"') {
                for (p++; *p && *p != '"' && n < sizeof bytes; p++) {
                    int c = (unsigned char)*p;
                    if (c == '\\' && p[1]) {
                        p++;
                        c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == '0' ? 0 : (unsigned char)*p;
                    }
                    bytes[n++] = (uint8_t)c;
                }
            } else {
                while (hexval(p[0]) >= 0 && hexval(p[1]) >= 0 && n < sizeof bytes) {
                    bytes[n++] = (uint8_t)(hexval(p[0]) << 4 | hexval(p[1]));
                    p += 2;
                }
                if (little)
                    for (size_t a = 0, b = n ? n - 1 : 0; a < b; a++, b--) { uint8_t t = bytes[a]; bytes[a] = bytes[b]; bytes[b] = t; }
            }
            if ((long)off + shift < 0x100) return -1;
            add_patch(f, (uint64_t)((long)off + shift) - 0x100, bytes, n);
        }
    }
    return 0;
}

/* IPS ("PATCH" ... "EOF": 24-bit offsets) and IPS32 ("IPS32" ... "EEOF"); offsets in the NSO file */
static int parse_ips(const uint8_t *b, size_t len, PatchFile *f) {
    int wide = len >= 5 && memcmp(b, "IPS32", 5) == 0;
    if (!wide && !(len >= 5 && memcmp(b, "PATCH", 5) == 0)) return -1;
    size_t at = 5, ow = wide ? 4 : 3;
    for (;;) {
        if (at + ow > len) return -1;
        if (!wide && memcmp(b + at, "EOF", 3) == 0) return 0;
        if (wide && at + 4 <= len && memcmp(b + at, "EEOF", 4) == 0) return 0;
        uint64_t off = 0;
        for (size_t k = 0; k < ow; k++) off = off << 8 | b[at + k];
        at += ow;
        if (at + 2 > len) return -1;
        size_t size = (size_t)b[at] << 8 | b[at + 1];
        at += 2;
        if (off < 0x100) return -1;
        if (size) {
            if (at + size > len) return -1;
            add_patch(f, off - 0x100, b + at, size);
            at += size;
        } else {                                       /* run: a count and one byte */
            if (at + 3 > len) return -1;
            size_t run = (size_t)b[at] << 8 | b[at + 1];
            uint8_t *fill = malloc(run ? run : 1);
            memset(fill, b[at + 2], run);
            add_patch(f, off - 0x100, fill, run);
            free(fill);
            at += 3;
        }
    }
}

static const GameModule *module_for(const GameImage *img, const char *id) {
    size_t l = strlen(id);
    while (l > 0 && id[l - 1] == '0') l--;           /* (ids are often written without their trailing zeros) */
    if (l < 8) return NULL;
    for (int k = 0; k < img->count; k++) {
        char hex[65];
        for (int b = 0; b < 32; b++) sprintf(hex + 2 * b, "%02X", img->mods[k].build_id[b]);
        if (strncasecmp(hex, id, l) == 0) return &img->mods[k];
    }
    return NULL;
}

/* One mod's patch files against the game's modules: written into memory (dry = 0), or only counted (the menu) */
static void patch_mod(Mod *m, const GameImage *img, int dry) {
    m->data_patches = m->code_files = m->other_files = 0;
    DIR *h = opendir(m->exefs);
    struct dirent *d;
    while (h && (d = readdir(h)) != NULL) {
        size_t l = strlen(d->d_name);
        int txt = l > 7 && strcasecmp(d->d_name + l - 7, ".pchtxt") == 0;
        int ips = l > 4 && strcasecmp(d->d_name + l - 4, ".ips") == 0;
        if (!txt && !ips) continue;
        char *path = join(m->exefs, d->d_name);
        size_t len = 0;
        uint8_t *b = read_all(path, &len);
        PatchFile f = { 0 };
        int ok = -1;
        if (b && txt) ok = parse_pchtxt((char *)b, &f);
        if (b && ips) {
            ok = parse_ips(b, len, &f);
            int k = 0;                                 /* the build id is the file's name */
            for (const char *p = d->d_name; isxdigit((unsigned char)*p) && k < 64; p++) f.build_id[k++] = (char)toupper(*p);
            f.build_id[k] = 0;
        }
        const GameModule *gm = ok == 0 ? module_for(img, f.build_id) : NULL;
        if (ok != 0) { m->other_files++; if (!dry) printf("mods: %s: %s can't be read: skipped\n", m->name, d->d_name); }
        else if (!gm) m->other_files++;                /* (another version's patches: quietly not ours) */
        else {
            int code = 0, outside = 0;
            for (int k = 0; k < f.n; k++) {
                uint64_t a = f.p[k].off, e = a + f.p[k].len;
                if (a < gm->text_off + gm->text_size && e > gm->text_off) code++;
                if (e > gm->data_off + gm->data_size) outside++;
            }
            if (code || outside) {
                m->code_files++;
                if (!dry) printf("mods: %s: %s changes the game's code (%d of %d patches): skipped (the code is translated "
                                 "ahead of time, so code patches can't work in ZLAA)\n", m->name, d->d_name, code, f.n);
            } else {
                if (!dry) for (int k = 0; k < f.n; k++) memcpy(guest_mem + gm->base + f.p[k].off, f.p[k].bytes, f.p[k].len);
                m->data_patches += f.n;
                if (!dry) printf("mods: %s: %s: %d data patches in %s\n", m->name, d->d_name, f.n, gm->name);
            }
        }
        for (int k = 0; k < f.n; k++) free(f.p[k].bytes);
        free(f.p);
        free(b);
        free(path);
    }
    if (h) closedir(h);
}

void mods_patch(const GameImage *img) {
    for (int i = 0; i < count; i++)
        if (list[i].m.on && list[i].m.exefs) patch_mod(&list[i].m, img, 0);
}

/* The menu: what each mod's patches would do with the game files in exefs_dir (only the modules' headers read) */
void mods_check(const char *exefs_dir) {
    static const char *const names[] = { "rtld", "main", "subsdk0", "subsdk1", "subsdk2", "subsdk3", "subsdk4", "subsdk5",
                                         "subsdk6", "subsdk7", "subsdk8", "subsdk9", "sdk" };
    GameImage img;
    memset(&img, 0, sizeof img);
    for (size_t k = 0; k < sizeof names / sizeof *names && exefs_dir && img.count < MAX_MODULES; k++) {
        char *path = join(exefs_dir, names[k]);
        FILE *f = fopen(path, "rb");
        uint8_t h[0x100];
        if (f && fread(h, 1, sizeof h, f) == sizeof h && memcmp(h, "NSO0", 4) == 0) {
            GameModule *m = &img.mods[img.count++];
            snprintf(m->name, sizeof m->name, "%s", names[k]);
            uint32_t v[6];
            for (int s = 0; s < 3; s++) { memcpy(&v[2 * s], h + 0x14 + 0x10 * s, 4); memcpy(&v[2 * s + 1], h + 0x18 + 0x10 * s, 4); }
            m->text_off = v[0]; m->text_size = v[1]; m->ro_off = v[2]; m->ro_size = v[3]; m->data_off = v[4]; m->data_size = v[5];
            memcpy(m->build_id, h + 0x40, 32);
        }
        if (f) fclose(f);
        free(path);
    }
    for (int i = 0; i < count; i++)
        if (list[i].m.exefs) patch_mod(&list[i].m, &img, 1);
}
