#!/bin/sh
# Installs stylus-cast-server for the current user and starts it with every desktop login.
# Usage: install.sh <path to built stylus-cast-server>
set -eu

here=$(cd "$(dirname "$0")" && pwd)
binary=${1:?usage: install.sh <stylus-cast-server binary>}

bin_dir="$HOME/.local/bin"
config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
unit_dir="$config_home/systemd/user"
autostart_dir="$config_home/autostart"
service=stylus-cast.service

have_systemd() {
    command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1
}

# 1. Stop a running copy so its binary can be replaced.
if have_systemd; then
    systemctl --user stop "$service" 2>/dev/null || true
fi

# A copy started by hand would keep port 9000 and stop the installed one from starting.
if pgrep -x stylus-cast-server >/dev/null 2>&1; then
    echo "[Warning] stylus-cast-server is already running (PID $(pgrep -x stylus-cast-server | tr '\n' ' '))."
    echo "          Stop it (Ctrl+C in its terminal) so the installed server can use its port."
fi

# 2. The server binary.
install -d "$bin_dir"
install -m 755 "$binary" "$bin_dir/stylus-cast-server"
echo "Installed $bin_dir/stylus-cast-server"

# 3. Permission to create the virtual pen tablet (asks for your password once).
if [ ! -f /etc/udev/rules.d/70-stylus-cast-uinput.rules ] || [ ! -w /dev/uinput ]; then
    echo "Granting this desktop user access to /dev/uinput (needs sudo)..."
    sudo sh -c "
        modprobe uinput || true
        install -D -m 644 '$here/70-stylus-cast-uinput.rules' /etc/udev/rules.d/70-stylus-cast-uinput.rules
        install -D -m 644 '$here/stylus-cast-uinput.conf' /etc/modules-load.d/stylus-cast-uinput.conf
        udevadm control --reload-rules
        udevadm trigger --subsystem-match=misc --sysname-match=uinput
    "
    udevadm settle 2>/dev/null || sleep 1
fi
if [ ! -w /dev/uinput ]; then
    echo "[Warning] /dev/uinput is still not writable; log out and back in, then run: systemctl --user restart $service"
fi

# 4. Start with the desktop session.
install -d "$autostart_dir"
if have_systemd; then
    install -d "$unit_dir"
    cat >"$unit_dir/$service" <<EOF
[Unit]
Description=Stylus-Cast S-Pen tablet server
PartOf=graphical-session.target
After=graphical-session.target

[Service]
ExecStart=%h/.local/bin/stylus-cast-server
Restart=on-failure
RestartSec=2

[Install]
WantedBy=graphical-session.target
EOF
    # Desktops that do not start graphical-session.target still run XDG autostart entries;
    # starting an already running service does nothing, so both paths are safe together.
    cat >"$autostart_dir/stylus-cast.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Stylus-Cast Server
Comment=S-Pen tablet server
Exec=sh -c 'systemctl --user import-environment WAYLAND_DISPLAY DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE; systemctl --user start $service'
NoDisplay=true
X-GNOME-Autostart-enabled=true
EOF
    systemctl --user daemon-reload
    systemctl --user enable "$service" >/dev/null 2>&1
    echo "Enabled $service (starts with your desktop session)"

    if [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then
        systemctl --user import-environment WAYLAND_DISPLAY DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE 2>/dev/null || true
        systemctl --user restart "$service"
        sleep 1
        if systemctl --user is-active --quiet "$service"; then
            echo "Stylus-Cast server is running. Logs: journalctl --user -u $service -f"
        else
            echo "[Warning] The service did not start. See: journalctl --user -u $service"
        fi
    fi

    if ! systemctl --user is-active --quiet graphical-session.target; then
        echo
        echo "Note: your session does not start graphical-session.target. If your compositor does not"
        echo "run XDG autostart entries (e.g. Hyprland or Sway without uwsm), add this to its config:"
        echo "  Hyprland: exec-once = systemctl --user import-environment WAYLAND_DISPLAY DISPLAY && systemctl --user start $service"
        echo "  Sway:     exec \"systemctl --user import-environment WAYLAND_DISPLAY DISPLAY && systemctl --user start $service\""
    fi
else
    # No systemd user manager: launch the server directly from XDG autostart.
    cat >"$autostart_dir/stylus-cast.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Stylus-Cast Server
Comment=S-Pen tablet server
Exec=$bin_dir/stylus-cast-server --log ${XDG_STATE_HOME:-$HOME/.local/state}/stylus-cast.log
NoDisplay=true
X-GNOME-Autostart-enabled=true
EOF
    install -d "${XDG_STATE_HOME:-$HOME/.local/state}"
    echo "Added $autostart_dir/stylus-cast.desktop (starts at your next login)"
fi
