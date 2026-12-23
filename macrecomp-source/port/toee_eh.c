/* SPDX-License-Identifier: GPL-3.0-only. Part of the ToEE port, December 2026; adapted from MacRecomp, revision 9950957. */
/* MSVC x86 C++ exception dispatch for lifted code (FuncInfo magic 0x19930520-0x19930522).
 * Derived from an earlier port's dispatcher, itself built on MacRecomp's win32_core.c.
 *
 * Each C++ frame links an EH record into fs:[0]:
 *   [ebp-0xC] next, [ebp-8] handler thunk (..., mov eax, FuncInfo; jmp __CxxFrameHandler3),
 *   [ebp-4] current state.
 * The first frame with a matching catch wins: inner frames run their unwind funclets, the
 * catching frame unwinds to its try block, the catch funclet runs and returns the continuation
 * address, the lifted function at the continuation runs to the catching function's return, and
 * g_force_return then makes every native frame from the thrower up to and including the catching
 * function return at once (see RECOMP_CALL_RAW in recomp_types.h).
 * Not handled: rethrow (`throw;`), exceptions thrown while another is being handled, exceptions
 * crossing a host callback, destruction of the thrown object, SEH __finally blocks of frames that
 * are skipped. */
#include <dlfcn.h>
#include <execinfo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "guest_call.h"
#include "guest_mem.h"
#include "toee_modules.h"

extern recomp_func_t recomp_lookup(uint32_t);
unsigned long toee_eh_caught; /* throws dispatched to a catch */

static int verbose(void) { return getenv("TOEE_EH_VERBOSE") != NULL; }

static int magic_ok(uint32_t m) { return m >= 0x19930520u && m <= 0x19930522u; }

/* FuncInfo behind an EH handler thunk, or 0 when the handler is not a C++ frame handler. */
static uint32_t handler_funcinfo(uint32_t handler)
{
    if (toee_module_at(handler) == NULL)
        return 0;
    for (uint32_t o = 0; o < 64; o++)
        if (MEM8(handler + o) == 0xB8u && MEM8(handler + o + 5) == 0xE9u) {
            uint32_t fi = MEM32(handler + o + 1);
            if (toee_module_at(fi) != NULL && magic_ok(MEM32(fi)))
                return fi;
        }
    return 0;
}

static int type_matches(uint32_t throwinfo, uint32_t ptype)
{
    if (ptype == 0)
        return 1; /* catch (...) */
    const char *want = (const char *)guest_ptr(ptype + 8);
    uint32_t arr = MEM32(throwinfo + 12), n = MEM32(arr);
    for (uint32_t i = 0; i < n && i < 32; i++) {
        uint32_t t = MEM32(MEM32(arr + 4 + 4 * i) + 4);
        if (t == ptype || strcmp(want, (const char *)guest_ptr(t + 8)) == 0)
            return 1;
    }
    return 0;
}

static void call_funclet(uint32_t fn, uint32_t ebp)
{
    g_ebp = ebp;
    g_seh_ebp = ebp;
    guest_call_cdecl(fn, 0, NULL);
}

/* Run one frame's unwind actions from state `from` down to (not including) `to`. */
static void unwind_frame(uint32_t record, uint32_t funcinfo, int from, int to, uint32_t ebp)
{
    uint32_t map = MEM32(funcinfo + 8);
    int maxstate = (int)MEM32(funcinfo + 4);
    for (int guard = 0; from > to && from >= 0 && from < maxstate && guard < 256; guard++) {
        int32_t next = (int32_t)MEM32(map + 8u * (uint32_t)from);
        uint32_t action = MEM32(map + 8u * (uint32_t)from + 4);
        MEM32(record + 8) = (uint32_t)next;
        if (action != 0)
            call_funclet(action, ebp);
        from = next;
    }
}

/* Entry address of the function that registers `handler`, found from the instruction that loads
 * the handler address (push imm32 or mov eax, imm32) by the usual MSVC prologue shapes. */
