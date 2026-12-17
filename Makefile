CXX ?= c++
TOOLCHAIN_IMAGE ?= ghcr.io/loveretro/tg5040-toolchain@sha256:f131c6af64029a8723d0ce8d3c2682642f5f091b04714f6beedda9bec18477ab
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Werror
PAK := build/Spore.pak

# App version: VERSION is the single source of truth (like package.json).
# A build of the exact tagged commit (vX.Y.Z, clean tree) is just "X.Y.Z";
# anything else gets the commit, e.g. "0.1.0+5c19d1f-dirty".
VERSION := $(shell cat VERSION)
GIT_REV := $(shell git rev-parse --short HEAD 2>/dev/null)
GIT_DIRTY := $(shell git status --porcelain 2>/dev/null | grep -q . && echo -dirty)
GIT_TAGGED := $(shell git tag --points-at HEAD 2>/dev/null | grep -qx 'v$(VERSION)' && echo yes)
BUILD_VERSION := $(VERSION)$(if $(and $(GIT_TAGGED),$(if $(GIT_DIRTY),,yes)),,$(if $(GIT_REV),+$(GIT_REV)$(GIT_DIRTY)))
VERSION_FLAG := -DSPORE_VERSION=\"$(BUILD_VERSION)\"

CORE := src/sim.cpp src/audio.cpp src/resonator.cpp src/textures.cpp src/midi_out.cpp src/player.cpp src/machines.cpp src/world_io.cpp src/device_volume.cpp
APP := $(CORE) src/audio_device.cpp src/tui.cpp src/gui.cpp src/mirror.cpp src/main.cpp
PKG_CONFIG ?= pkg-config
HEADERS := $(wildcard src/*.hpp)

ifeq ($(shell uname),Darwin)
HOST_LIBS := -framework CoreMIDI -framework CoreFoundation
endif

.PHONY: host run gui mirror screenshot test brick pak ship deploy deploy-adb mac-bridge run-mac-bridge clean

host: build/host/spore

build/host/spore: $(APP) src/transport_host.cpp $(HEADERS) VERSION
	@mkdir -p build/host
	$(CXX) $(CXXFLAGS) $(VERSION_FLAG) $$($(PKG_CONFIG) --cflags sdl2) $(APP) src/transport_host.cpp -o $@ $$($(PKG_CONFIG) --libs sdl2) $(HOST_LIBS)

run: host
	./build/host/spore

# Gamepad screen on the Mac, same render as the Brick. Restores the last
# patch; MACHINE=meet starts from a demo instead.
# THEME=sun|night, MOCK=1 for no MIDI.
gui: host
	SPORE_THEME="$(THEME)" ./build/host/spore gui $(MACHINE) $(if $(MOCK),--mock)

build/host/spore-test: $(CORE) tests/test.cpp tests/fixtures.hpp $(HEADERS)
	@mkdir -p build/host
	$(CXX) $(CXXFLAGS) -Isrc -Itests $(CORE) tests/test.cpp -o $@

test: build/host/spore-test host
	./build/host/spore-test
	./build/host/spore trace meet 400 > /dev/null

mac-bridge: build/host/mac-midi-bridge

build/host/mac-midi-bridge: scripts/mac-midi-bridge.c
	@mkdir -p build/host
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations $< -o $@ -framework CoreMIDI -framework CoreFoundation

run-mac-bridge: mac-bridge
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/run-mac-bridge.sh

# Live copy of the Spore screen in a Mac window: the Brick over ADB, or a
# local `make gui` when no Brick is attached.
build/host/spore-mirror: scripts/spore-mirror.c
	@mkdir -p build/host
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror $$($(PKG_CONFIG) --cflags sdl2) $< -o $@ $$($(PKG_CONFIG) --libs sdl2)

mirror: build/host/spore-mirror
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/mirror.sh

# PNG of whatever the Brick shows right now (Spore or NextUI), in build/screenshots/.
screenshot:
	ADB_SERIAL="$(ADB_SERIAL)" OUT="$(OUT)" sh scripts/screenshot.sh

# AArch64 build with the NextUI tg5040 toolchain (GCC 8.3). Also builds the
# test binary so determinism can be checked on the Brick.
brick:
	docker run --rm -v "$(CURDIR):/work" -w /work $(TOOLCHAIN_IMAGE) sh -ec '\
	  mkdir -p build/brick; \
	  "$$CXX" $(CXXFLAGS) $(VERSION_FLAG) -pthread -DSPORE_TARGET $$(pkg-config --cflags sdl2 alsa) $(APP) src/transport_brick.cpp -o build/brick/spore $$(pkg-config --libs sdl2 alsa); \
	  "$$CXX" $(CXXFLAGS) -Isrc -Itests $(CORE) tests/test.cpp -o build/brick/spore-test'
	file build/brick/spore

pak: brick
	@mkdir -p $(PAK)
	cp build/brick/spore build/brick/spore-test pak/launch.sh $(PAK)/
	chmod +x $(PAK)/launch.sh $(PAK)/spore $(PAK)/spore-test

deploy: pak
	@test -n "$(SD_ROOT)" || { echo 'Set SD_ROOT to the mounted SD card root'; exit 1; }
	@mkdir -p "$(SD_ROOT)/Tools/tg5040"
	cp -R $(PAK) "$(SD_ROOT)/Tools/tg5040/"

# Push the existing build/Spore.pak over ADB without rebuilding.
# ADB_SERIAL is optional when exactly one device is attached.
ship:
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/ship.sh

deploy-adb: pak ship

clean:
	rm -rf build
