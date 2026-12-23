/* SPDX-License-Identifier: GPL-3.0-only. Part of the ToEE port, December 2026; adapted from MacRecomp, revision 9950957. */
/* PE32 loader and module registry for the recompiled ToEE 2025. The image-mapping part is derived
 * from MacRecomp windows/runtime/src/pe_load.c (GPL-3.0), generalised to several images, any
 * section count, relocation to a chosen base and export lookup. Files are untrusted: every offset
 * and length is checked before use. */
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "recomp_types.h"
#include "guest_call.h"
#include "guest_mem.h"
#include "host_funcs.h"
#include "win32_thunk.h"
#include "toee_modules.h"

#define FAKE_MODULE_BASE 0x7F000000u
#define FAKE_MODULE_STEP 0x10000u

/* Guest DLLs: name, whether their code is lifted into this binary, and the base they are mapped
 * at (0 = the image's preferred base). tio.dll and zlib prefer 0x10000000, which the engine DLL
 * owns; they go where Windows put them in the reference snapshot, and were lifted at those bases. */
static const struct { const char *name; int lifted; uint32_t base; } g_guest_dlls[] = {
    {"temple.dll", 1, 0},      {"ToEE.dll", 1, 0},          {"ToEESteam.dll", 1, 0},
    {"tio.dll", 1, 0x03000000u}, {"zlib-1.2.1.dll", 1, 0x03020000u},
    {"pyToEE22.dll", 1, 0},    {"msvcr70.dll", 1, 0x1C000000u}, /* prefers 0x7C000000: inside the guest heap */
};

static toee_module_t g_mods[TOEE_MAX_MODULES];
static unsigned g_nmods;
static char g_game_dir[1024];
static int g_verbose = -1;

static int verbose(void)
{
    if (g_verbose < 0)
        g_verbose = getenv("RECOMP_STARTUP_VERBOSE") != NULL;
    return g_verbose;
}

void toee_modules_set_game_dir(const char *dir) { snprintf(g_game_dir, sizeof g_game_dir, "%s", dir); }
const char *toee_modules_game_dir(void) { return g_game_dir; }

static uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int span_ok(uint64_t off, uint64_t len, uint64_t size) { return off <= size && len <= size - off; }

static uint8_t *read_file(const char *path, uint64_t *size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || st.st_size <= 0) { fclose(f); return NULL; }
    uint8_t *buf = malloc((size_t)st.st_size);
    if (buf != NULL && fread(buf, 1, (size_t)st.st_size, f) != (size_t)st.st_size) { free(buf); buf = NULL; }
    fclose(f);
    *size = (uint64_t)st.st_size;
    return buf;
}

/* File name part of a Windows or host path. */
static const char *base_name(const char *path)
{
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    return b;
}

static size_t stem_len(const char *s)
{
    size_t n = strlen(s);
    return n >= 4 && (strcasecmp(s + n - 4, ".dll") == 0 || strcasecmp(s + n - 4, ".exe") == 0) ? n - 4 : n;
}

static int same_module_name(const char *a, const char *b)
{
    size_t na = stem_len(a), nb = stem_len(b);
    return na == nb && strncasecmp(a, b, na) == 0;
}

/* Case-insensitive lookup of a file in the game folder. */
static int find_game_file(const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s/%s", g_game_dir, name);
    return access(out, R_OK) == 0;
}

