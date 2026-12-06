# pc/Makefile — desktop Linux build of the ViLE engine core used by IkuraDroid.
#
# This Makefile compiles the exact same C++ sources that the Android
# build (app/src/main/jni/vile/Android.mk) compiles, with the same
# -DVILE_ARCH_LINUX flag. The upstream ViLE main() in vile.cpp serves
# as the desktop entry point, so no extra launcher code is needed.
#
# This file is part of IkuraDroid.
# Copyright (C) 2026 VienDesu! Porting Team
#
# IkuraDroid is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Usage:
#   make SDL2DIR=/path/to/prefix    # custom SDL2 prefix (static libs)
#   make                            # system SDL2 via pkg-config
#   make run GAME=/path/to/game     # launch with the game directory
#
# Automated drive test (optional):
#   Build with CXXFLAGS="-DIKURADROID_AUTODRIVE" and run the binary with
#   the IKURADROID_AUTODRIVE env var set (plus SDL_VIDEODRIVER=dummy for
#   headless boxes). A helper thread then pushes synthetic clicks so the
#   title menu and the in-game choice pipeline can be verified without a
#   human: it taps the first title spot, then alternates between the
#   choice rows and the text area while the engine log records every
#   CSET/CWO/CC the script issues.
#
#   Frame dumps for visual verification: set IKURADROID_SHOTS=1 as well
#   and the loop saves a full-frame BMP every 100 ticks
#   (IkuraDroidShotNNN.bmp in the working directory).
#
# Runtime notes:
#   - The engine reads vile.cfg from the working directory and accepts
#     CLI switches (--cwd, --game, --size, --fontface, --logfile ...).
#   - A TTF font named default.ttf (Cfg::Font::default_face) is expected
#     in the game directory or passed via --fontface; the same font ships
#     with the Android app as app/src/main/assets/default.ttf.
#   - SDL2_mixer is expected to provide at least WAV playback (LMM SE).
#     Music codecs (OGG/FLAC/MP3/MIDI) are optional and were disabled in
#     the reference prefix build.

# Use '>' as the recipe prefix so that editor/transport tab mangling
# can never break this Makefile.
.RECIPEPREFIX := >

# Directory layout
ROOT  := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
VILE  := $(ROOT)/app/src/main/jni/vile
BUILD := build

# Source directories: must mirror Android.mk exactly (minus media/hh and
# external/hq*, which the Android build does not compile either;
# external/xbrz is compiled on both sides).
DIRS := . common crowd crowd/tokimeki crowd/xchange1 crowd/xchange3 \
        cware cware/dividead external/xbrz dialogs engine bgi \
        ikura ikura/catgirl ikura/Heartdr ikura/virgin ikura/crescendo \
        ikura/hitomi ikura/idols ikura/kana ikura/kanaoka ikura/sagara \
        ikura/snow jast media res res/archives res/converters testing \
        tlove will will/critical will/lmm will/yume will/princess \
        will/starry windy windy/mayclub windy/nocturnal widgets \
        nscr

