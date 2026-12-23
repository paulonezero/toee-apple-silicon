# Third-party notices

The app contains code from the projects below. Full licence texts are in `licenses/`
(in the app: `Contents/Resources/licenses/`). The app contains no game data and no original game
program files.

## Shipped as separate files in the app

| Component | Version | Where | Licence | Text |
|---|---|---|---|---|
| glslang (libglslang, libSPIRV, libglslang-default-resource-limits) | 16.6.0 | built from source, linked into the program | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0 and others, per file | `glslang.txt` |
| SPIRV-Tools (libSPIRV-Tools, libSPIRV-Tools-opt) | 1.4.363.0 | built from source, linked into the program | Apache-2.0 | `SPIRV-Tools.txt` |
| innoextract | 1.9 | `MacOS/innoextract`, used once at setup | zlib licence | `innoextract.txt` |
| Boost (iostreams, filesystem, date_time, program_options, random, atomic, container) | 1.92.0 | built from source, linked into innoextract | Boost Software License 1.0 | `Boost.txt` |
| liblzma (XZ Utils) | 5.8.5 | built from source, linked into innoextract | 0BSD | `xz-liblzma.txt`, `xz-liblzma-0BSD.txt` |
| FFmpeg (libavutil, libavcodec, libavformat), unmodified, built with only the Bink demuxer and decoders | 9.1 | `Frameworks`, loaded at run time for the game's videos | LGPL-2.1-or-later | `COPYING.LGPLv2.1`, `FFMPEG-NOTICE.txt` |

## Compiled into the app's executable

| Component | Version | Licence | Text |
|---|---|---|---|
| SPIRV-Cross | 1.4.363.0 | Apache-2.0 (or MIT) | `SPIRV-Cross.txt` |
| MacRecomp runtime (`runtime/src`, `windows/runtime/src`: 16 files) | revision 9950957 | GPL-3.0, by [itsdunintime104](https://github.com/itsdunintime104/MacRecomp), three files changed; plus five port files adapted from it. Source: `macrecomp-source/` | `macrecomp-source/COPYING` |
| dlmalloc (Doug Lea), one file inside the MacRecomp runtime | 2.8.6 | MIT-0 | `dlmalloc.txt` |
| xboxrecomp: the header `recomp_types.h`, and the code layout its translator writes into every translated function | commit eb0aa1d | MIT, copyright 2026 sp00nz | `xboxrecomp.txt` |

xboxrecomp's own notice lists LGPL-2.1-or-later files taken from xemu (an audio processor core and
graphics register definitions for the Xbox). Those files are not part of MacRecomp's copy of
xboxrecomp and are not in this app: no LGPL code is linked into it, statically or otherwise.

## Present because the game's own program is translated into the executable

The executable is a translation of the game's `temple.exe` (the Temple+ engine host
built by the game's publisher from the open-source Temple+ project) and of the libraries that
program was built with. Their code is therefore present in translated form.

| Component | Version | Licence | Text |
|---|---|---|---|
| Temple+ | as built into GOG 1.11 | MIT, copyright 2015 Circle of Eight | `TemplePlus.txt` |
| Python | 2.7.14 | Python Software Foundation License 2 | `Python-2.7.14.txt` |
| OpenSSL (translated from the shipped `temple.exe`; the port does not link OpenSSL itself) | 1.0.2n | OpenSSL License and original SSLeay License | `OpenSSL-1.0.2.txt` |
| libjpeg-turbo | 1.5.3 | IJG licence, modified BSD-3-Clause, zlib | `libjpeg-turbo.md` |
| zlib | 1.2.11 (in Python), 1.2.1 (the game's `zlib-1.2.1.dll`) | zlib licence | `zlib-README.txt` |
| pybind11 | 2.2.4 | BSD-3-Clause | `pybind11.txt` |
| MinHook | 1.3.3 | BSD-2-Clause (includes Hacker Disassembler Engine, BSD-2-Clause) | `MinHook.txt` |
| EASTL | as in the Temple+ tree | BSD-3-Clause | `EASTL.txt`, `EASTL-3RDPARTY.txt` |
| spdlog | as in the Temple+ tree | MIT | `spdlog.txt` |
| fmt | 4.1.0 | BSD-2-Clause | `fmt.rst` |
| json11 | as in the Temple+ tree | MIT | `json11.txt` |
| Microsoft GSL | as in the Temple+ tree | MIT | `GSL.txt` |
| Dear ImGui | as in the Temple+ tree | MIT | `imgui.txt` |
| libffi (in Python's ctypes) | as in Python 2.7.14 | MIT | `libffi.txt` |
| stb_image | 2.08 | Public domain | notice in the Temple+ source |

Also translated into the executable, and not open source: the game's own engine library and its
Python 2.2 and Microsoft C runtime libraries.
They are the property of their owners; see the disclaimer in `README.md`.

## Notices required by these licences

- This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit
  (http://www.openssl.org/).
- This product includes cryptographic software written by Eric Young (eay@cryptsoft.com). This
  product includes software written by Tim Hudson (tjh@cryptsoft.com).
- This software is based in part on the work of the Independent JPEG Group.
- Python 2.7.14: Copyright (c) 2001-2017 Python Software Foundation; All Rights Reserved.

## FFmpeg

This software uses libraries from the FFmpeg project (https://ffmpeg.org), version 9.1, licensed
under the GNU Lesser General Public License, version 2.1 or later. The full licence text is in
`COPYING.LGPLv2.1`.

- The three libraries are separate files in the app's `Frameworks` folder, loaded at run time.
  You may replace them with your own build of the same FFmpeg major version.
- They are unmodified FFmpeg. The exact configure line is in `FFMPEG-NOTICE.txt`.
- Source: https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz
  (SHA-256 `1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433`), attached to the release, and on request
  from the distributor of this app.

## How this list was made

- Libraries in the app: `otool -L` over every file, and the build's link line.
- Libraries inside `temple.exe`: the Temple+ project's dependency package (Python 2.7.14,
  OpenSSL 1.0.2n, libjpeg-turbo 1.5.3, MinHook 1.3.3, pybind11 2.2.4, zlib 1.2.11), the libraries
  vendored in the Temple+ source tree, and version strings found in the shipped program.
- Listed by that package but not found in the shipped program: Breakpad, FFmpeg 3.4.1, googletest.
  (The FFmpeg in this app is the port's own addition, above.)
- Licence texts were taken from each project's repository or installed package, not from memory.
  Where the exact version in the program is unknown (spdlog, json11, GSL, Dear ImGui, EASTL,
  libffi) the text is from the project's current repository.
