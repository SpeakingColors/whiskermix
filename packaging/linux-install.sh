#!/bin/sh
# WhiskerMix installer (Linux, per user). Usage: sh install.sh [--yes]
#   --yes  answer yes to the optional steps (48 kHz PipeWire setting, media-key rule, virtual devices) without asking
# What it does: copies the app to ~/.local/opt/whiskermix, the Shimmer plugins to ~/.vst3, the wm-* tools to ~/.local/bin,
# adds a menu entry, installs the Digiface USB rule (sudo once), and then checks the audio system (PipeWire, which also
# serves PulseAudio and JACK apps) and switches the Digiface to the Pro Audio profile if it is plugged in.
set -e
yes=0; [ "${1:-}" = "--yes" ] && yes=1
ask() { [ "$yes" = 1 ] && return 0; printf '%s [y/N] ' "$1"; read -r a || a=""; case "$a" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac; }
here="$(cd "$(dirname "$0")" && pwd)"
opt="$HOME/.local/opt/whiskermix"; bin="$HOME/.local/bin"
mkdir -p "$opt" "$HOME/.vst3" "$HOME/.local/share/applications" "$HOME/.local/share/icons" "$bin"
cp -r "$here/app/." "$opt/"; chmod +x "$opt/WhiskerMix" "$opt/ShimmerDelay" "$opt/ShimmerReverb"
mkdir -p "$opt/udev"; cp "$here/udev/"*.rules "$opt/udev/"   # kept so wm-doctor --fix can put the rule back
cp -r "$here/plugins/." "$HOME/.vst3/"
cp "$here/assets/whiskermix-logo.svg" "$HOME/.local/share/icons/whiskermix.svg"
if [ -d "$here/tools" ]; then
  for t in "$here/tools/"wm-*; do [ -f "$t" ] && cp "$t" "$bin/" && chmod +x "$bin/$(basename "$t")"; done
  case ":$PATH:" in *":$bin:"*) ;; *) echo "Note: $bin is not in your PATH; run the tools with their full path or add it to PATH." ;; esac
fi
cat > "$HOME/.local/share/applications/whiskermix.desktop" <<D
[Desktop Entry]
Type=Application
Name=WhiskerMix
Comment=Mixer and MIDI hub for RME Digiface USB
Exec="$opt/WhiskerMix"
Icon=whiskermix
StartupWMClass=WhiskerMix
Categories=AudioVideo;Audio;Mixer;
D
echo "Installing the Digiface USB rule (sudo needed once)..."
sudo cp "$here/udev/70-whiskermix-digiface.rules" /etc/udev/rules.d/
if [ -f "$here/udev/71-whiskermix-mediakeys.rules" ] && ask "Let WhiskerMix read media keys (volume, mute) for its key listener? This lets your user read media-key devices, not typing keyboards."; then
  sudo cp "$here/udev/71-whiskermix-mediakeys.rules" /etc/udev/rules.d/
fi
sudo udevadm control --reload-rules && sudo udevadm trigger
if ask "Fix PipeWire at 48 kHz (recommended when the Digiface and Ferrofish run at 48 kHz)? Audio restarts for a moment."; then
  mkdir -p "$HOME/.config/pipewire/pipewire.conf.d"
  cat > "$HOME/.config/pipewire/pipewire.conf.d/10-whiskermix-rate.conf" <<P
# Written by the WhiskerMix installer. Remove this file to return to the system default.
context.properties = {
    default.clock.rate          = 48000
    default.clock.allowed-rates = [ 48000 ]
}
P
  systemctl --user restart pipewire pipewire-pulse wireplumber 2>/dev/null || echo "Note: could not restart PipeWire; log out and in again to apply the 48 kHz setting."
fi
if [ -f "$here/pipewire/20-whiskermix-devices.conf" ] && ask "Add the WhiskerMix virtual devices (Stream and Mic for other apps to record, Computer and Chat for apps to play to) and keep them linked? Audio restarts for a moment."; then
  mkdir -p "$HOME/.config/pipewire/pipewire.conf.d" "$HOME/.config/systemd/user"
  cp "$here/pipewire/20-whiskermix-devices.conf" "$HOME/.config/pipewire/pipewire.conf.d/"
  [ -x "$bin/wm-links" ] && "$bin/wm-links" init
  if [ -f "$here/systemd/whiskermix-links.service" ]; then
    cp "$here/systemd/whiskermix-links.service" "$HOME/.config/systemd/user/"
    systemctl --user daemon-reload 2>/dev/null || true
    systemctl --user restart pipewire pipewire-pulse wireplumber 2>/dev/null || echo "Note: could not restart PipeWire; log out and in again to get the virtual devices."
    systemctl --user enable --now whiskermix-links.service 2>/dev/null || echo "Note: could not start the link service; run: wm-links watch"
  fi
fi
if [ -x "$bin/wm-doctor" ]; then "$bin/wm-doctor" --fix || true; elif [ -x "$bin/wm-setup-audio" ]; then "$bin/wm-setup-audio" || true; fi
echo "Done. Replug the Digiface, run wm-doctor --fix once more, then start WhiskerMix from your menu."
