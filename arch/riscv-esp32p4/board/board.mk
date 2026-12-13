# Board profile of the ESP32-P4 build: the Guition JC1060P470C.
#
# Keep the board identifiers used by the Guition development images.

# Distribution preset for the GPIO0-reset JC1060 wiring. The JD9165
# variant is selected at boot. Keep standalone and recovery builds separate.
P4_PROFILE ?= custom
ifeq ($(P4_PROFILE),guition)
P4_BOARD ?= jc1060p470c-v2
P4_PANEL ?= auto
P4_BOARD_FLASH_MIB ?= 16
P4_FLASH_LAYOUT ?= ab
P4_SYSTEM_VOLUME ?= sd
P4_WIFI ?= 1
P4_AB_IMAGE_LIMIT ?= 0x500000
ifneq ($(P4_BOARD):$(P4_PANEL):$(P4_BOARD_FLASH_MIB):$(P4_FLASH_LAYOUT),jc1060p470c-v2:auto:16:ab)
$(error The Guition distribution requires JC1060 V2 wiring, automatic panel selection and 16 MiB A/B flash)
endif
ifneq ($(P4_SYSTEM_VOLUME):$(P4_WIFI):$(P4_AB_IMAGE_LIMIT),sd:1:0x500000)
$(error The Guition distribution requires SD, Wi-Fi and 5 MiB OTA slots)
endif
else ifneq ($(P4_PROFILE),custom)
$(error Unsupported P4_PROFILE '$(P4_PROFILE)')
endif

P4_BOARD ?= jc1060p470c-v2

ifneq ($(filter jc1060p470c jc1060wp470c,$(P4_BOARD)),)
$(error P4_BOARD=$(P4_BOARD) is ambiguous: use jc1060p470c-v1 (old panel) or jc1060p470c-v2 (new panel))
endif

ifeq ($(P4_BOARD),jc1060p470c-v1)
P4_BOARD_CPPFLAGS := -DP4_BOARD_JC1060P470C=1 -DP4_JC1060_PANEL_V1=1
else ifeq ($(P4_BOARD),jc1060p470c-v2)
P4_BOARD_CPPFLAGS := -DP4_BOARD_JC1060P470C=1 -DP4_JC1060_PANEL_V2=1
else
$(error Unsupported ESP32-P4 board '$(P4_BOARD)'; supported: jc1060p470c-v1, jc1060p470c-v2)
endif

# Panel selection is independent of board wiring (C6, SDIO, audio).
# Keep existing fixed profiles reproducible. Auto targets GPIO0-reset boards.
P4_PANEL ?= board
ifeq ($(P4_PANEL),auto)
P4_BOARD_CPPFLAGS += -DP4_JD9165_AUTO=1
else ifneq ($(P4_PANEL),board)
$(error P4_PANEL must be board or auto)
endif
P4_BOARD_PANEL_TABLE := jd9165_init
# The board's wiring code in esp32p4board.resource (board/jc1060p470c.c).
P4_BOARD_SETUP := jc1060p470c
# The GT911 runs from its own ROM; nothing to install. The portable driver
# (workbench/hidds/gt911) goes into the package and esp32p4board.resource
# wires it up.
P4_BOARD_TOUCH_MODULE := gt911
P4_BOARD_TOUCH_FW_FILENAME :=

# The V2 routes all four C6 data lines and runs 40 MHz after SDIO
# negotiation. Storage and radio must agree on the shared source divider.
ifeq ($(P4_BOARD)-$(P4_WIFI),jc1060p470c-v2-1)
ifeq ($(filter 0,$(P4_WIFI_HOSTED_OWNER) $(P4_WIFI_HOSTED_INIT) $(P4_WIFI_SDIO_SETUP)),)
P4_WIFI_SDIO_HIGH_SPEED_TEST ?= 1
P4_WIFI_SDIO_4BIT_TEST ?= 1
endif
endif

