// SPDX-License-Identifier: GPL-2.0-or-later
// The updater's file work (bb_update.h).
//
// A patch file: "BBOUPDT1", the size of what follows unpacked (u32), then zlib data: the header
// below, the new NACP, the new RomFS (or none: the installed one is kept), and three streams.
//   ops      varints, until the new code is complete: words taken from `literal`, words copied from
//            the old code, and (zigzag) how much the distance between the two places changed
//   changes  varints: copied words left as they are, then (zigzag) what is added to the next one
//   literal  the port's new code, as it is
#include "bb_update.h"

#include "../runtime/src/runtime_sha256.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

enum { CHUNK = 1024 * 1024, NRO_HEADER = 0x80, ASSET_HEADER = 56 };

typedef struct {
    uint32_t old_size, new_size; // the NROs' code, up to their icon, NACP and RomFS
    uint32_t id_count, id_at[BB_UPDATE_IDS];
    char old_sha256[64], new_sha256[64];
    uint32_t nacp_size, romfs_size;
    char romfs_sha256[64];
    uint32_t ops_size, changes_size, literal_size;
} Header;

static int fail(char *error, size_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(error, size, format, args);
    va_end(args);
    return -1;
}

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void write32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

// ---- update.txt ------------------------------------------------------------------------------------

static int parse_version(const char *text, unsigned out[3])
{
    int used = 0;
    return isdigit((unsigned char)text[0]) &&
           sscanf(text, "%5u.%5u.%5u%n", &out[0], &out[1], &out[2], &used) == 3 && !text[used];
}

int bb_update_newer(const char *version, const char *than)
{
    unsigned a[3], b[3];
    if (!parse_version(version, a) || !parse_version(than, b)) return 0;
    for (int i = 0; i < 3; ++i)
        if (a[i] != b[i]) return a[i] > b[i];
    return 0;
}

static int hex64(const char *s)
{
    return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}

