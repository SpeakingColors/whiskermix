# sourced by daw_abc.sh with HPOS=FL,FR,RL,RR,FC,LFE: an HDMI output that takes six plain channels
S=whiskermix-surround
one() { pw-cat -p --target $S --channel-map FL,FR,FC,LFE,RL,RR "$T/c$1.wav" & P=$!; sleep 1.5; local h a; send c; h=$(rec $H2 FL,FR,FC,LFE,RL,RR); send a; a=$(rec $D AUX0,AUX1); kill $P; sleep 0.7
  local gh ga; gh=$(echo "$h" | awk '{s="";for(i=1;i<=NF;i++)s=s ($i=="-"?0:1);print s}'); ga=$(echo "$a" | awk '{s="";for(i=1;i<=NF;i++)s=s ($i=="-"?0:1);print s}')
  if [ "$gh" = "$3" ] && [ "$ga" = "$4" ]; then echo "ok    $2   C: $h   A: $a"; else echo "FAIL  $2   C: $h   A: $a   not $3 $4"; bad=1; fi; }
one 0 "front left " 100000 10; one 1 "front right" 010000 01; one 2 "centre     " 001000 11; one 3 "sub        " 000100 00; one 4 "surround L " 000010 10; one 5 "surround R " 000001 01
[ "$(pactl get-default-sink)" = $S ] && echo "ok    new programs find 5.1" || { echo "FAIL  default $(pactl get-default-sink)"; bad=1; }
