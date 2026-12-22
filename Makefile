SHELL := /bin/bash
.DELETE_ON_ERROR:
CROSS ?= mips-linux-gnu-
CC := $(CROSS)gcc
NAME := disc-device-info
APP := card/$(NAME)
SDK := https://raw.githubusercontent.com/linuxct/snowsky-disc-sdk/21708e8606316c3e2087481574c641b23e7831c2
FW := https://raw.githubusercontent.com/linuxct/snowsky-disc-firmware-archive/1eda2e180b2697ed3a9184ac67c79c9ded631c1f/usr/lib
HW := .build/libdisc_hw.so.1
ALSA := .build/libtinyalsa.so.1
BINARY := $(APP)/$(NAME)
SOURCES := main.c
APP_FLAGS := -I$(CURDIR)/.build/include -L$(CURDIR)/.build -Wl,-rpath-link,$(CURDIR)/.build -l:libdisc_hw.so.1

.PHONY: all clean
all: $(NAME).zip

include ui.mk

.build/include/disc_hw.h: URL := $(SDK)/include/disc_hw.h
.build/include/disc_hw.h: SHA := 04efdc1616ff5a14e76249f88e8f1bde1f71d499e0c70cb9238f0531a6563a9f
$(HW): URL := $(FW)/libdisc_hw.so.1
$(HW): SHA := 5355c7202f3a462dd9dd0e2fcf4f957d3900c318a0b857a1969f66f5c0fd6b5e
$(ALSA): URL := $(FW)/libtinyalsa.so.1.1.1
$(ALSA): SHA := 5d94f6b00d3c4cbd7e4a0141a3e566054eee4ce857c93cb6742a323be3da5b96
.build/include/disc_hw.h $(HW) $(ALSA): Makefile
	mkdir -p $(@D)
	curl -fsSL '$(URL)' -o $@.tmp
	echo '$(SHA)  $@.tmp' | sha256sum -c -
	mv $@.tmp $@

$(APP):
	mkdir -p $@

$(BINARY): .build/include/disc_hw.h $(HW) $(ALSA)

$(NAME).zip: $(APP)/$(NAME) app.json icon.png
	cp app.json icon.png $(APP)/
	rm -f $@
	cd card && zip -q ../$@ $(NAME)/{app.json,icon.png,$(NAME),licenses/{LICENSE,FTL.TXT,OFL.txt,LVGL.txt,lv_drivers.txt}}

clean:
	rm -rf .build $(APP) $(NAME).zip $(NAME).zip.sha256
