LOCAL_PATH := $(call my-dir)

# xBRZ 1.9 (Zenju, GPLv3) - the post-compose upscaler kernel called by
# EDL_ScaleXBRZ in common/edl_gfx.cpp. The kernel needs C++17
# (std::clamp, generic lambdas) while the 2015-era engine core stays
# on -std=gnu++11 (Application.mk), so it builds as its own module at
# its own standard. The public header is plain C++11, so the core
# keeps including it directly.
include $(CLEAR_VARS)

LOCAL_MODULE := xbrz

LOCAL_CPPFLAGS := -std=gnu++17

LOCAL_SRC_FILES := xbrz.cpp

include $(BUILD_STATIC_LIBRARY)
