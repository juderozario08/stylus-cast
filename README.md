# Stylus-Cast: Ultra-Low-Latency Samsung S-Pen to macOS, Windows & Linux Digitizer

Stylus-Cast turns a Samsung Galaxy phone with an S-Pen into an offline, zero-loss USB or low-latency wireless absolute-coordinate Wacom-style drawing and handwriting tablet for macOS, Windows and Linux.

- **Zero-Loss USB Mode (No Hotspot Required):** Plug in a USB cable with USB Debugging enabled. The server automatically sets up `adb reverse` and receives stylus packets over a `TCP_NODELAY` USB stream (`Lost: 0`) with no Wi-Fi or Mobile Hotspot needed.
- **Direct Wireless Fallback (5 GHz Mobile Hotspot):** When unplugged, uses a direct **5 GHz Mobile Hotspot** (or LAN) with 16-byte little-endian UDP datagrams and 1 Hz discovery beacons.
- **240Hz–360Hz S-Pen Capture:** Requests unbuffered stylus dispatch (`requestUnbufferedDispatch(SOURCE_STYLUS)`), rejects palm and finger touches (`TOOL_TYPE_STYLUS` / `TOOL_TYPE_ERASER`), unrolls every historical `MotionEvent` sample (`0 until event.historySize`), and streams packets from a zero-allocation lock-free ring buffer.
- **Even Strokes & Unified Server Pipeline:** A single cross-platform `server/` codebase runs the exact same jitter buffer, parabolic gap interpolation, One Euro stroke smoother, and press/drag/release state machine on macOS, Windows and Linux. The defaults are the best settings, so no options are needed: over USB nothing is held back, over Wi-Fi a small delay (6–45 ms, adjusted automatically) hides network jitter, and light smoothing is on for both. `--delay` and `--smooth` are only manual overrides.
- **Native Stylus Input:**
  - **macOS:** Injects CoreGraphics `CGEvent` events with `kCGEventMouseSubtypeTabletPoint`, `kCGMouseEventPressure`, `kCGTabletEventPointPressure`, `kCGTabletEventTiltX`, and `kCGTabletEventTiltY` at `kCGHIDEventTap` (with zero local event suppression delay), plus tablet proximity events so apps can tell the pen tip from the eraser.
  - **Windows:** Injects native Windows Ink `PT_PEN` pointer events (`CreateSyntheticPointerDevice2` / `InjectSyntheticPointerInput`, Windows 10 1809+) with 1024-level pressure, `tiltX`/`tiltY`, hover, barrel button right-click/right-drag, and inverted eraser flags. Holding the barrel button when the pen touches down makes that stroke a right-click/right-drag.
  - **Linux (X11 & Wayland):** Creates a virtual pen tablet through `/dev/uinput` (`BTN_TOOL_PEN` / `BTN_TOOL_RUBBER`, `BTN_TOUCH`, `BTN_STYLUS`, `ABS_X`/`ABS_Y` at 1/16-pixel precision, 4096-level `ABS_PRESSURE`, `ABS_TILT_X`/`ABS_TILT_Y`), so libinput, X11 and every Wayland compositor (GNOME, KDE Plasma, Hyprland, Sway, …) see a real drawing tablet with hover, pressure, tilt and a separate eraser tool. Holding the barrel button when the pen touches down makes that stroke a right-click/right-drag (`BTN_STYLUS`). Displays are read from the compositor's own layout (Wayland `xdg-output`), from XRandR on X11, or from the kernel (DRM) without a display server.

---

## Repository Structure

