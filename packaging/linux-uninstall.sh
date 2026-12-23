#!/bin/sh
rm -rf "$HOME/.local/opt/whiskermix" "$HOME/.vst3/ShimmerDelay.vst3" "$HOME/.vst3/ShimmerReverb.vst3" \
  "$HOME/.local/share/applications/whiskermix.desktop" "$HOME/.local/share/icons/whiskermix.svg" "$HOME/.config/autostart/whiskermix.desktop"
for t in wm-doctor wm-links wm-monitor wm-hdmi wm-digiface-clock wm-setup-audio wm-hw-routing.sh wm-diagnose.sh; do rm -f "$HOME/.local/bin/$t"; done
systemctl --user disable --now whiskermix-links.service 2>/dev/null || true
rm -f "$HOME/.config/systemd/user/whiskermix-links.service" "$HOME/.config/pipewire/pipewire.conf.d/20-whiskermix-devices.conf"
rm -f "$HOME/.config/pipewire/pipewire.conf.d/10-whiskermix-rate.conf"
sudo rm -f /etc/udev/rules.d/70-whiskermix-digiface.rules /etc/udev/rules.d/71-whiskermix-mediakeys.rules
echo "WhiskerMix removed. Your settings in ~/.config/whiskermix were kept."
