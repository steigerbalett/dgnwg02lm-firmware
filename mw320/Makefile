# Firmware for the Xiaomi Gateway 2 with the Marvell SDK out of amazon-freertos.
#
#   python3 tools/holen.py   fetches the four other projects, next to this one
#   make
#   make ... INITIAL=1     the initial version: only WLAN setup and update, small
#   make ... EMU=1         for tests/emu.py, without the WLAN part of the SDK
FREMD ?= ../..
AWS ?= $(FREMD)/amazon-freertos
KERNEL ?= $(FREMD)/FreeRTOS-Kernel
LWIP ?= $(FREMD)/lwip
MQTT ?= $(FREMD)/paho.mqtt.embedded-c
VERSION ?= 0.9.10
# updates from the releases of this repo, only with the public key for their signature
# (tools/signieren.py). The tests have a key of their own.
REPO ?= steigerbalett/dgnwg02lm-firmware
SIGN_KEY ?= $(if $(EMU),tests/test_key.h,$(wildcard ../app/src/sign_key.h))
CROSS ?= arm-none-eabi-
# the image contains a date: that of the last change, so that everybody gets the same file
SOURCE_DATE_EPOCH ?= $(shell git log -1 --format=%at -- ../app . 2>/dev/null)
ifneq ($(SOURCE_DATE_EPOCH),)
export SOURCE_DATE_EPOCH
else
unexport SOURCE_DATE_EPOCH
endif
SDK := $(AWS)/vendors/marvell/WMSDK/mw320
SRC := $(SDK)/sdk/src
APP := ../app
CC := $(CROSS)gcc

NAME := dgw$(if $(INITIAL),-initial)$(if $(EMU),-emu)
OUT := out/$(NAME)

# ---- sources ----
ifdef INITIAL
APPSRC := $(addprefix $(APP)/src/,main.c cfg.c led.c sensor.c lux.c web.c ota.c layout.c rescue.c alive.c setup.c \
	name.c util.c)
