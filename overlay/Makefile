# Switch 2 only: make ounce. build.sh puts libultrahand in lib/ and packs data/chests.bin first.
.SUFFIXES:

ifeq ($(strip $(DEVKITPRO)),)
$(error "DEVKITPRO is not set")
endif

TOPDIR ?= $(CURDIR)
include $(TOPDIR)/lib/libultrahand/ultrahand_rules.mk

APP_TITLE   := Nearest Chests
APP_AUTHOR  := Link Notes
APP_VERSION := 0.4.5
TARGET      := nearest-chests
BUILD       := build
SOURCES     := source
INCLUDES    := source link
DATA        := data
NO_ICON     := 1

include $(TOPDIR)/lib/libultrahand/ultrahand.mk

ARCH := -march=armv8-a+simd+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS := -Wall -Os -ffunction-sections -fdata-sections -flto -fno-strict-aliasing \
          -fomit-frame-pointer $(ARCH) $(DEFINES)
CFLAGS += $(INCLUDE) -D__SWITCH__ -DAPP_VERSION="\"$(APP_VERSION)\""

CXXFLAGS := $(CFLAGS) -std=c++23 -fno-exceptions -fno-rtti -fno-unwind-tables \
            -fno-asynchronous-unwind-tables -Wno-dangling-else
ASFLAGS  := $(ARCH)
LDFLAGS   = -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -Wl,-Map,$(notdir $*.map) \
            -Wl,--gc-sections -Wl,--as-needed -Wl,-wrap,__cxa_throw \
            -Wl,-wrap,_Unwind_Resume -Wl,-wrap,__gxx_personality_v0

LIBS := -lcurl -lz -lminizip -lmbedtls -lmbedx509 -lmbedcrypto -lnx

include $(TOPDIR)/lib/libultrahand/ultrahand_switch2.mk

LIBDIRS := $(PORTLIBS_SWITCH2) $(PORTLIBS) $(LIBNX)

include $(TOPDIR)/lib/libultrahand/ultrahand_overlay.mk