```text
.
├── server/
│   ├── CMakeLists.txt           # Unified macOS, Windows & Linux CMake build
│   ├── Makefile                 # Thin cross-platform wrapper around CMake
│   ├── include/stylus_cast/     # Public headers
│   ├── src/
│   │   ├── main.cpp             # Unified entry point
│   │   ├── config.cpp           # Unified command-line options
│   │   ├── server.cpp           # Unified UDP + USB/TCP event loop and statistics
│   │   ├── adb_bridge.cpp       # Automatic `adb reverse` setup for USB mode
│   │   ├── protocol.cpp         # 16-byte wire packet decoding and sequencing
│   │   ├── pen_sample.cpp       # Full-precision sample type
│   │   ├── stream_filter.cpp    # Session ownership, stale filtering, loss counting
│   │   ├── jitter_buffer.cpp    # Even-timing playout, adaptive delay, gap filling
│   │   ├── stroke_smoother.cpp  # One Euro stroke smoothing
│   │   ├── pen_state.cpp        # Press/drag/release state machine
│   │   ├── display.cpp          # Shared letterboxing calculation
│   │   ├── trace.cpp            # Optional CSV recording
│   │   ├── posix/               # Shared macOS & Linux ifaddrs broadcast beacon
│   │   ├── macos/               # macOS CoreGraphics, Mach RT, kqueue backend
│   │   ├── linux/               # Linux uinput tablet, Wayland/XRandR/DRM displays, SCHED_FIFO, epoll backend
│   │   └── windows/             # Windows Ink PT_PEN, DPI/Monitor, IP Helper, QPC backend
│   ├── install/                 # `make install`: per-user install + start at login
│   │   ├── linux/               # systemd user service / XDG autostart, /dev/uinput udev rule
│   │   ├── macos/               # LaunchAgent
│   │   └── windows/             # Sign-in Run entry for the windowless server, firewall rule
│   └── tests/                   # Cross-platform unit & transport tests
├── android-client/
│   ├── gradlew, gradle/         # Gradle 8.14.3 wrapper
│   ├── settings.gradle.kts
│   ├── build.gradle.kts
│   ├── gradle.properties
│   └── app/
│       ├── build.gradle.kts
│       └── src/main/
│           ├── AndroidManifest.xml
│           └── java/com/styluscast/client/
│               ├── StylusPacket.kt    # 16-byte zero-allocation binary encoder & planar tilt math
│               ├── PacketSender.kt    # Lock-free SPSC ring buffer + USB TCP & Wi-Fi UDP sender
│               ├── BeaconDiscovery.kt # UDP :9001 listener for "MAC_TABLET_SERVER" broadcast beacon
│               ├── DigitizerView.kt   # Full-screen canvas, historical sample unrolling & palm rejection
│               └── MainActivity.kt    # Immersive fullscreen, USB monitoring & settings dialog
└── README.md
```

---

## Step-by-Step Setup Guide

### 1. Build & Run the Server (`server/`)

#### macOS
```bash
cd server
make
make test
./stylus-cast-server --stats
```
Or directly with CMake:
```bash
cd server
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/stylus-cast-server --stats
```

**macOS Accessibility Permission:** CoreGraphics `CGEventPost(kCGHIDEventTap, ...)` requires Accessibility authorization in **System Settings > Privacy & Security > Accessibility** (for your terminal app or `stylus-cast-server`). Run `./stylus-cast-server --prompt-accessibility` to trigger the prompt automatically.

#### Linux (X11 or Wayland)
Needs a C++17 compiler, `cmake` and `make` (e.g. `sudo apt install build-essential cmake`, `sudo dnf install gcc-c++ cmake make`, `sudo pacman -S base-devel cmake`). No X11 or Wayland development packages are needed: those libraries are loaded at run time.
```bash
cd server
make
make test
sudo make install-udev   # once (make install does this too): lets your desktop user create the virtual pen tablet
./stylus-cast-server --stats
```
Or directly with CMake:
```bash
cd server
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/stylus-cast-server --stats
```

**Linux Notes:**
- **Input permission (`/dev/uinput`):** The pen is injected through a virtual tablet, which normally only root may create. `sudo make install-udev` (run once from `server/`) loads the `uinput` module, loads it at every boot, and installs a udev rule giving the user logged in at the desktop access to `/dev/uinput`, much like granting Accessibility on macOS. The server prints these steps if access is missing. Running the server with `sudo` also works but is not recommended.
- **Displays & multiple monitors:** `--list-displays` shows the compositor's layout. The tablet covers the whole desktop and the server places the pen on the chosen `--display`, so leave the compositor's tablet mapping at its default (all monitors), e.g. Hyprland `input:tablet:output` empty, GNOME *Settings > Wacom Tablet* "Map to Monitor" unset, KDE *Drawing Tablet* "Map to screen" all screens.
- **Firewall:** For wireless mode, allow UDP ports `9000` and `9001` if a firewall is active (e.g. `sudo ufw allow 9000:9001/udp` or `sudo firewall-cmd --add-port=9000-9001/udp`). USB mode uses local loopback via ADB and needs no firewall rules or Wi-Fi.
- **Real-time priority (optional):** For the most even timing the playout thread asks for `SCHED_FIFO`; without permission it prints a warning and runs at normal priority, which works fine. To allow it, give your user an rtprio limit (e.g. membership of the `realtime` or `audio` group on many distributions).
- **adb:** Found in `PATH`, `$ANDROID_HOME`, `~/Android/Sdk` or the distribution package (`android-tools` / `adb`).