// A name in the release: no folders.
static int plain_name(const char *s)
{
    return s[0] != '.' && s[0] && !s[strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")];
}

static int parse_patch(const char *value, BbUpdatePatch *p)
{
    char ids[64];
    unsigned version[3];
    memset(p, 0, sizeof(*p));
    if (sscanf(value, "%15s %u %64s %63s %95s %u %64s", p->from, &p->code_size, p->code_sha256, ids, p->file,
               &p->size, p->sha256) != 7)
        return -1;
    for (char *at = ids; *at;) {
        char *end;
        const unsigned long offset = strtoul(at, &end, 10);
        if (end == at || p->id_count == BB_UPDATE_IDS || (*end && *end != ',') || p->code_size < BB_UPDATE_ID_SIZE ||
            offset > p->code_size - BB_UPDATE_ID_SIZE)
            return -1;
        p->id_at[p->id_count++] = (uint32_t)offset;
        at = *end ? end + 1 : end;
    }
    return parse_version(p->from, version) && hex64(p->code_sha256) && hex64(p->sha256) && plain_name(p->file) &&
                   p->size && p->size <= BB_UPDATE_PATCH_LIMIT
               ? 0
               : -1;
}

int bb_update_parse(const char *text, size_t size, BbUpdateInfo *out)
{
    memset(out, 0, sizeof(*out));
    unsigned version[3];
    for (size_t at = 0; at < size;) {
        const char *start = text + at;
        const char *newline = memchr(start, '\n', size - at);
        const size_t length = newline ? (size_t)(newline - start) : size - at;
        at += length + 1;
        char line[512];
        snprintf(line, sizeof(line), "%.*s", (int)(length < sizeof(line) ? length : sizeof(line) - 1), start);
        char *equals = strstr(line, " = ");
        if (!equals) continue;
        *equals = 0;
        char *value = equals + 3;
        value[strcspn(value, "\r")] = 0;
        if (!strcmp(line, "version")) {
            snprintf(out->version, sizeof(out->version), "%s", value);
        } else if (!strcmp(line, "note")) {
            const size_t used = strlen(out->notes);
            if (used + strlen(value) + 2 <= sizeof(out->notes))
                snprintf(out->notes + used, sizeof(out->notes) - used, "%s%s", used ? "\n" : "", value);
        } else if (!strcmp(line, "patch") && out->patch_count < BB_UPDATE_PATCHES) {
            if (!parse_patch(value, &out->patches[out->patch_count])) ++out->patch_count;
        }
    }
    return parse_version(out->version, version) ? 0 : -1;
}

// ---- files -----------------------------------------------------------------------------------------

static int read_all(int fd, void *data, size_t size)
{
    uint8_t *p = data;
    while (size) {
        const ssize_t n = read(fd, p, size);
        if (n <= 0) return -1;
        p += n, size -= (size_t)n;
    }
    return 0;
}

static int write_all(int fd, const void *data, size_t size)
{
    const uint8_t *p = data;
    while (size) {
        const ssize_t n = write(fd, p, size);
        if (n <= 0) return -1;
        p += n, size -= (size_t)n;
    }
    return 0;
}

// `size` bytes of the old code at `at`, its build ID zeroed.
static int read_code(int fd, uint32_t *position, uint32_t at, uint8_t *out, uint32_t size, const uint32_t *id_at,
                     int id_count)
{
    if (*position != at && lseek(fd, (off_t)at, SEEK_SET) != (off_t)at) return -1;
    if (read_all(fd, out, size)) return -1;
    *position = at + size;
    for (int i = 0; i < id_count; ++i)
        for (uint32_t b = id_at[i]; b < id_at[i] + BB_UPDATE_ID_SIZE; ++b)
            if (b >= at && b < at + size) out[b - at] = 0;
    return 0;
}

// An NRO's code size, or 0.
static uint32_t code_size(int fd)
{
    uint8_t header[NRO_HEADER];
    if (lseek(fd, 0, SEEK_SET) != 0 || read_all(fd, header, sizeof(header)) || memcmp(header + 0x10, "NRO0", 4)) return 0;
    return read32(header + 0x18);
}

int bb_update_match(const char *nro, const BbUpdateInfo *info, BbUpdateProgress progress, void *context,
                    char *error, size_t error_size)
{
    int result = BB_UPDATE_NONE;
    error[0] = 0;
    const int fd = open(nro, O_RDONLY);
    if (fd < 0) {
        fail(error, error_size, "the installed app can't be opened (%s)", strerror(errno));
        return BB_UPDATE_ERROR;
    }
    const uint32_t size = code_size(fd);
    uint8_t *chunk = malloc(CHUNK);
    if (!chunk) {
        fail(error, error_size, "out of memory");
        result = BB_UPDATE_ERROR;
    }
    for (int i = 0; result == BB_UPDATE_NONE && i < info->patch_count; ++i) {
        const BbUpdatePatch *p = &info->patches[i];
        if (p->code_size != size) continue;
        BbSha256 sha;
        bb_sha256_init(&sha);
        uint32_t position = NRO_HEADER;
        for (uint32_t at = 0; at < size;) {
            const uint32_t n = size - at < CHUNK ? size - at : CHUNK;
            if (read_code(fd, &position, at, chunk, n, p->id_at, p->id_count)) {
                fail(error, error_size, "the installed app can't be read");
                result = BB_UPDATE_ERROR;
                break;
            }
            bb_sha256_update(&sha, chunk, n);
            at += n;
            if (progress && progress(context, at, size)) {
                result = BB_UPDATE_ERROR;
                break;
            }
        }
        char digest[65];
        bb_sha256_final(&sha, digest);
        if (result == BB_UPDATE_NONE && !strcmp(digest, p->code_sha256)) result = i;
    }
    free(chunk);
    close(fd);
    return result;
}

// ---- the new NRO -----------------------------------------------------------------------------------

typedef struct {
    const uint8_t *p, *end;
    int bad;
} Stream;

static uint32_t varint(Stream *s)
{
    uint32_t v = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        if (s->p == s->end) break;
        const uint8_t b = *s->p++;
        v |= (uint32_t)(b & 127) << shift;
        if (!(b & 128)) return v;
    }
    s->bad = 1;
    return 0;
}

