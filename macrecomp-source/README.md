# MacRecomp source used in the app

The source of every part of ToEE Co8.app 0.1.1 that comes from, or is adapted from,
[MacRecomp](https://github.com/itsdunintime104/MacRecomp) by itsdunintime104, revision
`9950957421eb5d576f06fc2bb2530134b460b3da`. Licence: GPL-3.0, text in [COPYING](COPYING). Files that
name another author or licence keep it (`dlmalloc.c`: Doug Lea, MIT-0; `recomp_types.h`: sp00nz, MIT).

| Folder | What it is |
|---|---|
| `runtime/`, `windows/runtime/` | MacRecomp's own files. Three are changed (`win32_mem.c`, `win32_sync.c`, `win32_fs.c`), each with a note on its first line; the rest are as published |
| `changes.patch` | Those three changes, against the revision above |
| `port/` | Files written for this port by adapting MacRecomp code, and the headers they use |

This is not the whole program: it does not build the app by itself, and contains no game code.
Each file compiles on its own with Xcode's clang and the SDL2 headers:

    clang -std=gnu11 -DRECOMP_TSO=1 -O1 -DRECOMP_OPT=1 -fwrapv -fno-strict-aliasing \
      -ffp-contract=off -arch arm64 -w -DRECOMP_GLUE_NO_MAIN -mmacosx-version-min=26.0 \
      -DGAME_SAVE_NAME='"ToEERecomp"' -DGAME_EXE_NAME='"temple.exe"' \
      -DGAME_REG_KEY='"SOFTWARE\\Troika\\ToEE"' \
      -I port/include -I windows/runtime/include -I runtime/include \
      -I /opt/homebrew/include -I /opt/homebrew/include/SDL2 -c <file> -o <file>.o

`recomp_glue.c` also needs `-Drecomp_cpuid=recomp_cpuid_base`. Compiled this way, all 21 files give
the same machine code as the ones in the app.
