#!/usr/bin/env python3
"""Pretend to be the BlueBridge Pico: send controller packets to the PSP.

Start the BlueBridge app on the PSP, connect the PSP to the PC with
its mini-USB cable (and attach it to WSL with usbipd), then run one of:

  bluebridge.py list                 show whether the PSP is visible
  bluebridge.py pattern              send a moving test pattern at 250 Hz
  bluebridge.py keys                 drive the PSP from the keyboard (rough:
                                     a terminal can't see key releases)
  bluebridge.py remote               forward winkeys.py, which reads the real
                                     keyboard on Windows (holds, several keys)
  bluebridge.py latency              measure the USB round trip

Stop with Ctrl-C. Stopping the sender should make the app switch
back to "PSP buttons" within 100 ms.
"""
import argparse
import curses
import math
import socket
import statistics
import sys
import time

import usb.core
import usb.util

import bbproto as bb


# ---- USB -------------------------------------------------------------------

class Link:
    """Bulk link to the PSP's BlueBridge USB device."""

    def __init__(self, dev: usb.core.Device):
        self.dev = dev
        try:
            cfg = dev.get_active_configuration()
        except usb.core.USBError:
            cfg = None
        if cfg is None:
            dev.set_configuration()
        try:
            if dev.is_kernel_driver_active(bb.USB_INTERFACE):
                dev.detach_kernel_driver(bb.USB_INTERFACE)
        except (NotImplementedError, usb.core.USBError):
            pass
        usb.util.claim_interface(dev, bb.USB_INTERFACE)
        self.seq = 0

    def send(self, state: bb.InputState, flags: int = 0) -> int:
        seq = self.seq
        self.dev.write(bb.EP_OUT, bb.pack_input(seq, state, flags), timeout=100)
        self.seq = (self.seq + 1) & 0xFFFF
        return seq

    def read_status(self, timeout_ms: int) -> bb.Status | None:
        try:
            data = self.dev.read(bb.EP_IN, 64, timeout=timeout_ms)
        except usb.core.USBTimeoutError:
            return None
        return bb.unpack_status(bytes(data))

    def drain(self) -> None:
        """Throw away replies left over from earlier packets."""
        while self.read_status(5) is not None:
            pass

    def close(self) -> None:
        try:
            usb.util.release_interface(self.dev, bb.USB_INTERFACE)
        except usb.core.USBError:
            pass
        usb.util.dispose_resources(self.dev)


def find_psp() -> usb.core.Device | None:
    return usb.core.find(idVendor=bb.USB_VID, idProduct=bb.USB_PID)


def open_link(wait: bool, log=print) -> Link:
    """Open the PSP, waiting for it to appear if asked to."""
    announced = False
    while True:
        dev = find_psp()
        if dev is not None:
            try:
                return Link(dev)
            except usb.core.USBError as e:
                if e.errno == 13:
                    sys.exit("Permission denied opening the PSP. Install "
                             "pc-tools/99-bluebridge.rules (see README) or "
                             "run with sudo.")
                if not wait:
                    raise
        elif not wait:
            sys.exit(f"PSP not found ({bb.USB_VID:04x}:{bb.USB_PID:04x}). "
                     "Is the app running and the PSP attached to WSL?")
        if not announced:
            log(f"Waiting for the PSP ({bb.USB_VID:04x}:{bb.USB_PID:04x})...")
            announced = True
        time.sleep(0.5)


class Pacer:
    """Sleep until fixed time slots, so packets go out at a steady rate."""

    def __init__(self, rate_hz: float):
        self.period = 1.0 / rate_hz
        self.next = time.perf_counter()

    def wait(self) -> None:
        self.next += self.period
        delay = self.next - time.perf_counter()
        if delay > 0:
            time.sleep(delay)
        elif delay < -0.1:          # fell far behind: don't try to catch up
            self.next = time.perf_counter()


# ---- Commands --------------------------------------------------------------

SPEED_NAMES = {1: "low", 2: "full", 3: "high", 4: "super"}


def cmd_list(args) -> None:
    dev = find_psp()
    if dev is None:
        sys.exit(f"PSP not found ({bb.USB_VID:04x}:{bb.USB_PID:04x}).")
    print(f"Found PSP: bus {dev.bus} address {dev.address}, "
          f"speed {SPEED_NAMES.get(dev.speed, dev.speed)}")
    for cfg in dev:
        for intf in cfg:
            print(f"  interface {intf.bInterfaceNumber} "
                  f"class 0x{intf.bInterfaceClass:02x}")
            for ep in intf:
                print(f"    endpoint 0x{ep.bEndpointAddress:02x} "
                      f"max packet {ep.wMaxPacketSize}")


