CXX ?= c++
TOOLCHAIN_IMAGE ?= ghcr.io/loveretro/tg5040-toolchain@sha256:f131c6af64029a8723d0ce8d3c2682642f5f091b04714f6beedda9bec18477ab
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Werror
PAK := build/Petri.pak

# App version: VERSION is the single source of truth (like package.json).
# A build of the exact tagged commit (vX.Y.Z, clean tree) is just "X.Y.Z";
# anything else gets the commit, e.g. "0.1.0+5c19d1f-dirty".
VERSION := $(shell cat VERSION)
GIT_REV := $(shell git rev-parse --short HEAD 2>/dev/null)
GIT_DIRTY := $(shell git status --porcelain 2>/dev/null | grep -q . && echo -dirty)
GIT_TAGGED := $(shell git tag --points-at HEAD 2>/dev/null | grep -qx 'v$(VERSION)' && echo yes)
BUILD_VERSION := $(VERSION)$(if $(and $(GIT_TAGGED),$(if $(GIT_DIRTY),,yes)),,$(if $(GIT_REV),+$(GIT_REV)$(GIT_DIRTY)))
VERSION_FLAG := -DPETRI_VERSION=\"$(BUILD_VERSION)\"

CORE := src/sim.cpp src/audio.cpp src/resonator.cpp src/textures.cpp src/midi_out.cpp src/player.cpp src/machines.cpp src/world_io.cpp src/device_volume.cpp
APP := $(CORE) src/audio_device.cpp src/tui.cpp src/gui.cpp src/mirror.cpp src/main.cpp
PKG_CONFIG ?= pkg-config
HEADERS := $(wildcard src/*.hpp)

ifeq ($(shell uname),Darwin)
HOST_LIBS := -framework CoreMIDI -framework CoreFoundation
endif

.PHONY: host run gui mirror screenshot test brick pak release notes publish ship deploy deploy-adb mac-bridge run-mac-bridge clean

host: build/host/petri

build/host/petri: $(APP) src/transport_host.cpp $(HEADERS) VERSION
	@mkdir -p build/host
	$(CXX) $(CXXFLAGS) $(VERSION_FLAG) $$($(PKG_CONFIG) --cflags sdl2) $(APP) src/transport_host.cpp -o $@ $$($(PKG_CONFIG) --libs sdl2) $(HOST_LIBS)

run: host
	./build/host/petri

# Gamepad screen on the Mac, same render as the Brick. Restores the last
# patch; MACHINE=meet starts from a demo instead.
# THEME=sun|night, MOCK=1 for no MIDI.
gui: host
	PETRI_THEME="$(THEME)" ./build/host/petri gui $(MACHINE) $(if $(MOCK),--mock)

build/host/petri-test: $(CORE) tests/test.cpp tests/fixtures.hpp $(HEADERS)
	@mkdir -p build/host
	$(CXX) $(CXXFLAGS) -Isrc -Itests $(CORE) tests/test.cpp -o $@

test: build/host/petri-test host
	./build/host/petri-test
	./build/host/petri trace meet 400 > /dev/null

mac-bridge: build/host/mac-midi-bridge

build/host/mac-midi-bridge: scripts/mac-midi-bridge.c
	@mkdir -p build/host
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations $< -o $@ -framework CoreMIDI -framework CoreFoundation

run-mac-bridge: mac-bridge
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/run-mac-bridge.sh

# Live copy of the Petri screen in a Mac window: the Brick over ADB, or a
# local `make gui` when no Brick is attached.
build/host/petri-mirror: scripts/petri-mirror.c
	@mkdir -p build/host
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror $$($(PKG_CONFIG) --cflags sdl2) $< -o $@ $$($(PKG_CONFIG) --libs sdl2)

mirror: build/host/petri-mirror
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/mirror.sh

# PNG of whatever the Brick shows right now (Petri or NextUI), in build/screenshots/.
screenshot:
	ADB_SERIAL="$(ADB_SERIAL)" OUT="$(OUT)" sh scripts/screenshot.sh

# AArch64 build with the NextUI tg5040 toolchain (GCC 8.3). Also builds the
# test binary so determinism can be checked on the Brick.
brick:
	docker run --rm -v "$(CURDIR):/work" -w /work $(TOOLCHAIN_IMAGE) sh -ec '\
	  mkdir -p build/brick; \
	  "$$CXX" $(CXXFLAGS) $(VERSION_FLAG) -pthread -DPETRI_TARGET $$(pkg-config --cflags sdl2 alsa) $(APP) src/transport_brick.cpp -o build/brick/petri $$(pkg-config --libs sdl2 alsa); \
	  "$$CXX" $(CXXFLAGS) -Isrc -Itests $(CORE) tests/test.cpp -o build/brick/petri-test'
	file build/brick/petri

pak: brick
	@mkdir -p $(PAK)
	cp build/brick/petri build/brick/petri-test pak/launch.sh $(PAK)/
	chmod +x $(PAK)/launch.sh $(PAK)/petri $(PAK)/petri-test

# The download for players: build/Petri-X.Y.Z.zip, holding Petri.pak for
# Tools/tg5040. No saves in it, so copying its files over an install keeps them. Only from a clean checkout of the vX.Y.Z tag, so the version the
# app shows is exactly X.Y.Z. ANY=1 skips that check, for a trial run.
RELEASE_ZIP := build/Petri-$(VERSION).zip

release:
	@test -n "$(ANY)" || test "$(BUILD_VERSION)" = "$(VERSION)" || { \
	  echo "This build would be $(BUILD_VERSION). Commit, then tag v$(VERSION), or use ANY=1." >&2; exit 1; }
	$(MAKE) test pak
	rm -rf build/release $(RELEASE_ZIP)
	mkdir -p build/release/Petri.pak
	cp $(PAK)/petri $(PAK)/launch.sh LICENSE build/release/Petri.pak/
	cd build/release && zip -qrX ../Petri-$(VERSION).zip Petri.pak
	@echo "$(RELEASE_ZIP): $(BUILD_VERSION)"

# This version's section of CHANGELOG.md, for the GitHub release.
notes:
	@awk '/^## \[$(VERSION)\]/ {on = 1; next} /^## / {on = 0} on' CHANGELOG.md | sed '/./,$$!d' \
	  | sed 's#](docs/#](https://github.com/alex-boulanger/petri/blob/v$(VERSION)/docs/#g'

# Builds the zip and puts it on a new GitHub release for the pushed vX.Y.Z tag,
# with the notes above. Versions before 1.0 are marked as pre-releases.
publish: release
	@git ls-remote --exit-code --tags origin "refs/tags/v$(VERSION)" >/dev/null || { \
	  echo "Push the tag first: git push origin v$(VERSION)" >&2; exit 1; }
	$(MAKE) -s notes | gh release create "v$(VERSION)" $(RELEASE_ZIP) --verify-tag \
	  --title "Petri $(VERSION)" --notes-file - $(if $(filter 0.%,$(VERSION)),--prerelease)

deploy: pak
	@test -n "$(SD_ROOT)" || { echo 'Set SD_ROOT to the mounted SD card root'; exit 1; }
	@mkdir -p "$(SD_ROOT)/Tools/tg5040"
	cp -R $(PAK) "$(SD_ROOT)/Tools/tg5040/"

# Push the existing build/Petri.pak over ADB without rebuilding.
# ADB_SERIAL is optional when exactly one device is attached.
ship:
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/ship.sh

deploy-adb: pak ship

clean:
	rm -rf build
