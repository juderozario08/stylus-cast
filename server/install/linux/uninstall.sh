#!/bin/sh
# Stops stylus-cast-server, removes its autostart and the installed binary.
set -eu

config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
service=stylus-cast.service

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
    systemctl --user disable --now "$service" 2>/dev/null || true
    rm -f "$config_home/systemd/user/$service"
    systemctl --user daemon-reload
fi
pkill -x stylus-cast-server 2>/dev/null || true
rm -f "$config_home/autostart/stylus-cast.desktop" "$HOME/.local/bin/stylus-cast-server"

echo "Stylus-Cast server uninstalled."
echo "The /dev/uinput udev rule was kept; to remove it as well:"
echo "  sudo rm /etc/udev/rules.d/70-stylus-cast-uinput.rules /etc/modules-load.d/stylus-cast-uinput.conf"
