#!/bin/bash
# Drags the edges with pauses, as a hand does: the drawing must follow the window, no black strip.   bash tests/window_drag.sh APP      needs Xvfb, kwin_x11, xdotool, imagemagick, python3-pil
app=$(realpath "$1"); [ -n "$IN_BUS" ] || { export IN_BUS=1; exec timeout 100 dbus-run-session -- bash "$0" "$app"; }
t=$(mktemp -d); export HOME=$t XDG_RUNTIME_DIR=$t DISPLAY=:78; chmod 700 $t
Xvfb :78 -screen 0 1900x1500x24 >/dev/null 2>&1 & sleep 2; kwin_x11 >$t/k 2>&1 & sleep 5; mkdir -p $t/.config/WhiskerMix; echo '{"tooltips":1,"x_closeTold":1.000,"s_win":"100 100 780 671"}' > $t/.config/WhiskerMix/settings.json
"$app" >/dev/null 2>&1 & sleep 6; w=$(xdotool search --onlyvisible --name '^WhiskerMix$' | tail -1)
band() { import -window $w $t/band.png; eval "$(xdotool getwindowgeometry --shell $w)"; python3 -c "
from PIL import Image; im=Image.open('$t/band.png').convert('RGB'); W,H=im.size; y=H//2
r=0
while r<W and max(im.getpixel((W-1-r,y)))<4: r+=1
b=0
while b<H and max(im.getpixel((W//2,H-1-b)))<4: b+=1
ok=r<3 and b<3; print('ok   ' if ok else 'FAIL ','$1: window',W,'x',H,' black at the right',r,' bottom',b); __import__('sys').exit(0 if ok else 1)" || bad=1; }
bad=0; band start
for e in "right 25 0" "corner 20 5" "bottom 0 20" "right -30 0"; do set -- $e; eval "$(xdotool getwindowgeometry --shell $w)"; case $1 in right) x=$((X+WIDTH+1)); y=$((Y+HEIGHT/2));; bottom) x=$((X+WIDTH/2)); y=$((Y+HEIGHT+1));; *) x=$((X+WIDTH+1)); y=$((Y+HEIGHT+1));; esac
 xdotool mousemove $x $y; sleep 0.3; xdotool mousedown 1; for i in 1 2 3 4; do xdotool mousemove_relative -- $2 $3; sleep 0.1; done; sleep 0.9; for i in 1 2 3; do xdotool mousemove_relative -- $2 $3; sleep 0.1; done; sleep 0.7; band "$1 held"; xdotool mouseup 1; sleep 2; band "$1 let go"; done
kill $(jobs -p) 2>/dev/null; [ $bad = 0 ] && echo OK || echo FAILED; exit $bad