def pattern_state(t: float) -> bb.InputState:
    """Each button in turn for 0.25 s; sticks circle; triggers ramp."""
    s = bb.InputState()
    s.buttons = 1 << (int(t * 4) % len(bb.BUTTONS))
    a = t * math.pi            # one turn every 2 s
    s.lx = 128 + 127 * math.cos(a)
    s.ly = 128 + 127 * math.sin(a)
    s.rx = 128 + 127 * math.cos(-a)
    s.ry = 128 + 127 * math.sin(-a)
    ramp = int((t % 2.0) / 2.0 * 255)
    s.lt, s.rt = ramp, 255 - ramp
    return s


def run_sender(args, next_state, on_tick=None, log=print) -> None:
    """Send next_state() at args.rate until Ctrl-C or args.seconds.

    Every second, asks the PSP for its counters (one packet with the echo
    flag) and reports them, through on_tick if given, else log. Reconnects
    if the PSP disappears.
    """
    link = open_link(wait=True, log=log)
    pacer = Pacer(args.rate)
    start = time.perf_counter()
    last_report = start
    sent = errors = 0
    want_echo = False
    try:
        while True:
            now = time.perf_counter()
            if args.seconds and now - start >= args.seconds:
                break
            state = next_state(now - start)
            try:
                link.send(state, bb.FLAG_ECHO if want_echo else 0)
                sent += 1
                if want_echo:
                    want_echo = False
                    st = link.read_status(20)
                    if on_tick:
                        on_tick(sent, errors, st)
                    elif st:
                        log(f"sent {sent:7d}  PSP: received {st.received:7d} "
                            f"lost {st.lost}  invalid {st.invalid}"
                            f"{'  send errors ' + str(errors) if errors else ''}")
                    else:
                        log(f"sent {sent:7d}  (no reply from the PSP)")
            except usb.core.USBTimeoutError:
                errors += 1
            except usb.core.USBError as e:
                log(f"USB error: {e}. Reconnecting...")
                link.close()
                link = open_link(wait=True, log=log)
                pacer = Pacer(args.rate)
            if now - last_report >= 1.0:
                last_report = now
                want_echo = True
            pacer.wait()
    except KeyboardInterrupt:
        pass
    finally:
        link.close()
    log(f"Stopped after {sent} packets.")


def cmd_pattern(args) -> None:
    print(f"Sending the test pattern at {args.rate} Hz. Ctrl-C stops.")
    run_sender(args, pattern_state)


REMOTE_PORT = 47800
REMOTE_TIMEOUT = 0.2    # release everything if Windows goes quiet this long


