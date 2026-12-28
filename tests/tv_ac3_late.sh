# sourced by daw_abc.sh with ONE_HDMI=1: TV_AC3 appears after WhiskerMix started, goes, comes back; WhiskerMix restarts
. <(sed -n "/^C6=/,/^vols;/p" "$here/tv_ac3.sh" | grep -v "^vols;")
echo "== TV_AC3 was never there at the start: default $(pactl get-default-sink)"; paplay --channel-map=front-left,front-right,front-center,lfe,rear-left,rear-right "$T/c4.wav" & P=$!; sleep 1; send c; tv_on; sleep 4; H2=TV_AC3
is "appears later: rear left on C (a program that already played)" "$(c6)" "- - -55 - - -"; echo "   default $(pactl get-default-sink)"
echo "== TV_AC3 goes, the normal HDMI comes"; tv_off; node $H1 "HDMI 1" Audio/Sink FL,FR "device.id=901 priority.session=700"; sleep 3; is "folded on the stereo HDMI" "$(rec alsa_output.pci-0000_0e_00.1.hdmi-stereo-extra1 FL,FR)" "-58 -"
tv_on; sleep 3; is "TV_AC3 back: preferred again, HDMI output still in the list" "$(c6)" "- - -55 - - -"; is "HDMI 1 gets nothing" "$(rec $H1 FL,FR)" "- -"
echo "== you choose another output yourself, later"; sleep 14; pactl set-default-sink $H1; sleep 2; echo "   default $(pactl get-default-sink)"; pactl set-default-sink whiskermix-surround
kill $P; kill $A; sleep 2; echo "== WhiskerMix closed: default $(pactl get-default-sink)"; "$app" >"$T/app.log" 2>&1 & A=$!; sleep 9; echo "== started again: $(vols) default $(pactl get-default-sink)"
paplay "$T/st.wav" & P=$!; sleep 2; send c; is "stereo on C after a restart" "$(c6)" "-55 -55 -58 -58 - -"; send a; is "on A" "$(a2)" "-57 -57"; kill $P
