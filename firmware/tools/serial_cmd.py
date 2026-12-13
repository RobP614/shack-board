#!/usr/bin/env python3
"""Send one serial command to the board, print what it answers, and CLOSE the port.

Lesson from the Bills Board: holding the USB serial port open across a board reset wedged USB serial on the Mac
(the board itself was fine). So this opens the port, sends one command, reads for a few seconds, and always closes
it. DTR/RTS are forced low before opening so opening the port never resets the ESP32-S3.

    tools/.venv/bin/python firmware/tools/serial_cmd.py s            # status
    tools/.venv/bin/python firmware/tools/serial_cmd.py i --wait 2   # I2C scan + RTC
    tools/.venv/bin/python firmware/tools/serial_cmd.py u --enter    # line commands (u, u!) need Enter
    tools/.venv/bin/python firmware/tools/serial_cmd.py s --port /dev/cu.usbmodem1101

The port defaults to the only /dev/cu.usbmodem* device. Needs pyserial (tools/requirements.txt).
"""
import argparse
import glob
import sys
import time

try:
    import serial
except ImportError:
    sys.exit("pyserial missing: tools/.venv/bin/pip install -r tools/requirements.txt")


def pick_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if len(ports) != 1:
        sys.exit("found %d /dev/cu.usbmodem* ports (%s): pass --port" % (len(ports), ", ".join(ports) or "none"))
    return ports[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", help="command text, e.g. s, S, i, v, t, x, u!")
    ap.add_argument("--port", help="serial device (default: the only /dev/cu.usbmodem*)")
    ap.add_argument("--wait", type=float, default=1.5, help="seconds to read the answer (default 1.5)")
    ap.add_argument("--enter", action="store_true", help="send Enter after the command (needed for u / u!)")
    args = ap.parse_args()

    port = args.port or pick_port()
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.1
    # ESP32-S3 USB serial resets the chip when RTS is high while DTR is low. macOS raises both on open(), and pyserial
    # lowers DTR before RTS if both are preset False, which passes through exactly that state. So open with both
    # high (no reset), then drop RTS first and DTR second: never RTS-high-DTR-low.
    s.open()
    s.rts = False
    s.dtr = False
    try:
        s.reset_input_buffer()
        s.write(args.command.encode() + (b"\n" if args.enter else b""))
        s.flush()
        end = time.time() + args.wait
        while time.time() < end:
            data = s.read(4096)
            if data:
                sys.stdout.write(data.decode("utf-8", "replace"))
                sys.stdout.flush()
    finally:
        s.close()   # always: never hold the port across a reset


if __name__ == "__main__":
    main()