def cmd_remote(args) -> None:
    """Forward the state sent by winkeys.py (on Windows) to the PSP."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", args.port))
    sock.setblocking(False)
    latest = {"state": bb.InputState(), "time": 0.0}

    def next_state(t: float) -> bb.InputState:
        while True:
            try:
                data = sock.recv(64)
            except BlockingIOError:
                break
            s = bb.unpack_input(data)
            if s is not None:
                latest["state"] = s
                latest["time"] = time.perf_counter()
        if time.perf_counter() - latest["time"] > REMOTE_TIMEOUT:
            return bb.InputState()
        return latest["state"]

    print(f"Listening on 127.0.0.1:{args.port} for winkeys.py (run it on "
          f"Windows). Ctrl-C stops.")
    run_sender(args, next_state)


KEYMAP = {
    curses.KEY_UP: "UP", curses.KEY_DOWN: "DOWN",
    curses.KEY_LEFT: "LEFT", curses.KEY_RIGHT: "RIGHT",
    ord("i"): "NORTH", ord("j"): "WEST", ord("l"): "EAST", ord("k"): "SOUTH",
    ord("q"): "L1", ord("e"): "R1", ord("1"): "L2", ord("3"): "R2",
    ord("n"): "SELECT", ord("m"): "START", ord("p"): "HOME",
}
STICKMAP = {
    ord("w"): ("ly", 0), ord("s"): ("ly", 255),
    ord("a"): ("lx", 0), ord("d"): ("lx", 255),
    ord("t"): ("ry", 0), ord("g"): ("ry", 255),
    ord("f"): ("rx", 0), ord("h"): ("rx", 255),
}
KEYS_HELP = [
    "Arrows: D-pad    i j k l: North West South East (Triangle Square Cross Circle)",
    "q e: L1 R1    1 3: L2 R2    n: Select  m: Start  p: Home",
    "w a s d: left stick    t f g h: right stick    Ctrl-C: quit",
    "A terminal can't see key releases: each press holds for 0.25 s, and",
    "holding a key down keeps it pressed (after the key-repeat delay).",
]


def cmd_keys(args) -> None:
    curses.wrapper(lambda scr: keys_ui(scr, args))


def keys_ui(scr, args) -> None:
    hold = 0.25
    pressed: dict[str, float] = {}       # name -> release time
    sticks: dict[str, tuple[int, float]] = {}
    scr.nodelay(True)
    for row, line in enumerate(KEYS_HELP):
        scr.addstr(row, 0, line)
    scr.refresh()
    current = bb.InputState()
    info = {"line": "connecting..."}

    def next_state(t: float) -> bb.InputState:
        now = time.perf_counter()
        while (ch := scr.getch()) != -1:
            if ch in KEYMAP:
                pressed[KEYMAP[ch]] = now + hold
            elif ch in STICKMAP:
                axis, value = STICKMAP[ch]
                sticks[axis] = (value, now + hold)
        s = bb.InputState()
        for name, until in list(pressed.items()):
            if until > now:
                s.buttons |= bb.BTN[name]
            else:
                del pressed[name]
        for axis, (value, until) in list(sticks.items()):
            if until > now:
                setattr(s, axis, value)
            else:
                del sticks[axis]
        if s != current:
            current.__dict__.update(s.__dict__)
            draw()
        return s

    def on_tick(sent, errors, st) -> None:
        if st:
            info["line"] = (f"sent {sent}  PSP received {st.received}  "
                            f"lost {st.lost}  invalid {st.invalid}  "
                            f"send errors {errors}")
        else:
            info["line"] = f"sent {sent}  (no reply from the PSP)"
        draw()

    def draw() -> None:
        row = len(KEYS_HELP) + 1
        scr.move(row, 0)
        scr.clrtobot()
        scr.addstr(row, 0, f"Buttons: {bb.button_names(current.buttons)}")
        scr.addstr(row + 1, 0, f"Left stick {current.lx:3d},{current.ly:3d}   "
                               f"Right stick {current.rx:3d},{current.ry:3d}")
        scr.addstr(row + 3, 0, info["line"])
        scr.refresh()

    def log(message: str) -> None:
        info["line"] = message
        draw()

    draw()
    run_sender(args, next_state, on_tick, log)


def cmd_latency(args) -> None:
    """Round trip: packet with the echo flag out, status reply back."""
    link = open_link(wait=False)
    link.drain()
    rtts = []
    missing = 0
    state = bb.InputState()
    try:
        for i in range(args.count):
            t0 = time.perf_counter()
            seq = link.send(state, bb.FLAG_ECHO)
            while True:
                st = link.read_status(100)
                if st is None:
                    missing += 1
                    break
                if st.echo_seq == seq:
                    rtts.append((time.perf_counter() - t0) * 1000)
                    break
            time.sleep(1.0 / args.rate)
    except KeyboardInterrupt:
        pass
    finally:
        link.close()

    if not rtts:
        sys.exit("No replies from the PSP.")
    rtts.sort()

    def pct(p: float) -> float:
        return rtts[min(len(rtts) - 1, int(len(rtts) * p))]

    print(f"{len(rtts)} replies, {missing} missing")
    print(f"round trip ms: min {rtts[0]:.2f}  median {statistics.median(rtts):.2f}"
          f"  p95 {pct(0.95):.2f}  p99 {pct(0.99):.2f}  max {rtts[-1]:.2f}")
    print("One-way latency is roughly half the round trip. Under WSL, usbipd "
          "adds its own delay, so this is an upper bound.")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("list", help="show the PSP's USB device")

    for name, helptext in (("pattern", "send a moving test pattern"),
                           ("keys", "drive the PSP from the keyboard")):
        sp = sub.add_parser(name, help=helptext)
        sp.add_argument("--rate", type=float, default=bb.SEND_RATE_HZ,
                        help="packets per second (default %(default)s)")
        sp.add_argument("--seconds", type=float, default=0,
                        help="stop after this many seconds (default: run until Ctrl-C)")

    sp = sub.add_parser("remote", help="forward winkeys.py (Windows keyboard) to the PSP")
    sp.add_argument("--port", type=int, default=REMOTE_PORT)
    sp.add_argument("--rate", type=float, default=bb.SEND_RATE_HZ)
    sp.add_argument("--seconds", type=float, default=0)

    sp = sub.add_parser("latency", help="measure the USB round trip")
    sp.add_argument("--count", type=int, default=1000)
    sp.add_argument("--rate", type=float, default=100,
                    help="round trips per second (default %(default)s)")

    args = p.parse_args()
    {"list": cmd_list, "pattern": cmd_pattern, "keys": cmd_keys,
     "remote": cmd_remote, "latency": cmd_latency}[args.cmd](args)


if __name__ == "__main__":
    main()
