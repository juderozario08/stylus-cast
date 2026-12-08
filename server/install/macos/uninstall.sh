#!/bin/sh
# Stops stylus-cast-server, removes its LaunchAgent and the installed binary.
set -eu

label=com.styluscast.server

launchctl bootout "gui/$(id -u)/$label" 2>/dev/null || true
rm -f "$HOME/Library/LaunchAgents/$label.plist"
rm -rf "$HOME/Library/Application Support/StylusCast"

echo "Stylus-Cast server uninstalled. You can also remove it from"
echo "System Settings > Privacy & Security > Accessibility."
