/*
 * mod_archive.h - unpacking a mod's archive (.zip, .rar, .7z) for Add Mod (Android: libarchive,
 * tools/build_archive_deps.sh).
 */
#ifndef MOD_ARCHIVE_H
#define MOD_ARCHIVE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Unpacks the archive open on fd into the folder dest (made if needed): plain files and folders only, nothing outside
 * dest. Closes fd. The number of files, or -1 with a message in err. */
int mod_unpack(int fd, const char *dest, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif

#endif