static int map_image(toee_module_t *m, const uint8_t *d, uint64_t size, uint32_t want_base)
{
    if (!span_ok(0, 0x40, size) || d[0] != 'M' || d[1] != 'Z')
        return -1;
    uint32_t pe = rd32(d + 0x3C);
    if (!span_ok(pe, 4 + 20 + 100, size) || memcmp(d + pe, "PE\0\0", 4) != 0)
        return -1;
    const uint8_t *coff = d + pe + 4;
    if (rd16(coff) != 0x014Cu)
        return -1;
    uint32_t nsections = rd16(coff + 2), opt_size = rd16(coff + 16);
    const uint8_t *opt = coff + 20;
    if (rd16(opt) != 0x010Bu)
        return -1;
    uint32_t entry_rva = rd32(opt + 16), pref = rd32(opt + 28), image_size = rd32(opt + 56);
    uint32_t headers = rd32(opt + 60), ndirs = rd32(opt + 92);
    uint32_t base = want_base != 0 ? want_base : pref;
    if (image_size == 0 || (uint64_t)base + image_size > 0xE0000000u || base < 0x10000u ||
        !span_ok(0, headers, size) || headers > image_size || ndirs < 6 ||
        opt_size < 96 + 8ull * ndirs || !span_ok((uint64_t)(opt - d), opt_size, size))
        return -1;
    uint64_t sect = (uint64_t)(opt - d) + opt_size;
    if (!span_ok(sect, 40ull * nsections, size))
        return -1;
    for (unsigned i = 0; i < g_nmods; i++)
        if (g_mods[i].is_guest && base < g_mods[i].end && g_mods[i].base < base + image_size) {
            fprintf(stderr, "toee_modules: %s at 0x%08X overlaps %s\n", m->name, base, g_mods[i].name);
            return -1;
        }
    uint64_t page = (uint64_t)getpagesize();
    uint64_t start = base & ~(page - 1), end = ((uint64_t)base + image_size + page - 1) & ~(page - 1);
    if (mprotect(guest_ptr((uint32_t)start), (size_t)(end - start), PROT_READ | PROT_WRITE) != 0) {
        fprintf(stderr, "toee_modules: mprotect %s: %s\n", m->name, strerror(errno));
        return -1;
    }
    memset(guest_ptr(base), 0, image_size);
    memcpy(guest_ptr(base), d, headers);
    m->code_lo = m->code_hi = 0;
    for (uint32_t i = 0; i < nsections; i++) {
        const uint8_t *s = d + sect + 40ull * i;
        uint32_t vsz = rd32(s + 8), va = rd32(s + 12), rsz = rd32(s + 16), raw = rd32(s + 20), flags = rd32(s + 36);
        uint32_t n = rsz < vsz ? rsz : vsz;
        if (!span_ok(va, vsz, image_size) || !span_ok(raw, n, size))
            return -1;
        memcpy(guest_ptr(base + va), d + raw, n);
        if (flags & 0x20000000u) {
            if (m->code_lo == 0 || base + va < m->code_lo) m->code_lo = base + va;
            if (base + va + vsz > m->code_hi) m->code_hi = base + va + vsz;
        }
    }
    const uint8_t *dirs = opt + 96;
    uint32_t reloc_rva = rd32(dirs + 8 * 5), reloc_size = rd32(dirs + 8 * 5 + 4);
    uint32_t delta = base - pref, fixups = 0;
    if (delta != 0) {
        if (reloc_size == 0 || !span_ok(reloc_rva, reloc_size, image_size)) {
            fprintf(stderr, "toee_modules: %s cannot be moved to 0x%08X: no relocations\n", m->name, base);
            return -1;
        }
        for (uint32_t o = 0; o + 8 <= reloc_size;) {
            const uint8_t *blk = guest_ptr(base + reloc_rva + o);
            uint32_t page_rva = rd32(blk), bsize = rd32(blk + 4);
            if (bsize < 8 || o + bsize > reloc_size)
                break;
            for (uint32_t k = 0; k < (bsize - 8) / 2; k++) {
                uint16_t e = rd16(blk + 8 + 2 * k);
                if ((e >> 12) != 3)
                    continue;
                uint32_t rva = page_rva + (e & 0xFFFu);
                if (!span_ok(rva, 4, image_size))
                    continue;
                MEM32(base + rva) = MEM32(base + rva) + delta;
                fixups++;
            }
            o += bsize;
        }
        MEM32(base + pe + 4 + 20 + 28) = base; /* ImageBase in the mapped header */
    }
    m->base = base;
    m->end = base + image_size;
    m->entry_va = entry_rva != 0 ? base + entry_rva : 0;
    m->export_rva = rd32(dirs);
    m->export_size = rd32(dirs + 4);
    m->import_rva = rd32(dirs + 8);
    m->import_size = rd32(dirs + 12);
    m->is_guest = 1;
    fprintf(stderr, "toee_modules: %-16s 0x%08X-0x%08X entry 0x%08X code 0x%08X-0x%08X%s", m->name, m->base,
            m->end, m->entry_va, m->code_lo, m->code_hi, m->lifted ? "" : " (not lifted)");
    if (delta != 0)
        fprintf(stderr, " moved from 0x%08X, %u fixups", pref, fixups);
    fprintf(stderr, "\n");
    return 0;
}

static toee_module_t *new_module(const char *name)
{
    if (g_nmods == TOEE_MAX_MODULES) {
        fprintf(stderr, "toee_modules: module table full\n");
        return NULL;
    }
    toee_module_t *m = &g_mods[g_nmods];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", name);
    return m;
}

