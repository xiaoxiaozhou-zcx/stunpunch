#!/usr/bin/env python3
"""Tiny UDP/TCP echo server used by the stunpunch test suite."""

import argparse
import select
import socket
import sys


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('proto', choices=['udp', 'tcp'])
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--port', type=int, required=True)
    args = ap.parse_args()

    if args.proto == 'udp':
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind((args.host, args.port))
        print('udp echo on %s:%d' % (args.host, args.port), flush=True)
        while True:
            data, addr = s.recvfrom(65535)
            s.sendto(data, addr)

    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((args.host, args.port))
    s.listen(16)
    conns = [s]
    print('tcp echo on %s:%d' % (args.host, args.port), flush=True)
    while True:
        rlist, _, _ = select.select(conns, [], [])
        for c in rlist:
            if c is s:
                conn, _ = c.accept()
                conns.append(conn)
            else:
                try:
                    data = c.recv(65535)
                except OSError:
                    data = b''
                if not data:
                    c.close()
                    conns.remove(c)
                    continue
                try:
                    c.sendall(data)
                except OSError:
                    c.close()
                    conns.remove(c)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(0)
