#!/bin/sh
# The command the app copies (Settings, Devices) must write the same rule as packaging/udev/70-whiskermix-digiface.rules.
cd "$(dirname "$0")/.."
t=$(mktemp -d); mkdir "$t/bin"; printf '#!/bin/sh\n[ "$1" = tee ] && cat > "%s/rule"; exit 0\n' "$t" > "$t/bin/sudo"; chmod +x "$t/bin/sudo"
sed -n 's/.*R"CMD(\(.*\))CMD".*/\1/p' src/app/SettingsView.h > "$t/cmd"; [ -s "$t/cmd" ] || { echo "command not found in SettingsView.h"; exit 1; }
PATH="$t/bin:$PATH" sh "$t/cmd"; grep -v '^#' packaging/udev/70-whiskermix-digiface.rules | diff - "$t/rule" && echo "udev command: same rule"
r=$?; rm -rf "$t"; exit $r