toee_module_t *toee_module_index(unsigned i) { return i < g_nmods ? &g_mods[i] : NULL; }
toee_module_t *toee_module_exe(void) { return g_nmods > 0 ? &g_mods[0] : NULL; }

toee_module_t *toee_module_load_exe(const char *host_path)
{
    uint64_t size;
    uint8_t *d = read_file(host_path, &size);
    if (d == NULL) {
        fprintf(stderr, "toee_modules: cannot read %s\n", host_path);
        return NULL;
    }
    toee_module_t *m = new_module(base_name(host_path));
    if (m == NULL) { free(d); return NULL; }
    snprintf(m->host_path, sizeof m->host_path, "%s", host_path);
    m->lifted = 1;
    int rc = map_image(m, d, size, 0);
    free(d);
    if (rc != 0) {
        fprintf(stderr, "toee_modules: %s is not a usable PE32 image\n", host_path);
        return NULL;
    }
    m->attached = 1;
    g_nmods++;
    return m;
}

toee_module_t *toee_module_find(const char *name)
{
    const char *b = base_name(name);
    for (unsigned i = 0; i < g_nmods; i++)
        if (same_module_name(g_mods[i].name, b))
            return &g_mods[i];
    return NULL;
}

toee_module_t *toee_module_by_handle(uint32_t handle)
{
    for (unsigned i = 0; i < g_nmods; i++)
        if (toee_module_handle(&g_mods[i]) == handle)
            return &g_mods[i];
    return NULL;
}

toee_module_t *toee_module_at(uint32_t va)
{
    for (unsigned i = 0; i < g_nmods; i++)
        if (g_mods[i].is_guest && va >= g_mods[i].base && va < g_mods[i].end)
            return &g_mods[i];
    return NULL;
}

uint32_t toee_module_handle(const toee_module_t *m) { return m->is_guest ? m->base : m->fake_handle; }

/* NUL-terminated string at va inside m, or NULL. */
static const char *image_str(const toee_module_t *m, uint32_t va)
{
    if (va < m->base || va >= m->end)
        return NULL;
    uint32_t room = m->end - va;
    if (room > 256)
        room = 256;
    const char *s = guest_ptr(va);
    return memchr(s, 0, room) != NULL ? s : NULL;
}

uint32_t toee_module_proc(toee_module_t *m, const char *name, uint16_t ordinal, int by_ordinal)
{
    if (!m->is_guest) {
        /* Host DLL: a slice entry or the generated stub. win32_resolve_import reports names that
         * are not in the inventory. */
        return win32_resolve_import(m->name, name, ordinal, by_ordinal);
    }
    if (m->export_rva == 0 || m->export_size < 40 || m->export_rva + m->export_size > m->end - m->base)
        return 0;
    uint32_t ed = m->base + m->export_rva;
    uint32_t ord_base = MEM32(ed + 16), nfuncs = MEM32(ed + 20), nnames = MEM32(ed + 24);
    uint32_t funcs = m->base + MEM32(ed + 28), names = m->base + MEM32(ed + 32), ords = m->base + MEM32(ed + 36);
    if (funcs + 4ull * nfuncs > m->end || names + 4ull * nnames > m->end || ords + 2ull * nnames > m->end)
        return 0;
    uint32_t index = 0xFFFFFFFFu;
    if (by_ordinal) {
        index = (uint32_t)ordinal - ord_base;
    } else {
        for (uint32_t i = 0; i < nnames; i++) {
            const char *n = image_str(m, m->base + MEM32(names + 4 * i));
            if (n != NULL && strcmp(n, name) == 0) {
                index = MEM16(ords + 2 * i);
                break;
            }
        }
    }
    if (index >= nfuncs)
        return 0;
    uint32_t rva = MEM32(funcs + 4 * index);
    if (rva == 0)
        return 0;
    if (rva >= m->export_rva && rva < m->export_rva + m->export_size) {
        fprintf(stderr, "toee_modules: %s!%s is a forwarder, not supported\n", m->name, by_ordinal ? "#" : name);
        return 0;
    }
    return m->base + rva;
}

