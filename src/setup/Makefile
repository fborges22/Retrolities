# Native x64 Windows build of Setup (SETUP64.EXE), using MinGW-w64.
# The other targets are built by the common rules (project.mk).

ROOT := ../..
BUILD := $(ROOT)/build/win64
OBJ_DIR := $(BUILD)/obj/setup
BIN_DIR := $(BUILD)/bin

MINGW_PREFIX ?= x86_64-w64-mingw32-
CC := $(MINGW_PREFIX)gcc
RC := $(MINGW_PREFIX)windres

CPPFLAGS := -DRETRO_WIN64 -DRETRO_BITS=64 -DRETRO_GUI \
            -DWINVER=0x0601 -D_WIN32_WINNT=0x0601 -I. -I$(ROOT)/lib/retro
CFLAGS := -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type
LDLIBS := -lole32 -lshell32 -ladvapi32 -lgdi32 -luser32

SOURCES := core.c inf.c fsys.c wizard.c gui.c syswin.c $(ROOT)/lib/retro/platform.c
OBJECTS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(notdir $(SOURCES)))
RESOURCE := $(OBJ_DIR)/setup.res
TARGET := $(BIN_DIR)/SETUP64.EXE

vpath %.c . $(ROOT)/lib/retro

.PHONY: all win64 clean
all: win64
win64: $(TARGET)

$(OBJ_DIR)/%.o: %.c $(wildcard *.h)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(RESOURCE): setup.rc $(wildcard res/*)
	@mkdir -p $(@D)
	$(RC) -DRETRO_WIN64 -I. -O coff -o $@ $<

$(TARGET): $(OBJECTS) $(RESOURCE)
	@mkdir -p $(BIN_DIR)
	$(CC) -mwindows -static -o $@ $(OBJECTS) $(RESOURCE) $(LDLIBS)

clean:
	rm -rf $(OBJ_DIR) $(TARGET)
