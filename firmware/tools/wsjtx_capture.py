#!/usr/bin/env python3
"""Record the UDP messages WSJT-X sends, with timestamps, so the board's parser can be tested against the real thing.
Stdlib only: runs on Rob's PC with plain Python 3 (Windows, Mac or Linux). No radio needed for Heartbeat and
Status; Decode needs a receiver (or a .WAV played in WSJT-X: File > Open, those decodes are flagged "off air").

    python wsjtx_capture.py                        # join 224.0.0.1:2237, write wsjtx_capture.jsonl, Ctrl-C to stop
    python wsjtx_capture.py --out my.jsonl --show  # also print each message decoded
    python wsjtx_capture.py --unicast              # listen on port 2237 for unicast (WSJT-X UDP Server = 127.0.0.1)
    python wsjtx_capture.py --iface 192.168.1.20   # join the group on this local interface (PC with several NICs)
    python wsjtx_capture.py --show --read my.jsonl # just decode a capture file

WSJT-X settings (File > Settings > Reporting): UDP Server 224.0.0.1, port 2237, Outgoing interfaces = the LAN
adapter (and loopback, to capture on the same PC), Multicast TTL 1. JTAlert / GridTracker can keep running; this
listener shares the port (SO_REUSEADDR). In unicast mode only one program can own the port: close JTAlert first.

What to capture for the firmware tests (5 minutes is plenty):
  1. WSJT-X starting up and idle (Heartbeat, Status)          4. Enable Tx / Halt Tx, one CQ (transmitting true/false)
  2. a band change and a mode change (FT8 -> FT4 -> FT8)       5. a logged QSO (QSO Logged), if one happens
  3. a few receive periods with decodes                        6. File > Exit (Close)
Then send Rob's file to the repo: firmware/test/captures/, and run tools/gen_wsjtx_captures.py.

File format: one JSON object per line: {"t": unix time, "src": "ip:port", "len": bytes, "hex": "adbccbda..."}.
"""
import argparse
import json
import os
import socket
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wsjtx_proto as P  # noqa: E402


def show(rec):
    m = P.parse(bytes.fromhex(rec["hex"]))
    keep = {k: v for k, v in m.items() if k not in ("magic_ok",)}
    print(f"{time.strftime('%H:%M:%S', time.localtime(rec['t']))} {rec['src']:>21} {rec['len']:4d} B  "
          + json.dumps(keep, ensure_ascii=False))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--addr", default="224.0.0.1", help="multicast group (default 224.0.0.1)")
    ap.add_argument("--port", type=int, default=2237)
    ap.add_argument("--unicast", action="store_true", help="plain UDP listen on the port, no multicast join")
    ap.add_argument("--iface", default="0.0.0.0", help="local interface address for the multicast join")
    ap.add_argument("--out", default="wsjtx_capture.jsonl")
    ap.add_argument("--show", action="store_true", help="print each message decoded")
    ap.add_argument("--read", metavar="FILE", help="decode an existing capture file and exit")
    ap.add_argument("--seconds", type=float, default=0, help="stop after this long (0 = until Ctrl-C)")
    args = ap.parse_args()

    if args.read:
        with open(args.read) as f:
            for line in f:
                if line.strip():
                    show(json.loads(line))
        return 0

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"):
        try:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
        except OSError:
            pass
    s.bind(("", args.port))
    if not args.unicast:
        mreq = struct.pack("4s4s", socket.inet_aton(args.addr), socket.inet_aton(args.iface))
        s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)
    s.settimeout(1.0)
    where = f"port {args.port} (unicast)" if args.unicast else f"{args.addr}:{args.port} on {args.iface}"
    print(f"listening on {where}; writing {args.out}; Ctrl-C to stop")
    n = 0
    start = time.time()
    with open(args.out, "a") as out:
        try:
            while not args.seconds or time.time() - start < args.seconds:
                try:
                    data, src = s.recvfrom(65535)
                except socket.timeout:
                    continue
                rec = {"t": round(time.time(), 3), "src": f"{src[0]}:{src[1]}", "len": len(data), "hex": data.hex()}
                out.write(json.dumps(rec) + "\n")
                out.flush()
                n += 1
                if args.show:
                    show(rec)
                elif n % 10 == 0:
                    print(f"{n} messages")
        except KeyboardInterrupt:
            pass
    print(f"saved {n} messages to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
