#!/usr/bin/env bash
# Runs native MaSzyna on its own Xvfb display to watch, photograph and click its screens (task maszyna 08:
# the originals in the game; screens.py renders them without it).
#
#   maszyna.sh start <scenery.scn> <vehicle> [extra eu07.ini lines...]
#   maszyna.sh key <xdotool key names...>      e.g. key shift+q
#   maszyna.sh click <x> <y> [button]          a press held HOLD seconds [1.5] in the MaSzyna window (1 left, 3 right)
#   maszyna.sh shot <file.png>                 the whole display
#   maszyna.sh windows                         the windows: id, geometry, name (python.displaywindows adds one per screen)
#   maszyna.sh winshot <window id> <file.png>  one window
#   maszyna.sh stop
#
# Environment (defaults in brackets):
#   MASZYNA_CONTENT  MaSzyna game root, mounted read only for eu07 [~/ORTS/maszyna]
#   EU07         the eu07 binary [newest ~/NetBeansProjects/maszyna/cmake-build-review/bin/eu07_*]
#   MASZYNA_SRC  MaSzyna's source, for its shaders and python/local [~/NetBeansProjects/maszyna]
#   RUN          the run directory (links to the content, eu07 writes here) [~/.cache/maszyna-screens/run]
#   DISPLAY_NUM  Xvfb display [93]
#   SIZE         window size [1280x720]
#   PY3FIX       paths under the content of Python 2 screens to give eu07 as Python 3 copies (py3fix.py), e.g.
#                "dynamic/pkp/impuls_v1/en63_renderer.py scripts/koliber.py"; the folders above them become
#                folders of links in RUN, the content itself is not touched
#   PYENV        a Python 3 environment with Pillow, given to eu07's Python as PYTHONPATH
#                [~/NetBeansProjects/maszyna/cmake-build-review/pyenv]
set -euo pipefail

CONTENT="${MASZYNA_CONTENT:-$HOME/ORTS/maszyna}"
MASZYNA_SRC="${MASZYNA_SRC:-$HOME/NetBeansProjects/maszyna}"
EU07="${EU07:-$(ls -t "$MASZYNA_SRC"/cmake-build-review/bin/eu07_* 2>/dev/null | head -n 1)}"
RUN="${RUN:-${XDG_CACHE_HOME:-$HOME/.cache}/maszyna-screens/run}"
DISPLAY_NUM="${DISPLAY_NUM:-93}"
SIZE="${SIZE:-1280x720}"
PYENV="${PYENV:-$MASZYNA_SRC/cmake-build-review/pyenv}"
pysite="$(ls -d "$PYENV"/lib/python3*/site-packages 2>/dev/null | head -n 1)"
display=":$DISPLAY_NUM"
state="$RUN/.pids"

log() { echo "[maszyna.sh] $*" >&2; }
x() { env -u WAYLAND_DISPLAY DISPLAY="$display" "$@"; }

window() {
    # the main window: its name starts with "MaSzyna"
    x xdotool search --name '^MaSzyna' 2>/dev/null | head -n 1
}

prepare() {
    log "preparing $RUN from $CONTENT"
    rm -rf "$RUN"
    mkdir -p "$RUN/scenery" "$RUN/screenshots" "$RUN/home" "$RUN/shaders" "$RUN/python/local"
    for entry in "$CONTENT"/*; do
        name="$(basename "$entry")"
        case "$name" in
            eu07.ini|eu07_input-*.ini) cp "$entry" "$RUN/$name" ;;
            scenery|screenshots|shaders|python) ;;
            *) ln -s "$entry" "$RUN/$name" ;;
        esac
    done
    for entry in "$CONTENT"/scenery/*; do ln -s "$entry" "$RUN/scenery/$(basename "$entry")"; done
    # the build's shaders over the content's, as a build is unpacked over an install
    for entry in "$CONTENT"/shaders/* "$MASZYNA_SRC"/shaders/*; do
        [ -e "$entry" ] && ln -sfn "$entry" "$RUN/shaders/$(basename "$entry")"
    done
    # the source's Python 3 base class (the pack's is Python 2); the system's Python as eu07's home
    for entry in "$MASZYNA_SRC"/staticFiles/python/local/*; do ln -s "$entry" "$RUN/python/local/"; done
    ln -s /usr "$RUN/linuxpython64"
    for path in ${PY3FIX:-}; do overlay "$path"; done
    # the Koliber's variants keep an odometer file per vehicle in scripts/kilometry: a copy the run may write (the
    # content is mounted read only), once scripts/ is a folder of its own (a Python 3 copy in it)
    if [ -L "$RUN/scripts/kilometry" ]; then
        rm "$RUN/scripts/kilometry"
        cp -r "$CONTENT/scripts/kilometry" "$RUN/scripts/kilometry"
    fi
}

# RUN/<path> becomes a Python 3 copy of CONTENT/<path>; each folder above it a real folder of links
overlay() {
    local path="$1" cur="$RUN" src="$CONTENT" part entry
    local dir="${path%/*}"
    IFS='/' read -ra parts <<< "$dir"
    for part in "${parts[@]}"; do
        if [ -L "$cur/$part" ]; then
            rm "$cur/$part"
            mkdir "$cur/$part"
            for entry in "$src/$part"/*; do ln -s "$entry" "$cur/$part/$(basename "$entry")"; done
        fi
        cur="$cur/$part"; src="$src/$part"
    done
    rm -f "$cur/${path##*/}"
    python3 -I "$(dirname "$0")/py3fix.py" "$CONTENT/$path" "$cur/${path##*/}"
    log "Python 3 copy: $path"
}

