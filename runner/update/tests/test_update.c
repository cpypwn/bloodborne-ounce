// Host test of the updater's file work: a small NRO updated from a patch made here, and everything
// that can be wrong with either.
#include "../bb_update.h"
#include "../../runtime/src/runtime_sha256.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

enum { OLD_WORDS = 280000, NEW_WORDS = 280300, INSERTED = 300, ID_NOTE = 270000 * 4 };
static uint32_t old_code[OLD_WORDS], new_code[NEW_WORDS];
static uint8_t packed[1 << 20];
static size_t packed_size;

typedef struct {
    uint8_t data[1 << 20];
    size_t size;
} Stream;
static Stream ops, changes, literal, raw;

static void put(Stream *s, const void *data, size_t size)
{
    assert(s->size + size <= sizeof(s->data));
    memcpy(s->data + s->size, data, size);
    s->size += size;
}

static void number(Stream *s, uint32_t v)
{
    do {
        const uint8_t b = (uint8_t)((v & 127) | (v > 127 ? 128 : 0));
        put(s, &b, 1);
        v >>= 7;
    } while (v);
}

static uint32_t zigzag(int32_t v) { return (uint32_t)v << 1 ^ (uint32_t)(v >> 31); }

static void save(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, size, f) == size && !fclose(f));
}

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    rewind(f);
    uint8_t *data = malloc(*size + 1);
    assert(fread(data, 1, *size, f) == *size);
    fclose(f);
    return data;
}

// Code, then the icon, NACP and RomFS as elf2nro lays them out.
static size_t make_nro(uint8_t *out, const uint32_t *code, uint32_t words, const char *icon, const char *nacp,
                       const char *romfs)
{
    size_t at = (size_t)words * 4;
    memcpy(out, code, at);
    uint8_t *header = out + at;
    memset(header, 0, 56);
    memcpy(header, "ASET", 4);
    const char *parts[] = {icon, nacp, romfs};
    uint64_t offset = 56;
    at += 56;
    for (int i = 0; i < 3; ++i) {
        const uint64_t place[2] = {strlen(parts[i]) ? offset : 0, strlen(parts[i])};
        memcpy(header + 8 + 16 * i, place, 16);
        memcpy(out + at, parts[i], place[1]);
        at += place[1], offset += place[1];
    }
    return at;
}

static void pack(const char *nacp, const char *romfs, const char *kept_romfs)
{
    struct {
        uint32_t old_size, new_size, id_count, id_at[4];
        char old_sha[64], new_sha[64];
        uint32_t nacp, romfs;
        char romfs_sha[64];
        uint32_t ops, changes, literal;
    } h = {OLD_WORDS * 4, NEW_WORDS * 4, 2, {0x40, ID_NOTE, 0, 0}, "", "", (uint32_t)strlen(nacp),
           (uint32_t)strlen(romfs), "", (uint32_t)ops.size, (uint32_t)changes.size, (uint32_t)literal.size};
    char digest[65];
    bb_sha256_hex(new_code, sizeof(new_code), digest);
    memcpy(h.new_sha, digest, 64);
    const char *result = romfs[0] ? romfs : kept_romfs;
    bb_sha256_hex(result, strlen(result), digest);
    memcpy(h.romfs_sha, digest, 64);
    raw.size = 0;
    put(&raw, &h, sizeof(h));
    put(&raw, nacp, strlen(nacp));
    put(&raw, romfs, strlen(romfs));
    put(&raw, ops.data, ops.size);
    put(&raw, changes.data, changes.size);
    put(&raw, literal.data, literal.size);
    uLongf size = sizeof(packed) - 12;
    assert(compress(packed + 12, &size, raw.data, raw.size) == Z_OK);
    memcpy(packed, "BBOUPDT1", 8);
    const uint32_t raw_size = (uint32_t)raw.size;
    memcpy(packed + 8, &raw_size, 4);
    packed_size = size + 12;
}

static int stop_at;
static uint64_t last_done;
static int progress(void *context, uint64_t done, uint64_t total)
{
    (void)context;
    assert(done >= last_done && done <= total);
    last_done = done;
    return stop_at && !--stop_at;
}

static int build(const char *nro, char *error)
{
    last_done = 0;
    return bb_update_build(nro, packed, packed_size, "fresh.nro", progress, NULL, error, 200);
}

