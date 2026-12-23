/* Part of the ToEE port, used by the files in this folder; MIT, copyright 2026 paulonezero. */
/* Guest modules (PE32 images mapped into guest memory) and host DLL handles. */
#ifndef TOEE_MODULES_H
#define TOEE_MODULES_H
#include <stdint.h>

#define TOEE_MAX_MODULES 32

typedef struct toee_module {
    char name[64];       /* file name, e.g. "ToEE.dll" */
    char host_path[1024];
    uint32_t base, end;  /* guest range; 0 for a host DLL */
    uint32_t entry_va;   /* 0 when the image has no entry point */
    uint32_t export_rva, export_size;
    uint32_t import_rva, import_size;
    uint32_t code_lo, code_hi;
    int is_guest;        /* mapped PE image */
    int lifted;          /* its code is part of this binary */
    int attached;        /* DllMain(DLL_PROCESS_ATTACH) has run */
    uint32_t fake_handle; /* host DLLs only */
} toee_module_t;

/* Folder with the game's files (host path). Set before any load. */
void toee_modules_set_game_dir(const char *dir);
const char *toee_modules_game_dir(void);

/* Map the main executable. Returns NULL on failure. */
toee_module_t *toee_module_load_exe(const char *host_path);

/* LoadLibrary: name may carry a Windows path and may lack ".dll". Guest DLLs found in the game
 * folder are mapped, bound and (run_entry != 0) attached; any other DLL the import inventory
 * knows gets a fake handle. Returns the module or NULL. */
toee_module_t *toee_module_load(const char *name, int run_entry);
/* GetModuleHandle: as above but never loads. */
toee_module_t *toee_module_find(const char *name);
toee_module_t *toee_module_by_handle(uint32_t handle);
toee_module_t *toee_module_at(uint32_t va);
uint32_t toee_module_handle(const toee_module_t *m);
toee_module_t *toee_module_exe(void);

/* GetProcAddress. 0 when missing. */
uint32_t toee_module_proc(toee_module_t *m, const char *name, uint16_t ordinal, int by_ordinal);

/* Bind the import table of m (guest DLL exports, else host thunks). Returns unbound count. */
uint32_t toee_module_bind(toee_module_t *m);
/* Run pending DllMain(DLL_PROCESS_ATTACH) calls, dependencies first. */
void toee_module_attach_all(void);

/* Iterate modules: index 0.. until NULL. */
toee_module_t *toee_module_index(unsigned i);
#endif