#### Windows (Windows 10 1809+ / Windows 11)
With `make` (uses Ninja + `g++` by default):
```powershell
cd server
make
make test
.\stylus-cast-server.exe --stats
```
Or directly with CMake (MinGW or Visual Studio Developer PowerShell):
```powershell
cd server
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
.\build\stylus-cast-server.exe --stats
```

**Windows Notes:**
- **Windows Defender Firewall:** For wireless mode, allow `stylus-cast-server.exe` on Private/Public networks for UDP ports `9000` and `9001`. USB mode uses local loopback via ADB and does not need firewall rules or Wi-Fi.
- **Elevated Apps (UIPI):** Normal desktop apps work without elevation. Run `stylus-cast-server.exe` as Administrator only if drawing into an elevated window.

#### Install & Start Automatically at Login (Release Build)
From the repository root (or `make install` inside `server/`), on any of the three systems:
```bash
make install     # Release build, installed for your user, started now and at every login
make uninstall   # stop it and remove it again
```
Stop any copy you started by hand first, since only one server can use port 9000. The server starts when you log in to your desktop, not before, because it needs your desktop session to draw. Run `make install` again after pulling changes to update it.

| | Installed to | Starts via | Logs | Stop / start |
| --- | --- | --- | --- | --- |
| **Linux** | `~/.local/bin/stylus-cast-server` | systemd user service `stylus-cast.service` (with your graphical session), plus an XDG autostart entry for desktops without one | `journalctl --user -u stylus-cast -f` | `systemctl --user stop/start stylus-cast` |
| **macOS** | `~/Library/Application Support/StylusCast/` | LaunchAgent `com.styluscast.server` (restarted if it crashes) | `~/Library/Logs/StylusCast.log` | `launchctl bootout/bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.styluscast.server.plist` |
| **Windows** | `%LOCALAPPDATA%\Programs\StylusCast\` | Sign-in entry (`HKCU\...\Run`) for `stylus-cast-background.exe`, the same server without a console window | `%LOCALAPPDATA%\StylusCast\stylus-cast.log` | Task Manager / `make install` |

- **Linux:** the installer asks for your password once to grant `/dev/uinput` access (the same as `sudo make install-udev`). With GNOME, KDE Plasma or a compositor started through `uwsm`, nothing else is needed. With Hyprland or Sway started without `uwsm`, the installer prints the one `exec-once` / `exec` line to add to your compositor config.
- **macOS:** allow `stylus-cast-server` under **System Settings > Privacy & Security > Accessibility** when asked. macOS ties this permission to the exact binary, so after each reinstall remove and re-add it there.
- **Windows:** no administrator rights needed. For wireless mode, allow `stylus-cast-background.exe` when Windows Firewall asks, or run `make install` from an Administrator terminal to add the firewall rule automatically.

#### CLI Options
```text
stylus-cast-server [options]

  --delay <ms|auto>      Wi-Fi playout delay that hides jitter; 0 = off (default: auto).
                         USB never adds a delay.
  --smooth <0-10>        Stroke smoothing; 0 = off (default: 4)
  --port <port>          UDP and USB/TCP port for 16-byte stylus packets (default: 9000)
  --beacon-port <port>   UDP broadcast port for 1Hz discovery beacon (default: 9001)
  --display <index>      Target display index (default: 0 = primary/main display)
  --list-displays        List active displays and exit
  --aspect <W:H>         Letterbox target display mapping to W:H aspect ratio (e.g., 16:10)
  --client <ip>          Only accept Wi-Fi UDP packets from this IPv4 address
  --usb-only             Disable Wi-Fi UDP & beacon; accept USB/TCP connections only
  --no-usb               Disable USB/TCP listener and automatic ADB port forwarding
  --stats                Print packet rate, jitter and loss every 2 seconds
  --trace <file>         Record input and output timing to a CSV file for diagnosis
  --log <file>           Write messages to this file instead of the console
  --verbose, -v          Log stylus Down/Up transitions, USB, and discovery events
  --prompt-accessibility (macOS) Prompt System Settings if Accessibility is not granted
  --dry-run              Receive and validate packets without injecting OS events