else
APPSRC := $(wildcard $(APP)/src/*.c) $(wildcard $(APP)/bearssl/src/*/*.c)
endif
OWN := $(APPSRC) $(APP)/board/dgnwg02lm.c $(wildcard src/*.c) $(if $(EMU),tests/fake_wlan.c)
K := $(addprefix $(KERNEL)/,tasks.c queue.c list.c timers.c event_groups.c portable/GCC/ARM_CM4F/port.c)
L := $(wildcard $(LWIP)/src/core/*.c $(LWIP)/src/core/ipv4/*.c $(LWIP)/src/api/*.c) \
	$(LWIP)/src/netif/ethernet.c $(LWIP)/contrib/ports/freertos/sys_arch.c \
	$(if $(INITIAL),,$(LWIP)/src/apps/sntp/sntp.c)
M := $(addprefix $(MQTT)/MQTTPacket/src/,MQTTPacket.c MQTTConnectClient.c MQTTDeserializePublish.c \
	MQTTSerializePublish.c MQTTSubscribeClient.c)
S := $(addprefix $(SRC)/, \
	core/util/wm_utils.c core/util/critical_error.c core/util/panic.c core/util/flash.c \
	core/util/boot_flags.c core/util/hexbin.c core/util/dumphex.c core/util/keystore.c \
	core/util/crc/crc32.c core/util/crc/soft_crc32.c core/util/crc/soft_crc16.c \
	core/mdev/mdev.c core/wmstdio/wmstdio.c core/wmstdio/console.c core/pwrmgr/pwrmgr.c \
	core/wmtime/wmtime.c core/wmtime/swrtc.c core/wmtime/hwrtc.c \
	platform/os/freertos/os.c) \
	$(wildcard $(SRC)/middleware/xz/*.c) \
	$(addprefix $(SRC)/drivers/common/,mdev_crc.c mdev_gpio.c mdev_gpt.c mdev_wdt.c cyccnt.c) \
	$(addprefix $(SRC)/drivers/mw300/,mdev_adc.c mdev_dma.c mdev_iflash.c mdev_pinmux.c mdev_pm.c \
	mdev_rfctrl.c mdev_rtc.c mdev_sdio.c mdev_startup.c mdev_uart.c mdev_ssp.c) \
	$(wildcard $(SRC)/drivers/mw300/lowlevel/*.c)
LIBS := $(addprefix $(SDK)/bin/libs/,$(if $(EMU),,libwlcmgr.a libwifidriver.a) libpsm.a libpart.a)

# ---- options ----
CPU := -mcpu=cortex-m4 -mthumb -mfloat-abi=softfp -mfpu=fpv4-sp-d16
INC := -Iinc -I$(LWIP)/src/include -I$(LWIP)/contrib/ports/freertos/include -I$(KERNEL)/include \
	-I$(KERNEL)/portable/GCC/ARM_CM4F -I$(MQTT)/MQTTPacket/src \
	$(addprefix -I$(SRC)/,. incl incl/libc/arm_gcc incl/sdk incl/sdk/drivers incl/sdk/drivers/wlan \
	incl/sdk/drivers/mw300 incl/sdk/drivers/mw300/regs incl/platform/os/freertos boards)
COMMON := $(CPU) -Os -g -std=gnu11 -ffunction-sections -fdata-sections -fno-strict-aliasing -fcommon \
	-MMD -MP -DMW320 -D__FPU_PRESENT -D_USE_LONG_TIME_T -DSDK_VERSION='"mw320"' \
	-include $(SRC)/incl/autoconf.h $(INC)
# no names of folders of this PC in the image
COMMON += $(foreach d,$(AWS) $(KERNEL) $(LWIP) $(MQTT),-fmacro-prefix-map=$(d)/=)
OWNFLAGS := -Wall -DDGW_VERSION='"$(VERSION)"' $(if $(INITIAL),-DDGW_MINI) -DDGW_REPO='"$(REPO)"' \
	$(if $(SIGN_KEY),-DDGW_SIGN_KEY='"$(abspath $(SIGN_KEY))"') \
	-I$(APP)/src -I$(APP)/bearssl/inc -I$(APP)/bearssl/src
LD := $(SDK)/build/toolchains/arm_gcc/mw300-xip.ld
LDFLAGS := $(CPU) -nostartfiles -specs=nosys.specs -T$(LD) \
	-Wl,--gc-sections,--defsym=_rom_data=64,--defsym=_heap_size=0,-Map=$(OUT)/$(NAME).map \
	-Wl,--wrap,malloc,--wrap,free,--wrap,calloc,--wrap,realloc

# ---- rules ----
# object file: out/<name>/<own|sdk>/<path with _ instead of / and without ..>
objname = $(OUT)/$(1)/$(subst /,_,$(subst ..,,$(2:.c=.o)))
OBJ :=
define rule
$(call objname,$(1),$(2)): $(2) $(OUT)/flags | $(OUT)/$(1)
	$$(CC) $$(COMMON) $(3) -c -o $$@ $$<
OBJ += $(call objname,$(1),$(2))
endef

all: $(OUT)/$(NAME).bin $(OUT)/LIZENZ.txt

$(foreach f,$(OWN),$(eval $(call rule,own,$(f),$$(OWNFLAGS))))
$(foreach f,$(K) $(L) $(M) $(S),$(eval $(call rule,sdk,$(f),-w)))

$(OUT)/own $(OUT)/sdk:
	mkdir -p $@

# other options: build everything again
$(OUT)/flags: FORCE | $(OUT)/own $(OUT)/sdk
	@python3 tools/merken.py $@ $(NAME) $(VERSION) $(SOURCE_DATE_EPOCH) $(REPO) $(SIGN_KEY)

$(OUT)/wlanfw.bin: tools/wlanfw.py | $(OUT)/own
	python3 tools/wlanfw.py $(wildcard $(SDK)/wifi-firmware/mw30x/*.bin) $@

$(OUT)/wlanfw.o: src/wlanfw.S $(OUT)/wlanfw.bin
	$(CC) $(CPU) -Wa,-I$(OUT) -c -o $@ $<

$(OUT)/$(NAME).axf: $(OBJ) $(OUT)/wlanfw.o $(LIBS)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(OUT)/wlanfw.o -Wl,--start-group $(LIBS) -Wl,--end-group
	$(CROSS)size $@

$(OUT)/$(NAME).bin: $(OUT)/$(NAME).axf tools/mkbin.py
	python3 tools/mkbin.py $< $@
	python3 ../tools/check_mrvl.py $@

# belongs to every copy of the finished firmware
$(OUT)/LIZENZ.txt: LIZENZ-BIN.txt tools/lizenz.py fremd.json | $(OUT)/own
	python3 tools/lizenz.py $< $(SDK) $(KERNEL) $(LWIP) $(MQTT) $(if $(INITIAL),1,0) $@

-include $(OBJ:.o=.d)
FORCE:
.PHONY: all FORCE
