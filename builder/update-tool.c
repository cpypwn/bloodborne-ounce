// SPDX-License-Identifier: GPL-2.0-or-later
// builder/make-update.py's tool: finds how one build's code becomes another's (runner/update's
// patch format), and applies a patch as the console does.
//   update-tool diff OLD NEW GAME OUT   OLD, NEW: code images; GAME: where the recompiled game's
//                                       parts are, "NEW_OFFSET OLD_OFFSET SIZE" lines;
//                                       writes OUT.ops, OUT.changes and OUT.literal
//   update-tool apply NRO PATCH OUT
#include "../runner/update/bb_update.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WINDOW = 8, HASH_BITS = 25 };
static const int32_t NOWHERE = INT32_MIN;

static void die(const char *what, const char *name)
{
    fprintf(stderr, "update-tool: %s %s\n", what, name);
    exit(1);
}

static void *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) die("cannot open", path);
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    rewind(f);
    void *data = calloc(1, *size + 4);
    if (!data || fread(data, 1, *size, f) != *size) die("cannot read", path);
    fclose(f);
    return data;
}

// An AArch64 word without the address it may carry, so that code that only moved still matches.
static uint32_t shape(uint32_t w)
{
    if ((w & 0x7c000000) == 0x14000000) return w & 0xfc000000; // b, bl
    if ((w & 0x1f000000) == 0x10000000) return w & 0x9f00001f; // adr, adrp
    if ((w & 0x7f800000) == 0x11000000) return w & 0xffc003ff; // add, immediate
    if ((w & 0x3b000000) == 0x39000000) return w & 0xffc003ff; // ldr, str, unsigned offset
    return w;
}

static uint32_t hash(const uint32_t *p)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < WINDOW; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return (uint32_t)(h >> (64 - HASH_BITS));
}

static FILE *create(const char *prefix, const char *suffix)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s.%s", prefix, suffix);
    FILE *f = fopen(path, "wb");
    if (!f) die("cannot write", path);
    return f;
}

static void varint(FILE *f, uint32_t v)
{
    for (; v > 127; v >>= 7) fputc((int)(v & 127) | 128, f);
    fputc((int)v, f);
}

static uint32_t zigzag(uint32_t v)
{
    return v << 1 ^ (0u - (v >> 31));
}

static int diff(const char *old_path, const char *new_path, const char *game_path, const char *out)
{
    size_t old_size, new_size;
    const uint32_t *old = load(old_path, &old_size), *new = load(new_path, &new_size);
    if (old_size & 3 || new_size & 3) die("not whole words:", old_path);
    const uint32_t old_n = (uint32_t)(old_size / 4), new_n = (uint32_t)(new_size / 4);
    // Each new word's distance to the old one it comes from. The game's parts first: they are the
    // same objects in both builds, so they are only ever copied.
    int32_t *from = malloc((size_t)new_n * sizeof(*from));
    uint8_t *game = calloc(new_n, 1);
    for (uint32_t i = 0; i < new_n; ++i) from[i] = NOWHERE;
    FILE *f = fopen(game_path, "r");
    if (!f) die("cannot open", game_path);
    unsigned long to, at, size;
    while (fscanf(f, "%lu %lu %lu", &to, &at, &size) == 3) {
        if (!size) continue;
        if ((to ^ at) & 3 || to + size > new_size || at + size > old_size) die("a bad range in", game_path);
        for (unsigned long w = to / 4; w <= (to + size - 1) / 4; ++w)
            from[w] = (int32_t)((long)at - (long)to) / 4, game[w] = 1;
    }
    fclose(f);
    uint32_t *old_shape = malloc(old_size + 4), *new_shape = malloc(new_size + 4);
    uint32_t *table = malloc(sizeof(*table) << HASH_BITS);
    memset(table, 255, sizeof(*table) << HASH_BITS);
    for (uint32_t i = 0; i < old_n; ++i) old_shape[i] = shape(old[i]);
    for (uint32_t i = 0; i < new_n; ++i) new_shape[i] = shape(new[i]);
    for (uint32_t i = 0; i + WINDOW <= old_n; ++i) {
        int same = 1;
        for (int k = 1; k < WINDOW; ++k) same &= old_shape[i + (uint32_t)k] == old_shape[i];
        if (!same) table[hash(old_shape + i)] = i;
    }
    // Then the port's: the longest stretch that mostly agrees, at the last distance or where the
    // next words are found.
    int32_t distance = 0;
    for (uint32_t i = 0; i < new_n;) {
        if (from[i] != NOWHERE) {
            distance = from[i++];
            continue;
        }
        uint32_t best = 0;
        int32_t best_distance = 0;
        for (int k = 0; k < 2; ++k) {
            int64_t source = (int64_t)i + distance;
            if (k) {
                if (i + WINDOW > new_n) break;
                const uint32_t found = table[hash(new_shape + i)];
                if (found == UINT32_MAX) break;
                source = found;
            }
            int score = 0, top = 0;
            uint32_t length = 0;
            for (uint32_t n = 0; i + n < new_n && source + n >= 0 && source + n < old_n && from[i + n] == NOWHERE; ++n) {
                score += new_shape[i + n] == old_shape[source + n] ? 1 : -3;
                if (score > top) top = score, length = n + 1;
                if (score < top - 48) break;
            }
            if (top >= (k ? 6 : 12) && length > best) best = length, best_distance = (int32_t)(source - i);
        }
        if (!best) {
            ++i;
            continue;
        }
        distance = best_distance;
        for (uint32_t n = 0; n < best; ++n) from[i + n] = distance;
        i += best;
    }
    FILE *ops = create(out, "ops"), *changes = create(out, "changes"), *literal = create(out, "literal");
    uint32_t gap = 0, changed = 0, literals = 0, copies = 0;
    distance = 0;
    for (uint32_t i = 0; i < new_n;) {
        const uint32_t start = i;
        while (i < new_n && from[i] == NOWHERE) {
            if (game[i]) die("game code would be in the patch:", new_path);
            ++i;
        }
        const uint32_t fresh = i - start;
        fwrite(new + start, 4, fresh, literal);
        const uint32_t copied_at = i;
        const int32_t next = i < new_n ? from[i] : distance;
        for (; i < new_n && from[i] == next; ++i) {
            const uint32_t d = new[i] - old[(int64_t)i + next];
            if (d) {
                varint(changes, gap);
                varint(changes, zigzag(d));
                gap = 0, ++changed;
            } else {
                ++gap;
            }
        }
        varint(ops, fresh);
        varint(ops, i - copied_at);
        varint(ops, zigzag((uint32_t)next - (uint32_t)distance));
        distance = next;
        literals += fresh, ++copies;
    }
    if (fclose(ops) || fclose(changes) || fclose(literal)) die("cannot write", out);
    printf("%u new bytes, %u addresses moved, %u stretches\n", literals * 4, changed, copies);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 6 && !strcmp(argv[1], "diff")) return diff(argv[2], argv[3], argv[4], argv[5]);
    if (argc == 5 && !strcmp(argv[1], "apply")) {
        size_t size;
        void *patch = load(argv[3], &size);
        char error[256];
        if (!bb_update_build(argv[2], patch, size, argv[4], NULL, NULL, error, sizeof(error))) return 0;
        die(error, argv[2]);
    }
    die("usage: diff OLD NEW GAME OUT, or", "apply NRO PATCH OUT");
}
