/*
 * mod_archive.c - unpacking a mod's archive for Add Mod (mod_archive.h). Mods come as .zip, .rar (RAR4 and RAR5)
 * or .7z; libarchive reads all three. Only plain files and folders are written, under the destination folder:
 * an entry with an absolute path, a ".." part, a link or a device is skipped.
 */
#define _GNU_SOURCE
#include "mod_archive.h"
#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_dirs(char *path) {                  /* every folder of path (changed and put back) */
    for (char *p = path + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(path, 0777); *p = '/'; }
    mkdir(path, 0777);
}

/* The entry's name as a safe relative path ("a/b/c"), or 0 */
static int safe_name(const char *in, char *out, size_t size) {
    if (!in || !*in || strlen(in) >= size) return 0;
    snprintf(out, size, "%s", in);
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';          /* (archives made on Windows) */
    while (out[0] == '.' && out[1] == '/') memmove(out, out + 2, strlen(out + 2) + 1);
    size_t l = strlen(out);
    while (l && out[l - 1] == '/') out[--l] = 0;
    if (!l || out[0] == '/' || strchr(out, ':')) return 0;
    for (const char *p = out; *p;) {                                  /* no ".." part */
        const char *s = strchr(p, '/');
        size_t n = s ? (size_t)(s - p) : strlen(p);
        if (n == 2 && p[0] == '.' && p[1] == '.') return 0;
        p += n + (s ? 1 : 0);
    }
    return 1;
}

int mod_unpack(int fd, const char *dest, char *err, size_t err_size) {
    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_7zip(a);
    int files = 0, r;
    char path[4096], name[3000];
    if (err_size) err[0] = 0;
    snprintf(path, sizeof path, "%s", dest);
    make_dirs(path);
    if (archive_read_open_fd(a, fd, 1 << 16) != ARCHIVE_OK) {
        snprintf(err, err_size, "%s", archive_error_string(a) ? archive_error_string(a) : "not an archive");
        archive_read_free(a);
        close(fd);
        return -1;
    }
    struct archive_entry *e;
    while ((r = archive_read_next_header(a, &e)) == ARCHIVE_OK || r == ARCHIVE_WARN) {
        const char *raw = archive_entry_pathname_utf8(e);
        if (!raw) raw = archive_entry_pathname(e);
        if (!safe_name(raw, name, sizeof name)) { archive_read_data_skip(a); continue; }
        snprintf(path, sizeof path, "%s/%s", dest, name);
        mode_t type = archive_entry_filetype(e);
        if (type == AE_IFDIR) { make_dirs(path); continue; }
        if (type != AE_IFREG) { archive_read_data_skip(a); continue; }   /* (links, devices: never) */
        char *slash = strrchr(path, '/');
        *slash = 0;
        make_dirs(path);
        *slash = '/';
        int out = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
        if (out < 0) { snprintf(err, err_size, "%s: %s", name, strerror(errno)); r = ARCHIVE_FATAL; break; }
        const void *buf;
        size_t len;
        la_int64_t off;
        int ok = 1;
        while ((r = archive_read_data_block(a, &buf, &len, &off)) == ARCHIVE_OK) {
            if (lseek(out, off, SEEK_SET) < 0 || write(out, buf, len) != (ssize_t)len) { ok = 0; break; }
        }
        close(out);
        if (!ok) { snprintf(err, err_size, "%s: %s", name, strerror(errno)); r = ARCHIVE_FATAL; break; }
        if (r != ARCHIVE_EOF) {
            snprintf(err, err_size, "%s", archive_error_string(a) ? archive_error_string(a) : "it can't be read");
            break;
        }
        files++;
    }
    if (r != ARCHIVE_EOF && !*err)
        snprintf(err, err_size, "%s", archive_error_string(a) ? archive_error_string(a) : "it can't be read");
    int failed = r != ARCHIVE_EOF;
    archive_read_free(a);
    close(fd);
    return failed ? -1 : files;
}
