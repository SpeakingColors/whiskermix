#!/bin/bash
# The window is never narrower than the mixer needs (wider is fine, the pages fill it) under KDE's window manager: remembered stretched, resized, dragged at an edge, maximised and back.
#   bash tests/window_shape.sh APP      needs Xvfb, kwin_x11, wmctrl, xdotool
app=$(realpath "$1"); t=$(mktemp -d); export HOME=$t XDG_RUNTIME_DIR=$t DISPLAY=:78 LIBGL_ALWAYS_SOFTWARE=1; chmod 700 "$t"; bad=0
if [ -z "$IN_BUS" ]; then export IN_BUS=1; exec timeout 120 dbus-run-session -- bash "$0" "$app"; fi
Xvfb :78 -screen 0 1600x1500x24 >/dev/null 2>&1 & XV=$!; sleep 2; kwin_x11 >"$t/kwin.log" 2>&1 & K=$!; sleep 5
mkdir -p "$t/.config/WhiskerMix"; echo '{"tooltips":1,"dbl":1,"auto":1,"onstart":1,"hold":2.00,"gr":1,"aggClock":0,"aggDrift":0,"rcIn":"","x_closeTold":1.000,"s_win":"100 100 780 1200"}' > "$t/.config/WhiskerMix/settings.json"
"$app" >"$t/app.log" 2>&1 & A=$!; sleep 6
look() { eval "$(xdotool getwindowgeometry --shell "$w")"; python3 -c "
import sys; w,h=$WIDTH,$HEIGHT; ok=h<=w*931/1082+4; print('$1:',w,'x',h,'fits' if ok else 'TOO NARROW'); sys.exit(0 if ok or '$2'=='any' else 1)" || bad=1; }
w=$(xdotool search --onlyvisible --name '^WhiskerMix$' | tail -1); [ -n "$w" ] || { echo "no window"; cat "$t/app.log"; exit 1; }
xprop -id "$w" WM_NORMAL_HINTS | tee "$t/hints" | grep -i aspect || { cat "$t/hints"; echo "no shape told to the window manager"; bad=1; }
look "remembered stretched"
xdotool windowsize "$w" 700 1100; sleep 2; look "resized"
drag() { xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; for i in 1 2 3 4 5 6 7 8; do xdotool mousemove_relative -- $3 $4; sleep 0.05; done; xdotool mouseup 1; sleep 2; }
eval "$(xdotool getwindowgeometry --shell "$w")"; drag $((X+WIDTH/2)) $((Y+HEIGHT+1)) 0 25; look "bottom edge dragged"
eval "$(xdotool getwindowgeometry --shell "$w")"; drag $((X+WIDTH+1)) $((Y+HEIGHT/2)) 15 0; look "right edge dragged"
xdotool windowsize "$w" 1500 800; sleep 3; look "made wide"; [ "$WIDTH" = 1500 ] || { echo "FAIL a wide window was pushed back to $WIDTH"; bad=1; }
wmctrl -i -r "$w" -b add,maximized_vert,maximized_horz; sleep 2; look "maximised" any
wmctrl -i -r "$w" -b remove,maximized_vert,maximized_horz; sleep 2; look "back from maximised"
import -window root /tmp/shape.png 2>/dev/null; kill $A; sleep 2; grep -o '"s_win":"[^"]*"' "$t/.config/WhiskerMix/settings.json"; kill $K $XV 2>/dev/null
[ $bad = 0 ] && echo "OK" || echo "FAILED"; exit $bad