static uint32_t function_start(uint32_t near, uint32_t handler)
{
    for (uint32_t p = near; p > near - 0x40000u && toee_module_at(p - 16) != NULL; p--) {
        if (MEM32(p) != handler)
            continue;
        uint8_t op = MEM8(p - 1);
        if (op == 0x68u) { /* push handler */
            if (MEM8(p - 3) == 0x6Au && MEM8(p - 2) == 0xFFu) {
                if (MEM8(p - 6) == 0x55u && MEM8(p - 5) == 0x8Bu && MEM8(p - 4) == 0xECu)
                    return p - 6; /* push ebp; mov ebp,esp; push -1; push handler */
                if (MEM8(p - 9) == 0x55u && MEM8(p - 8) == 0x8Bu && MEM8(p - 7) == 0xECu && MEM8(p - 6) == 0x83u)
                    return p - 9; /* ... and esp, -N ... */
            }
        } else if (op == 0xB8u) { /* mov eax, handler; call __EH_prolog3* */
            if (MEM8(p - 3) == 0x6Au)
                return p - 3; /* push imm8 */
            if (MEM8(p - 6) == 0x68u)
                return p - 6; /* push imm32 */
            return p - 1;
        }
    }
    return 0;
}

int toee_cxx_dispatch(uint32_t args, uint32_t nargs)
{
    if (nargs < 3 || !magic_ok(MEM32(args)) || g_fs_base == 0)
        return 0;
    uint32_t object = MEM32(args + 4), throwinfo = MEM32(args + 8);
    if (throwinfo == 0) {
        fprintf(stderr, "toee_eh: rethrow (throw;) is not supported\n");
        return 0;
    }
    const char *tname = "?";
    {
        uint32_t arr = MEM32(throwinfo + 12);
        if (arr && MEM32(arr))
            tname = (const char *)guest_ptr(MEM32(MEM32(arr + 4) + 4) + 8);
    }
    struct { uint32_t record, funcinfo, ebp; } frames[128];
    int nframes = 0, catch_frame = -1, catch_try = -1, catch_idx = -1;
    for (uint32_t rec = MEM32(g_fs_base); rec != 0 && rec != 0xFFFFFFFFu && nframes < 128; rec = MEM32(rec)) {
        uint32_t funcinfo = handler_funcinfo(MEM32(rec + 4));
        if (funcinfo == 0)
            continue; /* an SEH frame (__except_handler4): skipped */
        frames[nframes].record = rec;
        frames[nframes].funcinfo = funcinfo;
        frames[nframes].ebp = rec + 0xC;
        int32_t state = (int32_t)MEM32(rec + 8);
        uint32_t ntry = MEM32(funcinfo + 12), trymap = MEM32(funcinfo + 16);
        for (uint32_t t = 0; t < ntry && catch_frame < 0; t++) {
            int32_t lo = (int32_t)MEM32(trymap + 20 * t), hi = (int32_t)MEM32(trymap + 20 * t + 4);
            uint32_t ncatch = MEM32(trymap + 20 * t + 12), handlers = MEM32(trymap + 20 * t + 16);
            if (state < lo || state > hi)
                continue;
            for (uint32_t c = 0; c < ncatch; c++)
                if (type_matches(throwinfo, MEM32(handlers + 16 * c + 4))) {
                    catch_frame = nframes;
                    catch_try = (int)t;
                    catch_idx = (int)c;
                    break;
                }
        }
        nframes++;
        if (catch_frame >= 0)
            break;
    }
    if (catch_frame < 0) {
        fprintf(stderr, "toee_eh: no catch for %s in %d C++ frames\n", tname, nframes);
        return 0;
    }
    uint32_t rec = frames[catch_frame].record, fi = frames[catch_frame].funcinfo, ebp = frames[catch_frame].ebp;
    uint32_t trymap = MEM32(fi + 16) + 20u * (uint32_t)catch_try;
    int32_t lo = (int32_t)MEM32(trymap), chigh = (int32_t)MEM32(trymap + 8);
    uint32_t h = MEM32(trymap + 16) + 16u * (uint32_t)catch_idx;
    uint32_t adjectives = MEM32(h), ptype = MEM32(h + 4), disp = MEM32(h + 8), funclet = MEM32(h + 12);
    uint32_t handler = MEM32(rec + 4), fstart = function_start(funclet, handler);

    /* The native frames to drop afterwards: every lifted frame from the thrower out to the
     * catching function. Found before anything is changed, so a failure leaves the state alone. */
    void *bt[256];
    int depth = backtrace(bt, 256), count = 0, found = 0;
    char want[32];
    snprintf(want, sizeof want, "sub_%08X", fstart);
    for (int i = 0; i < depth && !found; i++) {
        Dl_info info;
        if (dladdr(bt[i], &info) == 0 || info.dli_sname == NULL)
            continue;
        const char *n = info.dli_sname;
        if (strncmp(n, "orig_", 5) == 0)
            n += 5;
        if (strncmp(n, "sub_", 4) != 0)
            continue;
        count++;
        if (verbose())
            fprintf(stderr, "toee_eh:   native frame %s\n", info.dli_sname);
        found = strcmp(n, want) == 0;
    }
    if (fstart == 0 || !found) {
        fprintf(stderr, "toee_eh: %s: catching function 0x%08X (funclet 0x%08X) not found on the native stack\n", tname,
                fstart, funclet);
        return 0;
    }

    for (int f = 0; f < catch_frame; f++)
        unwind_frame(frames[f].record, frames[f].funcinfo, (int)MEM32(frames[f].record + 8), -1, frames[f].ebp);
    unwind_frame(rec, fi, (int)MEM32(rec + 8), lo, ebp);
    if (disp != 0 && ptype != 0) {
        uint32_t dst = ebp + disp;
        if (adjectives & 8u) {
            MEM32(dst) = object; /* caught by reference */
        } else {
            uint32_t arr = MEM32(throwinfo + 12), size = 4;
            for (uint32_t i = 0; i < MEM32(arr); i++) {
                uint32_t ct = MEM32(arr + 4 + 4 * i);
                if (MEM32(ct + 4) == ptype ||
                    strcmp((const char *)guest_ptr(ptype + 8), (const char *)guest_ptr(MEM32(ct + 4) + 8)) == 0) {
                    size = MEM32(ct + 20);
                    break;
                }
            }
            memcpy(guest_ptr(dst), guest_ptr(object), size); /* copy constructors are not run */
        }
    }
    MEM32(rec + 8) = (uint32_t)chigh;
    MEM32(g_fs_base) = rec; /* inner records are gone */
    /* A function with a catch saves esp at [ebp-0x10] on entry to its try blocks. */
    uint32_t saved_esp = MEM32(ebp - 0x10);
    g_ebp = ebp;
    g_seh_ebp = ebp;
    uint32_t cont = guest_call_cdecl(funclet, 0, NULL);
    recomp_func_t fn = recomp_lookup(cont);
    if (verbose() || fn == NULL)
        fprintf(stderr, "toee_eh: %s caught by 0x%08X (C++ frame %d), funclet 0x%08X, continue at 0x%08X esp 0x%08X, %d native frames%s\n",
                tname, fstart, catch_frame, funclet, cont, saved_esp, count, fn ? "" : " [continuation is not a lifted entry]");
    if (fn == NULL)
        abort(); /* state is already unwound: cannot fall back */
    g_esp = saved_esp;
    g_ebp = ebp;
    g_seh_ebp = ebp;
    fn(); /* the rest of the catching function, up to its return */
    g_force_return = count;
    toee_eh_caught++;
    return 1;
}