SRCS := $(foreach d,$(DIRS),$(wildcard $(VILE)/$(d)/*.cpp))
# ikurajni.cpp is the Android JNI entry (needs <jni.h>); the desktop
# build enters through the upstream ViLE main() in vile.cpp instead.
SRCS := $(filter-out %/ikurajni.cpp,$(SRCS))
OBJS := $(patsubst $(VILE)/%.cpp,$(BUILD)/obj/%.o,$(SRCS))
# ONScripter sources: exact list from vile/nscr/Android.mk LOCAL_SRC_FILES.
# Everything else in nscr/onscripter (onscripter_main.cpp defines SDL_main,
# AVIWrapper needs avifile, LUAHandler needs lua, the rest are standalone
# CLI tools) is intentionally not built, same as on Android.
ONS_TUS := ONScripter ONScripter_animation ONScripter_command \
           ONScripter_effect ONScripter_effect_breakup ONScripter_effect_cascade \
           ONScripter_event ONScripter_file ONScripter_file2 ONScripter_image \
           ONScripter_lut ONScripter_rmenu ONScripter_sound ONScripter_text \
           ScriptHandler ScriptParser ScriptParser_command \
           AnimationInfo FontInfo DirtyRect Encoding resize_image \
           DirectReader SarReader NsaReader sjis2utf16
OBJS += $(foreach tu,$(ONS_TUS),$(BUILD)/obj/nscr/onscripter/$(tu).o)

# ONScripter-Droid C parts (mirrors vile/nscr/Android.mk static libraries)
OBJS += $(patsubst $(VILE)/nscr/bzip2/%.c,$(BUILD)/obj/nscr/bzip2/%.o,$(wildcard $(VILE)/nscr/bzip2/*.c))
OBJS += $(BUILD)/host_stubs.o

# OpenBGI (BGI/Ethornell): the vendored public core (bgi/openbgi), the
# embedded API host (bgi/openbgi_host.c) and the glue (bgi_glue.cpp,
# which the DIRS wildcard above already collects). The core is plain
# C99 and compiles like the upstream `make lib`: its two include roots,
# the in-tree stb Vorbis decoder, FreeType as the rasteriser (the
# system's on the desktop stand; the Android build compiles the tree's
# own copy). The host adds the SDL headers.
OBGI := $(VILE)/bgi/openbgi
OBGI_DIRS := base fs core asm scn bpc vm wait sys sys/install sysobj gfx \
             gfx/background gfx/mgr gfx/particle gfx/window gfx/text \
             snd snd/bw snd/wm dbg dbg/views ui
OBGI_OBJS := $(patsubst $(OBGI)/src/%.c,$(BUILD)/obj/bgi/openbgi/src/%.o,$(foreach d,$(OBGI_DIRS),$(wildcard $(OBGI)/src/$(d)/*.c)))
OBGI_OBJS += $(BUILD)/obj/bgi/openbgi/gen/embfonts.o
OBJS += $(OBGI_OBJS)
OBJS += $(BUILD)/obj/bgi/openbgi_host.o

# ONScripter-Droid C++ flags (mirror vile/nscr/Android.mk LOCAL_CFLAGS;
# stubs for <jni.h>/<android/log.h> come from pc/stubs).
NSCR  := $(VILE)/nscr
JNI   := $(ROOT)/app/src/main/jni
# NSCR_ANDROID_DEFINE defaults to -DANDROID (the engine takes its
# touch/FINGER input path, like on the phone). For desktop verification
# runs override it: make NSCR_ANDROID_DEFINE= ... so the SDL mouse
# branch of runEventLoop becomes live.
NSCR_ANDROID_DEFINE ?= -DANDROID
NSCRXXFLAGS := -std=gnu++14 -fpermissive -w -O2 -g $(DEPFLAGS) \
       $(NSCREXTRAFLAGS) \
       -I$(NSCR)/onscripter -I$(NSCR)/bzip2 \
       -I$(JNI)/sdl/include -I$(JNI)/sdl_image -I$(JNI)/sdl_mixer \
       -I$(JNI)/sdl_ttf -I$(JNI)/smpeg2-2.0.0 -I$(JNI)/smpeg2-2.0.0/smpeg \
       -I$(ROOT)/pc/stubs \
       -DLINUX $(NSCR_ANDROID_DEFINE) -DUSE_SDL_RENDERER -DPDA_AUTOSIZE -DENABLE_1BYTE_CHAR \
       -DSDL_JAVA_PACKAGE_PATH=su_viende_ikuradroid

# Engine include paths (mirror Android.mk LOCAL_C_INCLUDES)
INC := -I$(VILE) -I$(VILE)/engine -I$(VILE)/dialogs -I$(VILE)/widgets \
       -I$(VILE)/common -I$(VILE)/tlove

# SDL2 discovery: explicit prefix wins, otherwise pkg-config.
SDL2DIR ?=
ifeq ($(SDL2DIR),)
  SDL_CFLAGS := $(shell pkg-config --cflags sdl2 SDL2_image SDL2_ttf SDL2_mixer SDL2_gfx 2>/dev/null)
  SDL_LIBS   := $(shell pkg-config --static --libs sdl2 SDL2_image SDL2_ttf SDL2_mixer SDL2_gfx 2>/dev/null)
  ifeq ($(SDL_LIBS),)
    $(warning No SDL2 found: install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-mixer-dev libsdl2-gfx-dev, or pass SDL2DIR=/path/to/prefix)
  endif
else
  SDL_CFLAGS := -I$(SDL2DIR)/include/SDL2
  # Static archives resolve left to right: the SDL2_* helpers must come
  # before -lSDL2, and their codec dependencies (png/jpeg/webp/freetype)
  # after the helpers. X11 and other SDL2 static deps come from
  # sdl2-config --static-libs.
  SDL_LIBS   := -L$(SDL2DIR)/lib -lSDL2_image -lSDL2_ttf -lSDL2_mixer -lSDL2_gfx \
                $(shell pkg-config --libs libpng libjpeg libwebp freetype2 2>/dev/null) \
                $(shell $(SDL2DIR)/bin/sdl2-config --static-libs 2>/dev/null)
endif

CXX      ?= g++
CXXFLAGS ?= -O2 -g0
FT_CFLAGS := $(shell pkg-config --cflags freetype2 2>/dev/null)
FT_LIBS   := $(shell pkg-config --libs freetype2 2>/dev/null || echo -lfreetype)
OBGI_CFLAGS := -std=c99 -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64 \
               -DBGI_USE_STB_VORBIS -DBGI_HAVE_FREETYPE -w \
               -I$(OBGI)/include -I$(OBGI)/src/include $(FT_CFLAGS) \
               -O2 -g0 $(DEPFLAGS)
# Header dependency tracking: emit .d files beside the objects and
# include them below. Without this, editing a class header (ebase.h,
# renderer.h, ...) left every other TU compiled against the old class
# layout - the engine then ran with derived-class constructors writing
# their members over freshly added base-class members, which showed up
# as new members silently resetting between the constructor and the
# first frame.
DEPFLAGS := -MMD -MP
ALLFLAGS := -std=gnu++11 -DVILE_ARCH_LINUX -fno-strict-aliasing \
            $(DEPFLAGS) $(CXXFLAGS) $(INC) $(SDL_CFLAGS)

.PHONY: all clean run
all: $(BUILD)/vile-pc

$(BUILD)/host_stubs.o: host_stubs.c
>mkdir -p $(dir $@)
>$(CC) -O2 -c $< -o $@

$(BUILD)/vile-pc: $(OBJS)
>mkdir -p $(dir $@)
>$(CXX) $(OBJS) $(SDL_LIBS) $(FT_LIBS) -lz -lm -o $@

# OpenBGI core objects: the vendored tree's own rule (C99, the flags of
# the upstream `make lib` recipe); -w keeps the stand's output readable.
$(BUILD)/obj/bgi/openbgi/src/%.o: $(OBGI)/src/%.c
>mkdir -p $(dir $@)
>$(CC) $(OBGI_CFLAGS) -c $< -o $@

$(BUILD)/obj/bgi/openbgi/gen/%.o: $(OBGI)/gen/%.c
>mkdir -p $(dir $@)
>$(CC) $(OBGI_CFLAGS) -c $< -o $@

# the embedded API host: the engine API plus the SDL headers of the stand
$(BUILD)/obj/bgi/openbgi_host.o: $(VILE)/bgi/openbgi_host.c
>mkdir -p $(dir $@)
>$(CC) $(OBGI_CFLAGS) $(SDL_CFLAGS) -c $< -o $@

# ONScripter objects get their own flags; the shorter stems of these
# pattern rules make GNU make prefer them over the generic one below.
$(BUILD)/obj/nscr/%.o: $(VILE)/nscr/%.cpp
>mkdir -p $(dir $@)
>$(CXX) $(NSCRXXFLAGS) -c $< -o $@

# xBRZ 1.9 needs C++17 (std::clamp, generic lambdas); the 2015-era
# engine core stays on the gnu++11 of ALLFLAGS. Same shorter-stem
# trick as the ONScripter rule above.
XBRZXXFLAGS := -std=gnu++17 -DVILE_ARCH_LINUX -fno-strict-aliasing \
               $(DEPFLAGS) $(CXXFLAGS) $(INC) $(SDL_CFLAGS)
$(BUILD)/obj/external/xbrz/%.o: $(VILE)/external/xbrz/%.cpp
>mkdir -p $(dir $@)
>$(CXX) $(XBRZXXFLAGS) -c $< -o $@

$(BUILD)/obj/nscr/bzip2/%.o: $(VILE)/nscr/bzip2/%.c
>mkdir -p $(dir $@)
>$(CC) -O2 -I$(NSCR)/bzip2 -c $< -o $@

# generic rule must come last; explicit ONScripter objects resolve through
# the shorter-stem nscr pattern rule above
$(BUILD)/obj/%.o: $(VILE)/%.cpp
>mkdir -p $(dir $@)
>$(CXX) $(ALLFLAGS) -c $< -o $@

run: $(BUILD)/vile-pc
>$(BUILD)/vile-pc --cwd $(GAME) $(ARGS)

clean:
>rm -rf $(BUILD)

# Header dependencies recorded by DEPFLAGS
-include $(OBJS:.o=.d)