static uint32_t unzigzag(uint32_t v)
{
    return v >> 1 ^ (0u - (v & 1));
}

typedef struct {
    int in, out;
    uint32_t position; // where `in` is
    const Header *header;
    BbSha256 file, code;
    int code_done;
    uint8_t *chunk;
    BbUpdateProgress progress;
    void *context;
    uint64_t done, total;
    int stopped;
} Build;

static int emit(Build *b, const void *data, size_t size)
{
    if (write_all(b->out, data, size)) return -1;
    bb_sha256_update(&b->file, data, size);
    if (!b->code_done) bb_sha256_update(&b->code, data, size);
    b->done += size;
    if (b->progress && b->progress(b->context, b->done, b->total)) {
        b->stopped = 1;
        return -1;
    }
    return 0;
}

// The new code: 0, 1 when the patch is malformed, -1 when a file failed or it was stopped.
static int build_code(Build *b, Stream ops, Stream changes, Stream literal)
{
    const uint32_t old_words = b->header->old_size / 4, new_words = b->header->new_size / 4;
    uint32_t at = 0, shift = 0, gap = changes.p == changes.end ? UINT32_MAX : varint(&changes);
    while (at < new_words) {
        uint32_t fresh = varint(&ops), copied = varint(&ops);
        shift += unzigzag(varint(&ops));
        if (ops.bad || (!fresh && !copied) || fresh > new_words - at || copied > new_words - at - fresh ||
            (size_t)(literal.end - literal.p) / 4 < fresh)
            return 1;
        while (fresh) {
            const uint32_t n = fresh < CHUNK / 4 ? fresh : CHUNK / 4;
            if (emit(b, literal.p, (size_t)n * 4)) return -1;
            literal.p += (size_t)n * 4;
            fresh -= n, at += n;
        }
        uint32_t from = at + shift; // wraps for a negative distance
        if (copied && (from >= old_words || copied > old_words - from)) return 1;
        while (copied) {
            const uint32_t n = copied < CHUNK / 4 ? copied : CHUNK / 4;
            if (read_code(b->in, &b->position, from * 4, b->chunk, n * 4, b->header->id_at, (int)b->header->id_count))
                return -1;
            uint32_t word = 0;
            while (!changes.bad && gap < n - word) {
                word += gap;
                write32(b->chunk + word * 4, read32(b->chunk + word * 4) + unzigzag(varint(&changes)));
                ++word;
                gap = changes.p == changes.end ? UINT32_MAX : varint(&changes);
            }
            if (changes.bad) return 1;
            if (gap != UINT32_MAX) gap -= n - word;
            if (emit(b, b->chunk, (size_t)n * 4)) return -1;
            copied -= n, from += n, at += n;
        }
    }
    return ops.p != ops.end || literal.p != literal.end || changes.p != changes.end;
}

static int copy_part(Build *b, uint64_t at, uint64_t size, BbSha256 *sha)
{
    if (lseek(b->in, (off_t)at, SEEK_SET) != (off_t)at) return -1;
    while (size) {
        const size_t n = size < CHUNK ? (size_t)size : CHUNK;
        if (read_all(b->in, b->chunk, n)) return -1;
        if (sha) bb_sha256_update(sha, b->chunk, n);
        if (emit(b, b->chunk, n)) return -1;
        size -= n;
    }
    return 0;
}

