#!/usr/bin/env python3
"""Serial monitor for the BlueBridge Pico (standard library only).

Shows what the Pico prints and sends your key presses to it (single-key
commands, e.g. "?" for help). Reconnects when the Pico reboots.

  picoterm.py [/dev/ttyACM0]

Quit with Ctrl-].
"""
import glob
import os
import select
import sys
import termios
import time
import tty

QUIT = b"\x1d"  # Ctrl-]


def find_port() -> str | None:
    ports = sorted(glob.glob("/dev/ttyACM*"))
    return ports[0] if ports else None


def open_port(path: str) -> int:
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    attrs[4] = attrs[5] = termios.B921600   # for the UART; ignored by USB
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def main() -> None:
    wanted = sys.argv[1] if len(sys.argv) > 1 else None
    stdin = sys.stdin.fileno()
    old = termios.tcgetattr(stdin)
    tty.setcbreak(stdin)
    out = sys.stdout.buffer
    try:
        print("picoterm: Ctrl-] quits", flush=True)
        while True:
            path = wanted or find_port()
            if not path or not os.path.exists(path):
                print("picoterm: waiting for the Pico (/dev/ttyACM*)...", flush=True)
                while not (path := wanted or find_port()) or not os.path.exists(path):
                    if select.select([stdin], [], [], 0.5)[0] and os.read(stdin, 1) == QUIT:
                        return
            try:
                fd = open_port(path)
            except OSError as e:
                if e.errno == 13:
                    sys.exit(f"picoterm: permission denied on {path}. Run: "
                             "sudo usermod -aG dialout $USER (then restart WSL)")
                time.sleep(0.5)
                continue
            print(f"picoterm: connected to {path}", flush=True)
            try:
                while True:
                    ready = select.select([fd, stdin], [], [])[0]
                    if fd in ready:
                        data = os.read(fd, 4096)
                        if not data:
                            raise OSError("closed")
                        out.write(data)
                        out.flush()
                    if stdin in ready:
                        key = os.read(stdin, 1)
                        if key == QUIT:
                            return
                        os.write(fd, key)
            except OSError:
                print("\npicoterm: disconnected", flush=True)
                os.close(fd)
                time.sleep(0.5)
    finally:
        termios.tcsetattr(stdin, termios.TCSADRAIN, old)


if __name__ == "__main__":
    main()
