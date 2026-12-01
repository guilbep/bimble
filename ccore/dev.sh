#!/usr/bin/env bash
# The dev loop for the C core behind the Vue lab: ccore/dev.sh [model]
#   Builds the host with `build.sh host` (tcc for changed files, clang -O2 for the rest), starts Vite (web-ui/, --strictPort) and the native host, prints
#   the lab URL, then watches src/, session/ and host/ (*.c, *.h). On every save: rebuild with tcc and, when
#   the build passes, restart the host on the same port, token and model. The open lab page sees
#   the new epoch in the change feed and re-syncs by itself. When the build fails, the compiler
#   output is printed and the old host keeps running. Every cycle prints one line when it starts
#   ("dev.sh: <file> changed, building") and one when it ends ("rebuilt in ...", "dev.sh: build
#   failed ..." or "dev.sh: the host did not start"): as many ends as starts means idle. A save
#   during a build is a cycle of its own, after that one (ticket K2: test/dev_test.mjs waited for a
#   fixed 600 ms of quiet, took a slow build for an idle loop, and saw its restart as the next one's).
#   model           default: a scratch copy of golden/frame.json in out/dev/ (the golden is never written)
#   CCORE_DEV_PORT  host port, default 47400
#   CCORE_DEV_VITE  Vite port, default 5173 (the host allows the two :5173 origins without config); 0: no Vite
#   BIMBLE_TOKEN    the token, default: random, one per dev.sh run
# Ctrl-C or SIGTERM stops Vite, the host and the watcher. Needs tcc, inotifywait (inotify-tools),
# and web-ui/node_modules (`npm ci` in web-ui/). Host output goes to out/dev/host.log.
set -uo pipefail
CCORE=$(cd "$(dirname "$0")" && pwd)
UI=$(cd "$CCORE/../web-ui" && pwd)
PORT=${CCORE_DEV_PORT:-47400}
VITE=${CCORE_DEV_VITE:-5173}
DEV=$CCORE/out/dev
mkdir -p "$DEV"

# The watcher: inotifywait on Linux, fswatch on macOS (brew install fswatch). Both print one path a line.
WATCH=inotifywait
command -v inotifywait > /dev/null || WATCH=fswatch
for tool in tcc "$WATCH" npx; do
    command -v "$tool" > /dev/null || { echo "dev.sh: $tool not found" >&2; exit 2; }
done
[[ -d $UI/node_modules ]] || { echo "dev.sh: no web-ui/node_modules: run npm ci in web-ui/" >&2; exit 2; }