// The patch file unpacked (freed by the caller) and its header, or NULL.
static uint8_t *unpack(const uint8_t *patch, size_t size, Header *h, size_t *body)
{
    if (size < 12 || memcmp(patch, "BBOUPDT1", 8)) return NULL;
    const uint32_t raw_size = read32(patch + 8);
    if (raw_size < sizeof(Header) || raw_size > 4u * BB_UPDATE_PATCH_LIMIT) return NULL;
    uint8_t *raw = malloc(raw_size);
    uLongf got = raw_size;
    if (!raw || uncompress(raw, &got, patch + 12, (uLong)(size - 12)) != Z_OK || got != raw_size) {
        free(raw);
        return NULL;
    }
    memcpy(h, raw, sizeof(*h)); // little-endian, as this is
    uint64_t left = raw_size - sizeof(*h);
    const uint32_t parts[] = {h->nacp_size, h->romfs_size, h->ops_size, h->changes_size, h->literal_size};
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        if (parts[i] > left) left = UINT64_MAX;
        else left -= parts[i];
    }
    int good = left == 0 && !(h->old_size & 3) && !(h->new_size & 3) && h->old_size > NRO_HEADER &&
               h->new_size > NRO_HEADER && h->id_count <= BB_UPDATE_IDS;
    for (uint32_t i = 0; good && i < h->id_count; ++i) good = h->id_at[i] <= h->old_size - BB_UPDATE_ID_SIZE;
    if (!good) {
        free(raw);
        return NULL;
    }
    *body = sizeof(*h);
    return raw;
}