int main(void)
{
    char digest[65], error[200];
    bb_sha256_hex("abc", 3, digest);
    assert(!strcmp(digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    // Any split gives the same digest, across every padding length.
    uint8_t bytes[200];
    for (size_t i = 0; i < sizeof(bytes); ++i) bytes[i] = (uint8_t)(i * 7);
    for (size_t n = 0; n <= sizeof(bytes); ++n) {
        BbSha256 s;
        char parts[65];
        bb_sha256_init(&s);
        bb_sha256_update(&s, bytes, n / 3);
        bb_sha256_update(&s, bytes + n / 3, n - n / 3);
        bb_sha256_final(&s, parts);
        bb_sha256_hex(bytes, n, digest);
        assert(!strcmp(parts, digest));
    }

    assert(bb_update_newer("0.2.1", "0.2.0") && bb_update_newer("0.10.0", "0.9.9") && bb_update_newer("1.0.0", "0.99.99"));
    assert(!bb_update_newer("0.2.0", "0.2.0") && !bb_update_newer("0.1.9", "0.2.0") && !bb_update_newer("0.2.1", "r188"));
    assert(!bb_update_newer("0.2", "0.1.0") && !bb_update_newer("0.2.1-x", "0.2.0") && !bb_update_newer("", ""));

    // The two builds: 300 words of new code go in at 1000, and calls further on move with it.
    for (uint32_t i = 0; i < OLD_WORDS; ++i) old_code[i] = i * 2654435761u;
    memset(old_code, 0, 0x80);
    memcpy((uint8_t *)old_code + 0x10, "NRO0", 4);
    old_code[0x18 / 4] = sizeof(old_code);
    for (uint32_t i = 0; i < NEW_WORDS; ++i)
        new_code[i] = i < 1000 ? old_code[i] : i < 1000 + INSERTED ? 0xabc00000u + i : old_code[i - INSERTED];
    memset(new_code + ID_NOTE / 4 + INSERTED, 0, 20); // the old build ID reads as zeros
    new_code[0x18 / 4] = sizeof(new_code);
    for (uint32_t i = 2000; i < NEW_WORDS; i += 500) new_code[i] -= 75;
    uint32_t gap = 0;
    for (uint32_t i = 0; i < NEW_WORDS; ++i) {
        if (i == 1000 || i == 0) {
            number(&ops, i ? INSERTED : 0);
            number(&ops, i ? NEW_WORDS - 1000 - INSERTED : 1000);
            number(&ops, i ? zigzag(-INSERTED) : 0);
        }
        if (i >= 1000 && i < 1000 + INSERTED) continue;
        const uint32_t from = i < 1000 ? old_code[i] : i * 4 >= ID_NOTE + INSERTED * 4 && i * 4 < ID_NOTE + INSERTED * 4 + 20
                                                      ? 0 : old_code[i - INSERTED];
        if (new_code[i] == from) {
            ++gap;
            continue;
        }
        number(&changes, gap);
        number(&changes, zigzag((int32_t)(new_code[i] - from)));
        gap = 0;
    }
    put(&literal, new_code + 1000, INSERTED * 4);
    char masked[65];
    bb_sha256_hex(old_code, sizeof(old_code), masked); // with the build ID still zero at 0x40
    uint32_t *zeroed = malloc(sizeof(old_code));
    memcpy(zeroed, old_code, sizeof(old_code));
    memset((uint8_t *)zeroed + ID_NOTE, 0, 20);
    bb_sha256_hex(zeroed, sizeof(old_code), masked);
    for (int i = 0; i < 20; ++i) ((uint8_t *)old_code)[0x40 + i] = ((uint8_t *)old_code)[ID_NOTE + i] = (uint8_t)(200 + i);

    static uint8_t old_nro[OLD_WORDS * 4 + 4096], want[NEW_WORDS * 4 + 4096];
    const size_t old_size = make_nro(old_nro, old_code, OLD_WORDS, "my own icon", "old nacp", "romfs");
    save("app.nro", old_nro, old_size);

    // update.txt.
    char text[2048];
    const int length = snprintf(text, sizeof(text),
        "version = 0.2.1\r\nnote = fix a thing (#3)\nnote = add another\nother = x\n"
        "patch = 0.1.9 4096 %s 64 other.bin 5 %s\npatch = 0.2.0 %u %s 64,%u update-1.bin 1234 %s\n"
        "patch = 0.2.0 %u %s 64 ../escape.bin 1234 %s\npatch = 0.2.0 %u %s 99999999 a.bin 1234 %s\npatch = nonsense\n",
        masked, masked, (unsigned)sizeof(old_code), masked, (unsigned)ID_NOTE, masked, (unsigned)sizeof(old_code), masked,
        masked, (unsigned)sizeof(old_code), masked, masked);
    static BbUpdateInfo info;
    assert(!bb_update_parse(text, (size_t)length, &info));
    assert(!strcmp(info.version, "0.2.1") && !strcmp(info.notes, "fix a thing (#3)\nadd another") && info.patch_count == 2);
    assert(info.patches[1].id_count == 2 && info.patches[1].size == 1234 && !strcmp(info.patches[1].file, "update-1.bin"));
    assert(bb_update_match("app.nro", &info, NULL, NULL, error, sizeof(error)) == 1);
    stop_at = 1;
    last_done = 0;
    assert(bb_update_match("app.nro", &info, progress, NULL, error, sizeof(error)) == BB_UPDATE_ERROR && !error[0]);
    assert(bb_update_match("missing.nro", &info, NULL, NULL, error, sizeof(error)) == BB_UPDATE_ERROR && error[0]);
    static BbUpdateInfo none;
    assert(bb_update_parse("<html>", 6, &none) && bb_update_parse("", 0, &none) && bb_update_parse("version = new\n", 14, &none));

    // The update, with and without a new RomFS, and for an app without an icon.
    size_t size;
    for (int i = 0; i < 3; ++i) {
        const char *icon = i == 2 ? "" : "my own icon";
        save("app.nro", old_nro, make_nro(old_nro, old_code, OLD_WORDS, icon, "old nacp", "romfs"));
        pack("the new nacp", i ? "" : "new romfs", "romfs");
        assert(!build("app.nro", error) && !error[0] && last_done);
        const size_t expected = make_nro(want, new_code, NEW_WORDS, icon, "the new nacp", i ? "romfs" : "new romfs");
        uint8_t *made = load("fresh.nro", &size);
        assert(made && size == expected && !memcmp(made, want, size));
        free(made);
        unlink("fresh.nro");
    }
    // Stopped anywhere: nothing is left, and no error is shown.
    save("app.nro", old_nro, make_nro(old_nro, old_code, OLD_WORDS, "my own icon", "old nacp", "romfs"));
    for (int at = 1; at < 12; at += 2) {
        stop_at = at;
        const int stopped = build("app.nro", error);
        if (stop_at) break; // more steps than the work has
        assert(stopped && !error[0] && access("fresh.nro", F_OK));
    }
    stop_at = 0;
    unlink("fresh.nro");
    // Another build of the app: refused, though it has the same size.
    old_nro[4000]++;
    save("other.nro", old_nro, old_size);
    old_nro[4000]--;
    assert(bb_update_match("other.nro", &info, NULL, NULL, error, sizeof(error)) == BB_UPDATE_NONE);
    assert(build("other.nro", error) && strstr(error, "not the build") && access("fresh.nro", F_OK));
    // A short or missing app.
    save("other.nro", old_nro, old_size - 6);
    assert(build("other.nro", error) && error[0] && access("fresh.nro", F_OK));
    assert(build("missing.nro", error) && error[0]);
    // Damage inside the unpacked data never reads out of bounds, and what still passes is the right
    // app: a flip in a part the console does not use, or in the NACP (the file's digest covers it).
    const size_t whole = make_nro(want, new_code, NEW_WORDS, "my own icon", "the new nacp", "romfs");
    const size_t nacp_at = sizeof(new_code) + 56 + strlen("my own icon");
    srand(1);
    static Stream good;
    good = raw;
    int refused = 0;
    for (int i = 0; i < 600; ++i) {
        raw = good;
        raw.data[(size_t)rand() % (i & 1 ? 240 : raw.size)] ^= (uint8_t)(1 + rand() % 255);
        uLongf packed_to = sizeof(packed) - 12;
        assert(compress(packed + 12, &packed_to, raw.data, raw.size) == Z_OK);
        packed_size = packed_to + 12;
        if (build("app.nro", error)) {
            assert(error[0] && access("fresh.nro", F_OK));
            ++refused;
            continue;
        }
        uint8_t *made = load("fresh.nro", &size);
        assert(size == whole && !memcmp(made, want, nacp_at) &&
               !memcmp(made + nacp_at + 12, want + nacp_at + 12, whole - nacp_at - 12));
        free(made);
        unlink("fresh.nro");
    }
    assert(refused > 400);
    pack("the new nacp", "", "romfs");
    packed_size /= 2;
    assert(build("app.nro", error) && strstr(error, "damaged"));
    pack("the new nacp", "", "romfs");
    assert(bb_update_build("app.nro", packed, packed_size, "no/such/folder.nro", NULL, NULL, error, sizeof(error)) && error[0]);

    // Into place, and back out when it can't be.
    char fresh[64], backup[64];
    bb_update_fresh_path("app.nro", fresh, sizeof(fresh));
    bb_update_backup_path("app.nro", "0.2.1", backup, sizeof(backup));
    assert(!strcmp(fresh, "app.nro.new") && !strcmp(backup, "app-before-0.2.1.nro"));
    save(fresh, "new", 3);
    save("app.nro", "old", 3);
    assert(!bb_update_replace("app.nro", fresh, backup, error, sizeof(error)));
    uint8_t *now = load("app.nro", &size), *before = load(backup, &size);
    assert(!memcmp(now, "new", 3) && !memcmp(before, "old", 3) && access(fresh, F_OK));
    free(now), free(before);
    assert(bb_update_replace("app.nro", fresh, "app-other.nro", error, sizeof(error)) && error[0]); // no new one
    now = load("app.nro", &size);
    assert(now && !memcmp(now, "new", 3) && access("app-other.nro", F_OK));
    free(now);
    // The old version goes once the one it was replaced by starts, not before.
    save(fresh, "half", 4);
    assert(bb_update_clean("app.nro", "0.2.0") == 1 && !access(backup, F_OK));
    assert(bb_update_clean("app.nro", "0.2.1") == 1 && access(backup, F_OK) && !access("app.nro", F_OK));
    assert(!bb_update_clean("app.nro", "0.2.1"));
    unlink("app.nro"), unlink("other.nro");
    free(zeroed);
    puts("ok");
    return 0;
}
