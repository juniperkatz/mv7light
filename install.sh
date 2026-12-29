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

launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true

if [ "${1:-}" = "--uninstall" ]; then
    [ -x "$BIN" ] && "$BIN" on || true
    rm -f "$PLIST" "$BIN" "$LOG" "$HOME/Library/Application Support/mv7light/saved"
    rmdir "$HOME/Library/Application Support/mv7light" 2>/dev/null || true
    echo "Removed mv7light."
    exit 0
fi

if ! xcode-select -p >/dev/null 2>&1; then
    echo "mv7light needs Apple's command line tools. Run xcode-select --install, then run this again." >&2
    exit 1
fi

cd "$(dirname "$0")"
mkdir -p "$HOME/.local/bin" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
clang -O2 -Wall -o "$BIN" mv7light.c -framework IOKit -framework CoreFoundation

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

echo "Installed. The light turns off at login and whenever the mic is plugged in."
case ":$PATH:" in
    *":$HOME/.local/bin:"*) ;;
    *) echo "Terminal does not search ~/.local/bin, so run the program as $BIN." ;;
esac
