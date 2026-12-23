/* SPDX-License-Identifier: GPL-3.0-only. Part of the ToEE port, December 2026; adapted from MacRecomp, revision 9950957. */
/* Boot driver for the recompiled ToEE 2025: what the Windows loader does for temple.exe, then the
 * lifted entry point on the host main thread. Pattern from MacRecomp windows/runtime/src/pe_boot.c
 * and pe_boot_main.c (GPL-3.0).
 * Usage: toeerecomp <game dir> <save dir>   (the game dir is never written to) */
#include <errno.h>
#include <execinfo.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <sys/wait.h>
#include <mach-o/dyld.h>

#include "toee_sound.h"
#include "recomp_types.h"
#include "diag.h"
#include "guest_call.h"
#include "guest_heap.h"
#include "guest_mem.h"
#include "host_funcs.h"
#include "win32_fs.h"
#include "win32_thunk.h"
#include "toee_modules.h"

int recomp_dispatch_init(void);
void toee_tls_run_callbacks(uint32_t reason); /* toee_tls.c */

#define MAIN_STACK_LO 0xFD000000u
#define MAIN_STACK_HI 0xFE000000u
#define ENTRY_RET_SENTINEL 0xFFFFF000u

/* TOEE_DUMP_DIR=<dir>: write every mapped module image as <dir>/<name>.bin when the run ends, for
 * tools/compare_snapshot.py. */
void toee_dump_modules(void)
{
    const char *dir = getenv("TOEE_DUMP_DIR");
    if (dir == NULL)
        return;
    toee_module_t *m;
    for (unsigned i = 0; (m = toee_module_index(i)) != NULL; i++) {
        if (!m->is_guest)
            continue;
        char path[1200];
        snprintf(path, sizeof path, "%s/%s.bin", dir, m->name);
        FILE *f = fopen(path, "wb");
        if (f == NULL)
            continue;
        fwrite(guest_ptr(m->base), 1, m->end - m->base, f);
        fclose(f);
    }
}

static void on_fatal(int sig, siginfo_t *si, void *uc)
{
    toee_dump_modules();
    (void)uc;
    char buf[512];
    uint32_t ret = 0;
    if (g_esp >= 0xE0000000u && g_esp < 0xFDFFFFFCu)
        memcpy(&ret, guest_ptr(g_esp), 4);
    int n = snprintf(buf, sizeof buf,
                     "\nFATAL signal %d (%s) addr %p guest_off 0x%llx g_esp 0x%08X [esp] 0x%08X fs 0x%08X\n",
                     sig, strsignal(sig), si->si_addr,
                     (unsigned long long)((uintptr_t)si->si_addr - (uintptr_t)g_guest_base), g_esp, ret, g_fs_base);
    write(2, buf, (size_t)n);
    recomp_icall_tail(buf, sizeof buf, 12);
    write(2, "icalls: ", 8);
    write(2, buf, strlen(buf));
    write(2, "\n", 1);
    void *frames[48];
    int nf = backtrace(frames, 48);
    backtrace_symbols_fd(frames, nf, 2);
    _exit(2);
}

static void install_fatal_handlers(void)
{
    static char altstack[1 << 16];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack, .ss_flags = 0};
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fatal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGTRAP, SIGFPE};
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++)
        sigaction(sigs[i], &sa, NULL);
}

/* ---- restart at another resolution (the window's Resolution menu) -------------------------
 * The size is read once at start, so a new one means a new start. The request is carried out when
 * the process leaves (atexit), after the game has gone through its own exit path and written its
 * config: the new size is stored and the program is started again in the same process. */
static char **g_argv;
static struct { int w, h, fit; } g_restart;

/* Replace the line "key=..." of a small text file. keep_comment keeps what follows a '#'. */
static void rewrite_key(const char *path, const char *key, const char *value, int keep_comment)
{
    static char in[65536], out[66000];
    FILE *f = fopen(path, "r");
    size_t n = f ? fread(in, 1, sizeof in - 1, f) : 0, o = 0, klen = strlen(key);
    if (f) fclose(f);
    in[n] = 0;
    int done = 0;
    for (char *line = in; *line;) {
        char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) + 1 : strlen(line);
        if (!done && strncmp(line, key, klen) == 0 && line[klen] == '=') {
            char *hash = keep_comment ? memchr(line, '#', len) : NULL;
            o += (size_t)snprintf(out + o, sizeof out - o, hash ? "%s=%-12s%.*s" : "%s=%s\n", key, value,
                                  hash ? (int)(len - (size_t)(hash - line)) : 0, hash ? hash : "");
            done = 1;
        } else if (o + len < sizeof out) {
            memcpy(out + o, line, len);
            o += len;
        }
        line += len;
    }
    if (!done || n == 0)
        return; /* no such line (or no file): leave it alone */
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = fopen(tmp, "w");
    if (f == NULL || fwrite(out, 1, o, f) != o || fclose(f) != 0 || rename(tmp, path) != 0)
        fprintf(stderr, "toee_boot: could not rewrite %s\n", path);
}

