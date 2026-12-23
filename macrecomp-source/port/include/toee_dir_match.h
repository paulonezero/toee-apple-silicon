/* SPDX-License-Identifier: GPL-3.0-only. Part of the ToEE port, December 2026; adapted from MacRecomp, revision 9950957. */
/* dir_match for MacRecomp's win32_fs.c, included into the build-time copy (Makefile), where the
 * shipped version is renamed dir_match_scan. That one lists the whole folder for every path
 * component; the game's Python importer probes thousands of names at start, and the listings were
 * most of the loading time. On a volume that ignores case the file system does the match itself.
 * Any case the direct lookup cannot settle goes to the scan. Same contract: 1 and the real name
 * in out, 0 when absent, -1 when dir is not a readable folder. */
#include <sys/attr.h>
#include <sys/unistd.h>

static int dir_match(const char *dir, const char *name, char *out, size_t cap)
{
    struct attrlist want = {.bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_NAME};
    struct {
        uint32_t length;
        attrreference_t ref;
        char text[1024];
    } __attribute__((packed, aligned(4))) got;
    char full[FS_HOST_MAX];

    if (pathconf(dir, _PC_CASE_SENSITIVE) != 0 || access(dir, R_OK) != 0)
        return dir_match_scan(dir, name, out, cap);
    int n = snprintf(full, sizeof full, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sizeof full)
        return dir_match_scan(dir, name, out, cap);
    if (getattrlist(full, &want, &got, sizeof got, FSOPT_NOFOLLOW) == 0) {
        const char *real = (const char *)&got.ref + got.ref.attr_dataoffset;
        /* Not equal: "." and "..", or a match by Unicode rules the scan does not make. */
        if (strcasecmp(real, name) == 0) {
            snprintf(out, cap, "%s", real);
            return 1;
        }
    } else if (errno == ENOENT && is_dir(dir)) {
        return 0;
    }
    return dir_match_scan(dir, name, out, cap);
}