if [[ $# -ge 1 ]]; then
    [[ -f $1 ]] || { echo "dev.sh: no model file $1" >&2; exit 2; }
    MODEL=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
else
    MODEL=$DEV/frame.json
    cp "$CCORE/golden/frame.json" "$MODEL"
fi
TOKEN=${BIMBLE_TOKEN:-$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')}
export BIMBLE_TOKEN=$TOKEN
export BIMBLE_ORIGINS="http://localhost:$VITE,http://127.0.0.1:$VITE"

now_ms() { local t=${EPOCHREALTIME/[.,]/}; echo $((t / 1000)); }
# (macOS's /bin/bash is 3.2: no EPOCHREALTIME, no fractional read timeout)
((BASH_VERSINFO[0] >= 5)) || now_ms() { perl -MTime::HiRes=time -e 'printf "%d\n", time * 1000'; }

host_pid="" vite_pid="" watch_pid=""
FIFO=$DEV/watch.fifo
# SMALL1: a stop signal sets `stopping` before anything else, and the main flow checks it before every
# build and every host start. The trap's own cleanup is not enough: a signal that arrives during the
# debounce's `read -t` runs the trap inside that read, and the read's timeout (bash leaves it by a
# long jump) abandoned the cleanup halfway, with the traps already reset; the loop then went on,
# rebuilt, started a new host and exited on "the watcher stopped" without stopping it (1 run in 60
# with SIGTERM 0-150 ms after a save; CI on main, 26 Nov: a host left listening).
stopping=0
stop() { # the exit of a stop signal: cleanup runs again in full if the trap's run was cut short
    cleanup
    exit "$stopping"
}
cleanup() {
    trap - INT TERM EXIT
    [[ -n $watch_pid ]] && kill "$watch_pid" 2> /dev/null
    [[ -n $host_pid ]] && kill "$host_pid" 2> /dev/null
    [[ -n $vite_pid ]] && kill -TERM -- "-$vite_pid" 2> /dev/null # Vite runs in its own process group
    # Every child, not only the recorded ones: a stop signal can arrive between `host &` and
    # `host_pid=$!` in start_host (a rebuild under way), and that host was left listening.
    local i kids
    kids=$(jobs -p)
    for i in $kids; do kill "$i" 2> /dev/null; done
    for i in $(seq 50); do
        local alive=0 k
        for k in $kids; do kill -0 "$k" 2> /dev/null && alive=1; done
        kill -0 "$host_pid" 2> /dev/null || kill -0 -- "-$vite_pid" 2> /dev/null || ((alive)) || break
        sleep 0.05
    done
    [[ -n $host_pid ]] && kill -KILL "$host_pid" 2> /dev/null
    [[ -n $vite_pid ]] && kill -KILL -- "-$vite_pid" 2> /dev/null
    for i in $kids; do kill -KILL "$i" 2> /dev/null; done
    wait 2> /dev/null
    rm -f "$FIFO"
    echo "dev.sh: stopped"
}
trap 'stopping=130; cleanup; exit 130' INT
trap 'stopping=143; cleanup; exit 143' TERM
trap cleanup EXIT

# The host runs from a copy of the binary: a build never writes the file of a running process, and a
# failed build leaves the running host untouched.
BIN=$CCORE/out/tcc/bimble-ccore
RUN=$DEV/bimble-ccore

build() { # prints the build output on failure; returns build.sh's status
    "$CCORE/build.sh" host > "$DEV/build.log" 2>&1 && return 0
    echo "dev.sh: build failed, the old host keeps running:"
    grep -v '^  .* ms$' "$DEV/build.log"
    return 1
}

start_host() { # spawns the host and waits for "listening"; returns non-zero if it exits first
    ((stopping)) && stop
    cp "$BIN" "$RUN.tmp" && mv -f "$RUN.tmp" "$RUN"
    ((stopping)) && stop
    "$RUN" --session --warm "$PORT" "$MODEL" > "$DEV/host.log" 2>&1 &
    host_pid=$!
    ((stopping)) && stop
    local i
    for i in $(seq 2000); do
        ((stopping)) && stop
        grep -q listening "$DEV/host.log" && return 0
        kill -0 "$host_pid" 2> /dev/null || break
        sleep 0.002
    done
    echo "dev.sh: the host did not start:"
    cat "$DEV/host.log"
    host_pid=""
    return 1
}

stop_host() {
    [[ -n $host_pid ]] || return 0
    kill -TERM "$host_pid" 2> /dev/null
    wait "$host_pid" 2> /dev/null
    host_pid=""
}

build || exit 1
start_host || exit 1
if [[ $VITE == 0 ]]; then # the host's loop alone (test/dev_test.mjs's stop rounds)
    echo "dev.sh: no Vite (CCORE_DEV_VITE=0); host on $PORT"
else
    # (its own process group: setsid on Linux; macOS has none, perl's POSIX::setsid does the same)
    own=(setsid)
    command -v setsid > /dev/null || own=(perl -MPOSIX -e 'setsid(); exec @ARGV')
    (cd "$UI" && exec "${own[@]}" npx vite --port "$VITE" --strictPort) > "$DEV/vite.log" 2>&1 < /dev/null &
    vite_pid=$!
    for i in $(seq 600); do
        curl -sf -o /dev/null "http://localhost:$VITE/" && break
        if ! kill -0 "$vite_pid" 2> /dev/null; then
            echo "dev.sh: Vite did not start:"; cat "$DEV/vite.log"; exit 1
        fi
        sleep 0.05
    done
    echo "lab: http://localhost:$VITE/?native=1&gl=1&port=$PORT&token=$TOKEN"
fi
echo "dev.sh: model $MODEL; host log out/dev/host.log; watching src/ session/ host/ (Ctrl-C stops)"

rm -f "$FIFO"
mkfifo "$FIFO"
if [[ $WATCH == fswatch ]]; then
    fswatch --latency 0.05 --event Created --event Updated --event Renamed "$CCORE/src" "$CCORE/session" "$CCORE/host" > "$FIFO" 2> /dev/null &
else
    inotifywait -m -q -e close_write,moved_to,create --format '%w%f' "$CCORE/src" "$CCORE/session" "$CCORE/host" > "$FIFO" 2> /dev/null &
fi
watch_pid=$!
exec 3< "$FIFO"

while true; do
    read -r -u 3 path || { ((stopping)) && stop; echo "dev.sh: the watcher stopped" >&2; exit 1; }
    ((stopping)) && stop
    [[ $path == *.c || $path == *.h ]] || continue
    # Debounce: an editor's save is often several events; wait for 50 ms of quiet.
    # (bash 3.2 reads whole seconds only: there fswatch's own 50 ms latency groups the events)
    if ((BASH_VERSINFO[0] >= 4)); then while read -r -t 0.05 -u 3 _; do :; done; fi
    ((stopping)) && stop
    echo "dev.sh: ${path#"$CCORE"/} changed, building"
    t0=$(now_ms)
    build || continue
    ((stopping)) && stop
    t1=$(now_ms)
    stop_host
    if start_host; then
        echo "rebuilt in $((t1 - t0)) ms, host up in $(($(now_ms) - t1)) ms"
    fi
done
