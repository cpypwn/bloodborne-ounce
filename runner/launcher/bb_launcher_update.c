// SPDX-License-Identifier: GPL-2.0-or-later
// The launcher's Updates page (bb_launcher_update.h). The page's thread does one job at a time, the
// check or the install, and publishes a phase under g_lock; the menu's thread
// (bb_launcher_update_tick) shows it, and swaps the finished NRO in.
#include "bb_launcher_update.h"

#include "../runtime/src/runtime_sha256.h"
#include "../update/bb_update.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

// From AVAILABLE on there is a newer version.
enum { IDLE, CHECKING, CURRENT, UNREACHED, AVAILABLE, BUILDER, DOWNLOADING, INSTALLING, READY, FAILED };
enum { JOB_NONE, JOB_CHECK, JOB_INSTALL };
enum { THREAD_STACK = 512 * 1024 };

static BbLauncher *g_menu;
static BbUpdateLink g_link;
static char g_version[16], g_nro[512], g_fresh[520];
static void (*g_report)(const char *format, ...);
static char page_title[32], action_label[48], action_shown[32], action_help[256];
static char notice_heading[48], notice_text[256];

// Shared with the page's thread, under g_lock.
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_worker_done, g_cancel, g_job, g_phase, g_percent;
static unsigned g_serial; // changes with the phase and the percentage
static char g_error[200];
static BbUpdateInfo g_info; // written by the check, read once its phase is out
static int g_patch;         // the one for this NRO

// The menu's thread only.
static pthread_t g_thread;
static int g_thread_live, g_pending, g_notice;
static unsigned g_seen;

// ---- the page's thread -------------------------------------------------------------------------

static void publish(int phase, int percent, const char *error)
{
    pthread_mutex_lock(&g_lock);
    if (!g_cancel && (phase != g_phase || percent != g_percent)) {
        g_phase = phase;
        g_percent = percent;
        snprintf(g_error, sizeof(g_error), "%s", error);
        ++g_serial;
    }
    pthread_mutex_unlock(&g_lock);
}

static int cancelled(void)
{
    pthread_mutex_lock(&g_lock);
    const int c = g_cancel;
    pthread_mutex_unlock(&g_lock);
    return c;
}

typedef struct {
    uint8_t *data;
    size_t size, limit;
    int percent; // of `limit`, shown as it comes
} Download;

static int take(void *context, const void *data, size_t size, size_t total)
{
    Download *d = context;
    (void)total;
    if (cancelled()) return 1;
    if (!data) {
        d->size = 0;
        return 0;
    }
    if (size > d->limit - d->size) return 1;
    memcpy(d->data + d->size, data, size);
    d->size += size;
    if (d->percent) publish(DOWNLOADING, (int)(d->size * 100 / d->limit), "");
    return 0;
}

// A file of the release; NULL with `error`. Freed by the caller.
static uint8_t *fetch(const char *name, size_t limit, int percent, size_t *size, char *error, size_t error_size)
{
    char url[512];
    snprintf(url, sizeof(url), "%s%s", g_link.base, name);
    Download d = {.data = malloc(limit), .limit = limit, .percent = percent};
    if (!d.data) {
        snprintf(error, error_size, "out of memory");
        return NULL;
    }
    char why[160] = "";
    const int status = g_link.get(g_link.client, url, take, &d, why, sizeof(why));
    if (status == 200) {
        *size = d.size;
        return d.data;
    }
    free(d.data);
    if (status) snprintf(error, error_size, "GitHub answered %d for %s", status, name);
    else snprintf(error, error_size, "%s", why[0] ? why : "no answer");
    return NULL;
}

static int scanning(void *context, uint64_t done, uint64_t total)
{
    (void)context, (void)done, (void)total;
    return cancelled();
}

static int installing(void *context, uint64_t done, uint64_t total)
{
    (void)context;
    publish(INSTALLING, (int)(done * 100 / total), "");
    return cancelled();
}

static void check(void)
{
    char error[200] = "";
    size_t size = 0;
    uint8_t *text = fetch("update.txt", BB_UPDATE_TEXT_LIMIT, 0, &size, error, sizeof(error));
    g_link.close();
    if (!text || bb_update_parse((const char *)text, size, &g_info)) {
        if (text) snprintf(error, sizeof(error), "GitHub's answer is not an update.txt");
        if (!cancelled()) g_report("Update: not checked: %s\n", error);
        publish(UNREACHED, 0, error);
        free(text);
        return;
    }
    free(text);
    if (!bb_update_newer(g_info.version, g_version)) {
        g_report("Update: this is %s, the release %s\n", g_version, g_info.version);
        publish(CURRENT, 0, "");
        return;
    }
    g_patch = bb_update_match(g_nro, &g_info, scanning, NULL, error, sizeof(error));
    if (g_patch == BB_UPDATE_ERROR) {
        if (error[0]) g_report("Update: %s is out, but %s\n", g_info.version, error);
        publish(UNREACHED, 0, error);
    } else if (g_patch == BB_UPDATE_NONE) {
        g_report("Update: %s is out, with no patch for this build of %s\n", g_info.version, g_version);
        publish(BUILDER, 0, "");
    } else {
        g_report("Update: %s is out (%s, %u bytes)\n", g_info.version, g_info.patches[g_patch].file,
                 (unsigned)g_info.patches[g_patch].size);
        publish(AVAILABLE, 0, "");
    }
}

