# sourced by daw_abc.sh. 
abc() { send a; ok 1 0 0 0 "$1, A"; send b; ok 0 1 0 0 "$1, B"; send c; ok 0 0 ${2:-0} ${3:-1} "$1, C"; send a; ok 1 0 0 0 "$1, back on A"; }
straight() { if ways "^$1.*$D:playback_AUX[01] " | grep -q .; then echo "FAIL  $1 also plays straight to the speakers"; bad=1; else echo "ok    $1 never straight to the speakers"; fi; }
ok 0 0 0 0 "nothing plays"
pw-cat -p "$T/st.wav" & P=$!; sleep 2; abc "computer sound"; kill $P
daw; abc "DAW, PipeWire"; straight daw
pw-metadata 0 default.configured.audio.sink >/dev/null; kill $DP; sleep 1
pw-jack jd jackdaw "Digiface.*playback" 60 >/dev/null 2>&1 & J=$!; sleep 3; abc "DAW, JACK"; straight jackdaw; pkill jd; sleep 1
# the DAW device: out on 1 and 2 through the mixer, 13 and 14 straight out, the interface's inputs come in
pw-cat -p --target whiskermix-daw --channel-map "$aux" -P '{ node.name=dawdev }' "$T/daw.wav" & P=$!; sleep 3; abc "WhiskerMix DAW"
[ "$(ways "^whiskermix-daw:monitor_AUX12.*$D:playback_AUX12 " | wc -l)" = 1 ] && echo "ok    channel 13 of the DAW device goes straight out" || { echo "FAIL  channel 13 of the DAW device"; bad=1; }
pw-cat -p --target 0 --channel-map AUX4,AUX5 -P '{ node.name=synth }' "$T/st.wav" & I=$!; sleep 1; for k in 4 5; do pw-link synth:output_AUX$k alsa_input.usb-RME_Digiface_USB-00.pro-input-0:input_AUX$k; done
in=$(timeout 2 pw-record --target whiskermix-daw-in --channel-map AUX3,AUX4,AUX5 --format s16 "$T/r.wav" 2>/dev/null; python3 "$T/lv.py" "$T/r.wav"); echo "$in" | grep -qE '^ +- +-[0-9]+ +-[0-9]+' && echo "ok    interface inputs 5/6 arrive in the DAW device, on the same channels   $in" || { echo "FAIL  inputs in the DAW device: $in"; pw-link -l | grep -A2 'daw-in:capture_AUX[345]'; bad=1; }
kill $P $I; sleep 1
# a program that keeps putting its direct connection back is moved, not left on the direct way
daw; ( for i in $(seq 1 120); do for k in 0 1; do pw-link daw:output_AUX$k $D:playback_AUX$k 2>/dev/null; done; sleep 0.25; done ) & R=$!; sleep 6; kill $R; sleep 13; abc "DAW that insisted"; straight daw; grep insists "$T/app.log"; kill $DP; sleep 1
