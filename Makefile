.DEFAULT_GOAL := all
# AS5 - build rules (this project started as Next-Gen Launcher 1.00)
# Layout follows the OpenOrbis PS4 Toolchain sample Makefiles (clang + ld.lld -> create-fself -> create-gp4 -> PkgTool.Core).

TITLE      := AS5
# AS5_VERSION is the single source of truth for the version. Everything else is derived:
#   - the in-app version label and the updater (-DAS5_VERSION_STRING, see src/version.h)
#   - param.sfo APP_VER and VERSION: MAJOR.MINOR.PATCH -> MM.mp, e.g. 2.1.2 -> 02.12
#   - the GitHub release title written by CI (make -s print-AS5_VERSION)
AS5_VERSION := 2.2.6-dev
VERSION    := $(shell echo '$(AS5_VERSION)' | sed -nE 's/^v?([0-9]+)\.([0-9])\.([0-9])([-+].*)?$$/\1 \2\3/p' | awk '{ printf "%02d.%s", $$1, $$2 }')
ifeq ($(VERSION),)
$(error AS5_VERSION '$(AS5_VERSION)' must be MAJOR.MINOR.PATCH with a one-digit minor and patch, e.g. 2.1.2-dev)
endif
# Source commit compiled into the app (Settings > About, /data/AS5/detect.log) so a
# PKG on the console can be matched to its commit: GITHUB_SHA in CI, else git.
AS5_COMMIT := $(shell sha="$${GITHUB_SHA:-$$(git rev-parse HEAD 2>/dev/null)}"; echo "$$sha" | tr -cd '0-9a-f' | cut -c1-12)
ifeq ($(AS5_COMMIT),)
AS5_COMMIT := unknown
endif
TITLE_ID   := NGLN00001
CONTENT_ID := IV0000-NGLN00001_00-NGLAUNCHER000000
USE_SQLITE ?= 1

# The title ID and content ID are kept from 1.00 so AS5 installs as an update.

# Libraries linked into the ELF (SceAudioOut is new in AS5 for its sounds).
LIBS := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lScePad -lSceSystemService -lSceAudioOut -lSceNet -lSceSsl -lSceHttp -lSceSysmodule

TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
TOOLBIN   := $(TOOLCHAIN)/bin/linux
INTDIR    := build/obj
CC        := clang
CXX       := clang++
LD        := ld.lld

CPPFILES := $(wildcard src/*.cpp)
OBJS     := $(patsubst src/%.cpp,$(INTDIR)/%.o,$(CPPFILES))
DEFS     := -DAS5_VERSION_STRING='"$(AS5_VERSION)"' -DAS5_APP_VER='"$(VERSION)"' -DAS5_BUILD_COMMIT='"$(AS5_COMMIT)"'
ifeq ($(USE_SQLITE),1)
OBJS     += $(INTDIR)/sqlite3.o
DEFS     += -DNGL_USE_SQLITE=1
endif

CFLAGS   := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -O2 -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -Ithird_party $(DEFS)
# gnu++17 (not c++17): strict ISO mode hides POSIX/BSD names such as nanosleep,
# CLOCK_MONOTONIC and gmtime_r in the toolchain libc headers, which breaks libc++.
CXXFLAGS := $(CFLAGS) -isystem $(TOOLCHAIN)/include/c++/v1 -std=gnu++17 -D_DEFAULT_SOURCE -D_BSD_SOURCE
SQLITE_FLAGS := -DSQLITE_ENABLE_DESERIALIZE -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_WAL -DSQLITE_MAX_MMAP_SIZE=0 -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_TEMP_STORE=3 -w
LDFLAGS  := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

PKGFILES = eboot.bin sce_sys/param.sfo sce_sys/icon0.png $(wildcard sce_sys/pic1.png) $(wildcard sce_sys/about/right.sprx) $(wildcard sce_module/*.prx) $(wildcard assets/fonts/*) $(wildcard assets/audio/*/*.wav) $(wildcard assets/autorun/*.lua)

.PHONY: all clean clean-build force-sfo check-paths

# make -s print-AS5_VERSION, print-VERSION, print-TITLE_ID, print-CONTENT_ID, print-AS5_COMMIT (used by CI)
print-%:
	@echo '$($*)'

# Always regenerate param.sfo. Cached timestamps can otherwise leave an old APP_VER in the PKG.
force-sfo:

all: check-paths $(CONTENT_ID).pkg

# "/app0" stops working once AS5 has access to the console's folders, so only
# src/sandbox.cpp may name it; everything else goes through sandbox::appFile().
check-paths:
	@if grep -nE '"/app0' src/*.cpp src/*.h src/*.inc | grep -v '^src/sandbox\.cpp:'; then \
	  echo 'error: use sandbox::appFile() instead of a fixed /app0 path'; exit 1; fi

$(CONTENT_ID).pkg: pkg.gp4
	$(TOOLBIN)/PkgTool.Core pkg_build $< .

pkg.gp4: eboot.bin sce_sys/param.sfo sce_sys/icon0.png
	$(TOOLBIN)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$(PKGFILES)"
	# create-gp4 drops or misplaces nested folders such as assets/audio/boot,
	# which makes PkgTool.Core fail with "Sequence contains no elements".
	python3 ci/fix_gp4.py $@

sce_sys/param.sfo: Makefile force-sfo
	mkdir -p sce_sys
	rm -f $@
	$(TOOLBIN)/PkgTool.Core sfo_new $@
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(TOOLBIN)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

eboot.bin: $(OBJS)
	$(LD) $(OBJS) -o build/eboot.elf $(LDFLAGS)
	$(TOOLBIN)/create-fself -in=build/eboot.elf -out=build/eboot.oelf --eboot "eboot.bin" --paid 0x3800000000000011

# Objects also depend on the Makefile because AS5_VERSION is compiled in.
$(INTDIR)/%.o: src/%.cpp src/*.h Makefile
	@mkdir -p $(INTDIR)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(INTDIR)/sqlite3.o: third_party/sqlite3.c
	@mkdir -p $(INTDIR)
	$(CC) $(CFLAGS) $(SQLITE_FLAGS) -o $@ $<

clean-build:
	rm -rf build eboot.bin pkg.gp4 *.pkg

clean: clean-build
	rm -f sce_sys/param.sfo

# Build trigger: ensure the latest source changes receive a fresh CI package.