# Where the system volume comes from: the self-contained recovery image in
# flash, or the desktop image on the SD card (image/mmakefile.src).
P4_SYSTEM_VOLUME ?= flash
ifneq ($(words $(P4_SYSTEM_VOLUME)),1)
$(error P4_SYSTEM_VOLUME must be exactly one of: flash, sd)
endif
ifeq ($(filter flash sd,$(P4_SYSTEM_VOLUME)),)
$(error Unsupported P4_SYSTEM_VOLUME '$(P4_SYSTEM_VOLUME)'; supported: flash, sd)
endif
ifeq ($(P4_SYSTEM_VOLUME),sd)
ifneq ($(P4_BOARD):$(P4_FLASH_LAYOUT):$(P4_WIFI),jc1060p470c-v2:ab:1)
$(error P4_SYSTEM_VOLUME=sd requires P4_BOARD=jc1060p470c-v2 P4_FLASH_LAYOUT=ab P4_WIFI=1)
endif
endif
# The recovery volume, which flashdisk.device serves (board/flash_layout.h).
P4_BOARD_FLASHDISK_SIZE_BYTES := 0x5c0000

# The package file name follows the radio option, so that a tree built
# with and without P4_WIFI cannot mix the two.
P4_BSP_SUFFIX := $(if $(filter 1,$(P4_WIFI)),-wifi)

# Physical flash capacity, for esptool and the flash layout checks.
P4_BOARD_FLASH_MIB ?= 16
ifneq ($(words $(P4_BOARD_FLASH_MIB)),1)
$(error P4_BOARD_FLASH_MIB must be one of 8, 16, or 32)
endif
P4_BOARD_FLASH_SIZE := $(P4_BOARD_FLASH_MIB)MB
P4_BOARD_CPPFLAGS += -DP4_BOARD_FLASH_MIB=$(P4_BOARD_FLASH_MIB)
P4_BOARD_REV_MIN := 100
P4_BOARD_REV_MAX := 199
# The factory layout retains its separate BSP image.
P4_BOARD_BSP_LIMIT := 0x400000

P4_FLASH_LAYOUT ?= factory
ifeq ($(P4_FLASH_LAYOUT),ab)
ifeq ($(filter 8 16 32,$(P4_BOARD_FLASH_MIB)),)
$(error Unsupported P4_BOARD_FLASH_MIB '$(P4_BOARD_FLASH_MIB)' for the A/B layout; supported: 8, 16, 32)
endif
P4_BOARD_CPPFLAGS += -DP4_FLASH_LAYOUT_AB=1
# Bound the combined application by the smaller of the two OTA slots.
P4_AB_IMAGE_LIMIT ?= 0x500000
P4_BOARD_CORE_LIMIT ?= $(P4_AB_IMAGE_LIMIT)
else ifneq ($(P4_FLASH_LAYOUT),factory)
$(error Unsupported ESP32-P4 flash layout '$(P4_FLASH_LAYOUT)')
else
ifneq ($(P4_BOARD_FLASH_MIB),16)
$(error The factory layout supports only P4_BOARD_FLASH_MIB=16; use P4_FLASH_LAYOUT=ab for 8 or 32 MiB)
endif
P4_BOARD_CORE_LIMIT ?= 0x100000
endif

ifeq ($(P4_PROFILE),guition)
ifneq ($(P4_BOARD_CORE_LIMIT):$(P4_BOARD_FLASH_SIZE),0x500000:16MB)
$(error Guition image size or slot limit mismatch)
endif
endif

# mmake does not invalidate objects when the board CPP flags change. Bind
# real build trees to one board once; profile-inspection Make snippets have
# no TOP. Other targets also visit these public headers through
# includes-copy. Their build trees must not acquire an ESP32-P4 identity.
ifeq ($(AROS_TARGET_ARCH)-$(AROS_TARGET_CPU),esp32p4-riscv)
ifneq ($(strip $(TOP)),)
P4_BUILD_PROFILE_CHECK := $(shell $(PYTHON) "$(SRCDIR)/arch/riscv-esp32p4/tools/check-build-profile.py" "$(TOP)" "$(P4_BOARD)" "$(P4_FLASH_LAYOUT)" --flash-mib "$(P4_BOARD_FLASH_MIB)" --panel "$(P4_PANEL)" --profile "$(P4_PROFILE)" 2>&1)
ifneq ($(strip $(P4_BUILD_PROFILE_CHECK)),OK)
$(error $(P4_BUILD_PROFILE_CHECK))
endif
endif
endif
