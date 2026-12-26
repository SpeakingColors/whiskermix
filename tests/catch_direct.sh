#!/bin/bash
# The way a DAW's sound takes when it plays straight to the interface. Needs pipewire, wireplumber, pw-link, pw-cat; sound hardware is not needed.
# In a container without logind first: mkdir -p /run/systemd/{seats,sessions,users,machines}
cd "$(dirname "$0")/.." || exit 1; T=$(mktemp -d); export XDG_RUNTIME_DIR=$T HOME=$T; bad=0
g++ -std=c++17 -O1 -Isrc tests/catch_direct_test.cpp src/pipewire/PipeGraph.cpp $(pkg-config --cflags --libs libpipewire-0.3) -lpthread -o "$T/t" || exit 1
export DBUS_SESSION_BUS_ADDRESS=unix:path=$T/bus; dbus-daemon --session --address="$DBUS_SESSION_BUS_ADDRESS" --nofork >/dev/null 2>&1 & P0=$!; sleep 0.5; pipewire >"$T/pw.log" 2>&1 & P1=$!; sleep 1; wireplumber >"$T/wp.log" 2>&1 & P2=$!; sleep 2
aux=$(seq -s, -f 'AUX%g' 0 33)
node() { pw-cli create-node adapter "{ factory.name=support.null-audio-sink node.name=$1 node.description=\"$2\" media.class=Audio/Sink audio.position=[ $3 ] monitor.channel-volumes=true object.linger=true }" >/dev/null; }
node alsa_output.usb-RME_Digiface_USB.pro-output-0 "Digiface USB" "$aux"; node whiskermix WhiskerMix FL,FR; sleep 1
python3 -c "
import wave; w=wave.open('$T/a.wav','wb'); w.setnchannels(16); w.setsampwidth(2); w.setframerate(48000); w.writeframes(b'\0\0'*16*48000*120)"
pw-cat -p --target alsa_output.usb-RME_Digiface_USB.pro-output-0 --channel-map "$(seq -s, -f 'AUX%g' 0 15)" -P '{ node.name=daw }' "$T/a.wav" & P3=$!; sleep 2
links() { pw-link -l -o 2>/dev/null | awk '/^[^ ]/{o=$0} /\|->/{print o" > "$2}' | grep -E "^(daw|whiskermix):" | sort; }
is() { local n; n=$(links | grep -cE "$1"); if [ "$n" = "$2" ]; then echo "ok    $3"; else echo "FAIL  $3 (found $n, not $2)"; bad=1; fi; }
D=alsa_output.usb-RME_Digiface_USB.pro-output-0
is "^daw:.* > $D" 16 "the DAW plays straight to the interface"
coproc G { "$T/t"; }; say() { echo "$1" >&"${G[1]}"; read -r -t 5 a <&"${G[0]}"; echo "      $a"; }
sleep 3; say status; links >"$T/l1"
is "^daw:.*AUX(0|1) > whiskermix:" 2 "channels 1 and 2 go into the mixer"
is "^daw:.*AUX(0|1) > $D" 0 "and no longer straight to the speakers"
is "^daw:.* > $D" 14 "the other channels stay direct"
is "^whiskermix:.* > $D" 2 "the mixer feeds the speakers"
sleep 4; is "^daw:.*AUX(0|1) > " 2 "it stays that way"
say off; sleep 2; is "^daw:.*AUX(0|1) > $D" 0 "switched off: no jump to full level"; is "^daw:.* > whiskermix" 0 "and nothing goes into the mixer"
say on
kill $P3; sleep 1; pw-cat -p --target $D --channel-map "$(seq -s, -f 'AUX%g' 0 15)" -P '{ node.name=daw }' "$T/a.wav" & P3=$!; sleep 3
is "^daw:.*AUX(0|1) > whiskermix:" 2 "a DAW that starts later is caught too"; is "^daw:.*AUX(0|1) > $D" 0 "one way only"
say quit; sleep 2; is "^daw:.*AUX(0|1) > $D" 0 "WhiskerMix closed: no jump to full level"
kill $P3; sleep 1; pw-cat -p --target $D --channel-map "$(seq -s, -f 'AUX%g' 0 15)" -P '{ node.name=daw }' "$T/a.wav" & P3=$!; sleep 2; is "^daw:.* > $D" 16 "the DAW opens its device again: straight to the interface"
[ $bad = 0 ] && echo "all right" || { echo FAILED; links; tail -5 "$T/wp.log"; }
kill $P3 $P2 $P1 $P0 2>/dev/null; wait 2>/dev/null; rm -rf "$T"; exit $bad
