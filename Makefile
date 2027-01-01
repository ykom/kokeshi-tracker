# Kokeshi Tracker
#   pip install ziglang     (the only build dependency, used as cross compiler)
#   make                    -> build/kokeshi, static ARM binary for the original RG35XX
#   make dist               -> build/KokeshiTracker_RG35XX.zip, ready for the SD card
#   make host               -> build/host, the same program for this PC (used by the tests)
#   make test               -> runs the ARM binary in qemu-arm-static and presses its buttons
SRC = src/tracker.c src/plat_linux.c src/fm.c
HDR = $(wildcard src/*.h)
OPT = -O3 -ffast-math -fno-finite-math-only -std=gnu99 -Wall -Wno-misleading-indentation -Wno-unused-const-variable
ZIG ?= python3 -m ziglang cc

build/kokeshi: $(SRC) $(HDR)
	@mkdir -p build
	$(ZIG) -target arm-linux-musleabihf -mcpu=cortex_a9 $(OPT) -static -s $(SRC) -o $@ -lm -lpthread

host: build/host
build/host: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(OPT) -g $(SRC) -o $@ -lm -lpthread

dist: build/kokeshi
	rm -rf build/sd build/KokeshiTracker_RG35XX.zip
	mkdir -p build/sd/Kokeshi
	cp dist/Kokeshi.sh build/sd/
	cp build/kokeshi dist/README.txt LICENSE THIRD_PARTY_LICENSES.txt build/sd/Kokeshi/
	cd build/sd && zip -qr ../KokeshiTracker_RG35XX.zip .

test: build/kokeshi
	python3 test/ui_test.py

clean:
	rm -rf build
.PHONY: host dist test clean
