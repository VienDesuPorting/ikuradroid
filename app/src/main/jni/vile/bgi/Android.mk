# OpenBGI — BGI/Ethornell (Buriko General Interpreter) engine for IkuraDroid
#
# Vendored copy of the PUBLIC upstream Cytlan/openbgi engine core
# (commit e6e9e24, 2026-11-25; provenance and license in openbgi/README.md,
# openbgi/LICENSE — GPL-2.0-only, GPLv3-compatible — and openbgi/NOTICES).
# The core is plain ISO C99 with no host code in it (no SDL, no window):
# it exposes the embedding API of openbgi/include/openbgi.h, and the host
# that drives it lives in openbgi_host.c in this directory (the upstream's
# examples/minihost.c is the reference pattern).
#
# What this module builds:
#   1. the engine core — openbgi/src/ minus host/, movie/ and tools/
#      (the upstream `make lib` set), with the stb Vorbis decoder
#      (-DBGI_USE_STB_VORBIS: no libvorbis on the device) and FreeType
#      as the rasteriser (-DBGI_HAVE_FREETYPE);
#   2. FreeType 2.4.12 — compiled from the tree's own copy in
#      sdl_ttf/external/freetype-2.4.12 (the same recipe the SDL2_ttf
#      module uses; sources outside this directory are fine for a static
#      library module, everything stays below jni/). The NDK ships no
#      FreeType, and SDL2_ttf's own copy sits in a different module;
#      identical symbols in two archives never both get pulled, the
#      linker takes what the first archive that satisfies them holds;
#   3. gen/embfonts.c — the empty built-in fonts table (upstream
#      generates it with EMBED_FONTS=); the host serves fonts at runtime
#      through OpenBGI_Host_t.fontFiles instead;
#   4. openbgi_host.c — the embedded host: clocks, the game folder as
#      the engine's file system, fonts, the SDL window/audio/input the
#      engine never touches itself. Dispatched from vile.cpp through
#      bgi_glue.cpp (BGIDroidRun), the ONScripter handover pattern.
#
# Nothing of the core or FreeType is compiled with C++; openbgi_host.c is
# C too, so the whole module rides the C99 standard like the upstream
# (`make lib` uses -std=c99 -D_POSIX_C_SOURCE=200809L).
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := openbgi-core

OBGI_DIR := openbgi
# The core's source directories, mirroring the upstream Makefile's
# ENGINE_SRC wildcard list (base fs core asm scn bpc vm wait sys sysobj
# gfx snd dbg ui with their subdirectories) — src/ but src/host/,
# src/movie/ and src/tools/, see openbgi/README.md.
OBGI_DIRS := base fs core asm scn bpc vm wait sys sys/install sysobj \
        gfx gfx/background gfx/mgr gfx/particle gfx/window gfx/text \
        snd snd/bw snd/wm dbg dbg/views ui

