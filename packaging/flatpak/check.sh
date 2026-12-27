#!/bin/bash
# Installs the Flatpak on a computer without any Flatpak store set up and opens it.
#   bash packaging/flatpak/check.sh FILE.flatpak     (for a clean test machine, not for your own computer)
f=$(realpath "$1"); id=io.github.speakingcolors.WhiskerMix
fail() { echo "::error::$*"; exit 1; }
if [ -z "$IN_BUS" ]; then
  sudo apt-get update -q; sudo apt-get install -yq flatpak xvfb x11-utils dbus-user-session dbus-x11 imagemagick pipewire pipewire-bin wireplumber python3-gi python3-pil >/dev/null || fail "tools"
  export IN_BUS=1 XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
  sudo mkdir -p "$XDG_RUNTIME_DIR"; sudo chown "$(id -u)" "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
  exec dbus-run-session -- bash "$0" "$f"
fi
[ -z "$(flatpak remotes --user --columns=name)" ] || fail "this computer already has a user store, the test would prove nothing"
# exactly what Gear Updater runs
flatpak install --user -y --noninteractive --reinstall "$f" > i.log 2>&1 || { cat i.log; fail "install: $(tail -n 3 i.log | tr '\n' ' ')"; }
flatpak info --user $id
miss=$(flatpak run --command=sh $id -c 'ldd /app/bin/WhiskerMix' | grep "not found" | tr -s '\t\n' ' ')
[ -z "$miss" ] || fail "missing libraries: $miss"
# a stand-in for the Digiface (34 channels) and a screen's sound output
mkdir -p ~/.config/pipewire/pipewire.conf.d; cat > ~/.config/pipewire/pipewire.conf.d/standin.conf <<C
context.objects = [
 { factory = adapter args = { factory.name = support.null-audio-sink node.name = "alsa_output.usb-RME_Digiface_USB-00.pro-output-0" node.description = "Digiface USB Pro" media.class = Audio/Sink audio.position = [ $(seq -s, -f 'AUX%g' 0 33) ] priority.session = 1000 } }
 { factory = adapter args = { factory.name = support.null-audio-sink node.name = "alsa_output.pci-0.hdmi-stereo" node.description = "HDMI" media.class = Audio/Sink audio.position = [ FL FR ] priority.session = 1500 } }
]
C
pipewire > pw.log 2>&1 & sleep 2; [ -S "$XDG_RUNTIME_DIR/pipewire-0" ] || fail "no PipeWire to test against: $(tail -n 2 pw.log | tr '\n' ' ')"
wireplumber > wp.log 2>&1 & sleep 3      # as on every desktop: it is what lets a sandboxed app into PipeWire
Xvfb :77 -screen 0 1400x1100x24 & sleep 2; export DISPLAY=:77
flatpak run $id > x.log 2>&1 & sleep 12
xwininfo -root -tree | grep -i whiskermix || { cat x.log; fail "no window: $(tail -n 3 x.log | tr '\n' ' ')"; }
import -window root window.png; c=$(identify -format %k window.png); echo "colours on screen: $c"; [ "$c" -gt 3000 ] || fail "the window looks empty ($c colours)"
timeout 5 pw-cli ls Node > nodes.txt 2>&1; grep -q whiskermix nodes.txt || { cat x.log nodes.txt wp.log; fail "the app is not connected to PipeWire"; }
# from inside the sandbox: its devices are there, connected to the interface and the screen, and programs play into it
pw-link -l > links.txt; pw-metadata > meta.txt
for l in "whiskermix:Main L|playback_AUX0" "whiskermix:PH 33/34 L|playback_AUX32" "whiskermix-computer:monitor_FL|whiskermix:PB ADAT 1/2" "whiskermix:System out L|hdmi-stereo:playback_FL"; do
  grep -F -A4 -- "${l%%|*}" links.txt | grep -F -- '|->' | grep -qF -- "${l##*|}" || { cat links.txt x.log wp.log; fail "not connected: $l"; }; done