static void restart_now(void)
{
    char ini[1200], value[32];
    const char *conf = getenv("TOEE_APP_CONF"), *launcher = getenv("TOEE_APP_LAUNCHER");
    snprintf(ini, sizeof ini, "%s/Game/ToEE-setup.ini", g_argv[2]);
    snprintf(value, sizeof value, "%d", g_restart.w);
    rewrite_key(ini, "renderWidth", value, 0);
    snprintf(value, sizeof value, "%d", g_restart.h);
    rewrite_key(ini, "renderHeight", value, 0);
    if (conf != NULL) { /* the app's launcher writes its RESOLUTION into the config at each start */
        if (g_restart.fit) snprintf(value, sizeof value, "screen");
        else snprintf(value, sizeof value, "%dx%d", g_restart.w, g_restart.h);
        rewrite_key(conf, "RESOLUTION", value, 1);
    }
    fprintf(stderr, "toee_boot: restarting at %dx%d%s\n", g_restart.w, g_restart.h, g_restart.fit ? " (screen)" : "");
    fflush(NULL);
    unsetenv("TOEE_TEST_RESOLUTION");
    unsetenv("TOEE_INPUT_SCRIPT");
    setenv("TOEE_APP_RESTARTED", "1", 1);
    if (launcher != NULL)
        execl(launcher, launcher, (char *)NULL);
    execv(g_argv[0], g_argv);
    fprintf(stderr, "toee_boot: restart failed: %s\n", strerror(errno));
}

void toee_restart_request(int w, int h, int fit)
{
    if (g_restart.w == 0)
        atexit(restart_now);
    g_restart.w = w;
    g_restart.h = h;
    g_restart.fit = fit;
}

int toee_setup_run(const char *support, const char *script);
void toee_screen_fit(int *w, int *h);
void toee_app_icon_apply(const char *support);

/* App mode: started with no arguments, as the executable of ToEE Co8.app. Everything the user owns
 * lives outside the app, so replacing the app never touches it:
 *   ~/Library/Application Support/ToEE Co8/game           the user's game files (first-run setup)
 *   ~/Library/Application Support/ToEE Co8/save           saves and the game's settings
 *   ~/Library/Application Support/ToEE Co8/settings.conf  RESOLUTION=screen|WxH, FULLSCREEN=1|0, SHOP_START=1|0, CO8_EXTRAS=1|0
 *   ~/Library/Logs/ToEE Co8/game.log                      the last run's log
 * TOEE_APP_SUPPORT and TOEE_APP_LOGDIR move the two roots (tests). */
static char g_app_game[1100], g_app_save[1100];
static char *g_app_argv[4];


