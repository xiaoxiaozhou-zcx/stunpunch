#!/usr/bin/env bash
# UPnP client smoke test: mock IGD on loopback, daemon must discover it,
# AddPortMapping and report the external address in status.json.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../stunpunch/src/stunpunch.c"
WORK="$HERE/.tmp-upnp"
PASS=0
FAIL=0
PIDS=()

say()  { printf '%s\n' "$*"; }
check() {
	if [ "$1" -eq 0 ]; then
		say "  PASS: $2"
		PASS=$((PASS + 1))
	else
		say "  FAIL: $2"
		FAIL=$((FAIL + 1))
	fi
}
cleanup() {
	for p in "${PIDS[@]:-}"; do
		kill "$p" 2>/dev/null
	done
	wait 2>/dev/null
}
trap cleanup EXIT

rm -rf "$WORK"
mkdir -p "$WORK"

say "== build =="
gcc -Wall -Wextra -O2 -std=gnu11 -o "$WORK/stunpunchd" "$SRC"
check $? "compile stunpunch.c"

python3 "$HERE/mock_upnp.py" --http-port 54321 >"$WORK/mock.log" 2>&1 &
PIDS+=($!)
sleep 1

cat >"$WORK/upnp.conf" <<EOF
stun_server 127.0.0.1 1
interval 25
nat_interval 1800
max_peers 4
max_conns 4
status_file $WORK/status.json
log_file $WORK/daemon.log
rule upnptest tcp 28000 127.0.0.1 29998 1 - - 1 28000
EOF

"$WORK/stunpunchd" -c "$WORK/upnp.conf" >"$WORK/daemon.out" 2>&1 &
PIDS+=($!)

for _ in $(seq 1 12); do
	[ -f "$WORK/status.json" ] && grep -q '"state": "mapped"' "$WORK/status.json" && break
	sleep 1
done

grep -q '"upnp": {"enabled": true, "state": "mapped"' "$WORK/status.json" 2>/dev/null
check $? "UPnP mapping state is mapped"

grep -q '"external_ip": "203.0.113.7"' "$WORK/status.json" 2>/dev/null
check $? "UPnP external IP is reported"

grep -q '"mapped_via": "upnp"' "$WORK/status.json" 2>/dev/null
check $? "public mapping is attributed to UPnP"

say ""
say "=============================="
say "passed: $PASS  failed: $FAIL"
[ "$FAIL" -eq 0 ]