static void install(void)
{
    const BbUpdatePatch *p = &g_info.patches[g_patch];
    char error[200] = "", digest[65] = "";
    size_t size = 0;
    uint8_t *patch = fetch(p->file, p->size, 1, &size, error, sizeof(error));
    g_link.close();
    if (patch) bb_sha256_hex(patch, size, digest);
    if (patch && strcmp(digest, p->sha256)) snprintf(error, sizeof(error), "the download is damaged");
    else if (patch) bb_update_build(g_nro, patch, size, g_fresh, installing, NULL, error, sizeof(error));
    const int made = patch && !error[0] && !cancelled();
    free(patch);
    if (made) {
        g_report("Update: %s made and checked\n", g_info.version);
        publish(READY, 0, "");
    } else if (!cancelled()) {
        g_report("Update: %s not installed: %s\n", g_info.version, error);
        publish(FAILED, 0, error);
    }
}

static void *worker(void *arg)
{
    (void)arg;
    char error[160] = "";
    if (g_link.open(error, sizeof(error))) {
        g_report("Update: %s\n", error);
        publish(g_job == JOB_CHECK ? UNREACHED : FAILED, 0, error);
    } else if (g_job == JOB_CHECK) {
        check();
    } else {
        install();
    }
    pthread_mutex_lock(&g_lock);
    g_worker_done = 1;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

// ---- the menu's thread ---------------------------------------------------------------------------

static void reap(int wait)
{
    if (!g_thread_live) return;
    pthread_mutex_lock(&g_lock);
    const int done = g_worker_done;
    pthread_mutex_unlock(&g_lock);
    if (!done && !wait) return;
    pthread_join(g_thread, NULL);
    g_thread_live = 0;
}

static void start_job(int job)
{
    if (g_thread_live) { // the last one still ends (cancelled): this one once it has
        g_pending = job;
        return;
    }
    g_pending = JOB_NONE;
    g_job = job;
    g_cancel = 0;
    g_worker_done = 0;
    publish(job == JOB_CHECK ? CHECKING : DOWNLOADING, 0, "");
    pthread_attr_t attr;
    if (!pthread_attr_init(&attr)) {
        pthread_attr_setstacksize(&attr, THREAD_STACK); // TLS handshakes need room
        g_thread_live = pthread_create(&g_thread, &attr, worker, NULL) == 0;
        pthread_attr_destroy(&attr);
    }
    if (!g_thread_live) publish(job == JOB_CHECK ? UNREACHED : FAILED, 0, "no thread for it");
}

static void show_rows(int phase, const char *error)
{
    const int newer = phase >= AVAILABLE;
    snprintf(page_title, sizeof(page_title), "%s", newer ? "Update available" : "Updates");
    if (newer) snprintf(action_label, sizeof(action_label), "Update to %s", g_info.version);
    else snprintf(action_label, sizeof(action_label), "Check for updates");
    action_shown[0] = 0;
    snprintf(action_help, sizeof(action_help), "Looks for a new version on GitHub.");
    if (phase == CHECKING) {
        snprintf(action_shown, sizeof(action_shown), "Checking");
    } else if (phase == CURRENT) {
        snprintf(action_shown, sizeof(action_shown), "Up to date");
    } else if (phase == UNREACHED) {
        snprintf(action_shown, sizeof(action_shown), "Not checked");
        snprintf(action_help, sizeof(action_help), "The last check failed: %s.", error);
    } else if (phase == BUILDER) {
        snprintf(action_help, sizeof(action_help), "This version needs the builder.");
    } else if (newer) {
        snprintf(action_shown, sizeof(action_shown), "%.1f MB", g_info.patches[g_patch].size / 1e6);
        snprintf(action_help, sizeof(action_help), "Downloads the new version, installs it and restarts.");
    }
}

static int close_notice(void *context, BbLauncher *menu)
{
    (void)context;
    g_notice = 0;
    bb_launcher_notice(menu, NULL);
    return BB_LAUNCHER_RESULT_NONE;
}

static int install_now(void *context, BbLauncher *menu)
{
    (void)context;
    (void)menu;
    g_notice = 1;
    start_job(JOB_INSTALL);
    return BB_LAUNCHER_RESULT_NONE;
}

static int install_cancel(void *context, BbLauncher *menu)
{
    pthread_mutex_lock(&g_lock);
    g_cancel = 1;
    g_phase = AVAILABLE;
    ++g_serial;
    pthread_mutex_unlock(&g_lock);
    g_link.stop();
    g_pending = JOB_NONE;
    g_report("Update: cancelled\n");
    return close_notice(context, menu);
}

static void show_notice(int phase, int percent, const char *error)
{
    BbLauncherNotice n = {.heading = notice_heading, .text = notice_text};
    snprintf(notice_heading, sizeof(notice_heading), "Update to %s", g_info.version);
    switch (phase) {
    case AVAILABLE:
        notice_text[0] = 0;
        n.detail = g_info.notes;
        n.accept = "Update", n.on_accept = install_now;
        break;
    case BUILDER:
        snprintf(notice_text, sizeof(notice_text),
                 "This version can't be installed from here. Make it on your computer with the %s builder.",
                 g_info.version);
        n.detail = g_info.notes;
        break;
    case DOWNLOADING:
    case INSTALLING:
        snprintf(notice_text, sizeof(notice_text), "%s: %d%%", phase == DOWNLOADING ? "Downloading" : "Installing",
                 percent);
        n.back = "Cancel", n.on_back = install_cancel;
        break;
    case FAILED:
        snprintf(notice_text, sizeof(notice_text), "Not updated: %s.", error);
        n.accept = "Try again", n.on_accept = install_now, n.on_back = close_notice;
        break;
    default:
        return;
    }
    bb_launcher_notice(g_menu, &n);
}

static int action(void *context, BbLauncher *menu)
{
    (void)context;
    (void)menu;
    pthread_mutex_lock(&g_lock);
    const int phase = g_phase;
    pthread_mutex_unlock(&g_lock);
    if (phase == FAILED) show_notice(AVAILABLE, 0, "");
    else if (phase >= AVAILABLE) show_notice(phase, 0, "");
    else if (phase != CHECKING) start_job(JOB_CHECK);
    return BB_LAUNCHER_RESULT_NONE;
}

void bb_launcher_update_add(BbLauncher *menu, const char *config_path, const BbUpdateLink *link,
                            const char *version, const char *nro, void (*report)(const char *format, ...))
{
    bb_launcher_update_end();
    if (!link) return;
    show_rows(IDLE, "");
    const int page = bb_launcher_add_page(menu, page_title);
    if (page < 0) return;
    g_menu = menu;
    g_link = *link;
    g_report = report;
    snprintf(g_version, sizeof(g_version), "%s", version);
    snprintf(g_nro, sizeof(g_nro), "%s", nro);
    bb_update_fresh_path(g_nro, g_fresh, sizeof(g_fresh));
    char value[16] = "";
    const int off = bb_config_get(config_path, "update_check", value, sizeof(value)) &&
                    (!strcasecmp(value, "off") || !strcmp(value, "0"));
    const BbLauncherRow act = {
        .key = "update_now",
        .label = action_label,
        .help = action_help,
        .count = 1,
        .values = {"-"},
        .shown = {action_shown},
        .activate = action,
    };
    const BbLauncherRow at_start = {
        .key = "update_check",
        .label = "Check at start",
        .help = "Looks for a new version when the launcher opens.",
        .count = 2,
        .values = {"off", "on"},
        .shown = {"Off", "On"},
        .index = !off,
        .fallback = 1,
    };
    const BbLauncherRow installed = {
        .key = "update_version",
        .label = "Version",
        .help = "The installed version.",
        .count = 1,
        .values = {"-"},
        .shown = {g_version},
        .read_only = 1,
    };
    bb_launcher_add_row(menu, page, &act);
    bb_launcher_add_row(menu, page, &at_start);
    bb_launcher_add_row(menu, page, &installed);
    if (!off) start_job(JOB_CHECK);
}

int bb_launcher_update_tick(BbLauncher *menu)
{
    if (!menu || menu != g_menu) return BB_LAUNCHER_RESULT_NONE;
    reap(0);
    if (g_pending && !g_thread_live) start_job(g_pending);
    char error[200];
    pthread_mutex_lock(&g_lock);
    int phase = g_phase;
    const int percent = g_percent;
    const unsigned serial = g_serial;
    snprintf(error, sizeof(error), "%s", g_error);
    pthread_mutex_unlock(&g_lock);
    if (serial == g_seen) return BB_LAUNCHER_RESULT_NONE;
    g_seen = serial;
    if (phase == READY) {
        reap(1);
        char backup[600];
        bb_update_backup_path(g_nro, g_info.version, backup, sizeof(backup));
        if (!g_link.replace(g_nro, g_fresh, backup, error, sizeof(error))) {
            g_report("Update: %s installed over %s\n", g_info.version, g_version);
            return BB_LAUNCHER_RESULT_RELAUNCH;
        }
        g_report("Update: %s not installed: %s\n", g_info.version, error);
        unlink(g_fresh);
        phase = FAILED;
        publish(FAILED, 0, error);
        g_seen = g_serial;
    }
    show_rows(phase, error);
    if (g_notice) show_notice(phase, percent, error);
    bb_launcher_redraw(menu);
    return BB_LAUNCHER_RESULT_NONE;
}

void bb_launcher_update_end(void)
{
    if (g_thread_live) {
        pthread_mutex_lock(&g_lock);
        g_cancel = 1;
        pthread_mutex_unlock(&g_lock);
        g_link.stop();
        reap(1);
    }
    if (g_menu && g_phase == READY) unlink(g_fresh);
    g_phase = IDLE;
    g_pending = JOB_NONE;
    g_cancel = g_notice = 0;
    g_seen = ++g_serial;
    g_menu = NULL;
}
