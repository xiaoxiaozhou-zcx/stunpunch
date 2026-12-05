#!/usr/bin/env bash
# End-to-end smoke tests for stunnat.
#
# Runs entirely on the loopback interface using a mock STUN server
# (tests/mock_stun.py) and simple echo servers (tests/echo.py), so no
# internet access or real NAT is required.
#
# Requirements: gcc, python3
# Usage:        bash tests/test_e2e.sh

set -u

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../stunnat/src/stunnat.c"
WORK="$HERE/.tmp"
PASS=0
FAIL=0
PIDS=()

say()  { printf '%s\n' "$*"; }
check() { # check <rc> <description>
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
gcc -Wall -Wextra -O2 -std=gnu11 -o "$WORK/stunnat" "$SRC" || exit 1
check 0 "compile stunnat.c"

BIN="$WORK/stunnat"

start() { # start <logfile> <command...>
	local log="$1"; shift
	"$@" >"$log" 2>&1 &
	PIDS+=($!)
}

wait_stun() { # wait_stun <udp-port>
	python3 - "$1" <<'EOF'
import socket, struct, sys, time
port = int(sys.argv[1])
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(0.3)
req = struct.pack('!HHI', 0x0001, 0, 0x2112A442) + b'\x11' * 12
for _ in range(30):
    s.sendto(req, ('127.0.0.1', port))
    try:
        s.recvfrom(2048)
        sys.exit(0)
    except socket.timeout:
        time.sleep(0.1)
sys.exit(1)
EOF
}

# ------------------------------------------------------------------
say ""
say "== NAT type detection =="
start "$WORK/mock1.log" python3 "$HERE/mock_stun.py" --port 34780
sleep 0.5

cat >"$WORK/nat-none.conf" <<EOF
stun_server 127.0.0.1 34780
log_file $WORK/nat-none.log
EOF
out=$("$BIN" -c "$WORK/nat-none.conf" --nat-test)
echo "$out"
echo "$out" | grep -q "无 NAT"
check $? "loopback without NAT is reported as 'no NAT'"

# full cone: fake external port + CHANGE-REQUEST answered from 127.0.0.2
start "$WORK/mock2.log" python3 "$HERE/mock_stun.py" --port 34781 --fake-port 40001
sleep 0.5
cat >"$WORK/nat-full.conf" <<EOF
stun_server 127.0.0.1 34781
log_file $WORK/nat-full.log
EOF
out=$("$BIN" -c "$WORK/nat-full.conf" --nat-test)
echo "$out"
echo "$out" | grep -q "全锥形"
check $? "full cone NAT detected via CHANGE-REQUEST"

# cone: server ignores CHANGE-REQUEST
start "$WORK/mock3.log" python3 "$HERE/mock_stun.py" --port 34782 --fake-port 40001 --no-change
sleep 0.5
cat >"$WORK/nat-cone.conf" <<EOF
stun_server 127.0.0.1 34782
log_file $WORK/nat-cone.log
EOF
out=$("$BIN" -c "$WORK/nat-cone.conf" --nat-test)
echo "$out"
echo "$out" | grep -q "受限"
check $? "restricted/port-restricted cone reported when CHANGE-REQUEST is unsupported"

# symmetric: two servers report different external ports
start "$WORK/mock4.log" python3 "$HERE/mock_stun.py" --port 34783 --fake-port 40001
start "$WORK/mock5.log" python3 "$HERE/mock_stun.py" --port 34784 --fake-port 40002
sleep 0.5
cat >"$WORK/nat-sym.conf" <<EOF
stun_server 127.0.0.1 34783
stun_server2 127.0.0.1 34784
log_file $WORK/nat-sym.log
EOF
out=$("$BIN" -c "$WORK/nat-sym.conf" --nat-test --json)
echo "$out"
echo "$out" | grep -q '"nat_type": "symmetric"'
check $? "symmetric NAT detected from differing mappings"
python3 -c "import json,sys; json.loads(sys.argv[1])" "$out" 2>/dev/null
check $? "--nat-test --json produces valid JSON"

# ------------------------------------------------------------------
say ""
say "== UDP traversal rule (keepalive + built-in relay) =="
start "$WORK/mock6.log" python3 "$HERE/mock_stun.py" --port 34785 --fake-port 41001
start "$WORK/udpecho.log" python3 "$HERE/echo.py" udp --port 29999
sleep 0.5

cat >"$WORK/udp.conf" <<EOF
stun_server 127.0.0.1 34785
interval 5
nat_interval 3600
status_file $WORK/status.json
log_file $WORK/udp.log
rule demo udp 20000 127.0.0.1 29999
EOF

"$BIN" -c "$WORK/udp.conf" >"$WORK/daemon.log" 2>&1 &
DPID=$!
PIDS+=($DPID)
sleep 1.5

python3 - <<'EOF'
import socket, sys
ok = True
for name in ('peer-a', 'peer-b'):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(3)
    s.sendto(name.encode(), ('127.0.0.1', 20000))
    try:
        data, src = s.recvfrom(2048)
    except socket.timeout:
        print('%s: no reply' % name)
        ok = False
        continue
    if data.decode() != name or src[1] != 20000:
        print('%s: bad reply %r from %r' % (name, data, src))
        ok = False
    else:
        print('%s: echo ok (from %r)' % (name, src))
    s.close()
sys.exit(0 if ok else 1)
EOF
check $? "two concurrent UDP peers are relayed to the target and back"

sleep 2.5
python3 - "$WORK/status.json" <<'EOF'
import json, sys
st = json.load(open(sys.argv[1]))
r = st['rules'][0]
ok = (st['nat']['public_port'] == 41001 and r['state'] == 'ok'
      and r['mapped_port'] == 41001 and r['peers'] >= 1
      and r['bytes_in'] > 0 and r['bytes_out'] > 0)
print(json.dumps(st, indent=2, ensure_ascii=False))
sys.exit(0 if ok else 1)
EOF
check $? "status.json reports mapped port 41001, ok state and traffic counters"

kill "$DPID" 2>/dev/null
wait "$DPID" 2>/dev/null

# ------------------------------------------------------------------
say ""
say "== TCP traversal rule (hold connection + built-in relay) =="
start "$WORK/mock7.log" python3 "$HERE/mock_stun.py" --port 34786 --tcp --fake-port 41002
start "$WORK/tcpecho.log" python3 "$HERE/echo.py" tcp --port 29998
sleep 0.5

cat >"$WORK/tcp.conf" <<EOF
stun_server 127.0.0.1 34786
interval 5
nat_interval 3600
status_file $WORK/status-tcp.json
log_file $WORK/tcp.log
rule tcpdemo tcp 20001 127.0.0.1 29998
EOF

"$BIN" -c "$WORK/tcp.conf" >"$WORK/daemon-tcp.log" 2>&1 &
TPID=$!
PIDS+=($TPID)
sleep 1.5

python3 - <<'EOF'
import socket, sys
s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.settimeout(5)
try:
    s.connect(('127.0.0.1', 20001))
    s.sendall(b'hello-tcp')
    data = s.recv(2048)
except Exception as e:
    print('tcp relay failed: %s' % e)
    sys.exit(1)
finally:
    s.close()
print('tcp relay reply: %r' % data)
sys.exit(0 if data == b'hello-tcp' else 1)
EOF
check $? "TCP connection is relayed to the target and back"

sleep 2.5
python3 - "$WORK/status-tcp.json" <<'EOF'
import json, sys
st = json.load(open(sys.argv[1]))
r = st['rules'][0]
ok = (r['proto'] == 'tcp' and r['state'] == 'ok' and r['mapped_port'] == 41002)
print(json.dumps(st, indent=2, ensure_ascii=False))
sys.exit(0 if ok else 1)
EOF
check $? "TCP rule keeps the mapping alive through the hold connection"

kill "$TPID" 2>/dev/null
wait "$TPID" 2>/dev/null

# ------------------------------------------------------------------
say ""
say "=============================="
say "passed: $PASS  failed: $FAIL"
[ "$FAIL" -eq 0 ]
