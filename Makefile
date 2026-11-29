CXX ?= c++
PKG_CONFIG ?= pkg-config
TOOLCHAIN_IMAGE ?= ghcr.io/loveretro/tg5040-toolchain@sha256:f131c6af64029a8723d0ce8d3c2682642f5f091b04714f6beedda9bec18477ab

.PHONY: host run test brick pak deploy deploy-adb mac-bridge run-mac-bridge clean

host: build/host/gen-brick

build/host/gen-brick: src/main.cpp src/midi.cpp src/midi.hpp src/sequencer.cpp src/sequencer.hpp src/worker.cpp src/worker.hpp
	@mkdir -p build/host
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread $$( $(PKG_CONFIG) --cflags sdl2 ) src/main.cpp src/midi.cpp src/sequencer.cpp src/worker.cpp -o $@ $$( $(PKG_CONFIG) --libs sdl2 )

run: host
	./build/host/gen-brick

mac-bridge: build/host/mac-midi-bridge

build/host/mac-midi-bridge: scripts/mac-midi-bridge.c
	@mkdir -p build/host
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations $< -o $@ -framework CoreMIDI -framework CoreFoundation

run-mac-bridge: mac-bridge
	ADB_SERIAL="$(ADB_SERIAL)" sh scripts/run-mac-bridge.sh

build/host/sequencer-test: src/sequencer.cpp src/sequencer.hpp tests/sequencer_test.cpp
	@mkdir -p build/host
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror src/sequencer.cpp tests/sequencer_test.cpp -o $@

test: host build/host/sequencer-test
	./build/host/sequencer-test
	./build/host/gen-brick --midi-list
	./build/host/gen-brick --midi-test

brick:
	docker run --rm -v "$(CURDIR):/work" -w /work $(TOOLCHAIN_IMAGE) sh -ec 'mkdir -p build/brick; "$$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -pthread -DGEN_BRICK_TARGET $$(pkg-config --cflags sdl2 alsa) src/main.cpp src/midi.cpp src/sequencer.cpp src/worker.cpp -o build/brick/gen-brick $$(pkg-config --libs sdl2 alsa)'
	file build/brick/gen-brick

pak: brick
	@mkdir -p build/GEN-BRICK.pak
	cp build/brick/gen-brick pak/launch.sh build/GEN-BRICK.pak/
	chmod +x build/GEN-BRICK.pak/launch.sh build/GEN-BRICK.pak/gen-brick

deploy: pak
	@test -n "$(SD_ROOT)" || { echo 'Set SD_ROOT to the mounted SD card root'; exit 1; }
	@mkdir -p "$(SD_ROOT)/Tools/tg5040"
	cp -R build/GEN-BRICK.pak "$(SD_ROOT)/Tools/tg5040/"

deploy-adb: pak
	@test -n "$(ADB_SERIAL)" || { echo 'Set ADB_SERIAL from adb devices -l'; exit 1; }
	@if adb -s "$(ADB_SERIAL)" shell pidof gen-brick | grep -q '[0-9]'; then echo 'Exit GEN-BRICK before deploying'; exit 1; fi
	adb -s "$(ADB_SERIAL)" shell mkdir -p /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak
	adb -s "$(ADB_SERIAL)" push build/GEN-BRICK.pak/gen-brick /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/gen-brick
	adb -s "$(ADB_SERIAL)" push build/GEN-BRICK.pak/launch.sh /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/launch.sh
	adb -s "$(ADB_SERIAL)" shell chmod 755 /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/gen-brick /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/launch.sh

clean:
	rm -rf build
