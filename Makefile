SHELL := /bin/bash
.DELETE_ON_ERROR:
CROSS ?= mips-linux-gnu-
CC := $(CROSS)gcc
ABI := -EL -march=mips32r2 -mabi=32 -mhard-float -mfp64 -mnan=2008
NAME := disc-device-info
APP := card/$(NAME)
SDK := https://raw.githubusercontent.com/linuxct/snowsky-disc-sdk/21708e8606316c3e2087481574c641b23e7831c2
FW := https://raw.githubusercontent.com/linuxct/snowsky-disc-firmware-archive/1eda2e180b2697ed3a9184ac67c79c9ded631c1f/usr/lib
HW := .build/libdisc_hw.so.1
ALSA := .build/libtinyalsa.so.1
SOURCES := .build/display.c .build/include/display.h .build/include/disc_hw.h

.PHONY: all clean
all: $(NAME).zip

$(SOURCES): URL = $(SDK)/$(patsubst .build/%,%,$@)
.build/display.c: SHA := 3ad3be44b52b329a67eaf8c37b0742d647e80307c23061ceba89c6f9ac95411f
.build/include/display.h: SHA := cea217a2645e1d8e024139710bd5f15b7082491b96b6421095e8b956096213d6
.build/include/disc_hw.h: SHA := 04efdc1616ff5a14e76249f88e8f1bde1f71d499e0c70cb9238f0531a6563a9f
$(HW): URL := $(FW)/libdisc_hw.so.1
$(HW): SHA := 5355c7202f3a462dd9dd0e2fcf4f957d3900c318a0b857a1969f66f5c0fd6b5e
$(ALSA): URL := $(FW)/libtinyalsa.so.1.1.1
$(ALSA): SHA := 5d94f6b00d3c4cbd7e4a0141a3e566054eee4ce857c93cb6742a323be3da5b96
$(SOURCES) $(HW) $(ALSA): Makefile
	mkdir -p $(@D)
	curl -fsSL '$(URL)' -o $@.tmp
	echo '$(SHA)  $@.tmp' | sha256sum -c -
	mv $@.tmp $@

$(APP)/$(NAME): main.c $(SOURCES) $(HW) $(ALSA) Makefile
	mkdir -p $(@D)
	$(CC) $(ABI) -std=gnu11 -Os -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 -I.build/include \
		main.c .build/display.c -L.build -Wl,-rpath-link,.build -l:libdisc_hw.so.1 -s -o $@

$(NAME).zip: $(APP)/$(NAME) app.json icon.png
	cp app.json icon.png $(APP)/
	rm -f $@
	cd card && zip -q ../$@ $(NAME)/{app.json,icon.png,$(NAME)}

clean:
	rm -rf .build $(APP) $(NAME).zip $(NAME).zip.sha256
