// SPDX-License-Identifier: GPL-2.0-or-later
// The launcher's Updates page (bb_launcher_update.c): looks for a newer release when the launcher
// opens (config.ini update_check) or when asked, and installs it: the patch for this NRO is
// downloaded, the new NRO made from it (runner/update/bb_update.h) and put in place, and the port
// starts again. Plain C and pthreads; the network and the swap come from the caller.
#pragma once

#include "bb_launcher.h"

#include <stddef.h>

typedef struct {
    const char *client; // the User-Agent
    const char *base;   // where a release's files are, with its last "/"
    // The network up for one job, on the page's thread; 0, or -1 with `error`.
    int (*open)(char *error, size_t error_size);
    void (*close)(void);
    // bb_update_http.h's calls.
    int (*get)(const char *client, const char *url,
               int (*take)(void *context, const void *data, size_t size, size_t total), void *context,
               char *error, size_t error_size);
    void (*stop)(void);
    // bb_update_replace, on the menu's thread.
    int (*replace)(const char *nro, const char *fresh, const char *backup, char *error, size_t error_size);
} BbUpdateLink;

// Adds the page, and starts looking. `version`: this build's; `nro`: its file. One page at a time.
void bb_launcher_update_add(BbLauncher *menu, const char *config_path, const BbUpdateLink *link,
                            const char *version, const char *nro, void (*report)(const char *format, ...));
// The menu's loop, each time round. BB_LAUNCHER_RESULT_RELAUNCH once the new version is in place.
int bb_launcher_update_tick(BbLauncher *menu);
// Before the menu ends: an update under way is given up and the page's thread joined.
void bb_launcher_update_end(void);
