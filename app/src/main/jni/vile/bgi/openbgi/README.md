OpenBGI core (vendored from Cytlan/openbgi)
===========================================

This directory holds the **engine core of the public OpenBGI** - the
open-source reimplementation of the Ethornell / Buriko General
Interpreter (BGI):

- upstream: https://github.com/Cytlan/openbgi (GPL-2.0-only, see LICENSE)
- vendored commit: `e6e9e24790d72ed3c4162092062f7425e82223ab`
  ("Fix BF_Movie file streaming", 2026-11-25; v1.0 plus 9 commits)
- 3rd-party notices of the upstream tree: NOTICES (the decoders under
  src/base/ carry their own SPDX lines)

What went in
------------

- `src/` - the engine core, byte-identical to the upstream tree
  (350 of 352 files; the two deltas are the compatibility block in
  `src/core/ftfont.c` and the program-header check of
  `src/core/detect.c`, both below): everything the upstream Makefile
  compiles into `libopenbgi`
  (base fs core asm scn bpc vm wait sys sysobj gfx snd dbg ui, with
  their subdirectories), **minus** `src/host/`, `src/movie/` and
  `src/tools/`. Per `docs/dev/embedding.md` of the upstream: "The core
  is src/ but src/host/, src/movie/ and src/tools/, with the headers of
  src/include/ and the API of include/". The core is plain ISO C99 and
  knows no platform macro - no SDL, no Android, no window.
- `include/` - the public embedding API (`openbgi.h`,
  `openbgi_ffmovie.h`), the only header the host includes.
- `gen/embfonts.c` - the built-in fonts table, generated upstream by
  `tools/mkembfonts.py`; vendored in its **empty** form (`EMBED_FONTS=`)
  so this tree needs no code generation at build time and carries none
  of the ~21 MB BIZUD faces. Fonts are handed over at runtime instead:
  the host serves the game folder's `default.ttf` (installed by the
  launcher's font channel) through `OpenBGI_Host_t.fontFiles`.

Left out (on purpose)
---------------------

- `src/host/` - the upstream's own hosts (posix/X11, win32, macOS,
  Haiku, wasm, headless, libretro). IkuraDroid is the host: the embedding
  lives in `../openbgi_host.c` on this API (`examples/minihost.c` of the
  upstream is the reference pattern).
- `src/movie/` - the ffmpeg-based movie decoder (MOVIES=none upstream).
  Movies are skipped by the core without a `movieDecoder`; wiring the
  project's pl_mpeg player through `OpenBGI_MovieDecoder_t` is a later
  step.
- `src/tools/`, `docs/`, `tests/`, `examples/`, `fonts/`, `icons/`,
  `shaders/`, `launcher/`, the standalone `Makefile` - engine-development
  material, not needed to build or run the core inside IkuraDroid.

Build configuration (mirrors the upstream `make lib` recipe)
------------------------------------------------------------

- `-std=c99 -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64`
- `-DBGI_USE_STB_VORBIS` - the Vorbis decoder inside the tree
  (`src/snd/stb_vorbis.c`); no libvorbis on the device.
- `-DBGI_HAVE_FREETYPE` - the engine's font rasteriser
  (`src/core/ftfont.c`). FreeType itself is compiled into the module
  from the tree's own copy (`sdl_ttf/external/freetype-2.4.12`, the same
  recipe the SDL2_ttf module uses) so the core needs no NDK-absent
  library. FreeType 2.4.12 predates two calls the rasteriser makes -
  `FT_Done_MM_Var` (2.9) and the `FT_SFNT_OS2` spelling (2.8.1) - which
  `src/core/ftfont.c` bridges version-gated; the module stays
  syntax-clean under a full `-fsyntax-only` sweep against the 2.4.12
  headers.
- `-Iinclude -Isrc/include` and nothing else of this tree.

Updating this tree
------------------

Re-vendor from a fresh upstream checkout, `diff -r` against the old
copy, and update the commit hash in this file. The tree is kept
pristine - never patch it in place; fixes go upstream or into the host. Two standing exceptions, to re-apply after a re-vendor:

- the compatibility block in `src/core/ftfont.c` (FreeType 2.4.12 vs
  the two newer calls); re-check whether it is still needed against
  the FreeType the tree carries.
- the program-header check of `src/core/detect.c` (`IsProgram`): a
  translation patch's rebuilt ipl._bp may declare a code size past its
  file's end, which the original's loader reads anyway (its own buffer,
  past the file); the detection rejected such a program, and the engine
  fell back to the default profile, whose opcode tables then fail the
  script's syscalls (Sakura no Uta RU: "80 52" undefined at IP $58,
  "91 9A" 0x80000000 rejected at IP $200).
