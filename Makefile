# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Native build (host GStreamer, for tests):   make libdovi && make && make test integration
# Cross build for LG webOS (in the container): scripts/cross-build.sh, see README.

VERSION    := 0.1.0
CC         ?= cc
PKG_CONFIG ?= pkg-config
BUILD      ?= build/native
DOVI       ?= $(CURDIR)/$(BUILD)/libdovi

CFLAGS     ?= -O2 -g
CFLAGS     += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -fPIC \
              -DPACKAGE_VERSION=\"$(VERSION)\" -Isrc -I$(DOVI)/include \
              -DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_56 -DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_56
GST_CFLAGS := $(shell $(PKG_CONFIG) --cflags gstreamer-1.0)
GST_LIBS   := $(shell $(PKG_CONFIG) --libs gstreamer-1.0)
DOVI_LIBS   = $(DOVI)/lib/libdovi.a -lpthread -ldl -lm

PLUGIN     := $(BUILD)/libgstdovil5fix.so
UNIT       := $(BUILD)/test_l5fix

.PHONY: all libdovi test integration check clean

all: $(PLUGIN)

libdovi: $(DOVI)/lib/libdovi.a

$(DOVI)/lib/libdovi.a:
	scripts/build-libdovi.sh $(DOVI)

$(PLUGIN): src/gstdovil5fix.c src/l5fix.c src/l5fix.h $(DOVI)/lib/libdovi.a
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(GST_CFLAGS) -shared -o $@ src/gstdovil5fix.c src/l5fix.c \
		$(GST_LIBS) $(DOVI_LIBS) -Wl,--no-undefined -Wl,--exclude-libs,ALL

$(UNIT): tests/test_l5fix.c src/l5fix.c src/l5fix.h $(DOVI)/lib/libdovi.a
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_l5fix.c src/l5fix.c $(DOVI_LIBS)

test: $(UNIT)
	./$(UNIT)

integration: $(PLUGIN)
	tests/integration.sh $(BUILD)

check: test integration

clean:
	rm -rf build
