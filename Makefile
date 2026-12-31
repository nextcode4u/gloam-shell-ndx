BLOCKSDS ?= /opt/blocksds/core
BLOCKSDSEXT ?= /opt/blocksds/external
# Resolve TLS platform calls through libnds before libc fallback stubs.
LIBS := -lmbedtls -lmbedx509 -lmbedcrypto -ldswifi9 -lnds9
LIBDIRS := $(BLOCKSDS)/libs/dswifi build/mbedtls
LDFLAGS += -Wl,--wrap=vramDefault -Wl,-e,gloam_start
NAME := gloam-shell-ndx
GAME_TITLE := Gloam Shell NDX
GAME_SUBTITLE := DSi SD frontend
GAME_AUTHOR := Gloam Shell NDX
GAME_ICON := forwarder/icon.png
SOURCEDIRS := arm9/source third_party/lodepng
INCLUDEDIRS := common/include arm9/include third_party/lodepng third_party/stb $(BLOCKSDS)/libs/version/include
ARM7ELF := build/frontend-arm7.elf
DEFINES := -DFRONTEND_DECODE_PROGRESS -DLODEPNG_NO_COMPILE_ENCODER -DLODEPNG_NO_COMPILE_ANCILLARY_CHUNKS
CFLAGS := -g -Wextra -Werror=implicit-function-declaration
# The SDK discovers sources with find. Pin their order so extracting the source
# ZIP on a different filesystem cannot change linker order and the ROM hash.
# override keeps the SDK's later += discovery from appending duplicates.
override SOURCES_S := $(sort $(shell find -L $(SOURCEDIRS) -name "*.s") common/source/wifi_lock.s)
override SOURCES_C := $(sort $(shell find -L $(SOURCEDIRS) -name "*.c"))
override SOURCES_CPP := $(sort $(shell find -L $(SOURCEDIRS) -name "*.cpp"))
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

# Keep source-archive and release builds reproducible. Only dev builds carry a revision.
.PHONY: dev
dev:
	@rev=$$(git rev-parse --short=8 HEAD) && $(MAKE) BUILD_REVISION=$$rev

REV_STAMP := build/compiler-profile/revision-$(if $(BUILD_REVISION),$(BUILD_REVISION),release).stamp
$(REV_STAMP):
	@mkdir -p $(@D)
	@rm -f build/compiler-profile/revision-*.stamp
	@touch $@
REV_OBJECTS := $(addprefix build/$(NAME)/arm9/source/,settings.c.o diagnostics.c.o)
$(REV_OBJECTS): $(REV_STAMP)
ifneq ($(BUILD_REVISION),)
$(REV_OBJECTS): private CFLAGS += -DGLOAM_REVISION=\"$(BUILD_REVISION)\"
endif

# An SDK switch can leave older object files newer than the new SDK headers.
SDK_STAMP := build/compiler-profile/sdk-$(strip $(file <$(BLOCKSDS)/version.txt)).stamp
$(SDK_STAMP):
	@mkdir -p $(@D)
	@rm -f build/compiler-profile/sdk-*.stamp
	@touch $@
$(OBJS_SOURCES) build/arm7/main.o build/arm7/sdmmc.twl.c.o build/homebrew-loader/load.bin: $(SDK_STAMP)

# Verify/build the pinned HTTPS libraries before compiling their consumers.
# The builder preserves output mtimes when the verified build is unchanged.
MBEDTLS_OFFLINE ?= 0
.PHONY: mbedtls
mbedtls:
	python3 tools/build_mbedtls.py --blocksds "$(BLOCKSDS)" --toolchain "$(ARM_NONE_EABI_PATH)" $(if $(filter 1,$(MBEDTLS_OFFLINE)),--offline)
MBEDTLS_LIBRARIES := $(addprefix build/mbedtls/lib/,libmbedtls.a libmbedx509.a libmbedcrypto.a)
$(OBJS_SOURCES): | mbedtls
$(MBEDTLS_LIBRARIES): | mbedtls
$(ELF): $(MBEDTLS_LIBRARIES)

# Optional size experiment for configuration/launch paths. Rendering, image/text
# decoding and directory sorting retain the SDK's speed optimization.
SIZE_OPTIMIZE_COLD ?= 0
ifneq ($(SIZE_OPTIMIZE_COLD),0)
ifneq ($(SIZE_OPTIMIZE_COLD),1)
$(error SIZE_OPTIMIZE_COLD must be 0 or 1)
endif
endif
COLD_MODULES := arguments association_editor bootstrap cheat_backend cheat_editor cheats \
    configuration configuration_reset dashboard diagnostics dsiware game_editor game_options \
    homebrew installed_titles item_preferences launch localization picker preferences scummvm \
    settings startup system_catalog system_routes tabs update_checker update_transport
