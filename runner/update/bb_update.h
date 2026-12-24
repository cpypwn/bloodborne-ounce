// SPDX-License-Identifier: GPL-2.0-or-later
// Updates the player's own NRO from a patch (builder/make-update.py). An NRO holds code made from
// the game, so none can be downloaded: a release has patches from earlier versions instead, which
// hold the port's changed code and, for the rest, only how far its addresses moved. A patch fits
// one build exactly; the installed NRO is checked against it first, and the new one before it
// replaces the old. Plain C and POSIX files (host test: tests/test_update.c).
//
// update.txt, in every release ("key = value" lines):
//   version = 0.2.1
//   note = one line of what changed (any number)
//   patch = FROM CODE_SIZE CODE_SHA256 ID_OFFSET[,ID_OFFSET] FILE FILE_SIZE FILE_SHA256 (one per
//           version it updates; CODE_SHA256 is of FROM's code with its build ID zeroed, which is at
//           the offsets)
// No patch line for the installed version: the update needs the builder.
#pragma once

#include <stddef.h>
#include <stdint.h>

enum { BB_UPDATE_PATCHES = 8, BB_UPDATE_IDS = 4, BB_UPDATE_ID_SIZE = 20 };
enum { BB_UPDATE_TEXT_LIMIT = 64 * 1024, BB_UPDATE_PATCH_LIMIT = 64 * 1024 * 1024 };

typedef struct {
    char from[16];
    uint32_t code_size;
    char code_sha256[65];
    uint32_t id_at[BB_UPDATE_IDS];
    int id_count;
    char file[96];
    uint32_t size;
    char sha256[65];
} BbUpdatePatch;

typedef struct {
    char version[16];
    char notes[768]; // a line each
    BbUpdatePatch patches[BB_UPDATE_PATCHES];
    int patch_count;
} BbUpdateInfo;

// Bytes done of `total`; not 0 stops the work.
typedef int (*BbUpdateProgress)(void *context, uint64_t done, uint64_t total);

// update.txt's text. 0, or -1 when it is not one.
int bb_update_parse(const char *text, size_t size, BbUpdateInfo *out);
// 1 when `version` (X.Y.Z) comes after `than`; 0 also when either is no such version.
int bb_update_newer(const char *version, const char *than);

enum { BB_UPDATE_NONE = -1, BB_UPDATE_ERROR = -2 };
// The patch for the NRO at `nro`: its index, BB_UPDATE_NONE, or BB_UPDATE_ERROR with `error`
// ("" when `progress` stopped it).
int bb_update_match(const char *nro, const BbUpdateInfo *info, BbUpdateProgress progress, void *context,
                    char *error, size_t error_size);
// The new NRO at `out`, from the one at `nro` and a patch file's bytes: written, then read back and
// checked. The icon stays the installed one's. 0, or -1 with `error` ("" when stopped) and no `out`.
int bb_update_build(const char *nro, const void *patch, size_t patch_size, const char *out,
                    BbUpdateProgress progress, void *context, char *error, size_t error_size);

// Beside the NRO: the new one while it is made, and the old one until the new one has started.
void bb_update_fresh_path(const char *nro, char *out, size_t size);
void bb_update_backup_path(const char *nro, const char *version, char *out, size_t size);
// `fresh` in place of `nro`, which becomes `backup`. 0, or -1 with `error` and `nro` as it was.
int bb_update_replace(const char *nro, const char *fresh, const char *backup, char *error, size_t error_size);
// At `version`'s start: what its update left behind. The files removed.
int bb_update_clean(const char *nro, const char *version);