static int run_wait(const char *exe, const char *a1, const char *a2, const char *a3)
{
    pid_t pid = fork();
    if (pid == 0) {
        execl(exe, exe, a1, a2, a3, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) < 0)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int conf_get(const char *path, const char *key, char *out, size_t size)
{
    FILE *f = fopen(path, "r");
    char line[256];
    size_t n = strlen(key);
    int found = 0;
    if (f == NULL)
        return 0;
    while (fgets(line, sizeof line, f) != NULL)
        if (strncmp(line, key, n) == 0 && line[n] == '=') {
            size_t len = strcspn(line + n + 1, " \t#\r\n");
            snprintf(out, size, "%.*s", (int)len, line + n + 1);
            found = 1;
        }
    fclose(f);
    return found;
}



static int app_prepare(char *self)
{
    static char exe[1100];
    char support[1024], logdir[1024], script[1200], conf[1100], probe[1200], value[64];
    const char *home = getenv("HOME"), *e;
    uint32_t size = sizeof exe;
    if (_NSGetExecutablePath(exe, &size) != 0 || realpath(exe, script) == NULL)
        snprintf(exe, sizeof exe, "%s", self);
    else
        snprintf(exe, sizeof exe, "%s", script);
    if (home == NULL)
        home = "/tmp";
    if ((e = getenv("TOEE_APP_SUPPORT")) != NULL) snprintf(support, sizeof support, "%s", e);
    else snprintf(support, sizeof support, "%s/Library/Application Support/ToEE Co8", home);
    if ((e = getenv("TOEE_APP_LOGDIR")) != NULL) snprintf(logdir, sizeof logdir, "%s", e);
    else snprintf(logdir, sizeof logdir, "%s/Library/Logs/ToEE Co8", home);
    snprintf(script, sizeof script, "%.*s/../Resources/toee-setup.sh", (int)(strrchr(exe, '/') - exe), exe);
    snprintf(g_app_game, sizeof g_app_game, "%s/game", support);
    snprintf(g_app_save, sizeof g_app_save, "%s/save", support);
    snprintf(conf, sizeof conf, "%s/settings.conf", support);
    if (w32_fs_mkdir_p(support) != 0 || w32_fs_mkdir_p(logdir) != 0) {
        fprintf(stderr, "toee_boot: cannot create %s or %s: %s\n", support, logdir, strerror(errno));
        return 1;
    }
    snprintf(probe, sizeof probe, "%s/game.log", logdir);
    if (getenv("TOEE_APP_NOLOG") == NULL && freopen(probe, getenv("TOEE_APP_RESTARTED") != NULL ? "a" : "w", stderr) != NULL)
        dup2(fileno(stderr), 1);
    snprintf(probe, sizeof probe, "%s/temple.exe", g_app_game);
    if (access(probe, R_OK) != 0) { /* no game yet: the first-run window, as a separate process */
        fprintf(stderr, "toee_boot: no game in %s, starting setup\n", g_app_game);
        if (run_wait(exe, "--setup", support, script) != 0 || access(probe, R_OK) != 0) {
            fprintf(stderr, "toee_boot: setup did not finish\n");
            return 1;
        }
    }
    if (run_wait("/bin/sh", script, "--config", support) != 0) {
        fprintf(stderr, "toee_boot: could not write the default settings\n");
        return 1;
    }
    if (access(conf, R_OK) != 0) {
        FILE *f = fopen(conf, "w");
        if (f != NULL) {
            fprintf(f, "RESOLUTION=screen   # screen, or a size such as 1280x720 (also set from the Resolution menu)\n"
                       "FULLSCREEN=1        # 1 = start in full screen, 0 = in a window\n"
                       "SHOP_START=1        # 1 = new games start in the Co8 equipment shop (added by this port),\n"
                       "                    # 0 = on the alignment vignette, as the Windows game does\n"
                       "CO8_EXTRAS=1        # 1 = Co8's larger additions (added by this port): New Content (play goes on\n"
                       "                    # after the Temple), high-level spells, level cap 20; 0 = as the Windows game\n");
            fclose(f);
        }
    }
    int w = 0, h = 0;
    if (!conf_get(conf, "RESOLUTION", value, sizeof value))
        snprintf(value, sizeof value, "screen");
    setenv("TOEE_APP_RESOLUTION", value, 1);
    if (sscanf(value, "%dx%d", &w, &h) != 2 || w < 640 || h < 480)
        toee_screen_fit(&w, &h);
    if (w >= 640 && h >= 480) {
        snprintf(probe, sizeof probe, "%s/Game/ToEE-setup.ini", g_app_save);
        snprintf(value, sizeof value, "%d", w);
        rewrite_key(probe, "renderWidth", value, 0);
        snprintf(value, sizeof value, "%d", h);
        rewrite_key(probe, "renderHeight", value, 0);
    }
    if (conf_get(conf, "SHOP_START", value, sizeof value) && strcmp(value, "0") == 0)
        setenv("TOEE_CO8_SHOP_START", "0", 1); /* shim/toee_shopstart.c; on unless switched off */
    if (conf_get(conf, "CO8_EXTRAS", value, sizeof value) && strcmp(value, "0") == 0)
        setenv("TOEE_CO8_EXTRAS", "0", 1);
    toee_app_icon_apply(support);
    if (!conf_get(conf, "FULLSCREEN", value, sizeof value) || strcmp(value, "0") != 0)
        setenv("TOEE_GFX_FULLSCREEN", "1", 1);
    setenv("TOEE_GFX", "metal", 0);
    setenv("TOEE_GFX_WINDOW", "1", 0);
    setenv("TOEE_APP_CONF", conf, 1);
    setenv("TOEE_APP_LAUNCHER", exe, 1);
    g_app_argv[0] = exe;
    g_app_argv[1] = g_app_game;
    g_app_argv[2] = g_app_save;
    g_argv = g_app_argv;
    return 0;
}

void toee_newcontent_prepare(const char *save_dir);
static char g_nc_dir[1100];
int main(int argc, char **argv)
{
    g_argv = argv;
    if (argc == 4 && strcmp(argv[1], "--setup") == 0) /* the app's first-run window */
        return toee_setup_run(argv[2], argv[3]);
    if (argc == 1 || (argc == 2 && strncmp(argv[1], "-psn", 4) == 0)) { /* opened as the app */
        if (app_prepare(argv[0]) != 0)
            return 1;
    } else if (argc != 3) {
        fprintf(stderr, "usage: %s <game dir> <save dir>\n", argv[0]);
        return 64;
    }
    const char *game_dir = g_argv[1], *save_dir = g_argv[2];
    setvbuf(stderr, NULL, _IOLBF, 0);
    install_fatal_handlers();
    if (guest_mem_init() != 0 || guest_heap_init() != 0)
        return 1;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)g_guest_base;
    if (w32_fs_mkdir_p(save_dir) != 0) {
        fprintf(stderr, "toee_boot: mkdir %s: %s\n", save_dir, strerror(errno));
        return 1;
    }
    toee_modules_set_game_dir(game_dir);
    w32_fs_set_game_dir(game_dir);
    w32_fs_set_save_dir(save_dir);
    if (w32_fs_mkdir_p((snprintf(g_nc_dir, sizeof g_nc_dir, "%s/Game", save_dir), g_nc_dir)) == 0)
    {
        /* CO8_EXTRAS (TOEE_CO8_EXTRAS, on unless 0) is one switch for New Content, the Co8 spell and
         * fix files and the level cap. Off turns the first two off; either way the cap in the
         * game's own ToEE-setup.ini is set to match before the game reads it: 20 on, 10 off (the
         * Windows value). TOEE_CO8_NEW_CONTENT and TOEE_CO8_FILES still work singly for tests. */
        const char *x = getenv("TOEE_CO8_EXTRAS");
        int extras = x == NULL || strcmp(x, "0") != 0;
        char ini[1200], cap[16] = "";
        if (!extras) {
            setenv("TOEE_CO8_NEW_CONTENT", "0", 1);
            setenv("TOEE_CO8_FILES", "0", 1);
        }
        snprintf(ini, sizeof ini, "%s/Game/ToEE-setup.ini", save_dir);
        if (conf_get(ini, "maxLevel", cap, sizeof cap) && atoi(cap) != (extras ? 20 : 10))
            rewrite_key(ini, "maxLevel", extras ? "20" : "10", 0);
        fprintf(stderr, "toee_boot: CO8_EXTRAS is %s (level cap %d)\n", extras ? "on" : "off", extras ? 20 : 10);
        toee_newcontent_prepare(save_dir); /* shim/toee_shopstart.c */
    }
    {
        char overlay[1100];
        snprintf(overlay, sizeof overlay, "%s/Game", save_dir);
        toee_sound_set_overlay_dir(overlay);
    }

    char exe_path[1100];
    snprintf(exe_path, sizeof exe_path, "%s/temple.exe", game_dir);
    toee_module_t *exe = toee_module_load_exe(exe_path);
    if (exe == NULL)
        return 1;
    uint32_t unbound = toee_module_bind(exe);
    fprintf(stderr, "toee_boot: exe imports bound, %u unbound\n", unbound);
    /* Indirect calls may target any module, a trampoline or a host thunk: no single code range. */
    g_xbox_code_lo = 0x00010000u;
    g_xbox_code_hi = 0xFE000000u;

    recomp_dispatch_init();
    diag_init();
    if (mprotect(guest_ptr(MAIN_STACK_LO), MAIN_STACK_HI - MAIN_STACK_LO, PROT_READ | PROT_WRITE) != 0) {
        perror("toee_boot: map main stack");
        return 1;
    }
    g_esp = MAIN_STACK_HI - 16u;
    g_fp_control_word = 0x027F;
    g_mxcsr = 0x1F80;
    w32_tib_attach(MAIN_STACK_HI, MAIN_STACK_LO);

    toee_tls_run_callbacks(1 /* DLL_PROCESS_ATTACH */);

    recomp_func_t entry = recomp_lookup(exe->entry_va);
    if (entry == NULL) {
        fprintf(stderr, "toee_boot: entry 0x%08X is not recompiled\n", exe->entry_va);
        return 3;
    }
    g_esp -= 4;
    MEM32(g_esp) = ENTRY_RET_SENTINEL;
    g_ebp = 0;
    g_seh_ebp = 0;
    fprintf(stderr, "toee_boot: calling entry 0x%08X\n", exe->entry_va);
    entry();
    fprintf(stderr, "toee_boot: entry returned eax=0x%08X\n", g_eax);
    toee_dump_modules();
    return (int)g_eax;
}
