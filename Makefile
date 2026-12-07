BLOCKSDS ?= /opt/wonderful/thirdparty/blocksds/core
BLOCKSDSEXT ?= /opt/wonderful/thirdparty/blocksds/external
NAME := DSiSSH
GAME_TITLE := DSiSSH
GAME_SUBTITLE := SSH terminal
GAME_AUTHOR := AdetsGithub
ARM7ELF := $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi_maxmod.elf
INCLUDEDIRS := include build/deps/include
LIBS := -lssh2 -lmbedcrypto -ldswifi9 -lnds9
LIBDIRS := build/deps $(BLOCKSDSEXT)/mbedtls $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds
CFLAGS += -std=gnu11 -Wextra
LDFLAGS += -Wl,--wrap=dldiGetInternal -Wl,--wrap=cothread_set_priority
ifeq ($(DSISSH_DEV),1)
NAME := DSiSSH-dev
SOURCEDIRS := source third_party/dsidev/src third_party/dsidev/third_party/hbmenu build/dev-loader-assets
INCLUDEDIRS += third_party/dsidev/include third_party/dsidev/third_party/hbmenu build/dev-loader
DEFINES += -DDSISSH_DEV_AGENT -D_NO_BOOTSTUB_
endif
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
