// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's updater: a file from the port's GitHub release over HTTPS (bb_update_http.cpp), on
// the caller's thread with the network up. Plain C, so the runner includes it as it is.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// GETs `url`, following redirects, and hands its bytes to `take` as they come. `take` is also
// called with nothing before each request; not 0 from it stops the download. The HTTP status
// (200: all of it came), or 0 with `error` when there was no answer or it was stopped.
int bbnet_update_get(const char *client, const char *url,
                     int (*take)(void *context, const void *data, size_t size, size_t total), void *context,
                     char *error, size_t error_size);
// From another thread: ends the request under way.
void bbnet_update_stop(void);

#ifdef __cplusplus
}
#endif