int bb_update_build(const char *nro, const void *patch, size_t patch_size, const char *out,
                    BbUpdateProgress progress, void *context, char *error, size_t error_size)
{
    static const char unreadable[] = "the installed app can't be read";
    static const char unwritable[] = "the SD card can't be written (is it full?)";
    static const char damaged[] = "the download is damaged";
    error[0] = 0;
    Header h;
    size_t body = 0;
    uint8_t *raw = unpack(patch, patch_size, &h, &body);
    if (!raw) return fail(error, error_size, "%s", damaged);
    Build b = {.in = open(nro, O_RDONLY), .out = -1, .header = &h, .chunk = malloc(CHUNK), .progress = progress,
               .context = context, .position = NRO_HEADER};
    int result = -1;
    uint8_t assets[ASSET_HEADER];
    struct stat st;
    if (!b.chunk) {
        fail(error, error_size, "out of memory");
        goto done;
    }
    if (b.in < 0 || code_size(b.in) != h.old_size || fstat(b.in, &st) ||
        lseek(b.in, (off_t)h.old_size, SEEK_SET) != (off_t)h.old_size || read_all(b.in, assets, sizeof(assets)) ||
        memcmp(assets, "ASET", 4)) {
        fail(error, error_size, "%s", unreadable);
        goto done;
    }
    b.position = h.old_size + sizeof(assets);
    // The asset header: u64 offset and size of the icon, the NACP and the RomFS.
    uint64_t old_at[3], old_size[3];
    for (int i = 0; i < 3; ++i) {
        old_at[i] = read32(assets + 8 + 16 * i) | (uint64_t)read32(assets + 12 + 16 * i) << 32;
        old_size[i] = read32(assets + 16 + 16 * i) | (uint64_t)read32(assets + 20 + 16 * i) << 32;
        if (old_size[i] > (uint64_t)st.st_size || old_at[i] > (uint64_t)st.st_size - old_size[i] ||
            old_at[i] + old_size[i] + h.old_size > (uint64_t)st.st_size) {
            fail(error, error_size, "%s", unreadable);
            goto done;
        }
    }
    const uint64_t new_size[3] = {old_size[0], h.nacp_size, h.romfs_size ? h.romfs_size : old_size[2]};
    const uint64_t file_size = (uint64_t)h.new_size + ASSET_HEADER + new_size[0] + new_size[1] + new_size[2];
    b.total = 2 * file_size; // written, then read back

    b.out = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (b.out < 0) {
        fail(error, error_size, "%s", unwritable);
        goto done;
    }
    bb_sha256_init(&b.file);
    bb_sha256_init(&b.code);
    const uint8_t *nacp = raw + body, *romfs = nacp + h.nacp_size, *ops = romfs + h.romfs_size;
    const uint8_t *changes = ops + h.ops_size, *literal = changes + h.changes_size;
    const int made = build_code(&b, (Stream){ops, changes, 0}, (Stream){changes, literal, 0},
                                (Stream){literal, literal + h.literal_size, 0});
    if (made) {
        if (!b.stopped) fail(error, error_size, "%s", made > 0 ? damaged : unwritable);
        goto done;
    }
    b.code_done = 1;
    char digest[65];
    bb_sha256_final(&b.code, digest);
    if (memcmp(digest, h.new_sha256, 64)) {
        fail(error, error_size, "this copy of the app is not the build the update is for");
        goto done;
    }
    memset(assets, 0, sizeof(assets));
    memcpy(assets, "ASET", 4);
    uint64_t at = ASSET_HEADER;
    for (int i = 0; i < 3; ++i) {
        write32(assets + 8 + 16 * i, new_size[i] ? (uint32_t)at : 0);
        write32(assets + 16 + 16 * i, (uint32_t)new_size[i]);
        at += new_size[i];
    }
    BbSha256 kept;
    bb_sha256_init(&kept);
    if (emit(&b, assets, sizeof(assets)) || copy_part(&b, h.old_size + old_at[0], old_size[0], NULL) ||
        emit(&b, nacp, h.nacp_size) ||
        (h.romfs_size ? emit(&b, romfs, h.romfs_size)
                      : copy_part(&b, h.old_size + old_at[2], old_size[2], &kept)) ||
        fsync(b.out)) {
        if (!b.stopped) fail(error, error_size, "%s", unwritable);
        goto done;
    }
    if (h.romfs_size) bb_sha256_update(&kept, romfs, h.romfs_size);
    bb_sha256_final(&kept, digest);
    if (memcmp(digest, h.romfs_sha256, 64)) {
        fail(error, error_size, "this copy of the app is not the build the update is for");
        goto done;
    }
    const int closed = close(b.out);
    b.out = open(out, O_RDONLY);
    char written[65];
    bb_sha256_final(&b.file, written);
    BbSha256 again;
    bb_sha256_init(&again);
    int good = !closed && b.out >= 0 && !fstat(b.out, &st) && (uint64_t)st.st_size == file_size;
    for (uint64_t left = file_size; good && left;) {
        const size_t n = left < CHUNK ? (size_t)left : CHUNK;
        good = !read_all(b.out, b.chunk, n);
        if (!good) break;
        bb_sha256_update(&again, b.chunk, n);
        left -= n;
        b.done += n;
        if (progress && progress(context, b.done, b.total)) {
            b.stopped = 1;
            goto done;
        }
    }
    bb_sha256_final(&again, digest);
    if (!good || strcmp(digest, written)) {
        fail(error, error_size, "%s", unwritable);
        goto done;
    }
    result = 0;
done:
    if (b.in >= 0) close(b.in);
    if (b.out >= 0) close(b.out);
    if (result) unlink(out);
    free(b.chunk);
    free(raw);
    return result;
}

// ---- in place of the old one -----------------------------------------------------------------------

void bb_update_fresh_path(const char *nro, char *out, size_t size)
{
    snprintf(out, size, "%s.new", nro);
}

void bb_update_backup_path(const char *nro, const char *version, char *out, size_t size)
{
    size_t stem = strlen(nro);
    if (stem > 4 && !strcmp(nro + stem - 4, ".nro")) stem -= 4;
    snprintf(out, size, "%.*s-before-%s.nro", (int)stem, nro, version);
}

int bb_update_replace(const char *nro, const char *fresh, const char *backup, char *error, size_t error_size)
{
    unlink(backup); // the SD card's rename does not replace a file
    if (rename(nro, backup)) return fail(error, error_size, "the old version can't be moved (%s)", strerror(errno));
    if (!rename(fresh, nro)) return 0;
    fail(error, error_size, "the new version can't be put in place (%s)", strerror(errno));
    rename(backup, nro);
    return -1;
}

int bb_update_clean(const char *nro, const char *version)
{
    char path[1024];
    bb_update_fresh_path(nro, path, sizeof(path));
    int removed = !unlink(path);
    bb_update_backup_path(nro, version, path, sizeof(path));
    return removed + !unlink(path);
}
