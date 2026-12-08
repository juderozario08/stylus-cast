#!/bin/sh
# Installs stylus-cast-server for the current user and starts it at every login (LaunchAgent).
# Usage: install.sh <path to built stylus-cast-server>
set -eu

binary=${1:?usage: install.sh <stylus-cast-server binary>}

label=com.styluscast.server
dest="$HOME/Library/Application Support/StylusCast"
plist="$HOME/Library/LaunchAgents/$label.plist"
log="$HOME/Library/Logs/StylusCast.log"
domain="gui/$(id -u)"

# Stop a running copy so its binary can be replaced.
launchctl bootout "$domain/$label" 2>/dev/null || true

# A copy started by hand would keep port 9000 and stop the installed one from starting.
if pgrep -x stylus-cast-server >/dev/null 2>&1; then
    echo "[Warning] stylus-cast-server is already running (PID $(pgrep -x stylus-cast-server | tr '\n' ' '))."
    echo "          Stop it (Ctrl+C in its terminal) so the installed server can use its port."
fi

mkdir -p "$dest" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
install -m 755 "$binary" "$dest/stylus-cast-server"
echo "Installed $dest/stylus-cast-server"

cat >"$plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key>
    <string>$label</string>
    <key>ProgramArguments</key>
    <array>
        <string>$dest/stylus-cast-server</string>
        <string>--prompt-accessibility</string>
    </array>
    <key>RunAtLoad</key>
    <true/>
    <key>KeepAlive</key>
    <dict>
        <key>SuccessfulExit</key>
        <false/>
    </dict>
    <key>ProcessType</key>
    <string>Interactive</string>
    <key>StandardOutPath</key>
    <string>$log</string>
    <key>StandardErrorPath</key>
    <string>$log</string>
</dict>
</plist>
EOF

launchctl bootstrap "$domain" "$plist"
echo "Stylus-Cast server is running and will start at every login. Logs: $log"
echo
echo "Accessibility: allow 'stylus-cast-server' in System Settings > Privacy & Security > Accessibility"
echo "(macOS asks now if it is not allowed yet). After each reinstall, remove and re-add it there,"
echo "then run: launchctl kickstart -k $domain/$label"
