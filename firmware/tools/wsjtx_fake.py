#!/usr/bin/env python3
"""Pretend to be WSJT-X: send a scripted FT8 session over UDP so the simulator (or the bench board) can be tested
without a radio or a PC running WSJT-X. Stdlib only.

    python3 firmware/tools/wsjtx_fake.py                       # multicast 224.0.0.1:2237, real time (15 s periods)
    python3 firmware/tools/wsjtx_fake.py --speed 5             # 3 s periods (quick check)
    python3 firmware/tools/wsjtx_fake.py --unicast 192.168.1.50   # straight to the board (wsjtx.mode = unicast)
    python3 firmware/tools/wsjtx_fake.py --loop                # repeat until Ctrl-C
    python3 firmware/tools/wsjtx_fake.py --iface 192.168.1.20  # multicast out of this local address (several NICs)

The session (one line per 15 s FT8 period, as WSJT-X sends it):
  Heartbeat + Status (14.074 MHz FT8, receiving) and a Heartbeat every 15 s
  RX   a batch of decodes: CQs (one from Japan), a CQ DX from EA8AB, other people's QSOs
  TX   W2MXL calls CQ (Status transmitting = true, then false)
  RX   K9ABC answers W2MXL                       -> the board's CALLING YOU alert
  TX   W2MXL sends K9ABC a report (DX call = K9ABC: K9ABC's replies no longer alert)
  RX   K9ABC R-12
  TX   RR73
  RX   K9ABC 73; QSO Logged K9ABC                -> LOGGED K9ABC
  RX   more decodes; then Close (WSJT-X quits)   -> ON AIR / decodes drop out 30 s later at most
Watch-list highlighting needs the board's WSJT-X tab: e.g. a watch prefix EA8 turns EA8AB purple.
"""
import argparse
import socket
import sys
import time

import wsjtx_proto as P

PERIOD_S = 15.0

RX1 = [("CQ JA1XYZ PM95", -12), ("CQ DX EA8AB IL18", 3), ("K1ABC W9XYZ R-07", -10), ("CQ POTA KD9ABC EN61", -15),
       ("VE3XYZ N4ABC EM73", -8), ("CQ K2DEF FN31", -4)]
RX2 = [("W2MXL K9ABC EN52", -7), ("CQ JA1XYZ PM95", -14), ("K1ABC W9XYZ 73", -9), ("CQ DX EA8AB IL18", 1)]
RX3 = [("W2MXL K9ABC R-12", -6), ("CQ K2DEF FN31", -5), ("<PJ4/K1ABC> W9XYZ RR73", -18)]
RX4 = [("W2MXL K9ABC 73", -7), ("CQ JA1XYZ PM95", -13), ("CQ NA W5ABC EM12", -11)]
RX5 = [("CQ DX EA8AB IL18", 2), ("CQ JA1XYZ PM95", -15), ("K1ABC W9XYZ RR73", -12)]


class Sender:
    def __init__(self, args):
        self.id = args.id
        self.speed = args.speed
        self.verbose = not args.quiet
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
        if args.unicast:
            self.dest = (args.unicast, args.port)
        else:
            self.dest = (args.addr, args.port)
            self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1)   # WSJT-X's default TTL
            self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)  # so a listener on this host hears it
            if args.iface:
                self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(args.iface))
        self.dial = args.dial
        self.state = dict(dx_call="", tx_enabled=False, transmitting=False, decoding=False, tx_message="")
        self.last_hb = 0.0

    def send(self, b, what):
        self.sock.sendto(b, self.dest)
        if self.verbose:
            print(f"{time.strftime('%H:%M:%S')}  -> {self.dest[0]}:{self.dest[1]}  {what} ({len(b)} bytes)")

    def heartbeat(self):
        self.send(P.heartbeat(self.id), "Heartbeat")
        self.last_hb = time.monotonic()

    def status(self, **changes):
        self.state.update(changes)
        s = self.state
        self.send(P.status(self.id, dial=self.dial, **s),
                  "Status " + ("TX " + s["tx_message"] if s["transmitting"] else "RX") +
                  (" decoding" if s["decoding"] else "") + (f" dx={s['dx_call']}" if s["dx_call"] else ""))

    def wait(self, seconds):
        end = time.monotonic() + seconds / self.speed
        while True:
            left = end - time.monotonic()
            if time.monotonic() - self.last_hb >= PERIOD_S / self.speed:
                self.heartbeat()
            if left <= 0:
                return
            time.sleep(min(left, 0.25))

    def rx(self, decodes):
        """An RX period: listen 13 s, then decode (the batch arrives in the last 2 s)."""
        self.wait(12.6)
        self.status(decoding=True)
        for msg, snr in decodes:
            self.send(P.decode(msg, self.id, snr=snr), f"Decode {snr:+03d} {msg}")
            time.sleep(0.03 / self.speed)
        self.status(decoding=False)
        self.wait(PERIOD_S - 12.6 - 0.1)

    def tx(self, message):
        """A TX period: ~12.6 s on the air."""
        self.status(tx_enabled=True, transmitting=True, tx_message=message)
        self.wait(12.6)
        self.status(transmitting=False)
        self.wait(PERIOD_S - 12.6)

    def session(self):
        self.heartbeat()
        self.status()
        self.rx(RX1)
        self.tx("CQ W2MXL FN20")
        self.rx(RX2)                                   # K9ABC answers: CALLING YOU
        self.status(dx_call="K9ABC")                   # WSJT-X auto-sequence picks him
        self.tx("K9ABC W2MXL -07")
        self.rx(RX3)
        self.tx("K9ABC W2MXL RR73")
        self.rx(RX4)
        self.send(P.qso_logged("K9ABC", "EN52", tx_hz=self.dial + 1500, rpt_sent="-07", rpt_rcvd="-12"),
                  "QSO Logged K9ABC")
        self.status(tx_enabled=False, dx_call="", tx_message="")
        self.rx(RX5)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--addr", default="224.0.0.1", help="multicast group (default 224.0.0.1)")
    ap.add_argument("--port", type=int, default=2237)
    ap.add_argument("--unicast", metavar="HOST", help="send straight to this address instead of the group")
    ap.add_argument("--iface", metavar="LOCAL_IP", help="multicast out of the interface with this address")
    ap.add_argument("--id", default="WSJT-X", help="client id (WSJT-X --rig-name gives 'WSJT-X - NAME')")
    ap.add_argument("--dial", type=int, default=14074000, help="dial frequency in Hz (default 14074000)")
    ap.add_argument("--speed", type=float, default=1.0, help="time compression (5 = 3 s periods)")
    ap.add_argument("--loop", action="store_true", help="repeat the session until Ctrl-C")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()
    s = Sender(args)
    try:
        while True:
            s.session()
            if not args.loop:
                break
    except KeyboardInterrupt:
        pass
    s.send(P.close(args.id), "Close")
    return 0


if __name__ == "__main__":
    sys.exit(main())