grep "default.audio.sink" meta.txt | grep -q whiskermix-computer || { cat meta.txt; fail "the computer's sound does not go to WhiskerMix"; }
# starts with the desktop: the entry is on the host, names the Flatpak, and what it runs works
a=~/.config/autostart/whiskermix.desktop; [ -f "$a" ] || fail "no start entry for the desktop"
cat "$a"; grep -qx "Exec=flatpak run $id --tray" "$a" || fail "the start entry does not start the Flatpak"
flatpak kill $id; sleep 2
# the mix must still be there after quitting: a fader is moved in the saved file, and has to come back out of the app that starts next
m=~/.var/app/$id/config/WhiskerMix/autosave.wmix; [ -f "$m" ] || fail "the mix is not saved in a folder that stays"
sed -i 's/\("name":"Main","volume":\)[-0-9.]*/\1-17.500/' "$m"; touch -d '1 hour ago' "$m"
$(sed -n 's/^Exec=//p' "$a") > boot.log 2>&1 & sleep 10
flatpak ps --columns=application | grep -q $id || { cat boot.log; fail "did not start the way the desktop starts it"; }
pw-link -l | grep -A1 -F "whiskermix:Main L" | grep -qF playback_AUX0 || fail "started hidden, but the sound is not connected"
grep -q '"name":"Main","volume":-17.500' "$m" && [ -n "$(find "$m" -mmin -5)" ] || { ls -l "$m"; grep -o '"name":"Main","volume":[-0-9.]*' "$m"; fail "the faders do not come back after a restart"; }
echo "faders after a restart: $(grep -o '"name":"Main","volume":[-0-9.]*' "$m")"
# a real update: the version people have now is put in and used, then this one goes over it while it runs, and the faders must stay
url=$(curl -fsSL https://api.github.com/repos/SpeakingColors/whiskermix/releases/latest | sed -n 's/.*"browser_download_url": *"\(.*WhiskerMix-v[^"]*\.zip\)".*/\1/p' | head -1)
if [ -n "$url" ] && curl -fsSL -o old.zip "$url" && unzip -qo old.zip '*.flatpak' -d old; then
  flatpak kill $id; sleep 2; flatpak install --user -y --noninteractive --reinstall "$(find old -name '*.flatpak' | head -1)" > i2.log 2>&1 || fail "older version: $(tail -n 3 i2.log | tr '\n' ' ')"
  sed -i 's/\("name":"Main","volume":\)[-0-9.]*/\1-18.500/' "$m"; rm -rf ~/.config/WhiskerMix-safe-copy; flatpak run $id > x2.log 2>&1 & sleep 10
  flatpak install --user -y --noninteractive --reinstall "$f" > i3.log 2>&1 || fail "update: $(tail -n 3 i3.log | tr '\n' ' ')"
  flatpak kill $id; sleep 2; flatpak run $id > x3.log 2>&1 & sleep 10
  grep -q '"name":"Main","volume":-18.500' "$m" || { grep -o '"name":"Main","volume":[-0-9.]*' "$m"; fail "the faders do not come back after an update from $url"; }
  echo "::notice::updated from ${url##*/}: the faders stayed"
  sed -i 's/\("name":"Main","volume":\)[-0-9.]*/\1-17.500/' "$m" ; flatpak kill $id; sleep 2; sed -i 's/\("name":"Main","volume":\)[-0-9.]*/\1-17.500/' "$m"; flatpak run $id > x4.log 2>&1 & sleep 10; echo x >/dev/null
else echo "::notice::the published version could not be fetched, the update was not tried"; fi
# even with the app's own folder gone the mix comes back from the second copy
flatpak kill $id; sleep 2; [ -f ~/.config/WhiskerMix-safe-copy/autosave.wmix ] || fail "no second copy of the mix"; rm -rf ~/.var/app/$id; flatpak run $id > x3.log 2>&1 & sleep 10
grep -q '"name":"Main","volume":-17.500' "$m" || fail "the faders do not come back after the app was removed with its data"; cat ~/.var/app/$id/config/WhiskerMix/start.log
/usr/bin/python3 "$(dirname "$0")/../../tests/tray_host.py" tray.png open > tray.log 2>&1 || { cat tray.log; fail "system tray: $(tail -n 1 tray.log)"; }
cat tray.log; cat x.log; flatpak kill $id
echo "::notice::installed without a store, opened, and connected the computer, the interface and HDMI"
