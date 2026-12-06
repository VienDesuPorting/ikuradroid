LOCAL_PATH := $(call my-dir)
VILE_LOCAL_PATH := $(LOCAL_PATH)
###########################

include $(CLEAR_VARS)

LOCAL_MODULE := ikuradroid

LOCAL_C_INCLUDES := $(LOCAL_PATH)/$(APP_SUBDIR) \
        $(LOCAL_PATH) \
        $(LOCAL_PATH)/../sdl/include \
        $(LOCAL_PATH)/nscr/onscripter \
        $(LOCAL_PATH)/nscr \
        $(LOCAL_PATH)/../sdl_ttf/include \
        $(LOCAL_PATH)/../sdl_image \
        $(LOCAL_PATH)/../sdl_gfx \
        $(LOCAL_PATH)/engine \
        $(LOCAL_PATH)/dialogs \
        $(LOCAL_PATH)/widgets \
        $(LOCAL_PATH)/common \
        $(LOCAL_PATH)/tlove

LOCAL_EXPORT_C_INCLUDES := $(LOCAL_C_INCLUDES)

LOCAL_SRC_FILES := \
        $(subst $(LOCAL_PATH)/,, \
        $(wildcard $(LOCAL_PATH)/*.cpp)\
        $(wildcard $(LOCAL_PATH)/bgi/*.cpp)\
        $(wildcard $(LOCAL_PATH)/common/*.cpp)\
    $(wildcard $(LOCAL_PATH)/crowd/*.cpp) \
    $(wildcard $(LOCAL_PATH)/crowd/tokimeki/*.cpp) \
    $(wildcard $(LOCAL_PATH)/crowd/xchange1/*.cpp) \
    $(wildcard $(LOCAL_PATH)/crowd/xchange3/*.cpp) \
    $(wildcard $(LOCAL_PATH)/cware/*.cpp) \
    $(wildcard $(LOCAL_PATH)/cware/dividead/*.cpp) \
        $(wildcard $(LOCAL_PATH)/dialogs/*.cpp)\
    $(wildcard $(LOCAL_PATH)/engine/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/catgirl/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/Heartdr/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/virgin/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/crescendo/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/hitomi/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/idols/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/kana/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/kanaoka/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/sagara/*.cpp) \
    $(wildcard $(LOCAL_PATH)/ikura/snow/*.cpp) \
        $(wildcard $(LOCAL_PATH)/jast/*.cpp)\
        $(wildcard $(LOCAL_PATH)/media/*.cpp)\
        $(wildcard $(LOCAL_PATH)/res/*.cpp)\
        $(wildcard $(LOCAL_PATH)/res/archives/*.cpp)\
        $(wildcard $(LOCAL_PATH)/res/converters/*.cpp)\
        $(wildcard $(LOCAL_PATH)/testing/*.cpp)\
        $(wildcard $(LOCAL_PATH)/tlove/*.cpp)\
        $(wildcard $(LOCAL_PATH)/widgets/*.cpp)\
        $(wildcard $(LOCAL_PATH)/will/*.cpp)\
        $(wildcard $(LOCAL_PATH)/will/critical/*.cpp) \
        $(wildcard $(LOCAL_PATH)/will/lmm/*.cpp) \
        $(wildcard $(LOCAL_PATH)/will/yume/*.cpp) \
        $(wildcard $(LOCAL_PATH)/will/princess/*.cpp) \
        $(wildcard $(LOCAL_PATH)/will/starry/*.cpp) \
        $(wildcard $(LOCAL_PATH)/windy/*.cpp)\
        $(wildcard $(LOCAL_PATH)/windy/mayclub/*.cpp)\
        $(wildcard $(LOCAL_PATH)/windy/nocturnal/*.cpp))

# nscr must go through --whole-archive: every engine object is pulled
# transitively anyway, but ons_title.o (the JNI bridge behind the
# library tile-name probe) is reached only through the dynamic JNI
# lookup, which the static linker never sees - a plain archive link
# drops that member and Java throws UnsatisfiedLinkError at probe time.
LOCAL_WHOLE_STATIC_LIBRARIES := nscr
# openbgi-core must stay before SDL2: the host objects it carries
# (openbgi_host.c) reference SDL2, and a plain archive link only pulls
# members that satisfy still-undefined symbols.
LOCAL_STATIC_LIBRARIES := xbrz openbgi-core SDL2 SDL2_image SDL2_ttf SDL2_gfx SDL2_mixer
# openbgi-core and SDL2_ttf both carry FreeType 2.4.12 objects (the
# same tree, the same recipe). There is no ndk-build link-group knob
# and none is needed: plain archive semantics already keep one copy of
# FreeType in the .so - a member is pulled only to satisfy an undefined
# symbol, so once either archive's copy defines the FT_* set, the
# identical members of the other archive are never pulled, and
# duplicate definitions cannot happen.
LOCAL_LDLIBS := -ldl -llog -lz -lGLESv1_CM -lGLESv2
LOCAL_CFLAGS := -DVILE_ARCH_LINUX

include $(BUILD_SHARED_LIBRARY)

# Both modules live two levels below jni/. all-subdir-makefiles only
# walks one level, so their module definitions must be included
# explicitly after the main shared library has been declared.
include $(VILE_LOCAL_PATH)/external/xbrz/Android.mk

# ONScripter-Droid: the nscr/bzip2 module definitions live
# in nscr/Android.mk, two levels below jni/. Keep this after the
# main shared library: the included file resets LOCAL_PATH.
include $(VILE_LOCAL_PATH)/nscr/Android.mk

# OpenBGI (BGI/Ethornell): the vendored public core + FreeType + the
# embedded API host, in bgi/Android.mk. Keep this after the main
# shared library as well: the included file resets LOCAL_PATH.
include $(VILE_LOCAL_PATH)/bgi/Android.mk
