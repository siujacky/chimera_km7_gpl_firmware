# SPDX-License-Identifier: GPL-3.0-or-later
# Build system for Chimera KM7 Open-Source GPLv3 8051 Firmware, Linux CLI & Web UI

SDCC      ?= sdcc
CC        ?= gcc
PYTHON    ?= python3
SINOWISP  ?= $(shell if [ -x ../bin/sinowisp ]; then echo ../bin/sinowisp; else echo sinowisp; fi)

BUILD_DIR := build
FW_SRCS   := firmware/main.c firmware/usb.c firmware/rgb.c firmware/keymap.c firmware/keepawake.c firmware/nvm.c firmware/typer.c firmware/security.c firmware/macro.c
FW_HDRS   := firmware/sh68f903a.h firmware/protocol.h firmware/keymap.h firmware/rgb.h firmware/usb.h firmware/keepawake.h firmware/nvm.h firmware/typer.h firmware/security.h firmware/macro.h
FW_OBJS   := $(patsubst firmware/%.c,$(BUILD_DIR)/%.rel,$(FW_SRCS))

SDCC_FLAGS := -mmcs51 --model-small --std-c11 --opt-code-size --max-allocs-per-node 15000 \
              --code-size 25088 --xram-loc 0x0000 --xram-size 0x1000

STOCK_FW  := ../chimera_km7_firmware.bin
STOCK_BL  := ../chimera_km7_bootloader.bin
OUT_PREF  := $(BUILD_DIR)/chimera_km7_gpl
CLI_BIN   := $(BUILD_DIR)/chimera-km7-ctl

.PHONY: all firmware cli check flash restore-stock web clean

all: firmware cli

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.rel: firmware/%.c $(FW_HDRS) | $(BUILD_DIR)
	$(SDCC) -c $(SDCC_FLAGS) -I firmware $< -o $@

$(BUILD_DIR)/firmware.ihx: $(FW_OBJS)
	$(SDCC) $(SDCC_FLAGS) $(FW_OBJS) -o $@

firmware: $(BUILD_DIR)/firmware.ihx
	$(PYTHON) tools/make_image.py $(BUILD_DIR)/firmware.ihx firmware/keymap.c $(STOCK_BL) $(OUT_PREF)
	$(PYTHON) tools/embed_firmware_html.py $(OUT_PREF)_isp.bin $(OUT_PREF)_isp.hex readme.html

cli: $(CLI_BIN)

$(CLI_BIN): cli/chimera-km7-ctl.c firmware/protocol.h | $(BUILD_DIR)
	$(CC) -O2 -std=c11 -Wall -Wextra -Werror cli/chimera-km7-ctl.c -o $@

check: all
	$(PYTHON) tools/sim_verify.py $(BUILD_DIR)/firmware.ihx $(OUT_PREF)_jtag_32k.hex $(OUT_PREF)_isp.bin
	$(PYTHON) tools/webcam_map_leds.py --self-test

flash: check
	$(SINOWISP) write --force \
		--platform sh68f881 \
		--vendor_id 0x3402 \
		--product_id 0x0301 \
		--isp_iface_num 1 \
		--isp_report_id 5 \
		$(OUT_PREF)_isp.bin

restore-stock:
	$(SINOWISP) write --force \
		--platform sh68f881 \
		--vendor_id 0x3402 \
		--product_id 0x0301 \
		--isp_iface_num 1 \
		--isp_report_id 5 \
		$(STOCK_FW)

web:
	$(PYTHON) gui/chimera_km7_ui.py --web

clean:
	rm -rf $(BUILD_DIR)