OBGI_CSRC := $(foreach d,$(OBGI_DIRS),$(wildcard $(LOCAL_PATH)/$(OBGI_DIR)/src/$(d)/*.c))

# FreeType 2.4.12 from the tree's own copy (see the header comment).
# The amalgamated sources compile as C; SDL_ttf's Android.mk uses the
# same list. The tree lives two levels above this module (bgi/ ->
# vile/ -> jni/): jni/sdl_ttf/external/freetype-2.4.12, hence the
# double hop - vile/Android.mk reaches the same tree with a single ../
# only because it sits one level higher.
FT_DIR := ../../sdl_ttf/external/freetype-2.4.12
FT_SRC := \
        $(FT_DIR)/src/autofit/autofit.c \
        $(FT_DIR)/src/base/ftbase.c \
        $(FT_DIR)/src/base/ftbbox.c \
        $(FT_DIR)/src/base/ftbdf.c \
        $(FT_DIR)/src/base/ftbitmap.c \
        $(FT_DIR)/src/base/ftcid.c \
        $(FT_DIR)/src/base/ftdebug.c \
        $(FT_DIR)/src/base/ftfstype.c \
        $(FT_DIR)/src/base/ftgasp.c \
        $(FT_DIR)/src/base/ftglyph.c \
        $(FT_DIR)/src/base/ftgxval.c \
        $(FT_DIR)/src/base/ftinit.c \
        $(FT_DIR)/src/base/ftlcdfil.c \
        $(FT_DIR)/src/base/ftmm.c \
        $(FT_DIR)/src/base/ftotval.c \
        $(FT_DIR)/src/base/ftpatent.c \
        $(FT_DIR)/src/base/ftpfr.c \
        $(FT_DIR)/src/base/ftstroke.c \
        $(FT_DIR)/src/base/ftsynth.c \
        $(FT_DIR)/src/base/ftsystem.c \
        $(FT_DIR)/src/base/fttype1.c \
        $(FT_DIR)/src/base/ftwinfnt.c \
        $(FT_DIR)/src/base/ftxf86.c \
        $(FT_DIR)/src/bdf/bdf.c \
        $(FT_DIR)/src/bzip2/ftbzip2.c \
        $(FT_DIR)/src/cache/ftcache.c \
        $(FT_DIR)/src/cff/cff.c \
        $(FT_DIR)/src/cid/type1cid.c \
        $(FT_DIR)/src/gzip/ftgzip.c \
        $(FT_DIR)/src/lzw/ftlzw.c \
        $(FT_DIR)/src/pcf/pcf.c \
        $(FT_DIR)/src/pfr/pfr.c \
        $(FT_DIR)/src/psaux/psaux.c \
        $(FT_DIR)/src/pshinter/pshinter.c \
        $(FT_DIR)/src/psnames/psmodule.c \
        $(FT_DIR)/src/raster/raster.c \
        $(FT_DIR)/src/sfnt/sfnt.c \
        $(FT_DIR)/src/smooth/smooth.c \
        $(FT_DIR)/src/tools/apinames.c \
        $(FT_DIR)/src/truetype/truetype.c \
        $(FT_DIR)/src/type1/type1.c \
        $(FT_DIR)/src/type42/type42.c \
        $(FT_DIR)/src/winfonts/winfnt.c

LOCAL_SRC_FILES := \
        $(OBGI_CSRC:$(LOCAL_PATH)/%=%) \
        $(FT_SRC) \
        $(OBGI_DIR)/gen/embfonts.c \
        openbgi_host.c

# The engine core: its two include roots and nothing else of the tree
# (upstream `make lib`: -Iinclude -Isrc/include). The host adds the SDL
# headers, two levels above this directory (bgi/ -> vile/ -> jni/), the
# same depth the nscr module uses.
LOCAL_C_INCLUDES := \
        $(LOCAL_PATH)/$(OBGI_DIR)/include \
        $(LOCAL_PATH)/$(OBGI_DIR)/src/include \
        $(LOCAL_PATH)/$(FT_DIR)/include \
        $(LOCAL_PATH)/../../sdl/include

LOCAL_EXPORT_C_INCLUDES := $(LOCAL_PATH)/$(OBGI_DIR)/include

# The upstream `make lib` recipe: C99, POSIX 2008, 64-bit file offsets,
# the in-tree stb Vorbis decoder, FreeType as the rasteriser. The core
# compiles clean with -Wall -Wextra -Wno-unused-parameter upstream; the
# remaining flags keep the old FreeType quiet under clang.
LOCAL_CFLAGS := -std=c99 \
        -D_POSIX_C_SOURCE=200809L \
        -D_FILE_OFFSET_BITS=64 \
        -DBGI_USE_STB_VORBIS \
        -DBGI_HAVE_FREETYPE \
        -DFT2_BUILD_LIBRARY \
        -Wall -Wno-unused-parameter -Wno-unused-variable \
        -Wno-sign-compare -Wno-unused-but-set-variable

# libm for the engine (and FreeType); the core needs nothing else.
LOCAL_EXPORT_LDLIBS := -lm

include $(BUILD_STATIC_LIBRARY)
