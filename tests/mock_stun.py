#!/usr/bin/env python3
"""Minimal STUN (RFC 5389) mock server used by the stunpunch test suite.

It implements just enough of the STUN binding protocol to exercise stunpunch:

  * Binding requests are answered with an XOR-MAPPED-ADDRESS attribute that
    reflects the source address of the request (like a real STUN server
    behind a transparent network).
  * With --fake-port the reported port is overridden, which makes it possible
    to simulate a NAT with a port translation.
  * By default a CHANGE-REQUEST is honoured by replying from a second socket
    bound to 127.0.0.2 (different IP and port), simulating a full cone NAT
    test.  With --no-change the reply is sent from the original socket, which
    makes the full cone detection inconclusive.
  * A TCP listener answers binding requests over TCP as well (used for the
    experimental TCP traversal "hold" connections).

This file is only a test helper, it is not used on a router.
"""

import argparse
import select
import socket
import struct
import sys

MAGIC = 0x2112A442


def parse_request(data):
    """Return (txid, change_ip, change_port) or None."""
    if len(data) < 20 or (data[0] & 0xC0) != 0:
        return None
    mtype, mlen = struct.unpack('!HH', data[:4])
    if mtype != 0x0001 or 20 + mlen > len(data):
        return None
    txid = data[8:20]
    change_ip = change_port = False
    off = 20
    while off + 4 <= 20 + mlen:
        atype, alen = struct.unpack('!HH', data[off:off + 4])
        val = data[off + 4:off + 4 + alen]
        if atype == 0x0003 and alen >= 4:
            flags = struct.unpack('!I', val[:4])[0]
            change_ip = bool(flags & 0x04)
            change_port = bool(flags & 0x02)
        off += 4 + ((alen + 3) & ~3)
    return txid, change_ip, change_port


def build_response(txid, addr, fake_port=None, fake_ip=None):
    host, port = addr[0], addr[1]
    if fake_port:
        port = fake_port
    if fake_ip:
        host = fake_ip
    ip_int = struct.unpack('!I', socket.inet_aton(host))[0]
    val = struct.pack('!BBHI', 0, 0x01, port ^ (MAGIC >> 16), ip_int ^ MAGIC)
    attr = struct.pack('!HH', 0x0020, len(val)) + val
    return struct.pack('!HHI', 0x0101, len(attr), MAGIC) + txid + attr


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--port', type=int, default=34780)
    ap.add_argument('--tcp', action='store_true', help='also serve STUN over TCP')
    ap.add_argument('--fake-port', type=int, default=0,
                    help='report this external port instead of the real one')
    ap.add_argument('--fake-ip', default='',
                    help='report this external IP instead of the real source address')
    ap.add_argument('--no-change', action='store_true',
                    help='ignore CHANGE-REQUEST (reply from the same socket)')
    args = ap.parse_args()

    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    udp.bind((args.host, args.port))

    alt = None
    if not args.no_change:
        alt = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        alt.bind(('127.0.0.2', 0))

    tcp = None
    conns = []
    if args.tcp:
        tcp = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        tcp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        tcp.bind((args.host, args.port))
        tcp.listen(16)

    print('mock stun server on %s:%d (fake_ip=%s fake_port=%d change=%s tcp=%s)'
          % (args.host, args.port, args.fake_ip or '-', args.fake_port,
             not args.no_change, bool(tcp)),
          flush=True)

    while True:
        rlist = [udp] + conns + ([tcp] if tcp else [])
        rlist, _, _ = select.select(rlist, [], [], 1.0)
        for s in rlist:
            if s is udp:
                data, addr = udp.recvfrom(2048)
                req = parse_request(data)
                if not req:
                    continue
                txid, change_ip, change_port = req
                resp = build_response(txid, addr, args.fake_port, args.fake_ip)
                if (change_ip or change_port) and alt is not None:
                    alt.sendto(resp, addr)
                else:
                    udp.sendto(resp, addr)
            elif s is tcp:
                conn, addr = tcp.accept()
                conn.setblocking(False)
                conns.append(conn)
                print('tcp stun client %s:%d' % addr[:2], flush=True)
            else:
                try:
                    data = s.recv(2048)
                except OSError:
                    data = b''
                if not data:
                    s.close()
                    conns.remove(s)
                    continue
                req = parse_request(data)
                if not req:
                    continue
                txid, _, _ = req
                resp = build_response(txid, s.getpeername(), args.fake_port, args.fake_ip)
                try:
                    s.sendall(resp)
                except OSError:
                    s.close()
                    conns.remove(s)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(0)
