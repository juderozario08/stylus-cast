# Thin wrapper: CMake is the single build definition for Windows, macOS and Linux.
.PHONY: all test clean install-udev

ifeq ($(OS),Windows_NT)
GENERATOR ?= Ninja
CXX       ?= g++
EXE       := .exe

all:
	cmake -S . -B build -G "$(GENERATOR)" -DCMAKE_CXX_COMPILER="$(CXX)" -DCMAKE_BUILD_TYPE=Release
	cmake --build build --parallel
	cmake -E copy_if_different build/stylus-cast-server$(EXE) stylus-cast-server$(EXE)
	cmake -E copy_if_different build/compile_commands.json compile_commands.json

clean:
	cmake -E rm -rf build stylus-cast-server$(EXE) compile_commands.json
else
all:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
	cmake --build build --parallel
	ln -sf build/stylus-cast-server stylus-cast-server
	ln -sf build/compile_commands.json compile_commands.json

clean:
	rm -rf build stylus-cast-server compile_commands.json

# Linux: lets the logged-in desktop user create the virtual pen tablet (/dev/uinput).
# Run once with sudo: sudo make -C server install-udev
install-udev:
	modprobe uinput || true
	install -D -m 644 linux/70-stylus-cast-uinput.rules /etc/udev/rules.d/70-stylus-cast-uinput.rules
	install -D -m 644 linux/stylus-cast-uinput.conf /etc/modules-load.d/stylus-cast-uinput.conf
	udevadm control --reload-rules
	udevadm trigger --subsystem-match=misc --sysname-match=uinput
endif

test: all
	ctest --test-dir build --output-on-failure
