#!/bin/bash
# Builds mv7light, installs it for this user, and has macOS turn the MV7+ light off
# at login and whenever the mic is plugged in.
# Use: ./install.sh   or   ./install.sh --uninstall
set -euo pipefail

LABEL=io.github.juniperkatz.mv7light
BIN="$HOME/.local/bin/mv7light"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
LOG="$HOME/Library/Logs/mv7light.log"
DOMAIN="gui/$(id -u)"

SAVED="$HOME/Library/Application Support/mv7light"

# launchctl can return before the old job is gone, and loading the new one then fails.
stop_agent() {
    launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true
    for _ in {1..50}; do
        launchctl print "$DOMAIN/$LABEL" >/dev/null 2>&1 || return 0
        sleep 0.2
    done
    echo "macOS did not stop the old copy of mv7light. Log out, log in, and try again." >&2
    exit 1
}

if [ "$(uname)" != Darwin ]; then
    echo "mv7light works only on a Mac." >&2
    exit 1
fi
if [ "$(id -u)" = 0 ]; then
    echo "Run this without sudo. mv7light installs for your account only." >&2
    exit 1
fi

case "${1:-}" in
    "") ;;
    --uninstall)
        stop_agent
        rm -f "$PLIST"
        if [ -x "$BIN" ] && ! "$BIN" on; then
            echo "mv7light will no longer run by itself, but the light was not restored." >&2
            echo "Plug in the mic and run ./install.sh --uninstall again to restore it." >&2
            echo "If you no longer have the mic, delete $BIN and $SAVED." >&2
            exit 1
        fi
        rm -f "$BIN" "$LOG" "$SAVED/saved" "$SAVED/saved.new" "$SAVED/lock"
        rmdir "$SAVED" 2>/dev/null || true
        echo "Removed mv7light and restored the light."
        exit 0
        ;;
    *)
        echo "Use ./install.sh to install or ./install.sh --uninstall to remove." >&2
        exit 2
        ;;
esac

if ! xcode-select -p >/dev/null 2>&1; then
    echo "mv7light needs Apple's command line tools. Run xcode-select --install, then run this again." >&2
    exit 1
fi

# Build first, so a failed build leaves a working copy alone.
cd "$(dirname "$0")"
mkdir -p "$HOME/.local/bin" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
NEW="$BIN.new"
trap 'rm -f "$NEW"' EXIT
clang -O2 -Wall -o "$NEW" mv7light.c -framework IOKit -framework CoreFoundation
stop_agent
mv -f "$NEW" "$BIN"

# 5357 and 4121 are the USB vendor and product numbers of the MV7+.
cat > "$PLIST" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>Label</key>
	<string>$LABEL</string>
	<key>ProgramArguments</key>
	<array>
		<string>$BIN</string>
		<string>off</string>
		<string>--wait</string>
	</array>
	<key>RunAtLoad</key>
	<true/>
	<key>LaunchEvents</key>
	<dict>
		<key>com.apple.iokit.matching</key>
		<dict>
			<key>mv7plus</key>
			<dict>
				<key>IOProviderClass</key>
				<string>IOUSBHostDevice</string>
				<key>idVendor</key>
				<integer>5357</integer>
				<key>idProduct</key>
				<integer>4121</integer>
				<key>IOMatchLaunchStream</key>
				<true/>
			</dict>
		</dict>
	</dict>
	<key>StandardOutPath</key>
	<string>$LOG</string>
	<key>StandardErrorPath</key>
	<string>$LOG</string>
</dict>
</plist>
XML
plutil -lint -s "$PLIST"
launchctl bootstrap "$DOMAIN" "$PLIST"

echo "Installed. If the mic is plugged in, its light goes off in a few seconds."
echo "From now on the light turns off at login and whenever you plug the mic in."
case ":$PATH:" in
    *":$HOME/.local/bin:"*) echo "To bring the light back, run: mv7light on" ;;
    *) echo "To bring the light back, run: ~/.local/bin/mv7light on" ;;
esac
