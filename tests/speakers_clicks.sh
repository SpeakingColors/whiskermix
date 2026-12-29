# sourced by daw_abc.sh with AC3=1: speakers changed by real clicks in the menus of the outputs, measured at the sockets (needs xdotool; the window has to be at 159,85, 100%)
#   AC3=1 STEPS=tests/speakers_clicks.sh bash tests/daw_abc.sh APP
rc() { xdotool mousemove $((159+$1)) $((85+$2)) click 3; sleep 1; }
hv() { xdotool mousemove $((159+$1)) $((85+$2)); sleep 1; }
ck() { hv $1 $2; xdotool click 1; sleep 1.5; }
up() { for i in 1 2 3 4 5 6; do send "vol+ 6"; done; }
# is "text" wanted: which of 1 2 3 4 5 6 15 16 and FL FR FC LFE SL SR sound
is() { local l g; l="$(rec $D AUX0,AUX1,AUX2,AUX3,AUX4,AUX5,AUX14,AUX15) | $(rec $H2 FL,FR,FC,LFE,RL,RR)"; g=$(echo "$l" | awk '{s="";for(i=1;i<=NF;i++)s=s ($i=="|"?" ":$i=="-"?0:1);print s}'); if [ "$g" = "$2" ]; then echo "ok    $1   $l"; else echo "FAIL  $1: $g, not $2   $l"; bad=1; fi; }
send a; up; pw-cat -p --target whiskermix-surround --channel-map FL,FR,FC,LFE,RL,RR "$T/c0.wav" & P=$!; sleep 1; is "a sound on the left only, speaker A" "10000000 000000"
rc 91 662; hv 250 313; hv 440 313; ck 440 401; is "ADAT 5/6 made D: A still plays alone" "10000000 000000"; ck 1006 716; is "D" "00001000 000000"
send a; rc 830 662; hv 600 291; hv 850 291; ck 850 434; is "A as one mono speaker, nothing leaks to other sockets" "10000000 000000"
send c; up; is "C in 5.1" "00000000 100000"
send b; up; rc 757 662; hv 500 269; hv 800 269; ck 800 269; is "Main B is no speaker any more, C became B" "00000000 100000"
sleep 3; kill $A; sleep 2; "$app" >"$T/app2.log" 2>&1 & A=$!; sleep 9; is "the same after a restart" "00000000 100000"
kill $P
