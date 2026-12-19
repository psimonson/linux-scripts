#!/bin/sh
# TWIDS - end to end integration test (POSIX).
# Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.

set -u

TWIDSD="${TWIDSD:-../src/twidsd/twidsd}"
TWIDSCTL="${TWIDSCTL:-../src/twidsctl/twidsctl}"
BUILD="${TWIDS_BUILD:-..}"

TMP="${TMPDIR:-/tmp}/twids-test-$$"
mkdir -p "$TMP" || exit 1
SOCK="$TMP/twidsd.sock"
CONF="$TMP/twids.conf"
LOG="$TMP/twidsd.log"
PID="$TMP/twidsd.pid"
HOOK="$BUILD/src/twidshook/.libs/libtwidshook.so"

DAEMON_PID=""
cleanup() {
    if [ -n "$DAEMON_PID" ]; then
        kill "$DAEMON_PID" 2>/dev/null
        wait "$DAEMON_PID" 2>/dev/null
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT INT TERM

fail() {
    echo "integration: FAIL: $*" >&2
    echo "--- daemon log ---" >&2
    cat "$LOG" 2>/dev/null >&2
    exit 1
}

ctl() {
    "$TWIDSCTL" --socket "$SOCK" --timeout 4000 "$@"
}

if [ ! -x "$TWIDSD" ] || [ ! -x "$TWIDSCTL" ]; then
    echo "integration: skipping (binaries not built)"
    exit 77
fi

cat > "$CONF" <<CONFEOF
mode = enforce
auto_drop = 0
interval_ms = 200
history = 64
watch_conns = 1
allow_cidrs = 127.0.0.0/8,::1/128
protect_ports = 22,5555
drop_ports = 4444
deny_exec = /bin/false,*/forbidden
allow_exec =
hook_library = $HOOK
CONFEOF

"$TWIDSD" --check-config --config "$CONF" >/dev/null || fail "check-config"
FALSE_CHECK="$("$TWIDSD" --self-test 2>&1)" || fail "self-test: $FALSE_CHECK"

"$TWIDSD" -f -c "$CONF" -s "$SOCK" -l "$LOG" &
DAEMON_PID=$!

i=0
while [ $i -lt 50 ]; do
    if ctl ping >/dev/null 2>&1; then
        break
    fi
    sleep 0.1
    i=$((i + 1))
done
ctl ping >/dev/null 2>&1 || fail "daemon did not start"

OUT="$(ctl status)" || fail "status failed"
echo "$OUT" | grep -q "TWIDS - Trip Wire" || fail "status banner"
echo "$OUT" | grep -q "mode          enforce" || fail "status mode"
echo "$OUT" | grep -q "hook library" || fail "status hook library"

OUT="$(ctl version)" || fail "version"
echo "$OUT" | grep -q "twidsd" || fail "version text"

OUT="$(ctl policy)" || fail "policy"
echo "$OUT" | grep -q "mode=enforce" || fail "policy mode"
echo "$OUT" | grep -q "drop_ports=4444" || fail "policy drop_ports"

OUT="$(ctl policy-set auto_drop 1)" || fail "policy-set"
echo "$OUT" | grep -q "updated=auto_drop" || fail "policy-set output"
OUT="$(ctl status)" || fail "status after policy-set"
echo "$OUT" | grep -q "auto_drop=1" || fail "policy-set applied"

# check-exec allow / deny (policy enforce => DENIED => exit 2)
OUT="$(ctl check-exec /bin/ls ls test 2>/dev/null)"
RC=$?
[ "$RC" -eq 0 ] || fail "check-exec allow rc=$RC"
echo "$OUT" | grep -q "allow" || fail "check-exec allow output"

OUT="$(ctl check-exec /bin/false false test 2>/dev/null)"
RC=$?
[ "$RC" -eq 2 ] || fail "check-exec deny rc=$RC (expected 2)"
echo "$OUT" | grep -q "deny" || fail "check-exec deny output"

# event history includes the check-exec decisions
sleep 0.2
OUT="$(ctl events 50)" || fail "events"
echo "$OUT" | grep -q "check-exec" && fail "event detail unexpectedly literal"
echo "$OUT" | grep -q "path=/bin/ls" || fail "events missing allow record"
echo "$OUT" | grep -q "path=/bin/false" || fail "events missing deny record"

# conns command
OUT="$(ctl conns)" || fail "conns"
echo "$OUT" | grep -q "Tracked connections:" || fail "conns header"

# cursor / events-since
CUR="$(ctl cursor)" || fail "cursor"
echo "$CUR" | grep -q "seq=" || fail "cursor output"
SEQ="$(echo "$CUR" | sed 's/seq=//')"
OUT="$(ctl events-since "$SEQ")" || fail "events-since"

# launch a program with the hook library; it must report fork/exec events.
if [ -f "$HOOK" ]; then
    CHILD_OUT="$TMP/child.out"
    OUT="$(ctl launch /bin/sh -c '/bin/true; /bin/true')" || fail "launch sh"
    echo "$OUT" | grep -q "pid=" || fail "launch output"
    sleep 0.5
    OUT="$(ctl events 100)" || fail "events after launch"
    # Hook-generated events (the daemon's own launch event carries path=/bin/sh
    # but no verdict, so require the exec verdict recorded for /bin/true).
    echo "$OUT" | grep -q "fork .*comm=sh .*kind=fork" \
        || fail "launched fork event missing"
    echo "$OUT" | grep -q "exec .*comm=sh .*path=/bin/true argv0=/bin/true verdict=allow" \
        || fail "launched /bin/true exec event missing"

    # The hook must deny a forbidden exec inside a launched process, and the
    # launched shell must observe failure (126 from the replacement wrapper).
    rm -f "$CHILD_OUT"
    ctl launch /bin/sh -c "/bin/false; echo rc=\$? > '$CHILD_OUT'" \
        >/dev/null 2>&1 || fail "launch denied child"
    i=0
    while [ $i -lt 40 ]; do
        [ -f "$CHILD_OUT" ] && break
        sleep 0.1
        i=$((i + 1))
    done
    [ -f "$CHILD_OUT" ] || fail "launched child did not finish"
    grep -q "^rc=126$" "$CHILD_OUT" \
        || fail "denied exec rc=$(cat "$CHILD_OUT") (expected 126)"
    sleep 0.2
    OUT="$(ctl events 100)" || fail "events after denied launch"
    echo "$OUT" | grep -q "path=/bin/false argv0=/bin/false verdict=denied" \
        || fail "denied exec event not logged"
    echo "$OUT" | grep -q "exit .*comm=sh .*kind=atexit" \
        || fail "launched exit event missing"
else
    echo "integration: hook library $HOOK not present; skipping launch checks"
fi

# Unknown command must produce BADREQ status 3.
ctl no-such-command >/dev/null 2>&1
RC=$?
[ "$RC" -eq 2 ] || [ "$RC" -eq 3 ] || fail "unknown command rc=$RC"

OUT="$(ctl shutdown)" || fail "shutdown"
echo "$OUT" | grep -q "shutting down" || fail "shutdown output"
wait "$DAEMON_PID" 2>/dev/null
DAEMON_PID=""
[ -S "$SOCK" ] && fail "socket left behind"

echo "integration: OK"
exit 0
