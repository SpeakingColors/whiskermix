#!/bin/bash
# What a DAW's sound does on speakers A, B and C (HDMI), with the real app: a stand-in Digiface (34 channels out and in), two stand-in HDMI
# outputs and stand-in DAWs, measured at the outputs.   bash tests/daw_abc.sh APP     needs pipewire, wireplumber, pw-jack, pactl, Xvfb, python3
[ -n "$IN_BUS" ] || { export IN_BUS=1; exec dbus-run-session -- bash "$0" "$@"; }
app=$(realpath "$1"); here=$(dirname "$(realpath "$0")"); T=$(mktemp -d); export XDG_RUNTIME_DIR=$T HOME=$T DISPLAY=:79; chmod 700 "$T"; bad=0; mkdir -p "$T/.config/WhiskerMix"
D=alsa_output.usb-RME_Digiface_USB-00.pro-output-0; H1=alsa_output.pci-0000_03_00.1.hdmi-stereo; H2=alsa_output.pci-0000_0e_00.1.hdmi-stereo-extra1
Xvfb :79 -screen 0 1400x1100x24 >/dev/null 2>&1 & [ -n "$AC3" ] && { mkdir -p "$T/.config/pipewire/pipewire-pulse.conf.d"; printf 'stream.properties = {\n  channelmix.upmix = true\n  channelmix.upmix-method = simple\n}\n' > "$T/.config/pipewire/pipewire-pulse.conf.d/99-stereo-everywhere.conf"; }
pipewire >"$T/pw.log" 2>&1 & sleep 1; wireplumber >"$T/wp.log" 2>&1 & pipewire-pulse >"$T/pp.log" 2>&1 & sleep 2
aux=$(seq -s, -f 'AUX%g' 0 33)
node() { pw-cli create-node adapter "{ factory.name=support.null-audio-sink node.name=$1 node.description=\"$2\" media.class=$3 audio.position=[ $4 ] object.linger=true $5 }" >/dev/null; }
node $D "Digiface USB Pro" Audio/Sink "$aux" "device.id=900 priority.session=1000"; node alsa_input.usb-RME_Digiface_USB-00.pro-input-0 "Digiface USB Pro" Audio/Source/Virtual "$aux" "device.id=900 priority.session=1000"
tv_on() { TV=$(pactl load-module module-null-sink sink_name=TV_AC3 channels=6 channel_map=front-left,front-right,rear-left,rear-right,front-center,lfe sink_properties=device.description=TV_Surround_5.1); pactl set-default-sink TV_AC3; }   # what Bazzite's ac3-surround service does
tv_off() { pactl unload-module "$TV"; }
[ -n "$AC3" ] && { ONE_HDMI=1; H2=TV_AC3; tv_on; }
[ -n "$ONE_HDMI" ] || node $H1 "HDMI 1" Audio/Sink "${HPOS:-FL,FR}" "device.id=901 priority.session=700"
[ -n "$AC3" ] || node $H2 "HDMI 2 (receiver)" Audio/Sink "${HPOS:-FL,FR}" "device.id=902 priority.session=1500"; sleep 1
[ -n "$HDEF" ] && pw-metadata 0 default.configured.audio.sink "{\"name\":\"$H2\"}" Spa:String:JSON >/dev/null
python3 - "$T" <<'P'
import sys,wave,math,array
def w(name,ch,on):
    f=wave.open(sys.argv[1]+'/'+name,'wb');f.setnchannels(ch);f.setsampwidth(2);f.setframerate(48000)
    b=array.array('h');
    for i in range(4800):
        for c in range(ch): b.append(int(8000*math.sin(2*math.pi*440*i/48000)) if c in on else 0)
    for _ in range(1500): f.writeframes(b.tobytes())
    f.close()
w('daw.wav',34,(0,1)); w('st.wav',2,(0,1))
for i,n in enumerate(('FL','FR','FC','LFE','SL','SR')): w('c%d.wav'%i,6,(i,))
P
cat > "$T/lv.py" <<'P'
import sys,wave,array,math
w=wave.open(sys.argv[1]);n=w.getnchannels();a=array.array('h');a.frombytes(w.readframes(w.getnframes()));a=a[len(a)//2//n*n:]
print(' '.join('%4d'%round(20*math.log10(max(1e-6,math.sqrt(sum((x/32768)**2 for x in a[c::n])/max(1,len(a[c::n]))))))if any(a[c::n]) else '   -' for c in range(n)))
P
rec() { rm -f "$T/r.wav"; timeout ${3:-1.6} pw-record --target "$1" -P '{ stream.capture.sink=true node.name=probe }' --channel-map "$2" --format s16 "$T/r.wav" 2>/dev/null; python3 "$T/lv.py" "$T/r.wav" 2>/dev/null || echo "?"; }
levels() { echo "$(rec $D AUX0,AUX1) |$(rec $D AUX2,AUX3) |$([ -n "$ONE_HDMI" ] || rec $H1 "${HPOS:-FL,FR}") |$(rec $H2 "${HPOS:-FL,FR}")"; }

# ok A B H1 H2 "text": which outputs must sound (1) and which must be silent (0)
ok() { local l want="$1$2$3$4" got; l=$(levels); got=$(echo "$l" | awk -F'|' '{s="";for(i=1;i<=4;i++){s=s ($i ~ /[0-9]/ ? 1 : 0)} print s}'); if [ "$got" = "$want" ]; then echo "ok    $5   $l"; else echo "FAIL  $5: $got, not $want   $l"; bad=1; fi; }
send() { printf '%s\n' "$1" > "$T/whiskermix/control"; sleep 0.8; }
ways() { pw-link -l -o | awk '/^[^ ]/{o=$0} /\|->/{print o" > "$2" "$3" "$4}' | grep -E "$1"; }
daw() { pw-cat -p --target $D --channel-map "$aux" -P '{ node.name=daw }' "$T/daw.wav" & DP=$!; sleep 3; }
[ -n "$SET" ] && echo "{\"tooltips\":1,\"dbl\":1,\"auto\":1,\"onstart\":1,\"hold\":2.00,\"gr\":1,\"aggClock\":0,\"aggDrift\":0,\"rcIn\":\"\",$SET}" > "$T/.config/WhiskerMix/settings.json"
"$app" >"$T/app.log" 2>&1 & A=$!; sleep 10; echo "app: $(tail -1 "$T/.config/WhiskerMix/start.log")"
echo "                                   dBFS:  A (1/2) | B (3/4) | HDMI 1 | HDMI 2"
. "${STEPS:-$here/daw_abc_steps.sh}"
kill $A; sleep 1; kill $(jobs -p) 2>/dev/null; wait 2>/dev/null; rm -rf "$T"; [ $bad = 0 ] && echo "all right" || echo FAILED; exit $bad