uint32_t toee_module_bind(toee_module_t *m)
{
    uint32_t unbound = 0;
    if (!m->is_guest || m->import_rva == 0 || m->import_size == 0)
        return 0;
    uint32_t image_size = m->end - m->base;
    for (uint32_t off = 0; off + 20 <= m->import_size; off += 20) {
        uint32_t desc = m->base + m->import_rva + off;
        uint32_t ilt = MEM32(desc), name_rva = MEM32(desc + 12), iat = MEM32(desc + 16);
        if (name_rva == 0 && iat == 0)
            break;
        const char *dll = image_str(m, m->base + name_rva);
        if (dll == NULL)
            break;
        if (ilt == 0)
            ilt = iat;
        toee_module_t *dep = toee_module_load(dll, 0);
        /* toee_module_load may have appended to g_mods; m stays valid (fixed array). */
        for (uint32_t k = 0;; k++) {
            if (!span_ok(ilt + 4ull * k, 4, image_size) || !span_ok(iat + 4ull * k, 4, image_size))
                break;
            uint32_t entry = MEM32(m->base + ilt + 4 * k);
            if (entry == 0)
                break;
            const char *name = "";
            uint16_t ordinal;
            int by_ordinal = (entry & 0x80000000u) != 0;
            if (by_ordinal) {
                ordinal = (uint16_t)(entry & 0xFFFFu);
            } else {
                name = image_str(m, m->base + entry + 2);
                if (name == NULL)
                    break;
                ordinal = MEM16(m->base + entry);
            }
            uint32_t value = 0;
            if (dep != NULL && dep->is_guest)
                value = toee_module_proc(dep, name, ordinal, by_ordinal);
            else
                value = win32_resolve_import(dll, name, ordinal, by_ordinal);
            MEM32(m->base + iat + 4 * k) = value;
            if (value == 0) {
                unbound++;
                fprintf(stderr, "toee_modules: %s: unbound import %s!%s#%u\n", m->name, dll, name, ordinal);
            }
        }
    }
    return unbound;
}

toee_module_t *toee_module_load(const char *name, int run_entry)
{
    const char *b = base_name(name);
    toee_module_t *m = toee_module_find(b);
    if (m == NULL) {
        char file[80];
        snprintf(file, sizeof file, "%.*s.dll", (int)stem_len(b), b);
        int known = -1;
        for (unsigned i = 0; i < sizeof g_guest_dlls / sizeof g_guest_dlls[0]; i++)
            if (same_module_name(g_guest_dlls[i].name, file))
                known = (int)i;
        char path[1100];
        if (known >= 0 && find_game_file(g_guest_dlls[known].name, path, sizeof path)) {
            uint64_t size;
            uint8_t *d = read_file(path, &size);
            m = d != NULL ? new_module(g_guest_dlls[known].name) : NULL;
            if (m == NULL) { free(d); return NULL; }
            snprintf(m->host_path, sizeof m->host_path, "%s", path);
            m->lifted = g_guest_dlls[known].lifted;
            int rc = map_image(m, d, size, g_guest_dlls[known].base);
            free(d);
            if (rc != 0) {
                fprintf(stderr, "toee_modules: %s could not be mapped\n", path);
                return NULL;
            }
            g_nmods++;
            toee_module_bind(m);
        } else {
            /* A host DLL: a handle that GetProcAddress can resolve against the inventory. */
            m = new_module(file);
            if (m == NULL)
                return NULL;
            m->fake_handle = FAKE_MODULE_BASE + FAKE_MODULE_STEP * g_nmods;
            m->attached = 1;
            g_nmods++;
            if (verbose())
                fprintf(stderr, "toee_modules: host DLL %s handle 0x%08X\n", m->name, m->fake_handle);
        }
    }
    if (run_entry)
        toee_module_attach_all();
    return m;
}

void toee_module_attach_all(void)
{
    /* Dependencies were appended after their importer, so attach from the end. */
    for (int i = (int)g_nmods - 1; i >= 0; i--) {
        toee_module_t *m = &g_mods[i];
        if (!m->is_guest || m->attached)
            continue;
        m->attached = 1;
        if (m->entry_va == 0 || !m->lifted)
            continue;
        uint32_t args[3] = {m->base, 1u /* DLL_PROCESS_ATTACH */, 0};
        fprintf(stderr, "toee_modules: DllMain %s (0x%08X)\n", m->name, m->entry_va);
        uint32_t ok = guest_call_cdecl(m->entry_va, 3, args);
        if (ok == 0)
            fprintf(stderr, "toee_modules: DllMain of %s returned FALSE\n", m->name);
    }
}
