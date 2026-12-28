# sourced by daw_abc.sh with AC3=1: a stand-in for Bazzite's TV_AC3 (6 channels, no HDMI output in the system), with the file that copies stereo
# programs to the rear speakers.   AC3=1 STEPS=tests/tv_ac3.sh bash tests/daw_abc.sh APP
C6=FL,FR,RL,RR,FC,LFE
c6() { rec TV_AC3 $C6; }; a2() { rec $D AUX0,AUX1; }; b2() { rec $D AUX2,AUX3; }
is() { # text, got, wanted numbers ("-" = silent), each at most 1 dB off
  if python3 - "$2" "$3" <<'P'
import sys
g,w=sys.argv[1].split(),sys.argv[2].split(); sys.exit(0 if len(g)==len(w) and all((a=='-')==(b=='-') and (a=='-' or abs(float(a)-float(b))<=1) for a,b in zip(g,w)) else 1)
P
  then echo "ok    $1   $2"; else echo "FAIL  $1   got $2   not $3"; bad=1; fi; }
one() { paplay --channel-map=front-left,front-right,front-center,lfe,rear-left,rear-right "$T/c$1.wav" & P=$!; sleep 1.5; }
vols() { python3 - "$T" <<'P'
import json,sys; d=json.load(open(sys.argv[1]+'/.config/WhiskerMix/autosave.wmix')); print({b['name']:b['volume'] for b in d['buses'] if b['crm']})
P
}
vols; pactl list short sinks | cut -f2,4,5,6; echo "default: $(pactl get-default-sink)"
[ "$(pactl get-default-sink)" = whiskermix-surround ] && echo "ok    the computer's output has six channels" || { echo "FAIL  default output $(pactl get-default-sink)"; bad=1; }
echo "-- real 5.1 on C (-40 dB), one channel at a time: FL FR RL RR FC LFE; then A (-42) and B (-27.6) as stereo"
n=0; for t in "FL|-55 - - - - -|-57 -|-43 -" "FR|- -55 - - - -|- -57|- -43" "FC|- - - - -55 -|-60 -60|-46 -46" "LFE|- - - - - -55|- -|- -" "RL|- - -55 - - -|-60 -|-46 -" "RR|- - - -55 - -|- -60|- -46"; do
  IFS='|' read -r who wc wa wb <<< "$t"; one $n; send c; is "$who on C" "$(c6)" "$wc"; is "     A stays silent while C plays" "$(a2)" "- -"; send a; is "$who on A" "$(a2)" "$wa"; is "     C stays silent while A plays" "$(c6)" "- - - - - -"; send b; is "$who on B" "$(b2)" "$wb"; kill $P; wait $P 2>/dev/null; n=$((n+1)); done
echo "-- stereo programs, with the system's own rear copies switched on"
paplay "$T/st.wav" & P=$!; sleep 2; send c; is "stereo on C: rear 3 dB lower" "$(c6)" "-55 -55 -58 -58 - -"; send a; is "stereo on A: not louder" "$(a2)" "-57 -57"; send b; is "stereo on B: not louder" "$(b2)" "-43 -43"
echo "-- volume, mute, dim on all six"
kill $P; python3 - "$T" <<'P'
import sys,wave,math,array
f=wave.open(sys.argv[1]+'/all.wav','wb');f.setnchannels(6);f.setsampwidth(2);f.setframerate(48000);b=array.array('h')
for i in range(4800): b.extend([int(8000*math.sin(2*math.pi*(300+100*c)*i/48000)) for c in range(6)])
for _ in range(1500): f.writeframes(b.tobytes())
f.close()
P
paplay --channel-map=front-left,front-right,front-center,lfe,rear-left,rear-right "$T/all.wav" & P=$!; sleep 2; send c
is "all six on C" "$(c6)" "-55 -55 -55 -55 -55 -55"; send "vol+ 6"; sleep 0.5; is "volume up (lands on a whole step, -36 dB)" "$(c6)" "-51 -51 -51 -51 -51 -51"; send "vol- 6"; send dim; is "dim" "$(c6)" "-77 -77 -77 -77 -77 -77"; send dim; send mute; is "mute" "$(c6)" "- - - - - -"; send mute; is "mute off" "$(c6)" "-57 -57 -57 -57 -57 -57"
echo "-- TV_AC3 goes away and comes back, three times, with sound playing"
for i in 1 2 3; do tv_off; sleep 3; is "gone: nothing on A or B" "$(a2) $(b2)" "- - - -"; [ "$(pactl get-default-sink)" = whiskermix-surround ] || { echo "FAIL  default while gone: $(pactl get-default-sink)"; bad=1; }; tv_on; sleep 3
  is "back: C plays again" "$(c6)" "-57 -57 -57 -57 -57 -57"; [ "$(pactl get-default-sink)" = whiskermix-surround ] && echo "ok    programs still play through WhiskerMix" || { echo "FAIL  default after it came back: $(pactl get-default-sink)"; bad=1; }; done
kill $P; sleep 1
echo "-- DAWs"
daw; send c; is "DAW on the Digiface, on C" "$(c6)" "-57 -57 -60 -60 - -"; send a; is "DAW on A" "$(a2)" "-57 -57"; send b; is "DAW on B" "$(b2)" "-43 -43"; kill $DP; sleep 1
pw-jack jd jackdaw "Digiface.*playback" 60 >/dev/null 2>&1 & sleep 3; send c; is "JACK DAW on C" "$(c6)" "-57 -57 -60 -60 - -"; send a; is "JACK DAW on A" "$(a2)" "-57 -57"; pkill jd; sleep 1
pw-cat -p --target whiskermix-daw --channel-map "$aux" "$T/daw.wav" & P=$!; sleep 3; send c; is "WhiskerMix DAW on C" "$(c6)" "-57 -57 -60 -60 - -"; send a; kill $P; sleep 1
