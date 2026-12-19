# Sourced by the native QEMU launchers. The calling shell owns the child
# and runs its exit trap even if QEMU fails.
start_drivewire() {
    set -- --tcp-port "$port" --rfm-root "$share"
    if [ "${Q9_DRIVEWIRE_LOOPBACK:-0}" = 1 ]; then
        set -- --bind 127.0.0.1 "$@"
    fi
    "$server" "$@" > "$out/drivewire.log" 2>&1 &
    server_pid=$!
    trap 'kill "$server_pid" 2>/dev/null || true; wait "$server_pid" 2>/dev/null || true' EXIT
    trap 'exit 130' INT TERM
    # Verify the child owns a live listener; a failed bind must not attach to another server.
    # The server needs from 0.1 s to about 1 s until it listens (longer on its first start on
    # macOS), so wait for the listening port, at most 10 s, instead of a fixed second.
    tries=0
    while :; do
        if ! kill -0 "$server_pid" 2>/dev/null; then
            cat "$out/drivewire.log" >&2
            exit 1
        fi
        if command -v lsof >/dev/null 2>&1; then
            lsof -nP -a -p "$server_pid" -iTCP:"$port" -sTCP:LISTEN >/dev/null 2>&1 && break
        elif [ "$tries" -ge 5 ]; then
            break
        fi
        tries=$((tries + 1))
        if [ "$tries" -ge 50 ]; then
            echo "DriveWire server does not listen on TCP $port" >&2
            cat "$out/drivewire.log" >&2
            exit 1
        fi
        sleep 0.2
    done
}
