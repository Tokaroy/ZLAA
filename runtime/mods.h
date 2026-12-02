/*
 * mods.h - the player's mods, as Switch emulators load them: one folder per mod in LAA_MODS_DIR (Android:
 * <app folder>/mods; desktop: ~/.local/share/ZLAA/mods).
 *
 * A mod's "romfs" folder (found anywhere inside it: <mod>/romfs, <mod>/atmosphere/contents/<title>/romfs, ...)
 * lies over the game's files: a file there replaces the game's file with the same path, or is added
 * (romfs.c builds the archive from the layers). Its "exefs" folder may hold patches (IPSwitch .pchtxt or .ips)
 * for the game's modules: those that change the game's data are written into memory when the game is loaded;
 * those that change code can't work here (the code is translated ahead of time) and are skipped, the whole file.
 *
 * Which mods are on and their order (the first wins when two replace the same file): LAA_MODS = "1:name|0:name|...",
 * kept by the settings (Mods page). Mods not listed are on, after the listed ones, by name.
 */
#ifndef MODS_H
#define MODS_H

#include "nso_loader.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[256];
    char *romfs, *exefs;          /* folders inside the mod, or NULL */
    int on;
    int files;                    /* files in its romfs */
    int patch_files;              /* .pchtxt / .ips files for any version */
    /* filled when the game is loaded (romfs.c, mods_patch) */
    int replaced, added, lost;    /* game files it replaced; files it added; its files another mod won */
    int data_patches, code_files; /* data patches applied; patch files skipped because they change code */
    int other_files;              /* patch files for another version of the game (or unreadable) */
} Mod;

const char *mods_folder(void);
int mods_scan(void);              /* (re)reads the folder and LAA_MODS: the number of mods */
int mods_count(void);
Mod *mods_get(int i);
void mods_move(int i, int to);    /* change the order (then mods_order to save it) */
const char *mods_order(void);     /* LAA_MODS's value for the current order and switches */
int mods_conflicts(int i, char *other, int size);   /* files mod i shares with an earlier mod that is on: count,
                                                       `other` = that mod's name */

/* The romfs folders of the mods that are on, first wins; then romfs_open's counts go back to them */
int mods_romfs_roots(const char **roots, int *which, int max);

/* Applies the data patches of the mods that are on to the loaded modules (before rtld runs) */
void mods_patch(const GameImage *img);
/* Counts only (data_patches, code_files, other_files), for the menu: the game files' modules read from exefs_dir */
void mods_check(const char *exefs_dir);

#ifdef __cplusplus
}
#endif

#endif
