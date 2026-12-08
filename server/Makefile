# Thin wrapper: CMake is the single build definition for Windows, macOS and Linux.
.PHONY: all test clean install uninstall install-udev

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

# Release build, installed for this user and started (without a console) at every sign-in.
install: all
	powershell -NoProfile -ExecutionPolicy Bypass -File install/windows/install.ps1 -BuildDir build

uninstall:
	powershell -NoProfile -ExecutionPolicy Bypass -File install/windows/uninstall.ps1
else
UNAME_S ?= $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
INSTALL_DIR := install/macos
else
INSTALL_DIR := install/linux
endif

all:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
	cmake --build build --parallel
	ln -sf build/stylus-cast-server stylus-cast-server
	ln -sf build/compile_commands.json compile_commands.json

clean:
	rm -rf build stylus-cast-server compile_commands.json

# Release build, installed for this user and started at every login
# (Linux: systemd user service / XDG autostart; macOS: LaunchAgent).
install: all
	sh $(INSTALL_DIR)/install.sh build/stylus-cast-server

uninstall:
	sh $(INSTALL_DIR)/uninstall.sh

# Linux: lets the logged-in desktop user create the virtual pen tablet (/dev/uinput).
# `make install` does this itself; on its own run once with sudo: sudo make -C server install-udev
install-udev:
	modprobe uinput || true
	install -D -m 644 install/linux/70-stylus-cast-uinput.rules /etc/udev/rules.d/70-stylus-cast-uinput.rules
	install -D -m 644 install/linux/stylus-cast-uinput.conf /etc/modules-load.d/stylus-cast-uinput.conf
	udevadm control --reload-rules
	udevadm trigger --subsystem-match=misc --sysname-match=uinput
endif

test: all
	ctest --test-dir build --output-on-failure