COLD_OBJECTS := $(addprefix build/$(NAME)/arm9/source/,$(addsuffix .c.o,$(COLD_MODULES)))
COLD_PROFILE := build/compiler-profile/cold-$(SIZE_OPTIMIZE_COLD).stamp
$(COLD_PROFILE):
	@mkdir -p $(@D)
	@rm -f build/compiler-profile/cold-0.stamp build/compiler-profile/cold-1.stamp
	@touch $@
$(COLD_OBJECTS): $(COLD_PROFILE) Makefile
$(COLD_OBJECTS): CFLAGS += -DFRONTEND_COLD_SIZE=$(SIZE_OPTIMIZE_COLD)
ifeq ($(SIZE_OPTIMIZE_COLD),1)
$(COLD_OBJECTS): CFLAGS += -Os
endif

$(ELF): Makefile

$(ROM): $(ARM7ELF) $(GAME_ICON)

# The driver override below is pinned to BlocksDS 1.25.0. Review it when upgrading.
# Hardware releases use upstream SD commands; legacy emulator workarounds are opt-in.
MELONDS_SD_COMPAT ?= 0
ifneq ($(MELONDS_SD_COMPAT),0)
ifneq ($(MELONDS_SD_COMPAT),1)
$(error MELONDS_SD_COMPAT must be 0 or 1)
endif
endif

# These custom ARM7 objects are outside the SDK's normal build directory.
# Invalidate them on a mode switch, including switching back without clean.
ARM7_CONFIG := build/arm7/sd-compat-$(MELONDS_SD_COMPAT).stamp
$(ARM7_CONFIG):
	@mkdir -p $(@D)
	@rm -f build/arm7/sd-compat-0.stamp build/arm7/sd-compat-1.stamp
	@touch $@

ARM7_FLAGS := -g -Os -mthumb -mcpu=arm7tdmi -ffunction-sections -fdata-sections \
    -specs=$(BLOCKSDS)/sys/crts/ds_arm7.specs -I$(BLOCKSDS)/libs/libnds/include -Ithird_party/libnds -Icommon/include \
    -DFRONTEND_MELONDS_SD_COMPAT=$(MELONDS_SD_COMPAT) -DUSE_DSWIFI \
    -I$(BLOCKSDS)/libs/dswifi/include -I$(BLOCKSDS)/libs/version/include

build/arm7/main.o: arm7/source/main.c common/include/hardware_protocol.h Makefile $(ARM7_CONFIG)
	@mkdir -p $(@D)
	$(ARM_NONE_EABI_PATH)arm-none-eabi-gcc $(ARM7_FLAGS) -c $< -o $@

build/arm7/sdmmc.twl.c.o: third_party/libnds/sdmmc_compat.twl.c third_party/libnds/common/libnds_internal.h Makefile $(ARM7_CONFIG)
	@mkdir -p $(@D)
	$(ARM_NONE_EABI_PATH)arm-none-eabi-gcc $(ARM7_FLAGS) -c $< -o $@

# The shared DSWifi gate must use the same representation on both CPUs.
build/arm7/wifi_lock.o: common/source/wifi_lock.s Makefile $(SDK_STAMP)
	@mkdir -p $(@D)
	$(ARM_NONE_EABI_PATH)arm-none-eabi-gcc $(ARM7_FLAGS) -c $< -o $@

$(ARM7ELF): build/arm7/main.o build/arm7/sdmmc.twl.c.o build/arm7/wifi_lock.o
	$(ARM_NONE_EABI_PATH)arm-none-eabi-gcc -mthumb -mcpu=arm7tdmi \
		-specs=$(BLOCKSDS)/sys/crts/ds_arm7.specs \
		-L$(BLOCKSDS)/libs/libnds/lib -L$(BLOCKSDS)/libs/dswifi/lib \
        -o $@ $^ -Wl,--start-group -ldswifi7 -lnds7 -lc -Wl,--end-group

LOADER_INPUTS := $(shell find third_party/nds-bootloader -type f)
build/homebrew-loader/load.bin: $(LOADER_INPUTS) tools/build_homebrew_loader.py
	python3 tools/build_homebrew_loader.py --blocksds $(BLOCKSDS) --tools $(ARM_NONE_EABI_PATH)

build/$(NAME)/arm9/source/loader_data.s.o: build/homebrew-loader/load.bin

# The SDK cleans the parent's entire build directory, but not the forwarder.
.PHONY: clean-forwarder
clean: clean-forwarder
clean-forwarder:
	$(MAKE) -C forwarder clean

# Optional DSi Menu return tile is bundled in development SD packages.
.PHONY: forwarder
all: forwarder
forwarder: $(ARM7ELF)
	$(MAKE) -C forwarder
	python3 tools/build_forwarder.py --package-only

# Generated archives stay under dist/; dependencies are fetched into build/.
.PHONY: sd
sd:
	python3 tools/build_release.py

# Optional emulator/player overlay, with matching source and license companions.
.PHONY: addons addons-check addons-pinned
addons:
	python3 tools/build_addons.py

addons-check:
	python3 tools/prepare_addons_release.py --check-only

addons-pinned:
	python3 tools/build_addons.py --pinned
