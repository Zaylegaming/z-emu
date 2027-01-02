#!/usr/bin/env python3
# Copyright 2027 Z Emu Project
# Licensed under GPLv2 or any later version
# Refer to the LICENSE.txt file included.
"""Tells whether the router of this computer is strict.

A strict router shows another port to each server. Without a relay, players behind one can only
reach players whose router is open enough.
"""

import os
import socket
import struct

SERVERS = [("stun.cloudflare.com", 3478), ("stun.l.google.com", 19302)]
MAGIC = 0x2112A442
XOR_MAPPED_ADDRESS = 0x20


def get_public_address(sock, server):
    """Asks a STUN server (RFC 8489) which address it sees."""
    sock.sendto(struct.pack("!HHI12s", 1, 0, MAGIC, os.urandom(12)), server)
    data, _ = sock.recvfrom(1500)
    position = 20
    while position < len(data):
        kind, size = struct.unpack_from("!HH", data, position)
        if kind == XOR_MAPPED_ADDRESS:
            port, address = struct.unpack_from("!HI", data, position + 6)
            address = socket.inet_ntoa(struct.pack("!I", address ^ MAGIC))
            return address, port ^ (MAGIC >> 16)
        position += 4 + (size + 3) // 4 * 4
    raise OSError("no address in the answer")


def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(2)
    sock.bind(("0.0.0.0", 0))
    seen = set()
    for host, port in SERVERS:
        for _ in range(3):
            try:
                address = get_public_address(sock, (socket.gethostbyname(host), port))
            except OSError as error:
                print(f"{host}: {error}")
                continue
            print(f"{host} sees {address[0]}:{address[1]}")
            seen.add(address)
            break
    print("strict" if len(seen) > 1 else "ordinary" if seen else "unknown")


if __name__ == "__main__":
    main()