case "${1:-}" in
start)
    scenery="${2:?scenery}"; vehicle="${3:?vehicle}"; shift 3
    [ -x "$EU07" ] || { log "no eu07 binary ($EU07)"; exit 1; }
    [ -e "/tmp/.X11-unix/X$DISPLAY_NUM" ] && { log "display $display is in use"; exit 1; }
    prepare
    w="${SIZE%x*}"; h="${SIZE#*x}"
    cat >> "$RUN/eu07.ini" <<EOF

// --- maszyna-displays (tools/maszyna.sh) ---
sceneryfile $scenery
humanctrlvehicle $vehicle
width $w
height $h
fullscreen no
fullscreenwindowed no
vsync no
captureonstart no
inactivepause no
convertmodels 0
multiplelogs no
python.enabled yes
EOF
    for line in "$@"; do echo "$line" >> "$RUN/eu07.ini"; done
    Xvfb "$display" -screen 0 "$((w + 640))x$((h + 360))x24" -nolisten tcp -r > "$RUN/xvfb.log" 2>&1 &
    echo $! > "$state"
    for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X$DISPLAY_NUM" ] && break; sleep 0.1; done
    x openbox > "$RUN/openbox.log" 2>&1 &
    echo $! >> "$state"
    sleep 1
    sandbox=()
    command -v bwrap > /dev/null && sandbox=(bwrap --die-with-parent --dev-bind / / --ro-bind "$CONTENT" "$CONTENT" --)
    log "starting $(basename "$EU07"): $scenery, $vehicle, on $display"
    (
        cd "$RUN"
        exec env -u WAYLAND_DISPLAY XDG_SESSION_TYPE=x11 DISPLAY="$display" HOME="$RUN/home" \
            XDG_CONFIG_HOME="$RUN/home/.config" ALSOFT_DRIVERS=null PYTHONPATH="$pysite" \
            "${sandbox[@]}" "$EU07" -s "$scenery" -v "$vehicle"
    ) > "$RUN/eu07.out" 2>&1 &
    echo $! >> "$state"
    ;;
key)
    shift
    win="$(window)"
    x xdotool windowactivate --sync "$win" 2>/dev/null || true
    # XTEST keys to the focused window: GLFW ignores the synthetic events of "key --window"
    for k in "$@"; do x xdotool key --delay 150 "$k"; sleep 0.3; done
    ;;
click)
    win="$(window)"
    x xdotool windowactivate --sync "$win" 2>/dev/null || true
    x xdotool mousemove --window "$win" "$2" "$3"
    sleep 0.3
    # held: eu07 picks the control in a later frame, a quick click is released before the pick resolves
    x xdotool mousedown "${4:-1}"
    sleep "${HOLD:-1.5}"
    x xdotool mouseup "${4:-1}"
    ;;
shot)
    x ffmpeg -loglevel error -y -f x11grab -i "$display" -frames:v 1 "$2"
    ;;
windows)
    for id in $(x xdotool search --onlyvisible --name '.' 2>/dev/null); do
        geo="$(x xdotool getwindowgeometry "$id" | tr '\n' ' ' | sed 's/Window [0-9]* *//')"
        echo "$id $geo $(x xdotool getwindowname "$id")"
    done
    ;;
winshot)
    eval "$(x xdotool getwindowgeometry --shell "$2")"
    x xdotool windowraise "$2"; sleep 0.5
    x ffmpeg -loglevel error -y -f x11grab -video_size "${WIDTH}x${HEIGHT}" -i "$display+$X,$Y" -frames:v 1 "$3"
    ;;
stop)
    if [ -e "$state" ]; then
        tac "$state" | while read -r pid; do kill "$pid" 2>/dev/null || true; done
        rm -f "$state"
    fi
    pkill -f "^$EU07 " 2>/dev/null || true
    ;;
*)
    awk 'NR > 1 && /^#/ { print; next } NR > 1 { exit }' "$0"; exit 1 ;;
esac