```

### 2. Build & Install the Android Client (`android-client/`)
1. From the repository root, build the APK into `dist/`:
   ```bash
   make debug    # outputs dist/stylus-cast-debug.apk
   make release  # outputs dist/stylus-cast-release.apk (signed, installable)
   ```
   This works the same on Windows, macOS and Linux (needs `make` and `cmake`). If `ANDROID_HOME` is unset or points at a missing folder, `make` uses Android Studio's SDK folder (`%LOCALAPPDATA%\Android\Sdk`, `~/Library/Android/sdk` or `~/Android/Sdk`). If `JAVA_HOME` is unset, it uses an installed JDK 21 or 17, because Gradle cannot run on newer JDKs. `make env` shows which ones it picked. Release APKs are signed with your computer's debug key, or with your own key if `android-client/keystore.properties` exists (`storeFile`, `storePassword`, `keyAlias`, `keyPassword`). Android only installs an update signed with the same key as the installed app, so an APK built on another computer needs that shared key, or the old app uninstalled first.
   *(Or open `android-client/` in **Android Studio** / run `./gradlew assembleDebug` with JDK 17–21 and Android SDK platform 34.)*
2. Connect your Samsung Galaxy phone over USB with **USB Debugging** enabled and install the app (`adb install -r dist/stylus-cast-debug.apk`).

### 3. Connect Over USB (Recommended — Zero Packet Loss, No Hotspot Needed)
1. Plug your Samsung Galaxy phone into your Mac, Windows or Linux PC via USB (with **USB Debugging** enabled; Wi-Fi and Mobile Hotspot can be turned **OFF**).
2. Start `stylus-cast-server` on your computer. The server automatically runs `adb reverse tcp:9000 tcp:9000` and prints:
   ```text
   [USB] ADB reverse active on tcp:9000 (ready for USB cable)
   ```
   *(If `adb` is not in your `PATH` or standard Android SDK location, you can run `adb reverse tcp:9000 tcp:9000` manually.)*
3. Launch **Stylus-Cast** on your phone. Within 1 second, the top-right status pill turns green and displays `Connected: USB`.
4. To force USB-only mode (disabling Wi-Fi scanning/locks completely), tap the top-right pill with your finger and choose **USB only (no Wi-Fi / hotspot needed)**, and/or start the server with `--usb-only`.

### 4. Connect Wirelessly (5 GHz Mobile Hotspot)
1. On your Samsung Galaxy phone, open **Settings > Connections > Mobile Hotspot and Tethering > Mobile Hotspot**, choose **5 GHz** band, and connect your computer to the hotspot.
2. Start `stylus-cast-server` and launch **Stylus-Cast** on the phone. Within 1 second, the status pill turns green and displays `Connected: <Host IP>`.
3. Tap the top-right pill with your **finger** to switch transport mode, enter a manual IP, or change the canvas aspect ratio (`Full`, `16:10`, `16:9`, `3:2`, `21:9`).

---

## Binary Wire Protocol Reference (16 Bytes, Little-Endian)

| Offset | Size | Type | Field | Description & Encoding |
| --- | --- | --- | --- | --- |
| `0` | 1 B | `uint8_t` | `type` | `0` = Hover (`ACTION_HOVER_MOVE`), `1` = Down (`ACTION_DOWN`), `2` = Move (`ACTION_MOVE` / historical), `3` = Up/Cancel (`ACTION_UP` / `ACTION_CANCEL`) |
| `1` | 1 B | `uint8_t` | `buttons` | Bit `0` (`0x01`): S-Pen primary barrel button (`BUTTON_STYLUS_PRIMARY`). Bit `1` (`0x02`): Eraser tool (`TOOL_TYPE_ERASER`, or secondary stylus button). |
| `2` | 2 B | `uint16_t` | `x` | Normalized horizontal coordinate inside the active drawing area mapped to `0..65535` |
| `4` | 2 B | `uint16_t` | `y` | Normalized vertical coordinate inside the active drawing area mapped to `0..65535` |
| `6` | 2 B | `uint16_t` | `pressure` | Clamped stylus pressure `[0.0, 1.0]` mapped to `0..65535` (`0` when `type == 0` hover) |
| `8` | 1 B | `int8_t` | `tiltX` | Horizontal tilt in degrees, clamped to `[-90, 90]`; positive = pen leans right |
| `9` | 1 B | `int8_t` | `tiltY` | Vertical tilt in degrees, clamped to `[-90, 90]`; positive = pen leans toward the user |
| `10` | 4 B | `uint32_t` | `seq` | Monotonically increasing packet counter for out-of-order/stale packet filtering |
| `14` | 2 B | `uint16_t` | `timestamp` | Sample time in 100 µs ticks, wrapping every 6.5 s; `0` = not provided (total = 16 bytes) |
